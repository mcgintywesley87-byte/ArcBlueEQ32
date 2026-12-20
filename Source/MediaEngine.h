#pragma once

// Media engine for the standalone's media deck.
//
// libVLC (LGPL, VideoLAN) is loaded at run time from the folder the app runs from
// (libvlc.dll + libvlccore.dll + plugins\). Nothing is linked at build time, so the app still starts
// when those files are missing; the deck then shows "media engine not found".
//
// Audio path: libVLC decodes and resamples to the device rate, hands us stereo through its
// audio callbacks (libvlc_audio_set_callbacks / libvlc_audio_set_format; libVLC 3 only offers 16-bit
// "S16N" there), we convert to float and push that into a
// lock-free single-producer/single-consumer FIFO, and the processor pulls it on the audio thread and
// mixes it into its input ahead of the EQ (ExternalAudioSource). So deck audio gets trim, the 32 bands,
// master and the -1 dBTP limiter, exactly like the sound arriving from CABLE.

#include "ExternalAudioSource.h"

#include <juce_core/juce_core.h>

#include <juce_graphics/juce_graphics.h>

#include <atomic>
#include <mutex>
#include <cstdint>
#include <memory>
#include <vector>

namespace arcblue
{
class MediaEngine final : public ExternalAudioSource
{
public:
    enum class State { noEngine, idle, opening, playing, paused, stopped, ended, error };

    struct Info
    {
        juce::String title, artist, codec;
        int sourceRate = 0, channels = 0, kbps = 0;
    };

    MediaEngine();
    ~MediaEngine() override;

    /** Tries to load libVLC from `folder` (normally the exe's folder). */
    bool load (const juce::File& folder);
    bool isAvailable() const noexcept { return instance != nullptr; }
    juce::String getVersion() const { return version; }
    juce::String getLoadError() const { return loadError; }

    /** Opens a local file or a URL (http/https/...) and starts playing at `outputRate`. */
    bool open (const juce::String& fileOrUrl, double outputRate);
    void play();
    void pause();
    void togglePlayPause();
    void stop();
    void seekSeconds (double seconds);

    /** If the audio device changed rate while playing, re-open the decoder at the new rate. */
    void followOutputRate (double outputRate);

    State getState() const;
    double getTimeSeconds() const;
    double getLengthSeconds() const;
    bool isSeekable() const;
    Info getInfo() const;
    juce::String getCurrentSource() const { return currentSource; }
    double getFormatRate() const noexcept { return (double) formatRate; }

    void setVolume (float gain01) noexcept { volume.store (juce::jlimit (0.0f, 1.0f, gain01)); }
    float getVolume() const noexcept { return volume.load(); }

    /** Peak of deck audio delivered to the processor since last call (for a level light). */
    float takePeak() noexcept { return peak.exchange (0.0f); }
    int64_t getFramesDelivered() const noexcept { return framesDelivered.load(); }
    int getFifoFrames() const noexcept { return fifo.getNumReady(); }

    /** Audio / subtitle tracks of the current media (ids are libVLC ids; subtitle -1 = off). */
    struct Track { int id; juce::String name; };
    std::vector<Track> getAudioTracks() const;
    std::vector<Track> getSubtitleTracks() const;
    int getAudioTrack() const;
    int getSubtitleTrack() const;
    void setAudioTrack (int id);
    void setSubtitleTrack (int id);
    /** Adds an external subtitle file (.srt, .ass, .ssa, .vtt, .sub) and selects it. */
    bool addSubtitleFile (const juce::File& file, bool select = true);
    /** Subtitle files next to `media` whose name starts with the media's name (e.g. Movie.srt, Movie.en.srt). */
    static juce::Array<juce::File> findMatchingSubtitles (const juce::File& media);

    /** Disc (DVD / audio CD) navigation. Menu keys: 0 select, 1 up, 2 down, 3 left, 4 right, 5 menu. */
    enum class Nav { select = 0, up = 1, down = 2, left = 3, right = 4, menu = 5 };
    void navigate (Nav n);
    int getTitleCount() const;
    int getTitle() const;
    void setTitle (int title);
    int getChapterCount() const;
    int getChapterCountForTitle (int title) const;
    int getChapter() const;
    void setChapter (int chapter);
    void nextChapter();
    void previousChapter();

    /** Video: libVLC renders RV32 frames into our buffers (vmem callbacks). */
    bool hasVideo() const noexcept { return videoWidth.load() > 0 && videoSerial.load() > 0; }
    juce::Point<int> getVideoSize() const noexcept { return visibleW.load() > 0 ? juce::Point<int> { visibleW.load(), visibleH.load() } : juce::Point<int> { videoWidth.load(), videoHeight.load() }; }
    uint64_t getVideoSerial() const noexcept { return videoSerial.load(); }
    /** Copies the newest frame into `dst` if it is newer than `lastSerial`; returns true if it did. */
    bool copyLatestFrame (juce::Image& dst, uint64_t& lastSerial);

    // ExternalAudioSource (audio thread)
    void addAudio (juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept override;

private:
    struct Api;
    std::unique_ptr<Api> api;
    juce::DynamicLibrary lib;
    void* instance = nullptr;
    void* player = nullptr;
    void* media = nullptr;
    juce::String version, loadError, currentSource;
    unsigned formatRate = 48000;

    // FIFO: interleaved stereo float frames, ~2 s at 48 kHz
    static constexpr int kFifoFrames = 96000;
    juce::AbstractFifo fifo { kFifoFrames };
    std::vector<float> fifoData;

    std::atomic<bool> consumerPaused { true }, flushPending { false }, shuttingDown { false };
    std::atomic<float> volume { 1.0f }, peak { 0.0f };
    std::atomic<int64_t> framesDelivered { 0 };
    float lastGain = 1.0f;

    void releaseMedia();
    void configureAudio (unsigned rate);

    // libVLC callbacks (decoder thread)
    static void cbPlay (void* opaque, const void* samples, unsigned count, int64_t pts);
    static void cbPause (void* opaque, int64_t pts);
    static void cbResume (void* opaque, int64_t pts);
    static void cbFlush (void* opaque, int64_t pts);
    static void cbDrain (void* opaque);
    void push (const int16_t* interleaved, int frames);

    // libVLC video callbacks (video output thread)
    static unsigned cbVideoSetup (void** opaque, char* chroma, unsigned* width, unsigned* height, unsigned* pitches, unsigned* lines);
    static void cbVideoCleanup (void* opaque);
    static void* cbVideoLock (void* opaque, void** planes);
    static void cbVideoUnlock (void* opaque, void* picture, void* const* planes);
    static void cbVideoDisplay (void* opaque, void* picture);

    std::mutex videoMutex;
    std::vector<uint8_t> videoWrite, videoFront;
    std::atomic<int> videoWidth { 0 }, videoHeight { 0 };
    std::atomic<uint64_t> videoSerial { 0 };
    double videoScale = 1.0;
    std::atomic<int> visibleW { 0 }, visibleH { 0 };

    JUCE_DECLARE_NON_COPYABLE (MediaEngine)
};
} // namespace arcblue
