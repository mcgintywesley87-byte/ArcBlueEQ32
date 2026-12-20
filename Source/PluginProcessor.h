#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "ExternalAudioSource.h"
#include "ParametricEq.h"

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <vector>

namespace arcblue
{
inline constexpr int kNumBands = 32;

/** ISO 266 1/3-octave centre frequencies, 16 Hz ... 20 kHz (band 1 ... band 32). */
inline constexpr std::array<float, kNumBands> kBandFrequencies {
    16.0f,    20.0f,    25.0f,    31.5f,    40.0f,    50.0f,    63.0f,    80.0f,
    100.0f,   125.0f,   160.0f,   200.0f,   250.0f,   315.0f,   400.0f,   500.0f,
    630.0f,   800.0f,   1000.0f,  1250.0f,  1600.0f,  2000.0f,  2500.0f,  3150.0f,
    4000.0f,  5000.0f,  6300.0f,  8000.0f,  10000.0f, 12500.0f, 16000.0f, 20000.0f
};

/** Q of a 1/3-octave band: sqrt(2^N) / (2^N - 1), N = 1/3  ->  ~4.318. */
inline constexpr double kThirdOctaveQ = 4.318473046963146;

inline constexpr float kBandGainRangeDb = 12.0f;
inline constexpr float kMasterMaxPct = 200.0f;     // 100 % = 0 dB, 200 % = +6.02 dB, 0 % = silence
inline constexpr float kLimiterCeilingDbTp = -1.0f;

/** Bands whose centre is above this fraction of the sample rate are left flat (Nyquist guard). */
inline constexpr double kMaxBandFreqRatio = 0.45;

namespace ids
{
    inline const juce::String inputTrim { "input_trim" };
    inline const juce::String masterVolume { "master_volume" };
    inline const juce::String bypass { "bypass" };
    juce::String bandGain (int bandIndex); // "band01_gain" ... "band32_gain"
    using peqIds::eqMode;
}

//==============================================================================
/** RBJ peaking biquad, transposed direct form II, double precision state. */
struct PeakingBiquad
{
    void setCoefficients (double sampleRate, double freq, double q, double gainDb) noexcept;
    void setIdentity() noexcept;
    void reset() noexcept { z1 = z2 = 0.0; }

    inline double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;
};

//==============================================================================
/**
    Look-ahead true-peak limiter.

    - True peak is estimated with an 8x oversampled (96 taps per phase, Kaiser-windowed
      sinc) interpolator. The long filter keeps the response flat up to Nyquist, so even
      wideband noise is read accurately (the old 4x/24-tap filter under-read it by ~1.4 dB).
      Gain is computed against a ceiling 0.2 dB below the target for the remaining error.
    - Required gain per sample is held for the look-ahead window, release-smoothed,
      then box-averaged over the same window, so the gain is fully down before the
      peak reaches the output (no overshoot), with a smooth attack.
    - A final sample-peak clamp at the ceiling is kept as a safety net.
*/
class TruePeakLimiter
{
public:
    /** Detector tuning. Defaults are the shipping values; tests may override before prepare(). */
    struct Config
    {
        int oversample = 8;          // detection oversampling factor
        int tapsPerPhase = 96;       // interpolator length per phase (long = accurate near Nyquist)
        double cutoff = 1.0;         // interpolator cutoff, in units of the original Nyquist
        double beta = 4.0;           // Kaiser window beta
        float detectionMarginDb = 0.2f;
    };

    void setConfig (const Config& c) noexcept { cfg = c; }
    void prepare (double sampleRate, int numChannels, float ceilingDbTp);
    void reset();
    void process (juce::AudioBuffer<float>& buffer, int numChannels);

    int getLatencySamples() const noexcept { return latency; }

    /** True if the last process() call reduced gain on at least one sample. */
    bool lastBlockWasLimiting() const noexcept { return lastBlockLimiting; }

    /** True if the last process() call had to clamp a sample to the ceiling. */
    bool lastBlockHitClamp() const noexcept { return lastBlockClamped; }

private:
    float truePeakOfNewestSample (int channel, float x) noexcept;

    Config cfg;
    int kOversample = 4;
    int kTapsPerPhase = 24;
    int kDetectorDelay = 12; // interpolated points sit between x[n-D] and x[n-D+1]

    std::vector<float> phases;               // [phase][tap]
    std::vector<std::vector<float>> history; // [channel][kTapsPerPhase], newest at historyPos
    int historyPos = 0;

    std::vector<std::vector<float>> delay;   // [channel][latency + 1]
    int delayPos = 0;

    std::vector<float> holdBuffer;           // required gains for the hold window
    int holdPos = 0;
    std::vector<double> boxBuffer;           // release-smoothed gains for the averaging window
    int boxPos = 0;
    double boxSum = 0.0;
    int boxSamplesSinceRecompute = 0;

    int lookahead = 64;
    int holdLength = 65;
    int latency = 0;
    float ceiling = 1.0f;          // output clamp (the real -1.0 dBTP ceiling)
    float detectCeiling = 1.0f;    // ceiling minus the detection margin
    double envelope = 1.0;
    double releaseCoeff = 0.0;
    int numChans = 2;

    bool lastBlockLimiting = false;
    bool lastBlockClamped = false;
};

//==============================================================================
/** Same 8x / 96-tap Kaiser-windowed-sinc true-peak detector the limiter uses,
    kept as a separate instance so output metering cannot change limiter state. */
class TruePeakDetector
{
public:
    void prepare (int numChannels, const TruePeakLimiter::Config& cfg = {});
    void reset();

    /** Returns the maximum true-peak (linear gain) in this block. */
    float process (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept;

private:
    float truePeakOfNewestSample (int channel, float x) noexcept;

    int kOversample = 8;
    int kTapsPerPhase = 96;
    int kDetectorDelay = 48;
    std::vector<float> phases;
    std::vector<std::vector<float>> history;
    int historyPos = 0;
    int numChans = 2;
};


//==============================================================================
struct Preset
{
    juce::String name;
    juce::String category;
    float inputTrimDb = 0.0f;
    std::array<float, kNumBands> gainsDb {};
    // Optional: only presets that set these change those controls.
    std::optional<float> masterPercent;         // 100 = unity, 200 = +6.02 dB
    std::optional<float> deckVolumePercent;     // 0-100; Standalone only

    // User preset layer (see user-presets.json). Factory slots keep their factory name as id.
    juce::String factoryId;                     // non-empty = a factory slot (id = its name in presets.json)
    bool userEdited = false;                    // factory slot whose values / name come from the user's file

    bool isFactory() const noexcept { return factoryId.isNotEmpty(); }
    bool isUser() const noexcept    { return factoryId.isEmpty(); }
};

//==============================================================================
class ArcBlueEQ32AudioProcessor final : public juce::AudioProcessor
{
public:
    ArcBlueEQ32AudioProcessor();
    ~ArcBlueEQ32AudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    /** Loads factory preset `index` (0-based) from the embedded presets.json.
        Always sets the 32 band gains and input trim. If the preset includes master_percent,
        also sets the master dial; if it includes deck_volume_percent, asks the Standalone
        media deck (when present) to set its volume. Never touches bypass or the limiter.
        Presets without those optional fields leave master and deck volume alone. */
    bool applyPreset (int index);
    const std::vector<Preset>& getPresets() const noexcept { return presets; }
    int getCurrentPresetIndex() const noexcept { return currentPreset.load(); }

    //==============================================================================
    // User presets (message thread only). The embedded factory set is never modified: the user's
    // changes live in user-presets.json (%APPDATA%\Arc Blue EQ32 on Windows, ~/.config/Arc Blue EQ32
    // on Linux) and are merged over the factory list by factory name. getPresets() returns the merged
    // list: the factory slots in factory order (with any user override applied), then the user's own.

    /** Overwrite slot `index` with the current settings (bands, trim, master, deck volume). */
    bool saveCurrentToPreset (int index);
    /** Add a new user preset from the current settings. Returns its index, or -1 (empty / taken name). */
    int saveCurrentAsNewPreset (const juce::String& name);
    /** Rename any slot (a factory slot keeps its factory id, so Reset brings the old name back). */
    bool renamePreset (int index, const juce::String& newName);
    /** Delete a user preset (factory slots can only be reset). */
    bool deletePreset (int index);
    /** Put a factory slot back to its factory name and values (re-applies it if it is selected). */
    bool resetPresetToFactory (int index);
    /** Remove every factory override. The user's own presets are kept. */
    void resetAllPresetsToFactory();

    /** Nothing selected any more (FLAT, or settings no longer match a slot). Does not change the sound. */
    void clearPresetSelection() { setCurrentPreset (-1); }

    bool isPresetNameTaken (const juce::String& name, int ignoreIndex = -1) const;
    bool hasFactoryOverrides() const;
    int findPresetIndex (const juce::String& name) const;
    Preset captureCurrentSettings (const juce::String& name) const;

    /** Where user presets are stored. ARCBLUE_USER_PRESETS_FILE overrides it (tests). */
    juce::File getUserPresetFile() const;
    /** Point at another file and reload (tests). */
    void setUserPresetFile (const juce::File& file);
    /** Re-read the user file and rebuild the merged list (keeps the current selection by name). */
    void reloadUserPresets();

    /** Sends a change message whenever the preset list (names / order / edited flags) changes. */
    juce::ChangeBroadcaster presetListChanged;

    /** The Standalone media deck registers this so a saved preset can remember the deck volume. */
    std::function<float()> onQueryDeckVolume;

    //==============================================================================
    // Editor size / mode, saved with the plugin state (the Standalone saves it on close).
    std::atomic<float> uiScaleFull { 1.0f }, uiScaleCompact { 1.0f };
    std::atomic<bool> uiCompact { false };

    /** The Standalone media deck registers this so a preset can set deck volume.
        Left empty in the VST3 (no deck), so those presets ignore deck volume there. */
    std::function<void (float /* percent, 0-100 */)> onApplyDeckVolume;

    juce::AudioProcessorValueTreeState apvts;

    /** Attach / detach a source mixed in ahead of the EQ. Detaching (nullptr) waits until the audio
        thread is no longer using the old source, so the caller may delete it right afterwards. */
    void setExternalSource (ExternalAudioSource* source) noexcept;

    /** Attach / detach a tap on the final output (post-limiter). Detaching waits like setExternalSource. */
    void setOutputSink (ExternalAudioSink* sink) noexcept;

    /** Sample rate the audio device is currently running at (0 before the first prepareToPlay). */
    double getLiveSampleRate() const noexcept { return liveSampleRate.load(); }

    bool isParametricMode() const noexcept;
    void setParametricMode (bool shouldBeParametric);
    /** Combined parametric magnitude at `freqHz` from the current APVTS values (UI curve). */
    float getParametricResponseDb (float freqHz) const;
    /** Flatten the active EQ: 32 graphic gains, or the 6 parametric gains. */
    void flattenActiveEq();

    /** Peak of the audio seen since the UI last cleared it (for the IN / OUT lights). */
    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    /** Pre-limiter sample peak per channel, max since the UI last exchanged it. */
    std::atomic<float> meterPeakL { 0.0f }, meterPeakR { 0.0f };

    /** Held maximum output true-peak (linear). Sticky until resetTruePeakHold(). */
    std::atomic<float> outputTruePeak { 0.0f };

    /** 0 = idle, 1 = limiting, 2 = ceiling hit (sticky until resetTruePeakHold). */
    std::atomic<int> limiterLamp { 0 };

    void resetTruePeakHold() noexcept
    {
        outputTruePeak.store (0.0f, std::memory_order_relaxed);
        if (limiterLamp.load (std::memory_order_relaxed) >= 2)
            limiterLamp.store (0, std::memory_order_relaxed);
    }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void loadFactoryPresets();
    void updateBandFilters (bool force);
    void updateParametricFilters (bool force);
    void applyPeqBand (int band, double freq, double q, double gainDb);

    // User preset layer
    void loadUserFile();
    bool writeUserFile() const;
    void rebuildPresetList (const juce::String& keepSelectedName);
    void setCurrentPreset (int index);
    juce::String getCurrentPresetName() const;

    std::vector<Preset> factoryPresets;     // pristine, from BinaryData
    std::vector<Preset> factoryOverrides;   // user versions of factory slots (factoryId set)
    std::vector<Preset> userPresets;        // the user's own presets
    std::vector<Preset> presets;            // merged list shown in the UI
    juce::File userPresetFileOverride;
    juce::var unknownUserFileFields;        // round-tripped so a newer file is not trimmed

    std::atomic<int> currentPreset { -1 };
    mutable juce::CriticalSection presetNameLock;
    juce::String currentPresetName;         // read by getStateInformation (any thread)

    std::array<std::atomic<float>*, kNumBands> bandGainParams {};
    std::atomic<float>* inputTrimParam = nullptr;
    std::atomic<float>* masterVolumeParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* eqModeParam = nullptr;

    struct PeqBandParams
    {
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* on = nullptr;
    };
    std::array<PeqBandParams, kNumPeqBands> peqParams {};

    // [band][channel]
    std::array<std::array<PeakingBiquad, 2>, kNumBands> filters {};
    std::array<juce::SmoothedValue<float>, kNumBands> bandGainSmoothers;
    std::array<bool, kNumBands> bandActive {};

    std::array<std::array<EqBiquad, 2>, kNumPeqBands> peqFilters {};
    std::array<juce::SmoothedValue<float>, kNumPeqBands> peqFreqSmoothers;
    std::array<juce::SmoothedValue<float>, kNumPeqBands> peqGainSmoothers;
    std::array<juce::SmoothedValue<float>, kNumPeqBands> peqQSmoothers;

    juce::SmoothedValue<float> inputTrimGain;
    juce::SmoothedValue<float> masterGain;
    juce::SmoothedValue<float> eqMix;   // 1 = EQ in, 0 = EQ bypassed (click-free crossfade)
    juce::SmoothedValue<float> modeMix; // 0 = Graphic 32, 1 = Parametric 6 (15 ms crossfade)

    TruePeakLimiter limiter;
    TruePeakDetector outputTruePeakDetector;

    // Host-bypass delay line so bypassed audio stays time-aligned with the reported latency.
    juce::AudioBuffer<float> bypassDelay;
    int bypassDelayPos = 0;

    double currentSampleRate = 44100.0;
    std::atomic<double> liveSampleRate { 0.0 };

    std::atomic<ExternalAudioSource*> externalSource { nullptr };
    std::atomic<bool> externalSourceBusy { false };
    std::atomic<ExternalAudioSink*> outputSink { nullptr };
    std::atomic<bool> outputSinkBusy { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArcBlueEQ32AudioProcessor)
};
} // namespace arcblue
