#include "MediaEngine.h"

#include <chrono>
#include <cstring>
#include <thread>

namespace arcblue
{
namespace
{
    // Minimal libVLC 3.x ABI (no SDK headers needed: everything is resolved at run time).
    struct VlcAudioTrack
    {
        unsigned channels;
        unsigned rate;
    };

    struct VlcTrack
    {
        uint32_t codec;
        uint32_t originalFourcc;
        int id;
        int type; // -1 unknown, 0 audio, 1 video, 2 text
        int profile;
        int level;
        void* detail; // VlcAudioTrack* for audio
        unsigned bitrate;
        char* language;
        char* description;
    };

    struct VlcTrackDescription
    {
        int id;
        char* name;
        VlcTrackDescription* next;
    };

    using PlayCb = void (*) (void*, const void*, unsigned, int64_t);
    using PtsCb = void (*) (void*, int64_t);
    using DrainCb = void (*) (void*);
    using VLockCb = void* (*) (void*, void**);
    using VUnlockCb = void (*) (void*, void*, void* const*);
    using VDisplayCb = void (*) (void*, void*);
    using VSetupCb = unsigned (*) (void**, char*, unsigned*, unsigned*, unsigned*, unsigned*);
    using VCleanupCb = void (*) (void*);

    juce::String fourccToString (uint32_t c)
    {
        juce::String s;
        for (int i = 0; i < 4; ++i)
        {
            const auto ch = (char) ((c >> (8 * i)) & 0xff);
            if (ch > 32 && ch < 127)
                s << juce::String::charToString ((juce::juce_wchar) ch);
        }
        s = s.toUpperCase();
        if (s == "MPGA" || s == "MP3") return "MP3";
        if (s == "MP4A") return "AAC";
        if (s == "VORB") return "VORBIS";
        if (s == "ARAW" || s.startsWith ("S16") || s.startsWith ("S24") || s.startsWith ("S32")
            || s.startsWith ("F32") || s.startsWith ("F64") || s == "U8") return "PCM";
        return s;
    }
}

struct MediaEngine::Api
{
    void* (*newInstance) (int, const char* const*) = nullptr;
    void (*release) (void*) = nullptr;
    const char* (*getVersion)() = nullptr;
    const char* (*errmsg)() = nullptr;
    void (*freeMem) (void*) = nullptr;
    void* (*mediaNewPath) (void*, const char*) = nullptr;
    void* (*mediaNewLocation) (void*, const char*) = nullptr;
    void (*mediaRelease) (void*) = nullptr;
    char* (*mediaGetMeta) (void*, int) = nullptr;
    unsigned (*mediaTracksGet) (void*, VlcTrack***) = nullptr;
    void (*mediaTracksRelease) (VlcTrack**, unsigned) = nullptr;
    void* (*playerNew) (void*) = nullptr;
    void (*playerRelease) (void*) = nullptr;
    void (*playerSetMedia) (void*, void*) = nullptr;
    int (*playerPlay) (void*) = nullptr;
    void (*playerSetPause) (void*, int) = nullptr;
    void (*playerStop) (void*) = nullptr;
    int64_t (*playerGetTime) (void*) = nullptr;
    void (*playerSetTime) (void*, int64_t) = nullptr;
    int64_t (*playerGetLength) (void*) = nullptr;
    int (*playerGetState) (void*) = nullptr;
    int (*playerIsSeekable) (void*) = nullptr;
    void (*audioSetCallbacks) (void*, PlayCb, PtsCb, PtsCb, PtsCb, DrainCb, void*) = nullptr;
    void (*audioSetFormat) (void*, const char*, unsigned, unsigned) = nullptr;
    void (*videoSetCallbacks) (void*, VLockCb, VUnlockCb, VDisplayCb, void*) = nullptr;
    void (*videoSetFormatCallbacks) (void*, VSetupCb, VCleanupCb) = nullptr;
    int (*videoGetSize) (void*, unsigned, unsigned*, unsigned*) = nullptr;
    VlcTrackDescription* (*audioGetTrackDescription) (void*) = nullptr;
    int (*audioGetTrack) (void*) = nullptr;
    int (*audioSetTrack) (void*, int) = nullptr;
    VlcTrackDescription* (*spuGetDescription) (void*) = nullptr;
    int (*spuGet) (void*) = nullptr;
    int (*spuSet) (void*, int) = nullptr;
    void (*trackDescriptionRelease) (VlcTrackDescription*) = nullptr;
    int (*addSlave) (void*, int, const char*, bool) = nullptr;
    void (*navigate) (void*, unsigned) = nullptr;
    int (*getTitleCount) (void*) = nullptr;
    int (*getTitle) (void*) = nullptr;
    void (*setTitle) (void*, int) = nullptr;
    int (*getChapterCount) (void*) = nullptr;
    int (*getChapterCountForTitle) (void*, int) = nullptr;
    int (*getChapter) (void*) = nullptr;
    void (*setChapter) (void*, int) = nullptr;
    void (*nextChapter) (void*) = nullptr;
    void (*previousChapter) (void*) = nullptr;
};

MediaEngine::MediaEngine() : api (std::make_unique<Api>())
{
    fifoData.resize ((size_t) kFifoFrames * 2, 0.0f);
}

MediaEngine::~MediaEngine()
{
    shuttingDown.store (true);
    consumerPaused.store (true);

    if (player != nullptr)
    {
        api->playerStop (player);
        api->playerRelease (player);
        player = nullptr;
    }
    releaseMedia();
    if (instance != nullptr)
    {
        api->release (instance);
        instance = nullptr;
    }
    // lib closes in its destructor
}

bool MediaEngine::load (const juce::File& folder)
{
    if (instance != nullptr)
        return true;

    juce::StringArray candidates;
   #if JUCE_WINDOWS
    candidates.add (folder.getChildFile ("libvlc.dll").getFullPathName());
    if (! folder.getChildFile ("libvlccore.dll").existsAsFile() || ! folder.getChildFile ("plugins").isDirectory())
    {
        loadError = "libvlc.dll / libvlccore.dll / plugins not found next to the app";
        return false;
    }
   #elif JUCE_MAC
    candidates.add (folder.getChildFile ("libvlc.dylib").getFullPathName());
   #else
    candidates.add (folder.getChildFile ("libvlc.so.5").getFullPathName());
    candidates.add ("libvlc.so.5");
   #endif

    bool opened = false;
    for (auto& c : candidates)
        if (lib.open (c))
        {
            opened = true;
            break;
        }

    if (! opened)
    {
        loadError = "libvlc library not found";
        return false;
    }

    bool missing = false;
    const auto get = [this, &missing] (auto& fn, const char* name)
    {
        fn = reinterpret_cast<std::remove_reference_t<decltype (fn)>> (lib.getFunction (name));
        if (fn == nullptr)
            missing = true;
    };

    get (api->newInstance, "libvlc_new");
    get (api->release, "libvlc_release");
    get (api->getVersion, "libvlc_get_version");
    get (api->errmsg, "libvlc_errmsg");
    get (api->freeMem, "libvlc_free");
    get (api->mediaNewPath, "libvlc_media_new_path");
    get (api->mediaNewLocation, "libvlc_media_new_location");
    get (api->mediaRelease, "libvlc_media_release");
    get (api->mediaGetMeta, "libvlc_media_get_meta");
    get (api->mediaTracksGet, "libvlc_media_tracks_get");
    get (api->mediaTracksRelease, "libvlc_media_tracks_release");
    get (api->playerNew, "libvlc_media_player_new");
    get (api->playerRelease, "libvlc_media_player_release");
    get (api->playerSetMedia, "libvlc_media_player_set_media");
    get (api->playerPlay, "libvlc_media_player_play");
    get (api->playerSetPause, "libvlc_media_player_set_pause");
    get (api->playerStop, "libvlc_media_player_stop");
    get (api->playerGetTime, "libvlc_media_player_get_time");
    get (api->playerSetTime, "libvlc_media_player_set_time");
    get (api->playerGetLength, "libvlc_media_player_get_length");
    get (api->playerGetState, "libvlc_media_player_get_state");
    get (api->playerIsSeekable, "libvlc_media_player_is_seekable");
    get (api->audioSetCallbacks, "libvlc_audio_set_callbacks");
    get (api->audioSetFormat, "libvlc_audio_set_format");
    get (api->videoSetCallbacks, "libvlc_video_set_callbacks");
    get (api->videoSetFormatCallbacks, "libvlc_video_set_format_callbacks");
    get (api->videoGetSize, "libvlc_video_get_size");
    get (api->audioGetTrackDescription, "libvlc_audio_get_track_description");
    get (api->audioGetTrack, "libvlc_audio_get_track");
    get (api->audioSetTrack, "libvlc_audio_set_track");
    get (api->spuGetDescription, "libvlc_video_get_spu_description");
    get (api->spuGet, "libvlc_video_get_spu");
    get (api->spuSet, "libvlc_video_set_spu");
    get (api->trackDescriptionRelease, "libvlc_track_description_list_release");
    get (api->addSlave, "libvlc_media_player_add_slave");
    get (api->navigate, "libvlc_media_player_navigate");
    get (api->getTitleCount, "libvlc_media_player_get_title_count");
    get (api->getTitle, "libvlc_media_player_get_title");
    get (api->setTitle, "libvlc_media_player_set_title");
    get (api->getChapterCount, "libvlc_media_player_get_chapter_count");
    get (api->getChapterCountForTitle, "libvlc_media_player_get_chapter_count_for_title");
    get (api->getChapter, "libvlc_media_player_get_chapter");
    get (api->setChapter, "libvlc_media_player_set_chapter");
    get (api->nextChapter, "libvlc_media_player_next_chapter");
    get (api->previousChapter, "libvlc_media_player_previous_chapter");

    if (missing)
    {
        loadError = "libvlc is not version 3.x (missing functions)";
        lib.close();
        return false;
    }

    version = juce::String::fromUTF8 (api->getVersion());
    if (! version.startsWith ("3."))
    {
        loadError = "libvlc " + version + " not supported (needs 3.x)";
        lib.close();
        return false;
    }

    // Subtitle files are matched by the deck itself (findMatchingSubtitles), so libVLC's own
    // folder scan is off to avoid loading the same file twice.
    const char* args[] = { "--quiet", "--no-stats", "--no-video-title-show", "--no-sub-autodetect-file" };
    instance = api->newInstance ((int) std::size (args), args);
    if (instance == nullptr)
        instance = api->newInstance (0, nullptr);

    if (instance == nullptr)
    {
        const char* e = api->errmsg();
        loadError = "libvlc failed to start" + (e != nullptr ? juce::String (": ") + e : juce::String());
        lib.close();
        return false;
    }

    player = api->playerNew (instance);
    if (player == nullptr)
    {
        loadError = "libvlc could not create a player";
        api->release (instance);
        instance = nullptr;
        lib.close();
        return false;
    }

    api->audioSetCallbacks (player, &MediaEngine::cbPlay, &MediaEngine::cbPause, &MediaEngine::cbResume,
                            &MediaEngine::cbFlush, &MediaEngine::cbDrain, this);
    api->videoSetCallbacks (player, &MediaEngine::cbVideoLock, &MediaEngine::cbVideoUnlock, &MediaEngine::cbVideoDisplay, this);
    api->videoSetFormatCallbacks (player, &MediaEngine::cbVideoSetup, &MediaEngine::cbVideoCleanup);
    return true;
}

void MediaEngine::releaseMedia()
{
    if (media != nullptr)
    {
        api->mediaRelease (media);
        media = nullptr;
    }
}

void MediaEngine::configureAudio (unsigned rate)
{
    formatRate = rate > 0 ? rate : 48000;
    api->audioSetFormat (player, "S16N", formatRate, 2); // libVLC 3 audio callbacks only deliver S16N
}

bool MediaEngine::open (const juce::String& fileOrUrl, double outputRate)
{
    if (! isAvailable())
        return false;

    stop();
    releaseMedia();

    const auto src = fileOrUrl.trim().unquoted();
    const bool isFile = juce::File::isAbsolutePath (src) && juce::File (src).existsAsFile();

    if (isFile)
        media = api->mediaNewPath (instance, juce::File (src).getFullPathName().toRawUTF8());
    else if (src.contains ("://"))
        media = api->mediaNewLocation (instance, src.toRawUTF8());

    if (media == nullptr)
        return false;

    currentSource = src;
    configureAudio ((unsigned) juce::roundToInt (outputRate));
    api->playerSetMedia (player, media);
    play();
    return true;
}

void MediaEngine::play()
{
    if (player == nullptr || media == nullptr)
        return;

    const auto st = getState();
    if (st == State::ended || st == State::error)
        stop(); // libVLC 3 needs a stop before it will play the same media again
    consumerPaused.store (false);
    if (st == State::paused)
        api->playerSetPause (player, 0);
    else if (st != State::playing && st != State::opening)
        api->playerPlay (player);
}

void MediaEngine::pause()
{
    if (player == nullptr)
        return;
    consumerPaused.store (true); // stop pulling now; libVLC catches up a moment later
    api->playerSetPause (player, 1);
}

void MediaEngine::togglePlayPause()
{
    const auto st = getState();
    if (st == State::playing || st == State::opening)
        pause();
    else
        play();
}

void MediaEngine::stop()
{
    if (player == nullptr)
        return;
    consumerPaused.store (true);
    shuttingDown.store (true); // unblocks a waiting cbPlay so libVLC can stop
    api->playerStop (player);
    shuttingDown.store (false);
    flushPending.store (true);

    // libVLC is stopped, so nothing new can arrive: wait (briefly) for the audio thread to empty the
    // FIFO now, so the old track's tail cannot eat the start of the next one.
    for (int i = 0; i < 40 && flushPending.load(); ++i)
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
}

void MediaEngine::seekSeconds (double seconds)
{
    if (player != nullptr && media != nullptr)
        api->playerSetTime (player, (int64_t) (juce::jmax (0.0, seconds) * 1000.0));
}

void MediaEngine::followOutputRate (double outputRate)
{
    const auto rate = (unsigned) juce::roundToInt (outputRate);
    if (player == nullptr || media == nullptr || rate == 0 || rate == formatRate)
        return;

    const auto st = getState();
    if (st != State::playing && st != State::paused && st != State::opening)
    {
        formatRate = rate; // applied on next open/play
        return;
    }

    const auto t = api->playerGetTime (player);
    stop();
    configureAudio (rate);
    consumerPaused.store (false);
    api->playerPlay (player);
    if (t > 0)
        api->playerSetTime (player, t);
    if (st == State::paused)
        pause();
}

MediaEngine::State MediaEngine::getState() const
{
    if (player == nullptr)
        return State::noEngine;
    if (media == nullptr)
        return State::idle;

    switch (api->playerGetState (player))
    {
        case 1: case 2: return State::opening;
        case 3: return State::playing;
        case 4: return State::paused;
        case 5: return State::stopped;
        case 6: return State::ended;
        case 7: return State::error;
        default: return State::idle;
    }
}

double MediaEngine::getTimeSeconds() const
{
    if (player == nullptr || media == nullptr)
        return 0.0;
    return juce::jmax ((int64_t) 0, api->playerGetTime (player)) / 1000.0;
}

double MediaEngine::getLengthSeconds() const
{
    if (player == nullptr || media == nullptr)
        return 0.0;
    return juce::jmax ((int64_t) 0, api->playerGetLength (player)) / 1000.0;
}

bool MediaEngine::isSeekable() const
{
    return player != nullptr && media != nullptr && api->playerIsSeekable (player) != 0;
}

MediaEngine::Info MediaEngine::getInfo() const
{
    Info info;
    if (media == nullptr)
        return info;

    const auto meta = [this] (int what)
    {
        juce::String s;
        if (char* m = api->mediaGetMeta (media, what))
        {
            s = juce::String::fromUTF8 (m);
            api->freeMem (m);
        }
        return s;
    };
    info.title = meta (0);  // libvlc_meta_Title
    info.artist = meta (1); // libvlc_meta_Artist

    VlcTrack** tracks = nullptr;
    const unsigned n = api->mediaTracksGet (media, &tracks);
    for (unsigned i = 0; i < n && tracks != nullptr; ++i)
    {
        const auto* t = tracks[i];
        if (t == nullptr || t->type != 0)
            continue;
        info.codec = fourccToString (t->codec);
        info.kbps = (int) (t->bitrate / 1000);
        if (const auto* a = static_cast<const VlcAudioTrack*> (t->detail))
        {
            info.sourceRate = (int) a->rate;
            info.channels = (int) a->channels;
        }
        break;
    }
    if (tracks != nullptr)
        api->mediaTracksRelease (tracks, n);

    return info;
}

//==============================================================================
void MediaEngine::push (const int16_t* interleaved, int frames)
{
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + milliseconds (1000);

    while (frames > 0)
    {
        if (shuttingDown.load())
            return;

        const int space = fifo.getFreeSpace();
        if (space <= 0)
        {
            // Full: wait for the audio device to pull. While paused wait as long as it takes;
            // otherwise give up after 1 s (device not running) and drop.
            if (! consumerPaused.load() && steady_clock::now() > deadline)
                return;
            std::this_thread::sleep_for (milliseconds (4));
            continue;
        }

        const int n = juce::jmin (space, frames);
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        constexpr float scale = 1.0f / 32768.0f;
        for (int i = 0; i < n1 * 2; ++i)
            fifoData[(size_t) s1 * 2 + (size_t) i] = (float) interleaved[i] * scale;
        for (int i = 0; i < n2 * 2; ++i)
            fifoData[(size_t) s2 * 2 + (size_t) i] = (float) interleaved[n1 * 2 + i] * scale;
        fifo.finishedWrite (n1 + n2);

        interleaved += (size_t) (n1 + n2) * 2;
        frames -= n1 + n2;
    }
}

void MediaEngine::addAudio (juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept
{
    if (flushPending.exchange (false))
    {
        int s1, n1, s2, n2;
        fifo.prepareToRead (fifo.getNumReady(), s1, n1, s2, n2);
        fifo.finishedRead (n1 + n2);
    }

    if (consumerPaused.load())
        return;

    const int want = juce::jmin (numSamples, fifo.getNumReady());
    if (want <= 0)
        return;

    const float target = volume.load();
    const float start = lastGain;
    lastGain = target;
    const float step = (target - start) / (float) juce::jmax (1, want);

    int s1, n1, s2, n2;
    fifo.prepareToRead (want, s1, n1, s2, n2);

    auto* l = buffer.getWritePointer (0);
    auto* r = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;
    float pk = 0.0f;
    int outIndex = 0;

    const auto mix = [&] (int startFrame, int count)
    {
        const float* src = fifoData.data() + (size_t) startFrame * 2;
        for (int i = 0; i < count; ++i, ++outIndex)
        {
            const float g = start + step * (float) outIndex;
            const float a = src[2 * i] * g;
            const float b = src[2 * i + 1] * g;
            if (r != nullptr)
            {
                l[outIndex] += a;
                r[outIndex] += b;
            }
            else
            {
                l[outIndex] += 0.5f * (a + b);
            }
            pk = juce::jmax (pk, std::abs (a), std::abs (b));
        }
    };
    mix (s1, n1);
    mix (s2, n2);
    fifo.finishedRead (n1 + n2);

    framesDelivered.fetch_add (n1 + n2, std::memory_order_relaxed);
    if (pk > peak.load (std::memory_order_relaxed))
        peak.store (pk, std::memory_order_relaxed);
}

//==============================================================================
namespace
{
    template <typename Fn>
    std::vector<MediaEngine::Track> readTracks (VlcTrackDescription* list, Fn&& release)
    {
        std::vector<MediaEngine::Track> out;
        for (auto* d = list; d != nullptr; d = d->next)
            out.push_back ({ d->id, d->name != nullptr ? juce::String::fromUTF8 (d->name) : juce::String ("Track " + juce::String (d->id)) });
        if (list != nullptr)
            release (list);
        return out;
    }
}

std::vector<MediaEngine::Track> MediaEngine::getAudioTracks() const
{
    if (player == nullptr || media == nullptr)
        return {};
    return readTracks (api->audioGetTrackDescription (player), api->trackDescriptionRelease);
}

std::vector<MediaEngine::Track> MediaEngine::getSubtitleTracks() const
{
    if (player == nullptr || media == nullptr)
        return {};
    return readTracks (api->spuGetDescription (player), api->trackDescriptionRelease);
}

int MediaEngine::getAudioTrack() const { return player != nullptr && media != nullptr ? api->audioGetTrack (player) : -1; }
int MediaEngine::getSubtitleTrack() const { return player != nullptr && media != nullptr ? api->spuGet (player) : -1; }

void MediaEngine::setAudioTrack (int id)
{
    if (player != nullptr && media != nullptr)
        api->audioSetTrack (player, id);
}

void MediaEngine::setSubtitleTrack (int id)
{
    if (player != nullptr && media != nullptr)
        api->spuSet (player, id);
}

void MediaEngine::navigate (Nav n) { if (player != nullptr && media != nullptr) api->navigate (player, (unsigned) n); }
int MediaEngine::getTitleCount() const { return player != nullptr && media != nullptr ? api->getTitleCount (player) : -1; }
int MediaEngine::getTitle() const { return player != nullptr && media != nullptr ? api->getTitle (player) : -1; }
void MediaEngine::setTitle (int t) { if (player != nullptr && media != nullptr) api->setTitle (player, t); }
int MediaEngine::getChapterCount() const { return player != nullptr && media != nullptr ? api->getChapterCount (player) : -1; }
int MediaEngine::getChapterCountForTitle (int t) const { return player != nullptr && media != nullptr ? api->getChapterCountForTitle (player, t) : -1; }
int MediaEngine::getChapter() const { return player != nullptr && media != nullptr ? api->getChapter (player) : -1; }
void MediaEngine::setChapter (int c) { if (player != nullptr && media != nullptr) api->setChapter (player, c); }
void MediaEngine::nextChapter() { if (player != nullptr && media != nullptr) api->nextChapter (player); }
void MediaEngine::previousChapter() { if (player != nullptr && media != nullptr) api->previousChapter (player); }

bool MediaEngine::addSubtitleFile (const juce::File& file, bool select)
{
    if (player == nullptr || media == nullptr || ! file.existsAsFile())
        return false;
    const auto uri = juce::URL (file).toString (false);
    return api->addSlave (player, 0 /* libvlc_media_slave_type_subtitle */, uri.toRawUTF8(), select) == 0;
}

juce::Array<juce::File> MediaEngine::findMatchingSubtitles (const juce::File& mediaFile)
{
    juce::Array<juce::File> found;
    if (! mediaFile.existsAsFile())
        return found;
    const auto base = mediaFile.getFileNameWithoutExtension().toLowerCase();
    for (const auto& f : mediaFile.getParentDirectory().findChildFiles (juce::File::findFiles, false, "*"))
    {
        const auto ext = f.getFileExtension().toLowerCase();
        if (ext != ".srt" && ext != ".ass" && ext != ".ssa" && ext != ".vtt" && ext != ".sub")
            continue;
        const auto name = f.getFileNameWithoutExtension().toLowerCase();
        if (name == base || name.startsWith (base + "."))
            found.add (f);
    }
    found.sort();
    return found;
}

//==============================================================================
unsigned MediaEngine::cbVideoSetup (void** opaque, char* chroma, unsigned* width, unsigned* height, unsigned* pitches, unsigned* lines)
{
    auto* self = static_cast<MediaEngine*> (*opaque);
    unsigned w = *width, h = *height;
    if (w == 0 || h == 0)
        return 0;
    const unsigned srcW = w;
    if (w > 1920) // keep the copy cheap: cap at 1920 wide, same aspect
    {
        h = (unsigned) juce::roundToInt ((double) h * 1920.0 / (double) w);
        w = 1920;
    }
    w &= ~1u;
    h &= ~1u;
    std::memcpy (chroma, "RV32", 4);
    *width = w;
    *height = h;
    pitches[0] = w * 4;
    lines[0] = h;

    std::lock_guard<std::mutex> lock (self->videoMutex);
    self->videoScale = (double) w / (double) srcW;
    self->visibleW = 0;
    self->visibleH = 0;
    self->videoWrite.assign ((size_t) w * h * 4, 0);
    self->videoFront.assign ((size_t) w * h * 4, 0);
    self->videoWidth.store ((int) w);
    self->videoHeight.store ((int) h);
    return 1;
}

void MediaEngine::cbVideoCleanup (void* opaque)
{
    auto* self = static_cast<MediaEngine*> (opaque);
    std::lock_guard<std::mutex> lock (self->videoMutex);
    self->videoWidth.store (0);
    self->videoHeight.store (0);
    self->videoSerial.store (0);
}

void* MediaEngine::cbVideoLock (void* opaque, void** planes)
{
    auto* self = static_cast<MediaEngine*> (opaque);
    planes[0] = self->videoWrite.data(); // only the video thread touches videoWrite
    return nullptr;
}

void MediaEngine::cbVideoUnlock (void*, void*, void* const*) {}

void MediaEngine::cbVideoDisplay (void* opaque, void*)
{
    auto* self = static_cast<MediaEngine*> (opaque);
    std::lock_guard<std::mutex> lock (self->videoMutex);
    std::swap (self->videoWrite, self->videoFront);
    self->videoSerial.fetch_add (1);
}

bool MediaEngine::copyLatestFrame (juce::Image& dst, uint64_t& lastSerial)
{
    // The decoder buffer can be a little taller / wider than the picture (alignment padding):
    // crop to the visible size libVLC reports.
    if (visibleW == 0 && player != nullptr && videoSerial.load() > 0)
    {
        unsigned vw = 0, vh = 0;
        if (api->videoGetSize (player, 0, &vw, &vh) == 0 && vw > 0 && vh > 0)
        {
            visibleW = juce::roundToInt (vw * videoScale);
            visibleH = juce::roundToInt (vh * videoScale);
        }
    }

    std::lock_guard<std::mutex> lock (videoMutex);
    const auto serial = videoSerial.load();
    const int bufW = videoWidth.load();
    const int w = visibleW > 0 ? juce::jmin (visibleW.load(), bufW) : bufW;
    const int h = visibleH > 0 ? juce::jmin (visibleH.load(), videoHeight.load()) : videoHeight.load();
    if (serial == 0 || serial == lastSerial || w <= 0 || h <= 0 || videoFront.size() < (size_t) bufW * h * 4)
        return false;

    if (! dst.isValid() || dst.getWidth() != w || dst.getHeight() != h)
        dst = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());

    juce::Image::BitmapData bd (dst, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
    {
        const auto* src = reinterpret_cast<const uint32_t*> (videoFront.data() + (size_t) y * bufW * 4);
        auto* row = reinterpret_cast<uint32_t*> (bd.getLinePointer (y));
        for (int x = 0; x < w; ++x)
            row[x] = src[x] | 0xff000000u; // BGRX -> opaque ARGB
    }
    lastSerial = serial;
    return true;
}

//==============================================================================
void MediaEngine::cbPlay (void* opaque, const void* samples, unsigned count, int64_t)
{
    static_cast<MediaEngine*> (opaque)->push (static_cast<const int16_t*> (samples), (int) count);
}

void MediaEngine::cbPause (void* opaque, int64_t)
{
    static_cast<MediaEngine*> (opaque)->consumerPaused.store (true);
}

void MediaEngine::cbResume (void* opaque, int64_t)
{
    static_cast<MediaEngine*> (opaque)->consumerPaused.store (false);
}

void MediaEngine::cbFlush (void* opaque, int64_t)
{
    static_cast<MediaEngine*> (opaque)->flushPending.store (true);
}

void MediaEngine::cbDrain (void* opaque)
{
    // End of stream: let what is buffered play out (up to 3 s) before libVLC reports "ended".
    auto* self = static_cast<MediaEngine*> (opaque);
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + seconds (3);
    while (self->fifo.getNumReady() > 0 && ! self->shuttingDown.load() && ! self->consumerPaused.load()
           && steady_clock::now() < deadline)
        std::this_thread::sleep_for (milliseconds (10));
}
} // namespace arcblue
