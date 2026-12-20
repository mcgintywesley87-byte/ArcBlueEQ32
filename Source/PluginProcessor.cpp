#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ParametricEq.h"

#include <thread>

#include <BinaryData.h>

#include <algorithm>
#include <cmath>

namespace arcblue
{
juce::String ids::bandGain (int bandIndex)
{
    return "band" + juce::String (bandIndex + 1).paddedLeft ('0', 2) + "_gain";
}

//==============================================================================
// PeakingBiquad
//==============================================================================
void PeakingBiquad::setCoefficients (double sampleRate, double freq, double q, double gainDb) noexcept
{
    // RBJ Audio EQ Cookbook peaking filter.
    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const double cosW0 = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * q);

    const double a0 = 1.0 + alpha / A;
    b0 = (1.0 + alpha * A) / a0;
    b1 = (-2.0 * cosW0) / a0;
    b2 = (1.0 - alpha * A) / a0;
    a1 = (-2.0 * cosW0) / a0;
    a2 = (1.0 - alpha / A) / a0;
}

void PeakingBiquad::setIdentity() noexcept
{
    b0 = 1.0;
    b1 = b2 = a1 = a2 = 0.0;
}

//==============================================================================
// TruePeakLimiter
//==============================================================================
void TruePeakLimiter::prepare (double sampleRate, int numChannels, float ceilingDbTp)
{
    numChans = juce::jmax (1, numChannels);
    kOversample = juce::jmax (1, cfg.oversample);
    kTapsPerPhase = juce::jmax (2, cfg.tapsPerPhase);
    kDetectorDelay = kTapsPerPhase / 2;
    const int kNumTaps = kOversample * kTapsPerPhase;

    ceiling = juce::Decibels::decibelsToGain (ceilingDbTp);
    detectCeiling = juce::Decibels::decibelsToGain (ceilingDbTp - cfg.detectionMarginDb);

    // Polyphase interpolator: Kaiser-windowed sinc. A cutoff a little above the original
    // Nyquist keeps the passband flat right up to Nyquist (a cutoff exactly at Nyquist
    // would under-read wideband content by up to ~1 dB).
    {
        const double centre = (kNumTaps - 1) * 0.5;
        const double beta = cfg.beta;
        const auto besselI0 = [] (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k)
            {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };

        std::vector<double> h ((size_t) kNumTaps, 0.0);
        for (int k = 0; k < kNumTaps; ++k)
        {
            const double t = (k - centre) / kOversample;
            const double ft = cfg.cutoff * t;
            const double sinc = std::abs (ft) < 1.0e-12 ? 1.0
                                                        : std::sin (juce::MathConstants<double>::pi * ft)
                                                              / (juce::MathConstants<double>::pi * ft);
            const double r = (k - centre) / centre;
            const double window = besselI0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / besselI0 (beta);
            h[(size_t) k] = sinc * window;
        }

        phases.assign ((size_t) (kOversample * kTapsPerPhase), 0.0f);
        for (int p = 0; p < kOversample; ++p)
        {
            double sum = 0.0;
            for (int j = 0; j < kTapsPerPhase; ++j)
                sum += h[(size_t) (j * kOversample + p)];

            for (int j = 0; j < kTapsPerPhase; ++j)
                phases[(size_t) (p * kTapsPerPhase + j)] = (float) (h[(size_t) (j * kOversample + p)] / sum);
        }
    }

    lookahead = juce::jmax (1, juce::roundToInt (sampleRate * 0.0015)); // 1.5 ms
    holdLength = lookahead + 1;
    latency = lookahead + kDetectorDelay - 1;
    releaseCoeff = std::exp (-1.0 / (0.100 * sampleRate)); // 100 ms release

    history.assign ((size_t) numChans, std::vector<float> ((size_t) kTapsPerPhase, 0.0f));
    delay.assign ((size_t) numChans, std::vector<float> ((size_t) (latency + 1), 0.0f));
    holdBuffer.assign ((size_t) holdLength, 1.0f);
    boxBuffer.assign ((size_t) lookahead, 1.0);

    reset();
}

void TruePeakLimiter::reset()
{
    for (auto& h : history)
        std::fill (h.begin(), h.end(), 0.0f);
    for (auto& d : delay)
        std::fill (d.begin(), d.end(), 0.0f);

    std::fill (holdBuffer.begin(), holdBuffer.end(), 1.0f);
    std::fill (boxBuffer.begin(), boxBuffer.end(), 1.0);

    historyPos = delayPos = holdPos = boxPos = 0;
    boxSum = (double) lookahead;
    boxSamplesSinceRecompute = 0;
    envelope = 1.0;
}

float TruePeakLimiter::truePeakOfNewestSample (int channel, float x) noexcept
{
    auto& hist = history[(size_t) channel];
    historyPos = (historyPos + 1) % kTapsPerPhase; // caller advances once per sample (see process)
    hist[(size_t) historyPos] = x;

    float peak = 0.0f;
    for (size_t p = 0; p < (size_t) kOversample; ++p)
    {
        float y = 0.0f;
        int idx = historyPos;
        for (size_t j = 0; j < (size_t) kTapsPerPhase; ++j)
        {
            y += phases[p * (size_t) kTapsPerPhase + j] * hist[(size_t) idx]; // x[n - j]
            idx = (idx == 0 ? kTapsPerPhase - 1 : idx - 1);
        }
        peak = juce::jmax (peak, std::abs (y));
    }

    // The interpolated points lie between x[n-D] and x[n-D+1]; include both sample peaks too.
    const int i5 = (historyPos - (kDetectorDelay - 1) + kTapsPerPhase) % kTapsPerPhase;
    const int i6 = (historyPos - kDetectorDelay + kTapsPerPhase) % kTapsPerPhase;
    peak = juce::jmax (peak, std::abs (hist[(size_t) i5]), std::abs (hist[(size_t) i6]));
    return peak;
}

void TruePeakLimiter::process (juce::AudioBuffer<float>& buffer, int numChannels)
{
    const int chans = juce::jmin (numChannels, numChans);
    const int numSamples = buffer.getNumSamples();
    const int delaySize = latency + 1;
    lastBlockLimiting = false;
    lastBlockClamped = false;

    for (int i = 0; i < numSamples; ++i)
    {
        // 1) True-peak detection across all channels (history advances once per sample).
        float peak = 0.0f;
        const int savedHistoryPos = historyPos;
        for (int ch = 0; ch < chans; ++ch)
        {
            historyPos = savedHistoryPos;
            const float x = buffer.getSample (ch, i);
            peak = juce::jmax (peak, truePeakOfNewestSample (ch, x));
            delay[(size_t) ch][(size_t) delayPos] = x;
        }

        // 2) Gain needed for this peak, held over the look-ahead window.
        holdBuffer[(size_t) holdPos] = peak > detectCeiling ? detectCeiling / peak : 1.0f;
        holdPos = (holdPos + 1) % holdLength;
        const double held = (double) *std::min_element (holdBuffer.begin(), holdBuffer.end());

        // 3) Instant attack into the envelope (the box filter shapes the attack), smooth release.
        envelope = held < envelope ? held : held + (envelope - held) * releaseCoeff;

        // 4) Box-average over the look-ahead window.
        boxSum += envelope - boxBuffer[(size_t) boxPos];
        boxBuffer[(size_t) boxPos] = envelope;
        boxPos = (boxPos + 1) % lookahead;

        if (++boxSamplesSinceRecompute >= 4096) // stop floating-point drift
        {
            boxSum = 0.0;
            for (auto v : boxBuffer)
                boxSum += v;
            boxSamplesSinceRecompute = 0;
        }

        const float gain = (float) juce::jmin (1.0, boxSum / (double) lookahead);
        if (gain < 0.9999f)
            lastBlockLimiting = true;

        // 5) Delayed audio out, with a sample-peak safety clamp at the ceiling.
        const int readPos = (delayPos + 1) % delaySize;
        for (int ch = 0; ch < chans; ++ch)
        {
            const float y = delay[(size_t) ch][(size_t) readPos] * gain;
            if (y > ceiling || y < -ceiling)
                lastBlockClamped = true;
            buffer.setSample (ch, i, juce::jlimit (-ceiling, ceiling, y));
        }
        delayPos = readPos;
    }
}


//==============================================================================
// TruePeakDetector (same interpolator as the limiter, separate state)
//==============================================================================
void TruePeakDetector::prepare (int numChannels, const TruePeakLimiter::Config& cfg)
{
    numChans = juce::jmax (1, numChannels);
    kOversample = juce::jmax (1, cfg.oversample);
    kTapsPerPhase = juce::jmax (2, cfg.tapsPerPhase);
    kDetectorDelay = kTapsPerPhase / 2;
    const int kNumTaps = kOversample * kTapsPerPhase;

    const double centre = (kNumTaps - 1) * 0.5;
    const double beta = cfg.beta;
    const auto besselI0 = [] (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    };

    std::vector<double> h ((size_t) kNumTaps, 0.0);
    for (int k = 0; k < kNumTaps; ++k)
    {
        const double t = (k - centre) / kOversample;
        const double ft = cfg.cutoff * t;
        const double sinc = std::abs (ft) < 1.0e-12 ? 1.0
                                                    : std::sin (juce::MathConstants<double>::pi * ft)
                                                          / (juce::MathConstants<double>::pi * ft);
        const double r = (k - centre) / centre;
        const double window = besselI0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / besselI0 (beta);
        h[(size_t) k] = sinc * window;
    }

    phases.assign ((size_t) (kOversample * kTapsPerPhase), 0.0f);
    for (int p = 0; p < kOversample; ++p)
    {
        double sum = 0.0;
        for (int j = 0; j < kTapsPerPhase; ++j)
            sum += h[(size_t) (j * kOversample + p)];

        for (int j = 0; j < kTapsPerPhase; ++j)
            phases[(size_t) (p * kTapsPerPhase + j)] = (float) (h[(size_t) (j * kOversample + p)] / sum);
    }

    history.assign ((size_t) numChans, std::vector<float> ((size_t) kTapsPerPhase, 0.0f));
    reset();
}

void TruePeakDetector::reset()
{
    for (auto& h : history)
        std::fill (h.begin(), h.end(), 0.0f);
    historyPos = 0;
}

float TruePeakDetector::truePeakOfNewestSample (int channel, float x) noexcept
{
    auto& hist = history[(size_t) channel];
    historyPos = (historyPos + 1) % kTapsPerPhase;
    hist[(size_t) historyPos] = x;

    float peak = 0.0f;
    for (size_t p = 0; p < (size_t) kOversample; ++p)
    {
        float y = 0.0f;
        int idx = historyPos;
        for (size_t j = 0; j < (size_t) kTapsPerPhase; ++j)
        {
            y += phases[p * (size_t) kTapsPerPhase + j] * hist[(size_t) idx];
            idx = (idx == 0 ? kTapsPerPhase - 1 : idx - 1);
        }
        peak = juce::jmax (peak, std::abs (y));
    }

    const int i5 = (historyPos - (kDetectorDelay - 1) + kTapsPerPhase) % kTapsPerPhase;
    const int i6 = (historyPos - kDetectorDelay + kTapsPerPhase) % kTapsPerPhase;
    peak = juce::jmax (peak, std::abs (hist[(size_t) i5]), std::abs (hist[(size_t) i6]));
    return peak;
}

float TruePeakDetector::process (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept
{
    const int chans = juce::jmin (numChannels, numChans);
    const int numSamples = buffer.getNumSamples();
    float peak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const int savedHistoryPos = historyPos;
        for (int ch = 0; ch < chans; ++ch)
        {
            historyPos = savedHistoryPos;
            peak = juce::jmax (peak, truePeakOfNewestSample (ch, buffer.getSample (ch, i)));
        }
    }

    return peak;
}

//==============================================================================
// Processor
//==============================================================================
ArcBlueEQ32AudioProcessor::ArcBlueEQ32AudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ArcBlueEQ32", createParameterLayout())
{
    for (int b = 0; b < kNumBands; ++b)
        bandGainParams[(size_t) b] = apvts.getRawParameterValue (ids::bandGain (b));

    inputTrimParam = apvts.getRawParameterValue (ids::inputTrim);
    masterVolumeParam = apvts.getRawParameterValue (ids::masterVolume);
    bypassParam = apvts.getRawParameterValue (ids::bypass);
    eqModeParam = apvts.getRawParameterValue (ids::eqMode);

    for (int b = 0; b < kNumPeqBands; ++b)
    {
        peqParams[(size_t) b].freq = apvts.getRawParameterValue (peqIds::freq (b));
        peqParams[(size_t) b].gain = apvts.getRawParameterValue (peqIds::gain (b));
        peqParams[(size_t) b].q = apvts.getRawParameterValue (peqIds::q (b));
        peqParams[(size_t) b].on = apvts.getRawParameterValue (peqIds::on (b));
    }

    loadFactoryPresets();
    loadUserFile();
    rebuildPresetList ({});
}

juce::AudioProcessorValueTreeState::ParameterLayout ArcBlueEQ32AudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (int b = 0; b < kNumBands; ++b)
    {
        const float f = kBandFrequencies[(size_t) b];
        const auto freqText = f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz"
                                           : juce::String (f, f < 100.0f ? 1 : 0) + " Hz";

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { ids::bandGain (b), 1 },
            "Band " + juce::String (b + 1).paddedLeft ('0', 2) + " (" + freqText + ")",
            juce::NormalisableRange<float> (-kBandGainRangeDb, kBandGainRangeDb, 0.1f),
            0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
    }

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ids::inputTrim, 1 }, "Input Trim",
        juce::NormalisableRange<float> (-24.0f, 6.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ids::masterVolume, 1 }, "Master Volume",
        juce::NormalisableRange<float> (0.0f, kMasterMaxPct, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%")));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ids::bypass, 1 }, "EQ Bypass", false));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ids::eqMode, 1 }, "Parametric EQ", false));

    for (int b = 0; b < kNumPeqBands; ++b)
    {
        auto freqRange = juce::NormalisableRange<float> (kPeqMinHz, kPeqMaxHz);
        freqRange.setSkewForCentre (1000.0f);
        auto qRange = juce::NormalisableRange<float> (kPeqMinQ, kPeqMaxQ);
        qRange.setSkewForCentre (1.0f);

        const auto bandName = juce::String (peqBandName (b));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { peqIds::freq (b), 1 }, bandName + " Freq",
            freqRange, kPeqDefaultHz[(size_t) b],
            juce::AudioParameterFloatAttributes()
                .withLabel ("Hz")
                .withStringFromValueFunction ([] (float v, int) { return formatPeqFrequency (v); })
                .withValueFromStringFunction ([] (const juce::String& t) { return parsePeqFrequency (t); })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { peqIds::gain (b), 1 }, bandName + " Gain",
            juce::NormalisableRange<float> (-kPeqGainRangeDb, kPeqGainRangeDb, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; })));
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { peqIds::q (b), 1 }, bandName + " Q",
            qRange, kPeqDefaultQ[(size_t) b],
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int) { return formatPeqQ (v); })));
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { peqIds::on (b), 1 }, bandName + " On", true));
    }

    return layout;
}

void ArcBlueEQ32AudioProcessor::loadFactoryPresets()
{
    factoryPresets.clear();

    const auto json = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::presets_json, BinaryData::presets_jsonSize));
    const auto* list = json.getProperty ("presets", {}).getArray();
    if (list == nullptr)
    {
        jassertfalse; // presets.json is malformed
        return;
    }

    for (const auto& entry : *list)
    {
        const auto* gains = entry.getProperty ("gains_db", {}).getArray();
        if (gains == nullptr || gains->size() != kNumBands)
        {
            jassertfalse;
            continue;
        }

        Preset p;
        p.name = entry.getProperty ("name", "Preset").toString();
        p.category = entry.getProperty ("category", {}).toString();
        p.inputTrimDb = (float) static_cast<double> (entry.getProperty ("input_trim_db", 0.0));

        for (int b = 0; b < kNumBands; ++b)
            p.gainsDb[(size_t) b] = juce::jlimit (-kBandGainRangeDb, kBandGainRangeDb,
                                                  (float) static_cast<double> (gains->getReference (b)));

        if (auto* obj = entry.getDynamicObject())
        {
            if (obj->hasProperty ("master_percent"))
                p.masterPercent = juce::jlimit (0.0f, kMasterMaxPct,
                                                (float) static_cast<double> (obj->getProperty ("master_percent")));
            if (obj->hasProperty ("deck_volume_percent"))
                p.deckVolumePercent = juce::jlimit (0.0f, 100.0f,
                                                    (float) static_cast<double> (obj->getProperty ("deck_volume_percent")));
        }

        p.factoryId = p.name;
        factoryPresets.push_back (std::move (p));
    }
}

//==============================================================================
// User presets
//==============================================================================
namespace
{
    constexpr const char* kUserFileFormat = "arcblue-eq32-user-presets";

    juce::var presetToVar (const Preset& p)
    {
        auto* o = new juce::DynamicObject();
        if (p.isFactory())
            o->setProperty ("factory_name", p.factoryId);
        o->setProperty ("name", p.name);
        if (p.category.isNotEmpty())
            o->setProperty ("category", p.category);
        o->setProperty ("input_trim_db", std::round ((double) p.inputTrimDb * 100.0) / 100.0);
        juce::Array<juce::var> g;
        for (auto v : p.gainsDb)
            g.add (std::round ((double) v * 100.0) / 100.0);
        o->setProperty ("gains_db", g);
        if (p.masterPercent.has_value())
            o->setProperty ("master_percent", std::round ((double) *p.masterPercent * 10.0) / 10.0);
        if (p.deckVolumePercent.has_value())
            o->setProperty ("deck_volume_percent", std::round ((double) *p.deckVolumePercent * 10.0) / 10.0);
        return juce::var (o);
    }

    /** Reads one preset object. Returns false if it is unusable (no name / wrong band count). */
    bool presetFromVar (const juce::var& v, Preset& p)
    {
        auto* obj = v.getDynamicObject();
        if (obj == nullptr)
            return false;
        p.name = obj->getProperty ("name").toString().trim();
        p.factoryId = obj->getProperty ("factory_name").toString();
        p.category = obj->getProperty ("category").toString();
        p.inputTrimDb = juce::jlimit (-24.0f, 6.0f, (float) static_cast<double> (obj->getProperty ("input_trim_db")));
        const auto* gains = obj->getProperty ("gains_db").getArray();
        if (gains == nullptr || gains->size() != kNumBands)
            return false;
        for (int b = 0; b < kNumBands; ++b)
            p.gainsDb[(size_t) b] = juce::jlimit (-kBandGainRangeDb, kBandGainRangeDb, (float) static_cast<double> (gains->getReference (b)));
        if (obj->hasProperty ("master_percent"))
            p.masterPercent = juce::jlimit (0.0f, kMasterMaxPct, (float) static_cast<double> (obj->getProperty ("master_percent")));
        if (obj->hasProperty ("deck_volume_percent"))
            p.deckVolumePercent = juce::jlimit (0.0f, 100.0f, (float) static_cast<double> (obj->getProperty ("deck_volume_percent")));
        if (p.name.isEmpty())
            p.name = p.factoryId;
        return p.name.isNotEmpty();
    }
}

juce::File ArcBlueEQ32AudioProcessor::getUserPresetFile() const
{
    if (userPresetFileOverride != juce::File())
        return userPresetFileOverride;
    const auto env = juce::SystemStats::getEnvironmentVariable ("ARCBLUE_USER_PRESETS_FILE", {});
    if (env.isNotEmpty() && juce::File::isAbsolutePath (env))
        return juce::File (env);
    // Windows: %APPDATA%\Arc Blue EQ32   Linux: ~/.config/Arc Blue EQ32   macOS: ~/Library/Arc Blue EQ32
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Arc Blue EQ32").getChildFile ("user-presets.json");
}

void ArcBlueEQ32AudioProcessor::setUserPresetFile (const juce::File& file)
{
    userPresetFileOverride = file;
    reloadUserPresets();
}

void ArcBlueEQ32AudioProcessor::reloadUserPresets()
{
    const auto keep = getCurrentPresetName();
    loadUserFile();
    rebuildPresetList (keep);
}

void ArcBlueEQ32AudioProcessor::loadUserFile()
{
    factoryOverrides.clear();
    userPresets.clear();
    unknownUserFileFields = juce::var();

    const auto file = getUserPresetFile();
    if (! file.existsAsFile())
        return;

    const auto json = juce::JSON::parse (file.loadFileAsString());
    if (json.getDynamicObject() == nullptr)
        return; // unreadable: ignore it (it is only replaced when the user saves again)

    unknownUserFileFields = json;

    if (const auto* list = json.getProperty ("factory_overrides", {}).getArray())
        for (const auto& v : *list)
        {
            Preset p;
            if (presetFromVar (v, p) && p.isFactory())
                factoryOverrides.push_back (std::move (p));
        }

    if (const auto* list = json.getProperty ("user_presets", {}).getArray())
        for (const auto& v : *list)
        {
            Preset p;
            if (presetFromVar (v, p))
            {
                p.factoryId = {};
                if (p.category.isEmpty())
                    p.category = "User";
                userPresets.push_back (std::move (p));
            }
        }
}

bool ArcBlueEQ32AudioProcessor::writeUserFile() const
{
    auto* root = new juce::DynamicObject();
    // Keep fields written by a newer version.
    if (auto* old = unknownUserFileFields.getDynamicObject())
        for (const auto& prop : old->getProperties())
            root->setProperty (prop.name, prop.value);

    root->setProperty ("format", kUserFileFormat);
    root->setProperty ("version", 1);
    root->setProperty ("note", "Arc Blue EQ32 user presets. factory_overrides replace a factory preset by its factory name "
                               "(Reset in the preset menu removes the override); user_presets are your own. "
                               "The factory presets built into the app are never changed.");
    juce::Array<juce::var> ov, up;
    for (const auto& p : factoryOverrides)
        ov.add (presetToVar (p));
    for (const auto& p : userPresets)
        up.add (presetToVar (p));
    root->setProperty ("factory_overrides", ov);
    root->setProperty ("user_presets", up);

    const auto file = getUserPresetFile();
    file.getParentDirectory().createDirectory();
    return file.replaceWithText (juce::JSON::toString (juce::var (root), false));
}

void ArcBlueEQ32AudioProcessor::rebuildPresetList (const juce::String& keepSelectedName)
{
    const int oldIndex = currentPreset.load();
    juce::String oldFactoryId;
    if (juce::isPositiveAndBelow (oldIndex, (int) presets.size()))
        oldFactoryId = presets[(size_t) oldIndex].factoryId;

    presets.clear();
    for (const auto& f : factoryPresets)
    {
        auto merged = f;
        for (const auto& o : factoryOverrides)
            if (o.factoryId == f.factoryId)
            {
                merged = o;
                merged.category = f.category;
                merged.factoryId = f.factoryId;
                merged.userEdited = true;
                break;
            }
        presets.push_back (std::move (merged));
    }
    for (const auto& u : userPresets)
        presets.push_back (u);

    // Keep the selection: same factory slot, else the same name.
    int sel = -1;
    if (oldFactoryId.isNotEmpty())
        for (size_t i = 0; i < presets.size(); ++i)
            if (presets[i].factoryId == oldFactoryId)
                sel = (int) i;
    if (sel < 0 && keepSelectedName.isNotEmpty())
        sel = findPresetIndex (keepSelectedName);
    setCurrentPreset (sel);

    presetListChanged.sendChangeMessage();
}

void ArcBlueEQ32AudioProcessor::setCurrentPreset (int index)
{
    currentPreset.store (index);
    const juce::ScopedLock sl (presetNameLock);
    currentPresetName = juce::isPositiveAndBelow (index, (int) presets.size()) ? presets[(size_t) index].name : juce::String();
}

juce::String ArcBlueEQ32AudioProcessor::getCurrentPresetName() const
{
    const juce::ScopedLock sl (presetNameLock);
    return currentPresetName;
}

int ArcBlueEQ32AudioProcessor::findPresetIndex (const juce::String& name) const
{
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name == name)
            return (int) i;
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name.equalsIgnoreCase (name.trim()))
            return (int) i;
    return -1;
}

bool ArcBlueEQ32AudioProcessor::isPresetNameTaken (const juce::String& name, int ignoreIndex) const
{
    const auto n = name.trim();
    for (size_t i = 0; i < presets.size(); ++i)
        if ((int) i != ignoreIndex && presets[i].name.trim().equalsIgnoreCase (n))
            return true;
    return false;
}

bool ArcBlueEQ32AudioProcessor::hasFactoryOverrides() const
{
    return ! factoryOverrides.empty();
}

Preset ArcBlueEQ32AudioProcessor::captureCurrentSettings (const juce::String& name) const
{
    Preset p;
    p.name = name;
    for (int b = 0; b < kNumBands; ++b)
        p.gainsDb[(size_t) b] = juce::jlimit (-kBandGainRangeDb, kBandGainRangeDb, bandGainParams[(size_t) b]->load());
    p.inputTrimDb = inputTrimParam->load();
    p.masterPercent = masterVolumeParam->load();
    if (onQueryDeckVolume)
        p.deckVolumePercent = juce::jlimit (0.0f, 100.0f, onQueryDeckVolume());
    return p;
}

bool ArcBlueEQ32AudioProcessor::saveCurrentToPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return false;

    // Pick up changes another instance may have written, then find the same slot again.
    const auto target = presets[(size_t) index];
    loadUserFile();

    auto captured = captureCurrentSettings (target.name);
    if (target.isFactory())
    {
        captured.factoryId = target.factoryId;
        bool replaced = false;
        for (auto& o : factoryOverrides)
            if (o.factoryId == target.factoryId)
            {
                o = captured;
                replaced = true;
            }
        if (! replaced)
            factoryOverrides.push_back (captured);
    }
    else
    {
        captured.category = target.category.isNotEmpty() ? target.category : "User";
        bool replaced = false;
        for (auto& u : userPresets)
            if (u.name == target.name)
            {
                u = captured;
                replaced = true;
                break;
            }
        if (! replaced)
            userPresets.push_back (captured);
    }

    const bool ok = writeUserFile();
    rebuildPresetList (target.name);
    int sel = -1;
    for (size_t i = 0; i < presets.size() && sel < 0; ++i)
        if (target.isFactory() ? presets[i].factoryId == target.factoryId : presets[i].name == target.name)
            sel = (int) i;
    setCurrentPreset (sel);
    return ok;
}

int ArcBlueEQ32AudioProcessor::saveCurrentAsNewPreset (const juce::String& rawName)
{
    const auto name = rawName.trim().substring (0, 60);
    loadUserFile();
    rebuildPresetList (getCurrentPresetName());
    if (name.isEmpty() || isPresetNameTaken (name))
        return -1;

    auto p = captureCurrentSettings (name);
    p.category = "User";
    userPresets.push_back (p);
    if (! writeUserFile())
    {
        userPresets.pop_back();
        return -1;
    }
    rebuildPresetList (name);
    const int idx = findPresetIndex (name);
    setCurrentPreset (idx);
    return idx;
}

bool ArcBlueEQ32AudioProcessor::renamePreset (int index, const juce::String& rawName)
{
    const auto name = rawName.trim().substring (0, 60);
    if (! juce::isPositiveAndBelow (index, (int) presets.size()) || name.isEmpty() || isPresetNameTaken (name, index))
        return false;

    const auto target = presets[(size_t) index];
    const bool wasSelected = currentPreset.load() == index;
    loadUserFile();

    if (target.isFactory())
    {
        bool found = false;
        for (auto& o : factoryOverrides)
            if (o.factoryId == target.factoryId)
            {
                o.name = name;
                found = true;
            }
        if (! found)
        {
            auto o = target;            // keep its current values, only the name changes
            o.name = name;
            o.userEdited = false;
            factoryOverrides.push_back (o);
        }
    }
    else
    {
        for (auto& u : userPresets)
            if (u.name == target.name)
            {
                u.name = name;
                break;
            }
    }

    const bool ok = writeUserFile();
    rebuildPresetList (wasSelected ? name : getCurrentPresetName());
    if (wasSelected)
        setCurrentPreset (findPresetIndex (name));
    return ok;
}

bool ArcBlueEQ32AudioProcessor::deletePreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets.size()) || presets[(size_t) index].isFactory())
        return false;

    const auto target = presets[(size_t) index];
    const bool wasSelected = currentPreset.load() == index;
    const auto keep = wasSelected ? juce::String() : getCurrentPresetName();
    loadUserFile();

    const auto before = userPresets.size();
    userPresets.erase (std::remove_if (userPresets.begin(), userPresets.end(),
                                       [&target] (const Preset& u) { return u.name == target.name; }),
                       userPresets.end());
    const bool removed = userPresets.size() != before;

    const bool ok = writeUserFile();
    if (wasSelected)
        setCurrentPreset (-1);   // the sound stays as it is; nothing is selected any more
    rebuildPresetList (keep);
    if (wasSelected)
        setCurrentPreset (-1);
    return ok && removed;
}

bool ArcBlueEQ32AudioProcessor::resetPresetToFactory (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets.size()) || ! presets[(size_t) index].isFactory())
        return false;

    const auto factoryId = presets[(size_t) index].factoryId;
    const bool wasSelected = currentPreset.load() == index;
    loadUserFile();
    factoryOverrides.erase (std::remove_if (factoryOverrides.begin(), factoryOverrides.end(),
                                            [&factoryId] (const Preset& o) { return o.factoryId == factoryId; }),
                            factoryOverrides.end());
    const bool ok = writeUserFile();
    rebuildPresetList (getCurrentPresetName());
    if (wasSelected)
        applyPreset (index);   // hear the factory values again
    return ok;
}

void ArcBlueEQ32AudioProcessor::resetAllPresetsToFactory()
{
    const int sel = currentPreset.load();
    const bool selectedWasFactory = juce::isPositiveAndBelow (sel, (int) presets.size()) && presets[(size_t) sel].isFactory();
    loadUserFile();
    factoryOverrides.clear();
    writeUserFile();
    rebuildPresetList (getCurrentPresetName());
    if (selectedWasFactory)
        applyPreset (sel);
}

bool ArcBlueEQ32AudioProcessor::applyPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return false;

    const auto& p = presets[(size_t) index];

    const auto setParam = [this] (const juce::String& id, float value)
    {
        if (auto* param = apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (value));
            param->endChangeGesture();
        }
    };

    for (int b = 0; b < kNumBands; ++b)
        setParam (ids::bandGain (b), p.gainsDb[(size_t) b]);

    setParam (ids::inputTrim, p.inputTrimDb);
    setParam (ids::eqMode, 0.0f); // graphic presets always recall in Graphic 32
    setParametricMode (false);

    if (p.masterPercent.has_value())
        setParam (ids::masterVolume, *p.masterPercent);

    if (p.deckVolumePercent.has_value() && onApplyDeckVolume)
        onApplyDeckVolume (*p.deckVolumePercent);

    setCurrentPreset (index);
    return true;
}

bool ArcBlueEQ32AudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == out;
}

void ArcBlueEQ32AudioProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    liveSampleRate.store (sampleRate);

    for (size_t b = 0; b < (size_t) kNumBands; ++b)
    {
        bandActive[b] = (double) kBandFrequencies[b] < kMaxBandFreqRatio * sampleRate;
        bandGainSmoothers[b].reset (sampleRate, 0.03);
        bandGainSmoothers[b].setCurrentAndTargetValue (bandGainParams[b]->load());

        for (auto& f : filters[b])
            f.reset();
    }
    updateBandFilters (true);

    for (size_t b = 0; b < (size_t) kNumPeqBands; ++b)
    {
        peqFreqSmoothers[b].reset (sampleRate, 0.03);
        peqGainSmoothers[b].reset (sampleRate, 0.03);
        peqQSmoothers[b].reset (sampleRate, 0.03);
        peqFreqSmoothers[b].setCurrentAndTargetValue (peqParams[b].freq->load());
        peqQSmoothers[b].setCurrentAndTargetValue (peqParams[b].q->load());
        const float g = peqParams[b].on->load() > 0.5f ? peqParams[b].gain->load() : 0.0f;
        peqGainSmoothers[b].setCurrentAndTargetValue (g);
        for (auto& f : peqFilters[b])
            f.reset();
    }
    updateParametricFilters (true);

    inputTrimGain.reset (sampleRate, 0.05);
    inputTrimGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (inputTrimParam->load()));
    masterGain.reset (sampleRate, 0.05);
    masterGain.setCurrentAndTargetValue (masterVolumeParam->load() / 100.0f);
    eqMix.reset (sampleRate, 0.02);
    eqMix.setCurrentAndTargetValue (bypassParam->load() > 0.5f ? 0.0f : 1.0f);
    modeMix.reset (sampleRate, kModeCrossfadeSeconds);
    modeMix.setCurrentAndTargetValue (eqModeParam->load() > 0.5f ? 1.0f : 0.0f);

    limiter.prepare (sampleRate, 2, kLimiterCeilingDbTp);
    outputTruePeakDetector.prepare (2);
    outputTruePeak.store (0.0f, std::memory_order_relaxed);
    meterPeakL.store (0.0f, std::memory_order_relaxed);
    meterPeakR.store (0.0f, std::memory_order_relaxed);
    limiterLamp.store (0, std::memory_order_relaxed);
    setLatencySamples (limiter.getLatencySamples());

    bypassDelay.setSize (2, limiter.getLatencySamples() + 1);
    bypassDelay.clear();
    bypassDelayPos = 0;
}

void ArcBlueEQ32AudioProcessor::updateBandFilters (bool force)
{
    for (size_t b = 0; b < (size_t) kNumBands; ++b)
    {
        if (! bandActive[b])
        {
            if (force)
                for (auto& f : filters[b])
                    f.setIdentity();
            continue;
        }

        if (force)
        {
            const double g = (double) bandGainSmoothers[b].getCurrentValue();
            for (auto& f : filters[b])
                f.setCoefficients (currentSampleRate, (double) kBandFrequencies[b], kThirdOctaveQ, g);
        }
    }
}

void ArcBlueEQ32AudioProcessor::applyPeqBand (int band, double freq, double q, double gainDb)
{
    const auto i = (size_t) band;
    const double nyquistGuard = kMaxBandFreqRatio * currentSampleRate;
    const double f = juce::jlimit (20.0, juce::jmax (20.0, nyquistGuard), freq);
    const double qq = juce::jlimit ((double) kPeqMinQ, (double) kPeqMaxQ, q);

    if (f >= nyquistGuard)
    {
        for (auto& filter : peqFilters[i])
            filter.setIdentity();
        return;
    }

    for (auto& filter : peqFilters[i])
        setPeqBandCoefficients (filter, kPeqBandTypes[i], currentSampleRate, f, qq, gainDb);
}

void ArcBlueEQ32AudioProcessor::updateParametricFilters (bool force)
{
    for (int b = 0; b < kNumPeqBands; ++b)
    {
        if (! force)
            continue;

        applyPeqBand (b,
                      (double) peqFreqSmoothers[(size_t) b].getCurrentValue(),
                      (double) peqQSmoothers[(size_t) b].getCurrentValue(),
                      (double) peqGainSmoothers[(size_t) b].getCurrentValue());
    }
}

bool ArcBlueEQ32AudioProcessor::isParametricMode() const noexcept
{
    return eqModeParam != nullptr && eqModeParam->load() > 0.5f;
}

void ArcBlueEQ32AudioProcessor::setParametricMode (bool shouldBeParametric)
{
    if (auto* param = apvts.getParameter (ids::eqMode))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (shouldBeParametric ? 1.0f : 0.0f);
        param->endChangeGesture();
    }

    if (shouldBeParametric)
        clearPresetSelection();
}

float ArcBlueEQ32AudioProcessor::getParametricResponseDb (float freqHz) const
{
    const double sr = liveSampleRate.load() > 0.0 ? liveSampleRate.load() : 48000.0;
    double db = 0.0;

    for (int b = 0; b < kNumPeqBands; ++b)
    {
        const auto& p = peqParams[(size_t) b];
        if (p.on->load() < 0.5f)
            continue;

        EqBiquad filter;
        setPeqBandCoefficients (filter, kPeqBandTypes[(size_t) b], sr,
                                (double) p.freq->load(), (double) p.q->load(), (double) p.gain->load());
        db += filter.magnitudeDb ((double) freqHz, sr);
    }

    return (float) db;
}

void ArcBlueEQ32AudioProcessor::flattenActiveEq()
{
    const auto resetParam = [this] (const juce::String& id)
    {
        if (auto* param = apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->getDefaultValue());
            param->endChangeGesture();
        }
    };

    if (isParametricMode())
    {
        for (int b = 0; b < kNumPeqBands; ++b)
            resetParam (peqIds::gain (b));
    }
    else
    {
        for (int b = 0; b < kNumBands; ++b)
            resetParam (ids::bandGain (b));
    }
}

void ArcBlueEQ32AudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const int numChannels = juce::jmin (numIn, numOut, 2);
    const int numSamples = buffer.getNumSamples();

    // Media deck (standalone only): mixed into the input, so it goes through trim, EQ, master and limiter.
    externalSourceBusy.store (true);
    if (auto* src = externalSource.load())
        if (numChannels > 0)
            src->addAudio (buffer, numChannels, numSamples);
    externalSourceBusy.store (false);

    {
        float peakIn = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peakIn = juce::jmax (peakIn, buffer.getMagnitude (ch, 0, numSamples));
        if (peakIn > inputPeak.load (std::memory_order_relaxed))
            inputPeak.store (peakIn, std::memory_order_relaxed);
    }

    for (size_t b = 0; b < (size_t) kNumBands; ++b)
        bandGainSmoothers[b].setTargetValue (bandGainParams[b]->load());

    for (size_t b = 0; b < (size_t) kNumPeqBands; ++b)
    {
        peqFreqSmoothers[b].setTargetValue (peqParams[b].freq->load());
        peqQSmoothers[b].setTargetValue (peqParams[b].q->load());
        const float g = peqParams[b].on->load() > 0.5f ? peqParams[b].gain->load() : 0.0f;
        peqGainSmoothers[b].setTargetValue (g);
    }

    inputTrimGain.setTargetValue (juce::Decibels::decibelsToGain (inputTrimParam->load()));
    masterGain.setTargetValue (juce::jlimit (0.0f, kMasterMaxPct, masterVolumeParam->load()) / 100.0f);
    eqMix.setTargetValue (bypassParam->load() > 0.5f ? 0.0f : 1.0f);
    modeMix.setTargetValue (eqModeParam->load() > 0.5f ? 1.0f : 0.0f);

    constexpr int chunk = 32; // coefficient update rate while a band gain is gliding
    std::array<float, chunk> trim {}, mix {}, master {}, mode {};

    for (int start = 0; start < numSamples; start += chunk)
    {
        const int n = juce::jmin (chunk, numSamples - start);

        for (size_t b = 0; b < (size_t) kNumBands; ++b)
        {
            auto& sm = bandGainSmoothers[b];
            if (! sm.isSmoothing())
                continue;

            const double g = (double) sm.skip (n);
            if (bandActive[b])
                for (auto& f : filters[b])
                    f.setCoefficients (currentSampleRate, (double) kBandFrequencies[b], kThirdOctaveQ, g);
        }

        for (int b = 0; b < kNumPeqBands; ++b)
        {
            const double freq = (double) peqFreqSmoothers[(size_t) b].skip (n);
            const double q = (double) peqQSmoothers[(size_t) b].skip (n);
            const double gain = (double) peqGainSmoothers[(size_t) b].skip (n);
            applyPeqBand (b, freq, q, gain);
        }

        for (size_t i = 0; i < (size_t) n; ++i)
        {
            trim[i] = inputTrimGain.getNextValue();
            mix[i] = eqMix.getNextValue();
            master[i] = masterGain.getNextValue();
            mode[i] = modeMix.getNextValue();
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto* data = buffer.getWritePointer (ch, start);
            const auto c = (size_t) ch;

            for (size_t i = 0; i < (size_t) n; ++i)
            {
                const double dry = (double) data[i];
                const double trimmed = dry * (double) trim[i];

                double graphic = trimmed;
                for (size_t b = 0; b < (size_t) kNumBands; ++b)
                    if (bandActive[b])
                        graphic = filters[b][c].process (graphic);

                double parametric = trimmed;
                for (size_t b = 0; b < (size_t) kNumPeqBands; ++b)
                    parametric = peqFilters[b][c].process (parametric);

                const double modeAmt = (double) mode[i];
                const double wet = graphic * (1.0 - modeAmt) + parametric * modeAmt;
                const double m = (double) mix[i];
                data[i] = (float) ((wet * m + dry * (1.0 - m)) * (double) master[i]);
            }
        }
    }

    {
        const auto storeMax = [] (std::atomic<float>& slot, float peak)
        {
            float prev = slot.load (std::memory_order_relaxed);
            while (peak > prev && ! slot.compare_exchange_weak (prev, peak, std::memory_order_relaxed))
            {}
        };
        storeMax (meterPeakL, numChannels > 0 ? buffer.getMagnitude (0, 0, numSamples) : 0.0f);
        storeMax (meterPeakR, numChannels > 1 ? buffer.getMagnitude (1, 0, numSamples) : 0.0f);
    }

    limiter.process (buffer, numChannels);

    {
        float peakOut = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            peakOut = juce::jmax (peakOut, buffer.getMagnitude (ch, 0, numSamples));
        if (peakOut > outputPeak.load (std::memory_order_relaxed))
            outputPeak.store (peakOut, std::memory_order_relaxed);
    }

    {
        const float tp = outputTruePeakDetector.process (buffer, numChannels);
        float prev = outputTruePeak.load (std::memory_order_relaxed);
        while (tp > prev && ! outputTruePeak.compare_exchange_weak (prev, tp, std::memory_order_relaxed))
        {}

        const float ceilingLin = juce::Decibels::decibelsToGain (kLimiterCeilingDbTp - 0.05f);
        int lamp = 0;
        if (limiter.lastBlockWasLimiting())
            lamp = 1;
        if (limiter.lastBlockHitClamp() || tp >= ceilingLin)
            lamp = 2;

        if (lamp == 2)
            limiterLamp.store (2, std::memory_order_relaxed);
        else if (lamp == 1)
        {
            if (limiterLamp.load (std::memory_order_relaxed) < 2)
                limiterLamp.store (1, std::memory_order_relaxed);
        }
        else if (limiterLamp.load (std::memory_order_relaxed) == 1)
            limiterLamp.store (0, std::memory_order_relaxed);
    }

    // Recorder (standalone only): the exact post-limiter output.
    outputSinkBusy.store (true);
    if (auto* sink = outputSink.load())
        if (numChannels > 0)
            sink->outputAudio (buffer, numChannels, numSamples);
    outputSinkBusy.store (false);
}

void ArcBlueEQ32AudioProcessor::setExternalSource (ExternalAudioSource* source) noexcept
{
    externalSource.store (source);
    // seq_cst store above + load below: either the audio thread sees the new pointer, or we see it busy.
    while (externalSourceBusy.load())
        std::this_thread::yield();
}

void ArcBlueEQ32AudioProcessor::setOutputSink (ExternalAudioSink* sink) noexcept
{
    outputSink.store (sink);
    while (outputSinkBusy.load())
        std::this_thread::yield();
}

void ArcBlueEQ32AudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Host bypass: dry signal, delayed by the reported latency so it stays time-aligned.
    const int numChannels = juce::jmin (buffer.getNumChannels(), bypassDelay.getNumChannels());
    const int size = bypassDelay.getNumSamples();
    if (size <= 0)
        return;

    int pos = bypassDelayPos;
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const int readPos = (pos + 1) % size;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            bypassDelay.setSample (ch, pos, buffer.getSample (ch, i));
            buffer.setSample (ch, i, bypassDelay.getSample (ch, readPos));
        }
        pos = readPos;
    }
    bypassDelayPos = pos;
}

juce::AudioProcessorEditor* ArcBlueEQ32AudioProcessor::createEditor()
{
    return new ArcBlueEQ32AudioProcessorEditor (*this);
}

void ArcBlueEQ32AudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("presetIndex", currentPreset.load(), nullptr);
    state.setProperty ("presetName", getCurrentPresetName(), nullptr);
    state.setProperty ("uiScale", (double) uiScaleFull.load(), nullptr);
    state.setProperty ("uiScaleCompact", (double) uiScaleCompact.load(), nullptr);
    state.setProperty ("uiCompact", uiCompact.load(), nullptr);
    state.setProperty ("eqMode", isParametricMode(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ArcBlueEQ32AudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            int index = (int) state.getProperty ("presetIndex", -1);
            const auto name = state.getProperty ("presetName", {}).toString();
            if (name.isNotEmpty())
            {
                // Indices of user presets can move (deleted / added in another session): prefer the name.
                if (! juce::isPositiveAndBelow (index, (int) presets.size()) || presets[(size_t) index].name != name)
                    index = findPresetIndex (name);
            }
            setCurrentPreset (juce::isPositiveAndBelow (index, (int) presets.size()) ? index : -1);
            uiScaleFull.store (juce::jlimit (0.5f, 2.0f, (float) (double) state.getProperty ("uiScale", 1.0)));
            uiScaleCompact.store (juce::jlimit (0.5f, 2.0f, (float) (double) state.getProperty ("uiScaleCompact", 1.0)));
            uiCompact.store ((bool) state.getProperty ("uiCompact", false));
            apvts.replaceState (state);

            const bool hasModeParam = state.getChildWithProperty ("id", ids::eqMode).isValid();
            if (state.hasProperty ("eqMode"))
                setParametricMode ((bool) state.getProperty ("eqMode"));
            else if (! hasModeParam)
                setParametricMode (false); // older sessions had no mode parameter
        }
    }
}
} // namespace arcblue

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new arcblue::ArcBlueEQ32AudioProcessor();
}
