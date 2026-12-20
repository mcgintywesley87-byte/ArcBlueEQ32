// Standalone-only: the top-bay "Integrated Hi-Res Media Deck" (not compiled into the VST3).
//
// Open a file (button or drag-and-drop) or a web address, play / pause / stop, seek, time, volume,
// title / artist and source format. Audio is decoded by libVLC (loaded at run time from the app's
// folder) and mixed into the processor input ahead of the EQ, so it goes through the 32 bands, the
// master dial and the -1 dBTP limiter. If libVLC is missing the deck says "media engine not found".

#include "MediaDeckApi.h"
#include "MediaEngine.h"
#include "PluginEditor.h" // colours
#include "RemovableDrives.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <thread>

namespace arcblue
{
namespace
{
    juce::File deckDataDir()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Arc Blue EQ32");
        d.createDirectory();
        return d;
    }

    void deckLog (const juce::String& text)
    {
        auto f = deckDataDir().getChildFile ("media-deck.log");
        if (f.getSize() > 200 * 1024)
            f.deleteFile();
        f.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + text + "\n");
    }

    juce::String formatTime (double s)
    {
        const auto t = (int) juce::jmax (0.0, s);
        const int h = t / 3600, m = (t / 60) % 60, sec = t % 60;
        if (h > 0)
            return juce::String::formatted ("%d:%02d:%02d", h, m, sec);
        return juce::String::formatted ("%02d:%02d", m, sec);
    }

    juce::String rateText (double hz) { return juce::String (hz / 1000.0, 1) + " kHz"; }

    //==========================================================================
    class IconButton final : public juce::Button
    {
    public:
        enum class Icon { open, link, play, pause, stop, collapse, expand, prev, next };

        IconButton (const juce::String& name, Icon i, bool big = false) : juce::Button (name), icon (i), isBig (big) {}

        void setIcon (Icon i)
        {
            if (icon != i)
            {
                icon = i;
                repaint();
            }
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const float alpha = isEnabled() ? 1.0f : 0.35f;
            auto b = getLocalBounds().toFloat().reduced (2.0f);
            const bool chevron = icon == Icon::collapse || icon == Icon::expand;

            if (chevron)
            {
                g.setColour (colours::glass.withAlpha (alpha));
                g.fillRoundedRectangle (b, 4.0f);
                g.setColour (colours::arc.withAlpha ((over ? 1.0f : 0.7f) * alpha));
                g.drawRoundedRectangle (b, 4.0f, 1.2f);
            }
            else
            {
                const float d = juce::jmin (b.getWidth(), b.getHeight());
                b = b.withSizeKeepingCentre (d, d);
                if (isBig)
                {
                    g.setColour (colours::arc.withAlpha (0.18f * alpha));
                    g.fillEllipse (b);
                    b = b.reduced (3.0f);
                }
                g.setColour ((down ? colours::steel : colours::glass).withAlpha (alpha));
                g.fillEllipse (b);
                g.setColour (colours::arc.withAlpha ((over ? 1.0f : (isBig ? 0.9f : 0.55f)) * alpha));
                g.drawEllipse (b, isBig ? 2.0f : 1.3f);
            }

            const auto c = b.getCentre();
            const float s = juce::jmin (b.getWidth(), b.getHeight()) * (chevron ? 0.30f : 0.22f);
            g.setColour ((isBig || over ? colours::arc : colours::chrome).withAlpha (alpha));

            juce::Path p;
            switch (icon)
            {
                case Icon::play:
                    p.addTriangle (c.x - s * 0.7f, c.y - s, c.x - s * 0.7f, c.y + s, c.x + s, c.y);
                    break;
                case Icon::pause:
                    p.addRectangle (c.x - s * 0.8f, c.y - s, s * 0.55f, s * 2.0f);
                    p.addRectangle (c.x + s * 0.25f, c.y - s, s * 0.55f, s * 2.0f);
                    break;
                case Icon::stop:
                    p.addRectangle (c.x - s * 0.8f, c.y - s * 0.8f, s * 1.6f, s * 1.6f);
                    break;
                case Icon::prev:
                    p.addRectangle (c.x - s, c.y - s, s * 0.35f, s * 2.0f);
                    p.addTriangle (c.x + s * 0.9f, c.y - s, c.x + s * 0.9f, c.y + s, c.x - s * 0.55f, c.y);
                    break;
                case Icon::next:
                    p.addRectangle (c.x + s * 0.65f, c.y - s, s * 0.35f, s * 2.0f);
                    p.addTriangle (c.x - s * 0.9f, c.y - s, c.x - s * 0.9f, c.y + s, c.x + s * 0.55f, c.y);
                    break;
                case Icon::open:
                    p.addTriangle (c.x - s, c.y + s * 0.15f, c.x + s, c.y + s * 0.15f, c.x, c.y - s);
                    p.addRectangle (c.x - s, c.y + s * 0.45f, s * 2.0f, s * 0.4f);
                    break;
                case Icon::link:
                    g.setFont (juce::FontOptions (b.getHeight() * 0.28f, juce::Font::bold));
                    g.drawText ("URL", b, juce::Justification::centred);
                    return;
                case Icon::collapse:
                case Icon::expand:
                {
                    const float dir = icon == Icon::collapse ? -1.0f : 1.0f;
                    p.startNewSubPath (c.x - s, c.y - dir * s * 0.45f);
                    p.lineTo (c.x, c.y + dir * s * 0.45f);
                    p.lineTo (c.x + s, c.y - dir * s * 0.45f);
                    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    return;
                }
            }
            g.fillPath (p);
        }

    private:
        Icon icon;
        bool isBig;
    };

    //==========================================================================
    /** Small smoked-glass text pill (VIDEO, QUEUE, TRACKS, REC). */
    class PillButton final : public juce::Button
    {
    public:
        explicit PillButton (const juce::String& name) : juce::Button (name) { setButtonText (name); }
        juce::Colour lit { colours::arc };
        bool on = false;

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const float alpha = isEnabled() ? 1.0f : 0.35f;
            auto b = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour ((down ? colours::steel : colours::chassis).withAlpha (alpha));
            g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
            g.setColour ((on ? lit : colours::arc.withAlpha (over ? 0.9f : 0.5f)).withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (b, b.getHeight() * 0.5f, on ? 1.6f : 1.1f);
            g.setColour ((on ? lit : colours::chrome).withAlpha (alpha));
            g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText (getButtonText(), b, juce::Justification::centred);
        }
    };

    //==========================================================================
    /** Draws the engine's newest video frame, letterboxed on smoked glass. */
    class VideoView final : public juce::Component, private juce::Timer
    {
    public:
        explicit VideoView (MediaEngine& e) : engine (e) { startTimerHz (60); setOpaque (true); }
        std::function<void()> onDoubleClick;

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black);
            if (frame.isValid() && engine.hasVideo())
            {
                const auto area = getLocalBounds().toFloat();
                const float scale = juce::jmin (area.getWidth() / (float) frame.getWidth(), area.getHeight() / (float) frame.getHeight());
                const auto r = juce::Rectangle<float> ((float) frame.getWidth() * scale, (float) frame.getHeight() * scale).withCentre (area.getCentre());
                g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
                g.drawImage (frame, r);
            }
            else
            {
                g.setColour (colours::textSecondary.withAlpha (0.6f));
                g.setFont (juce::FontOptions (juce::jmin (14.0f, (float) getHeight() * 0.2f)));
                g.drawText ("no video", getLocalBounds(), juce::Justification::centred);
            }
            g.setColour (colours::steel);
            g.drawRect (getLocalBounds());
        }

        void mouseDoubleClick (const juce::MouseEvent&) override
        {
            if (onDoubleClick)
                onDoubleClick();
        }

        uint64_t framesShown = 0;

    private:
        void timerCallback() override
        {
            if (! isVisible() || (getPeer() == nullptr && getParentComponent() == nullptr))
                return;
            if (engine.copyLatestFrame (frame, serial))
            {
                ++framesShown;
                repaint();
            }
            else if (frame.isValid() && ! engine.hasVideo())
            {
                frame = {};
                repaint();
            }
        }

        MediaEngine& engine;
        juce::Image frame;
        uint64_t serial = 0;
    };

    /** Pop-out movie window: resizable, double-click (or F / Esc) for full screen. */
    class VideoWindow final : public juce::DocumentWindow
    {
    public:
        explicit VideoWindow (MediaEngine& e)
            : juce::DocumentWindow ("Arc Blue EQ32 - Video", colours::chassis, juce::DocumentWindow::allButtons)
        {
            auto* v = new VideoView (e);
            view = v;
            v->onDoubleClick = [this] { toggleFullScreen(); };
            setContentOwned (v, false);
            setWantsKeyboardFocus (true);
           #if JUCE_WINDOWS || JUCE_MAC
            setUsingNativeTitleBar (true);
           #endif
            setResizable (true, true);
            setResizeLimits (320, 180, 10000, 10000);
            centreWithSize (960, 540);
        }

        void toggleFullScreen() { setFullScreen (! isFullScreen()); }

        std::function<bool (const juce::KeyPress&)> onKey; // disc menu navigation

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (onKey && onKey (k))
                return true;
            if (k.getTextCharacter() == 'f' || k.getTextCharacter() == 'F') { toggleFullScreen(); return true; }
            if (k == juce::KeyPress::escapeKey && isFullScreen()) { setFullScreen (false); return true; }
            return juce::DocumentWindow::keyPressed (k);
        }

        void closeButtonPressed() override
        {
            setFullScreen (false);
            setVisible (false);
        }

        VideoView* view = nullptr;
    };

    //==========================================================================
    /** Records the processor's final output (post-EQ, post-limiter) to a 24-bit WAV. */
    class Recorder final : public ExternalAudioSink
    {
    public:
        Recorder() { thread.startThread(); }
        ~Recorder() override
        {
            stop();
            thread.stopThread (2000);
        }

        static juce::File folder()
        {
            auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                         .getChildFile ("Arc Blue EQ32").getChildFile ("Recordings");
            d.createDirectory();
            return d;
        }

        bool start (double sampleRate, int numChannels)
        {
            stop();
            if (sampleRate <= 0.0)
                return false;

            file = folder().getChildFile ("Arc Blue EQ32 " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".wav")
                       .getNonexistentSibling();
            auto stream = file.createOutputStream();
            if (stream == nullptr)
                return false;

            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> os (stream.release());
            auto* writer = wav.createWriterFor (os.get(), sampleRate, (unsigned) numChannels, 24, {}, 0);
            if (writer == nullptr)
                return false;
            os.release(); // the writer owns the stream now

            channels = numChannels;
            rate = sampleRate;
            samples.store (0);
            peak.store (0.0f);
            auto tw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer, thread, 32768);
            const juce::SpinLock::ScopedLockType sl (lock);
            threaded = std::move (tw);
            active = threaded.get();
            return true;
        }

        void stop()
        {
            std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
            {
                const juce::SpinLock::ScopedLockType sl (lock);
                active = nullptr;
                old = std::move (threaded);
            }
            old.reset(); // flushes and closes the file
        }

        bool isRecording() const { return active != nullptr; }
        double getSeconds() const { return rate > 0.0 ? (double) samples.load() / rate : 0.0; }
        float getPeak() const { return peak.load(); }
        juce::File getFile() const { return file; }

        void outputAudio (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept override
        {
            const juce::SpinLock::ScopedTryLockType sl (lock);
            if (! sl.isLocked() || active == nullptr)
                return;
            const float* chans[2] = { buffer.getReadPointer (0), buffer.getReadPointer (numChannels > 1 ? 1 : 0) };
            active->write (chans, numSamples);
            samples.fetch_add (numSamples);
            float pk = juce::jmax (buffer.getMagnitude (0, 0, numSamples), numChannels > 1 ? buffer.getMagnitude (1, 0, numSamples) : 0.0f);
            if (pk > peak.load())
                peak.store (pk);
        }

    private:
        juce::TimeSliceThread thread { "Arc Blue EQ32 recorder" };
        juce::SpinLock lock;
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> threaded;
        juce::AudioFormatWriter::ThreadedWriter* active = nullptr;
        juce::File file;
        int channels = 2;
        double rate = 0.0;
        std::atomic<juce::int64> samples { 0 };
        std::atomic<float> peak { 0.0f };
    };

    //==========================================================================
    //==========================================================================
    /** Polls for USB drives / SD cards and optical drives every 2 s off the message thread. */
    class DriveWatcher final : private juce::Thread
    {
    public:
        DriveWatcher() : juce::Thread ("Arc Blue drive watcher") { startThread (juce::Thread::Priority::low); }
        ~DriveWatcher() override { stopThread (3000); }

        /** Latest snapshot; `changed` is set when the drive list differs from the previous call. */
        juce::Array<drives::Drive> get (bool& changed, bool& optical)
        {
            const juce::ScopedLock sl (lock);
            changed = serial != lastSeenSerial;
            lastSeenSerial = serial;
            optical = hasOptical;
            return current;
        }

        bool hasScanned() const { const juce::ScopedLock sl (lock); return serial > 0; }

    private:
        void run() override
        {
            juce::String lastSig = "<none>";
            while (! threadShouldExit())
            {
                auto found = drives::findRemovableDrives();
                const bool optical = drives::hasOpticalDrive();
                const auto sig = drives::signature (found) + (optical ? "|cd" : "");
                if (sig != lastSig)
                {
                    lastSig = sig;
                    const juce::ScopedLock sl (lock);
                    current = found;
                    hasOptical = optical;
                    ++serial;
                }
                wait (2000);
            }
        }

        juce::CriticalSection lock;
        juce::Array<drives::Drive> current;
        bool hasOptical = false;
        int serial = 0, lastSeenSerial = 0;
    };

    class MediaDeck final : public MediaDeckComponent,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer
    {
    public:
        static constexpr int kExpandedHeight = 150;
        static constexpr int kCollapsedHeight = 44;

        explicit MediaDeck (ArcBlueEQ32AudioProcessor& p) : processor (p)
        {
            for (auto* b : { &openButton, &linkButton, &playButton, &stopButton })
                addAndMakeVisible (b);
            for (auto* b : { &videoPill, &usbPill })
                addAndMakeVisible (b);
            usbPill.setTooltip ("Play music or movies from a USB flash drive or SD card plugged into this PC");
            usbPill.onClick = [this] { showUsbMenu(); };
            for (juce::Component* b : { (juce::Component*) &prevButton, (juce::Component*) &nextButton,
                                        (juce::Component*) &queuePill, (juce::Component*) &tracksPill, (juce::Component*) &recPill })
                addChildComponent (b);
            prevButton.setTooltip ("Previous in the queue (or back to the start of this one)");
            nextButton.setTooltip ("Next in the queue");
            queuePill.setTooltip ("Show the play queue");
            tracksPill.setTooltip ("Pick the audio language and subtitles");
            recPill.setTooltip ("Record what you hear (after the EQ and limiter) to Documents\\Arc Blue EQ32\\Recordings");
            recPill.lit = colours::meterRed;
            prevButton.onClick = [this] { previous(); };
            nextButton.onClick = [this] { playIndex (queueIndex + 1); };
            queuePill.onClick = [this] { showQueueMenu(); };
            tracksPill.onClick = [this] { showTracksMenu(); };
            recPill.onClick = [this] { toggleRecording(); };
            for (auto* b : { &menuPill, &chPrevPill, &chNextPill })
                addChildComponent (b);
            menuPill.setTooltip ("Show the disc menu (use the arrow keys and Enter in the video window, or TRACKS > Disc)");
            chPrevPill.setTooltip ("Previous chapter");
            chNextPill.setTooltip ("Next chapter");
            menuPill.onClick = [this] { showDiscMenu(); };
            chPrevPill.onClick = [this] { engine->previousChapter(); deckLog ("disc: previous chapter"); };
            chNextPill.onClick = [this] { engine->nextChapter(); deckLog ("disc: next chapter"); };
            videoPill.setTooltip ("Show the video in its own window (double-click it, or press F, for full screen)");
            videoPill.onClick = [this] { showVideoWindow (videoWindow == nullptr || ! videoWindow->isVisible()); };
            addChildComponent (collapseButton);
            addChildComponent (expandButton);
            collapseButton.setVisible (true);

            openButton.setTooltip ("Open a music or video file (you can also drag one onto the deck)");
            linkButton.setTooltip ("Play a web address (stream or file link)");
            playButton.setTooltip ("Play / pause");
            stopButton.setTooltip ("Stop");
            collapseButton.setTooltip ("Hide the media deck");
            expandButton.setTooltip ("Show the media deck");

            openButton.onClick = [this] { showOpenMenu(); };
            linkButton.onClick = [this] { askForUrl(); };
            playButton.onClick = [this]
            {
                if (! ready.load())
                    return;
                if (engine->getState() == MediaEngine::State::idle)
                    chooseFile();
                else
                    engine->togglePlayPause();
            };
            stopButton.onClick = [this]
            {
                if (ready.load())
                    engine->stop();
            };
            collapseButton.onClick = [this] { setCollapsed (true); };
            expandButton.onClick = [this] { setCollapsed (false); };

            seekBar.setSliderStyle (juce::Slider::LinearHorizontal);
            seekBar.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            seekBar.setRange (0.0, 1.0);
            seekBar.setColour (juce::Slider::trackColourId, colours::arc);
            seekBar.setColour (juce::Slider::backgroundColourId, colours::steel);
            seekBar.setColour (juce::Slider::thumbColourId, colours::chrome);
            seekBar.onDragStart = [this] { seeking = true; };
            seekBar.onDragEnd = [this]
            {
                seeking = false;
                if (ready.load())
                {
                    const double target = seekBar.getValue() * engine->getLengthSeconds();
                    engine->seekSeconds (target);
                    deckLog ("seek -> " + juce::String (target, 1) + " s");
                }
            };
            addAndMakeVisible (seekBar);

            volume.setSliderStyle (juce::Slider::LinearHorizontal);
            volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 18);
            volume.setRange (0.0, 100.0, 1.0);
            volume.setTextValueSuffix (" %");
            volume.setValue (80.0, juce::dontSendNotification);
            volume.setDoubleClickReturnValue (true, 80.0);
            volume.setColour (juce::Slider::trackColourId, colours::arc);
            volume.setColour (juce::Slider::backgroundColourId, colours::steel);
            volume.setColour (juce::Slider::thumbColourId, colours::chrome);
            volume.setTooltip ("Media deck volume (before the EQ). The master dial still controls the final level.");
            volume.onValueChange = [this] { engine->setVolume ((float) volume.getValue() / 100.0f); };
            addAndMakeVisible (volume);

            engine = std::make_unique<MediaEngine>();
            engine->setVolume (0.8f);

            processor.onApplyDeckVolume = [this] (float percent)
            {
                volume.setValue ((double) juce::jlimit (0.0f, 100.0f, percent), juce::sendNotification);
            };
            processor.onQueryDeckVolume = [this] { return (float) volume.getValue(); };
            thumb = std::make_unique<VideoView> (*engine);
            thumb->onDoubleClick = [this] { showVideoWindow (true); };
            addChildComponent (*thumb);

            // Start libVLC off the message thread (the first start scans its plugins).
            const auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
            loader = std::thread ([this, exeDir]
            {
                const bool ok = engine->load (exeDir);
                failed.store (! ok);
                ready.store (ok);
            });

            // "--play <file or url>" on the command line (also used by the automated test).
            const auto args = juce::JUCEApplicationBase::getCommandLineParameterArray();
            const int idx = args.indexOf ("--play");
            if (idx >= 0 && idx + 1 < args.size())
                pendingOpen = args[idx + 1].unquoted();
            pendingDisc = args.contains ("--disc") || juce::SystemStats::getEnvironmentVariable ("ARCBLUE_TEST_AUTODISC", {}).isNotEmpty(); // test hook: play the first disc found
            const int sk = args.indexOf ("--seek"); // test hook: seek once playback starts
            if (sk >= 0 && sk + 1 < args.size())
                pendingSeek = args[sk + 1].getDoubleValue();

            updateButtons();
            startTimerHz (10);
        }

        ~MediaDeck() override
        {
            stopTimer();
            scanCancel.store (true);
            scanPool.removeAllJobs (true, 5000);
            processor.onApplyDeckVolume = nullptr;
            processor.onQueryDeckVolume = nullptr;
            processor.setOutputSink (nullptr);
            recorder.stop();
            videoWindow.reset();
            thumb.reset();
            if (loader.joinable())
                loader.join();
            processor.setExternalSource (nullptr); // waits until the audio thread lets go
            engine.reset();
        }

        int getPreferredHeight() const override { return collapsed ? kCollapsedHeight : kExpandedHeight; }

        //======================================================================
        // Remote control for the editor's COMPACT strip
        void transport (Transport t) override
        {
            if (! ready.load())
                return;
            switch (t)
            {
                case Transport::playPause: if (playButton.onClick) playButton.onClick(); break;
                case Transport::stop:      if (stopButton.onClick) stopButton.onClick(); break;
                case Transport::previous:  if (queueIndex >= 0) previous(); break;
                case Transport::next:      playIndex (queueIndex + 1); break;
            }
        }

        bool isPlaying() const override
        {
            if (! ready.load()) return false;
            const auto st = engine->getState();
            return st == MediaEngine::State::playing || st == MediaEngine::State::opening;
        }

        bool hasMedia() const override
        {
            return ready.load() && engine->getState() != MediaEngine::State::idle;
        }

        juce::String getNowPlayingText() const override
        {
            if (titleText.isNotEmpty() && hasMedia())
                return artistText.isNotEmpty() ? titleText + "  -  " + artistText : titleText;
            if (failed.load())
                return "Media engine not found";
            return ready.load() ? juce::String ("Nothing loaded - press play to open music or video") : statusText;
        }

        juce::String getTimeText() const override { return hasMedia() ? timeText : juce::String(); }

        //======================================================================
        bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
        void filesDropped (const juce::StringArray& files, int, int) override
        {
            if (! files.isEmpty())
                addToQueue (files, ! isBusy());
        }

        void paint (juce::Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            g.setColour (colours::glass);
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (colours::steel);
            g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.setColour (colours::textSecondary);

            if (collapsed)
            {
                g.drawText ("MEDIA DECK", 14, 0, 90, getHeight(), juce::Justification::centredLeft);
                g.setColour (colours::chassis);
                g.fillRoundedRectangle (readout.toFloat(), 4.0f);
                g.setColour (colours::steel);
                g.drawRoundedRectangle (readout.toFloat(), 4.0f, 1.0f);
                g.setFont (juce::FontOptions (13.0f));
                g.setColour (colours::chrome);
                auto line = titleText;
                if (artistText.isNotEmpty())
                    line << "  -  " << artistText;
                if (timeText.isNotEmpty())
                    line << "     " << timeText;
                g.drawFittedText (line.isNotEmpty() ? line : statusText, readout.reduced (10, 0), juce::Justification::centredLeft, 1);
                return;
            }

            g.drawText ("INTEGRATED HI-RES MEDIA DECK", 14, 6, 300, 16, juce::Justification::centredLeft);

            // Readout window
            g.setColour (colours::chassis.darker (0.4f));
            g.fillRoundedRectangle (readout.toFloat(), 5.0f);
            g.setColour (colours::steel);
            g.drawRoundedRectangle (readout.toFloat(), 5.0f, 1.0f);

            auto rd = readout.reduced (12, 8);
            if (thumb->isVisible())
                rd.removeFromLeft (thumb->getWidth() + 4);
            auto timeArea = rd.removeFromRight (190);
            g.setColour (colours::chrome);
            g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
            g.drawFittedText (titleText.isNotEmpty() ? titleText : "No media loaded", rd.removeFromTop (24), juce::Justification::centredLeft, 1);
            g.setColour (colours::textSecondary);
            g.setFont (juce::FontOptions (12.5f));
            g.drawFittedText (artistText, rd.removeFromTop (18), juce::Justification::centredLeft, 1);
            g.setColour (colours::arc);
            g.setFont (juce::FontOptions (11.5f));
            g.drawFittedText (formatText, rd.removeFromBottom (18), juce::Justification::centredLeft, 1);

            g.setColour (colours::arc);
            g.setFont (juce::FontOptions (20.0f));
            g.drawText (timeText, timeArea.removeFromTop (42), juce::Justification::centredRight);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.setColour (stateColour);
            g.drawText (stateText, timeArea, juce::Justification::centredRight);

            // Status line under the seek bar
            g.setFont (juce::FontOptions (11.5f));
            g.setColour (statusIsWarning ? colours::meterAmber : colours::textSecondary.withAlpha (0.85f));
            g.drawFittedText (statusText, seekBar.getX(), seekBar.getBottom() + 2, seekBar.getWidth(), 16,
                              juce::Justification::centredLeft, 1);

            // Button captions
            g.setFont (juce::FontOptions (10.0f));
            g.setColour (colours::textSecondary);
            const auto caption = [&g] (juce::Component& c, const juce::String& t)
            { if (c.isVisible()) g.drawText (t, c.getX() - 10, c.getBottom() + 1, c.getWidth() + 20, 13, juce::Justification::centred); };
            caption (openButton, "open");
            caption (linkButton, "link");
            caption (playButton, "play / pause");
            caption (stopButton, "stop");
            caption (prevButton, "prev");

            caption (nextButton, "next");
            g.drawText ("DECK VOLUME", volume.getX(), volume.getY() - 16, 120, 14, juce::Justification::centredLeft);

            if (recTimeText.isNotEmpty())
            {
                g.setColour (colours::meterRed);
                g.fillEllipse ((float) recTimeArea.getX(), (float) recTimeArea.getCentreY() - 4.0f, 8.0f, 8.0f);
                g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                g.drawText ("REC " + recTimeText, recTimeArea.withTrimmedLeft (12), juce::Justification::centredLeft);
            }
        }

        void resized() override
        {
            auto r = getLocalBounds();

            if (collapsed)
            {
                collapseButton.setVisible (false);
                expandButton.setVisible (true);
                for (juce::Component* c : expandedOnly())
                    c->setVisible (false);
                thumb->setVisible (false);
                expandButton.setBounds (r.getRight() - 44, 10, 32, 24);
                playButton.setBounds (r.getRight() - 84, 6, 32, 32);
                readout = juce::Rectangle<int> (110, 7, r.getWidth() - 110 - 96, 30);
                return;
            }

            collapseButton.setVisible (true);
            expandButton.setVisible (false);
            for (juce::Component* c : expandedOnly())
                c->setVisible (true);
            updateOptionalButtons();

            collapseButton.setBounds (r.getRight() - 44, 6, 32, 22);

            const int left = 14;
            const int readoutW = juce::roundToInt ((float) r.getWidth() * 0.47f);
            readout = juce::Rectangle<int> (left, 26, readoutW, 76);
            seekBar.setBounds (left - 4, readout.getBottom() + 4, readoutW + 8, 20);
            thumb->setBounds (readout.getX() + 4, readout.getY() + 4, 120, readout.getHeight() - 8);

            // Transport strip
            int x = readout.getRight() + 26;
            const int cy = 56;
            const auto small = [&x, cy] (juce::Component& c) { c.setBounds (x, cy - 18, 36, 36); x += 48; };
            small (openButton);
            small (linkButton);
            small (prevButton);
            playButton.setBounds (x, cy - 27, 54, 54);
            x += 64;
            small (nextButton);
            small (stopButton);

            // Pill row: only the pills that are showing take space (MENU / CH only while a disc plays).
            int px = readout.getRight() + 26;
            for (auto* pill : { &videoPill, &usbPill, &queuePill, &tracksPill, &recPill, &menuPill, &chPrevPill, &chNextPill })
            {
                const int w = pill == &usbPill ? 72 : pill == &recPill ? 50
                            : (pill == &menuPill || pill == &chPrevPill || pill == &chNextPill) ? 48 : 62;
                pill->setBounds (px, 110, w, 20);
                if (pill->isVisible())
                    px += w + 7;
            }
            recTimeArea = { px, 110, 90, 20 };
            if (recTimeArea.getRight() > r.getRight() - 8)   // no room in the pill row: put it under the volume slider
                recTimeArea = { readout.getRight() + 26 + 330, 84, 90, 20 };

            x += 10;
            volume.setBounds (x, cy - 10, juce::jmax (120, r.getRight() - x - 16), 24);
        }

        std::array<juce::Component*, 12> expandedOnly()
        {
            return { &openButton, &linkButton, &stopButton, &prevButton, &nextButton, &seekBar, &volume,
                     &videoPill, &usbPill, &queuePill, &tracksPill, &recPill };
        }

    private:
        // Features switched on so far (later steps turn more of these on).
        void updateOptionalButtons()
        {
            prevButton.setVisible (! collapsed && featurePlaylist);
            nextButton.setVisible (! collapsed && featurePlaylist);
            queuePill.setVisible (! collapsed && featurePlaylist);
            tracksPill.setVisible (! collapsed && featureTracks);
            recPill.setVisible (! collapsed && featureRecord);
            for (auto* pill : { &menuPill, &chPrevPill, &chNextPill })
                pill->setVisible (! collapsed && discActive);
        }

        void relayoutPills()
        {
            if (! collapsed)
                resized();
        }
        static constexpr bool featurePlaylist = true, featureTracks = true, featureRecord = true;

        void showVideoWindow (bool show)
        {
            if (juce::SystemStats::getEnvironmentVariable ("ARCBLUE_TEST_NO_WINDOWS", {}).isNotEmpty())
                show = false; // headless test runs (no window manager)
            if (show)
            {
                if (videoWindow == nullptr)
                {
                    videoWindow = std::make_unique<VideoWindow> (*engine);
                    videoWindow->onKey = [this] (const juce::KeyPress& k) { return handleDiscKey (k); };
                }
                videoWindow->setVisible (true);
                videoWindow->toFront (true);
            }
            else if (videoWindow != nullptr)
            {
                videoWindow->closeButtonPressed();
            }
            videoPill.on = videoWindow != nullptr && videoWindow->isVisible();
            videoPill.repaint();
        }

        void setCollapsed (bool c)
        {
            if (collapsed == c)
                return;
            collapsed = c;
            resized();
            repaint();
            if (onPreferredHeightChanged)
                onPreferredHeightChanged();
        }

        static constexpr const char* kMediaPatterns =
            "*.mp3;*.wav;*.flac;*.m4a;*.aac;*.ogg;*.opus;*.wma;*.aif;*.aiff;*.alac;*.ape;*.mka;*.mp4;*.m4v;*.mkv;*.webm;*.mov;*.avi;*.wmv;*.mpg;*.mpeg;*.ts";

        static bool isMediaFile (const juce::File& f)
        {
            return juce::StringArray::fromTokens (kMediaPatterns, ";", {}).contains ("*" + f.getFileExtension().toLowerCase());
        }

        bool isBusy() const
        {
            const auto st = engine->getState();
            return st == MediaEngine::State::playing || st == MediaEngine::State::paused || st == MediaEngine::State::opening;
        }

        void showOpenMenu()
        {
            if (! ready.load())
                return;
            juce::PopupMenu m;
            m.addItem (1, "Play files...  (replaces the queue)");
            m.addItem (2, "Add files to the queue...");
            m.addItem (3, "Add a whole folder...");
            m.addSeparator();
            m.addItem (4, "Play a web link...");
            m.addItem (5, "Play from a USB drive or SD card...");
            // Disc items only on PCs that have a CD / DVD drive (nothing that looks broken otherwise).
            discsForMenu = findDiscs();
            if (! discsForMenu.isEmpty())
            {
                m.addSeparator();
                for (int i = 0; i < discsForMenu.size(); ++i)
                    m.addItem (200 + i, "Play disc:  " + discsForMenu[i].menuText(), discsForMenu[i].playable());
            }
            m.setLookAndFeel (&getLookAndFeel());
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (openButton),
                             [this, safe = juce::Component::SafePointer<juce::Component> (this)] (int r)
                             {
                                 if (safe == nullptr) return;
                                 if (r == 1) chooseFiles (true, false);
                                 if (r == 2) chooseFiles (false, false);
                                 if (r == 3) chooseFiles (false, true);
                                 if (r == 4) askForUrl();
                                 if (r == 5) showUsbMenu (openButton);
                                 if (r >= 200 && r < 200 + discsForMenu.size()) playDisc (discsForMenu[r - 200]);
                             });
        }

        //======================================================================
        // Discs
        struct Disc
        {
            enum Kind { empty, dvd, audioCd, other } kind = empty;
            juce::String drive, label, path; // drive "D:", path = folder to give libVLC on non-Windows tests
            bool playable() const { return kind == dvd || kind == audioCd; }
            juce::String menuText() const
            {
                const auto name = drive + (label.isNotEmpty() ? "  " + label : juce::String());
                switch (kind)
                {
                    case dvd:     return name + "  (DVD video)";
                    case audioCd: return name + "  (audio CD)";
                    case other:   return name + "  (data disc - open its files instead)";
                    case empty:   return name + "  (no disc inserted)";
                }
                return name;
            }
        };

        static juce::Array<Disc> findDiscs()
        {
            juce::Array<Disc> out;
            const auto testDir = juce::SystemStats::getEnvironmentVariable ("ARCBLUE_TEST_DVD_DIR", {});
            if (testDir.isNotEmpty()) // box tests: pretend this folder / mount is a disc
            {
                Disc d;
                d.kind = Disc::dvd; d.drive = "TEST"; d.label = juce::File (testDir).getFileName(); d.path = testDir;
                out.add (d);
                return out;
            }
            juce::Array<juce::File> roots;
            juce::File::findFileSystemRoots (roots);
            for (const auto& r : roots)
            {
                if (! r.isOnCDRomDrive())
                    continue;
                Disc d;
                d.drive = r.getFullPathName().substring (0, 2);
                d.label = r.getVolumeLabel();
                if (r.getChildFile ("VIDEO_TS").isDirectory())
                    d.kind = Disc::dvd;
                else if (! r.findChildFiles (juce::File::findFiles, false, "*.cda").isEmpty())
                    d.kind = Disc::audioCd;
                else if (r.exists() && d.label.isNotEmpty())
                    d.kind = Disc::other;
                out.add (d);
            }
            return out;
        }

        static juce::String discUrl (const Disc& d, int attempt)
        {
           #if JUCE_WINDOWS
            const auto loc = d.drive;
           #else
            const auto loc = d.path;
           #endif
            if (d.kind == Disc::audioCd)
                return "cdda:///" + loc;
            return juce::String (attempt == 0 ? "dvd:///" : "dvdsimple:///") + loc;
        }

        void playDisc (const Disc& d)
        {
            discActive = true;
            discAttempt = 0;
            discCurrent = d;
            discLabel = d.label.isNotEmpty() ? d.label : d.drive;
            startDisc();
        }

        void startDisc()
        {
            const auto url = discUrl (discCurrent, discAttempt);
            deckLog ("disc: opening " + url + " (" + discCurrent.menuText() + ")");
            openSource (url);
            fallbackTitle = discCurrent.kind == Disc::audioCd ? "Audio CD  " + discLabel : "DVD  " + discLabel;
            discActive = true; // openSource clears it for ordinary files
            discOpenedAt = juce::Time::getMillisecondCounter();
            statusText = discCurrent.kind == Disc::dvd ? "Disc loading. Menu: MENU button, then arrows + Enter in the video window."
                                                       : "Audio CD loading...";
            updateOptionalButtons();
            relayoutPills();
            if (discCurrent.kind == Disc::dvd)
                showVideoWindow (true); // menus are on screen only: show them (the user asked to play a disc)
        }

        /** MENU: ask for the disc's own menu key; if the disc has no such menu, go to the title menu (title 0). */
        void showDiscMenu()
        {
            engine->navigate (MediaEngine::Nav::menu);
            deckLog ("disc: menu");
            juce::Timer::callAfterDelay (700, [safe = juce::Component::SafePointer<juce::Component> (this), this]
            {
                if (safe != nullptr && discActive && engine->getTitle() > 0)
                {
                    deckLog ("disc: no root menu, going to the title menu");
                    engine->setTitle (0);
                }
            });
        }

        bool handleDiscKey (const juce::KeyPress& k)
        {
            if (! discActive)
                return false;
            if (k == juce::KeyPress::upKey) engine->navigate (MediaEngine::Nav::up);
            else if (k == juce::KeyPress::downKey) engine->navigate (MediaEngine::Nav::down);
            else if (k == juce::KeyPress::leftKey) engine->navigate (MediaEngine::Nav::left);
            else if (k == juce::KeyPress::rightKey) engine->navigate (MediaEngine::Nav::right);
            else if (k == juce::KeyPress::returnKey || k == juce::KeyPress::spaceKey) engine->navigate (MediaEngine::Nav::select);
            else if (k.getTextCharacter() == 'm' || k.getTextCharacter() == 'M') showDiscMenu();
            else if (k == juce::KeyPress::pageDownKey) engine->nextChapter();
            else if (k == juce::KeyPress::pageUpKey) engine->previousChapter();
            else return false;
            return true;
        }

        juce::Array<Disc> discsForMenu;
        Disc discCurrent;

        //======================================================================
        // USB / SD
        void showUsbMenu() { showUsbMenu (usbPill); }

        void showUsbMenu (juce::Component& target)
        {
            usbDrives = drives::findRemovableDrives();   // fresh, so a drive plugged in a second ago shows up
            juce::PopupMenu m;
            m.setLookAndFeel (&getLookAndFeel());
            m.addSectionHeader ("USB drives and SD cards");
            if (usbDrives.isEmpty())
                m.addItem (1, "None found - plug in a USB drive or SD card", false);
            for (int i = 0; i < usbDrives.size(); ++i)
            {
                const auto& d = usbDrives.getReference (i);
                if (! d.hasMedia)
                {
                    m.addItem (2, d.displayName(), false);
                    continue;
                }
                juce::PopupMenu sub;
                sub.setLookAndFeel (&getLookAndFeel());
                const int base = 1000 + i * 10;
                sub.addItem (base + 1, "Play all music and video on it");
                sub.addItem (base + 2, "Add all of it to the queue");
                sub.addSeparator();
                sub.addItem (base + 3, "Choose files on it...");
                sub.addItem (base + 4, "Choose a folder on it...");
                m.addSubMenu (d.displayName(), sub);
            }
            m.addSeparator();
            m.addItem (3, "Open files on this PC instead...");
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                             [this, safe = juce::Component::SafePointer<juce::Component> (this)] (int r)
                             {
                                 if (safe == nullptr || r == 0) return;
                                 if (r == 3) { chooseFiles (true, false); return; }
                                 const int i = (r - 1000) / 10, action = (r - 1000) % 10;
                                 if (r < 1000 || ! juce::isPositiveAndBelow (i, usbDrives.size())) return;
                                 const auto drive = usbDrives[i];
                                 if (action == 1) scanDrive (drive, true);
                                 if (action == 2) scanDrive (drive, false);
                                 if (action == 3) chooseFilesOnDrive (drive, false);
                                 if (action == 4) chooseFilesOnDrive (drive, true);
                             });
        }

        /** Themed (non-native) chooser that starts at the drive, so it matches the app. */
        void chooseFilesOnDrive (const drives::Drive& drive, bool folder)
        {
            if (! ready.load())
                return;
            const auto root = drive.getRootFolder();
            chooser = std::make_unique<juce::FileChooser> (folder ? "Choose a folder on " + drive.displayName()
                                                                  : "Choose music or video on " + drive.displayName(),
                                                           root, folder ? juce::String() : juce::String (kMediaPatterns),
                                                           false /* themed JUCE browser, not the Windows dialog */);
            const int chooserFlags = juce::FileBrowserComponent::openMode
                            | (folder ? juce::FileBrowserComponent::canSelectDirectories
                                      : juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems);
            chooser->launchAsync (chooserFlags, [this, folder, safe = juce::Component::SafePointer<juce::Component> (this)] (const juce::FileChooser& fc)
            {
                if (safe == nullptr)
                    return;
                const auto results = fc.getResults();
                if (results.isEmpty())
                    return;
                if (folder)
                {
                    drives::Drive pseudo;
                    pseudo.root = results[0].getFullPathName();
                    pseudo.label = results[0].getFileName();
                    scanDrive (pseudo, ! isBusy());
                    return;
                }
                juce::StringArray paths;
                for (const auto& f : results)
                    paths.add (f.getFullPathName());
                queue.clear();
                queueIndex = -1;
                addToQueue (paths, true);
            });
        }

        /** Finds the media on a drive / folder off the message thread, then queues it. */
        void scanDrive (const drives::Drive& drive, bool replaceAndPlay)
        {
            statusIsWarning = false;
            statusText = "Looking for music and video on " + drive.displayName() + "...";
            deckLog ("usb: scanning " + drive.root);
            repaint();
            scanCancel.store (false);
            const auto patterns = juce::StringArray::fromTokens (kMediaPatterns, ";", {});
            juce::Component::SafePointer<juce::Component> safe (this);
            scanPool.addJob ([this, safe, drive, replaceAndPlay, patterns]
            {
                const auto files = drives::findMediaFiles (drive.getRootFolder(), patterns, 5000, 8,
                                                           [this] { return scanCancel.load(); });
                juce::StringArray paths;
                for (const auto& f : files)
                    paths.add (f.getFullPathName());
                juce::MessageManager::callAsync ([this, safe, drive, replaceAndPlay, paths]
                {
                    if (safe == nullptr)
                        return;
                    deckLog ("usb: " + juce::String (paths.size()) + " media files on " + drive.root);
                    if (paths.isEmpty())
                    {
                        statusIsWarning = true;
                        statusText = "No music or video files found on " + drive.displayName() + ".";
                        repaint();
                        return;
                    }
                    if (replaceAndPlay)
                    {
                        queue.clear();
                        queueIndex = -1;
                    }
                    addToQueue (paths, replaceAndPlay || ! isBusy());
                    statusIsWarning = false;
                    statusText = juce::String (paths.size()) + (paths.size() == 1 ? " file" : " files") + " from "
                               + drive.displayName() + (replaceAndPlay ? " - playing through the EQ" : " added to the queue");
                    repaint();
                });
            });
        }

        void pollDrives()
        {
            bool changed = false, optical = false;
            const auto now = driveWatcher.get (changed, optical);
            hasOptical = optical;
            if (! changed)
                return;
            const auto withMedia = [] (const juce::Array<drives::Drive>& list)
            {
                juce::StringArray roots;
                for (const auto& d : list) if (d.hasMedia) roots.add (d.root);
                return roots;
            };
            const auto before = withMedia (knownDrives), after = withMedia (now);
            for (const auto& d : now)
                if (d.hasMedia && ! before.contains (d.root) && drivesSeenOnce)
                {
                    statusIsWarning = false;
                    statusText = d.displayName() + " plugged in - press USB / SD to play from it.";
                    deckLog ("usb: arrived " + d.displayName());
                }
            knownDrives = now;
            drivesSeenOnce = true;
            usbPill.on = ! after.isEmpty();
            usbPill.setTooltip (after.isEmpty() ? juce::String ("Play music or movies from a USB flash drive or SD card plugged into this PC")
                                                : "Play from " + juce::String (after.size()) + (after.size() == 1 ? " drive" : " drives")
                                                      + " plugged in: " + after.joinIntoString (", "));
            usbPill.repaint();
        }

        juce::Array<drives::Drive> usbDrives, knownDrives;
        bool drivesSeenOnce = false, hasOptical = false;
        DriveWatcher driveWatcher;
        juce::ThreadPool scanPool { 1 };
        std::atomic<bool> scanCancel { false };

        void chooseFile() { chooseFiles (true, false); }

        void chooseFiles (bool replace, bool folder)
        {
            if (! ready.load())
                return;

            chooser = std::make_unique<juce::FileChooser> (folder ? "Add a folder of music or video" : "Open music or video", lastDir,
                                                           folder ? juce::String() : juce::String (kMediaPatterns));
            const int flags = juce::FileBrowserComponent::openMode
                            | (folder ? juce::FileBrowserComponent::canSelectDirectories
                                      : juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems);
            chooser->launchAsync (flags, [this, replace, safe = juce::Component::SafePointer<juce::Component> (this)] (const juce::FileChooser& fc)
            {
                if (safe == nullptr)
                    return;
                juce::StringArray paths;
                for (const auto& f : fc.getResults())
                    paths.add (f.getFullPathName());
                if (paths.isEmpty())
                    return;
                lastDir = juce::File (paths[0]).isDirectory() ? juce::File (paths[0]) : juce::File (paths[0]).getParentDirectory();
                if (replace)
                {
                    queue.clear();
                    queueIndex = -1;
                }
                addToQueue (paths, replace || ! isBusy());
            });
        }

        /** Adds files / folders (folders = their media files, sorted by name). Plays the first new item if `playNow`. */
        void addToQueue (const juce::StringArray& paths, bool playNow)
        {
            const int firstNew = queue.size();
            for (const auto& p : paths)
            {
                const juce::File f (p);
                if (f.isDirectory())
                {
                    auto files = f.findChildFiles (juce::File::findFiles, true, "*");
                    files.sort();
                    for (const auto& c : files)
                        if (isMediaFile (c))
                            queue.add (c.getFullPathName());
                }
                else if (f.existsAsFile() || p.contains ("://"))
                {
                    queue.add (p);
                }
            }
            deckLog ("queue +" + juce::String (queue.size() - firstNew) + " (" + juce::String (queue.size()) + " total)");
            if (playNow && queue.size() > firstNew)
                playIndex (firstNew);
            updateQueuePill();
        }

        void playIndex (int index)
        {
            if (index < 0 || index >= queue.size())
                return;
            queueIndex = index;
            openSource (queue[index], false);
            updateQueuePill();
        }

        void previous()
        {
            if (engine->getTimeSeconds() > 3.0 || queueIndex <= 0)
            {
                deckLog ("prev: back to the start");
                engine->seekSeconds (0.0);
            }
            else
                playIndex (queueIndex - 1);
        }

        void updateQueuePill()
        {
            queuePill.setButtonText (queue.isEmpty() ? juce::String ("QUEUE")
                                                     : "QUEUE " + juce::String (juce::jmax (0, queueIndex) + 1) + "/" + juce::String (queue.size()));
            prevButton.setEnabled (queueIndex >= 0);
            nextButton.setEnabled (queueIndex + 1 < queue.size());
            queuePill.repaint();
        }

        void showQueueMenu()
        {
            juce::PopupMenu m;
            m.addSectionHeader (queue.isEmpty() ? "Queue is empty - use open or drop files here" : "Play queue");
            for (int i = 0; i < queue.size(); ++i)
            {
                const juce::File f (queue[i]);
                m.addItem (100 + i, juce::String (i + 1) + ".  " + (juce::File::isAbsolutePath (queue[i]) ? f.getFileName() : queue[i]),
                           true, i == queueIndex);
            }
            m.addSeparator();
            m.addItem (2, "Add files...");
            m.addItem (3, "Add a folder...");
            m.addItem (1, "Clear the queue", ! queue.isEmpty());
            m.setLookAndFeel (&getLookAndFeel());
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (queuePill),
                             [this, safe = juce::Component::SafePointer<juce::Component> (this)] (int r)
                             {
                                 if (safe == nullptr) return;
                                 if (r >= 100) playIndex (r - 100);
                                 if (r == 2) chooseFiles (false, false);
                                 if (r == 3) chooseFiles (false, true);
                                 if (r == 1)
                                 {
                                     // keep what is playing as the only item
                                     const auto cur = juce::isPositiveAndBelow (queueIndex, queue.size()) && isBusy() ? queue[queueIndex] : juce::String();
                                     queue.clear();
                                     queueIndex = -1;
                                     if (cur.isNotEmpty()) { queue.add (cur); queueIndex = 0; }
                                     updateQueuePill();
                                 }
                             });
        }

        void showTracksMenu()
        {
            juce::PopupMenu audioMenu, subMenu;
            const int curA = engine->getAudioTrack(), curS = engine->getSubtitleTrack();
            const auto audio = engine->getAudioTracks();
            const auto subs = engine->getSubtitleTracks();
            for (const auto& t : audio)
                audioMenu.addItem (1000 + t.id, t.name, true, t.id == curA);
            if (audio.empty())
                audioMenu.addItem (1, "(none)", false);
            for (const auto& t : subs)
                subMenu.addItem (5000 + t.id, t.id < 0 ? "Off" : t.name, true, t.id == curS);
            if (subs.empty())
                subMenu.addItem (2, "(none in this file)", false);
            subMenu.addSeparator();
            subMenu.addItem (3, "Load a subtitle file...");

            juce::PopupMenu m;
            if (discActive)
            {
                juce::PopupMenu disc, titles, chapters;
                disc.addItem (6000, "Disc menu");
                disc.addItem (6006, "Title menu");
                disc.addItem (6001, "Up"); disc.addItem (6002, "Down"); disc.addItem (6003, "Left");
                disc.addItem (6004, "Right"); disc.addItem (6005, "Select (Enter)");
                const int nTitles = engine->getTitleCount(), curT = engine->getTitle();
                for (int i = 0; i < nTitles && i < 99; ++i)
                    titles.addItem (7000 + i, "Title " + juce::String (i + 1), true, i == curT);
                if (nTitles <= 0) titles.addItem (1, "(not known yet)", false);
                const int nCh = engine->getChapterCount(), curC = engine->getChapter();
                for (int i = 0; i < nCh && i < 200; ++i)
                    chapters.addItem (7200 + i, "Chapter " + juce::String (i + 1), true, i == curC);
                if (nCh <= 0) chapters.addItem (1, "(none)", false);
                m.addSubMenu ("Disc", disc);
                m.addSubMenu ("Title" + (nTitles > 0 ? " (" + juce::String (nTitles) + ")" : juce::String()), titles);
                m.addSubMenu ("Chapter" + (nCh > 0 ? " (" + juce::String (nCh) + ")" : juce::String()), chapters);
                m.addSeparator();
            }
            m.addSubMenu ("Audio track", audioMenu);
            m.addSubMenu ("Subtitles", subMenu);
            m.setLookAndFeel (&getLookAndFeel());
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tracksPill),
                             [this, safe = juce::Component::SafePointer<juce::Component> (this)] (int r)
                             {
                                 if (safe == nullptr) return;
                                 if (r == 6000) showDiscMenu();
                                 else if (r == 6006) engine->setTitle (0);
                                 else if (r >= 6001 && r <= 6005) { engine->navigate ((MediaEngine::Nav) (r == 6000 ? 5 : r == 6005 ? 0 : r - 6000)); deckLog ("disc nav " + juce::String (r)); }
                                 else if (r >= 7000 && r < 7200) { engine->setTitle (r - 7000); deckLog ("disc: title " + juce::String (r - 7000 + 1)); }
                                 else if (r >= 7200 && r < 7500) { engine->setChapter (r - 7200); deckLog ("disc: chapter " + juce::String (r - 7200 + 1)); }
                                 else if (r >= 5000 - 1 && r < 9000) { engine->setSubtitleTrack (r - 5000); deckLog ("subtitle track -> " + juce::String (r - 5000)); }
                                 else if (r >= 1000 - 1 && r < 5000 - 1) { engine->setAudioTrack (r - 1000); deckLog ("audio track -> " + juce::String (r - 1000)); }
                                 else if (r == 3) chooseSubtitle();
                             });
        }

        void chooseSubtitle()
        {
            chooser = std::make_unique<juce::FileChooser> ("Load subtitles", lastDir, "*.srt;*.ass;*.ssa;*.vtt;*.sub");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this, safe = juce::Component::SafePointer<juce::Component> (this)] (const juce::FileChooser& fc)
                                  {
                                      if (safe != nullptr && fc.getResult().existsAsFile())
                                          deckLog ("subtitle file " + fc.getResult().getFileName() + (engine->addSubtitleFile (fc.getResult()) ? " loaded" : " FAILED"));
                                  });
        }

        void toggleRecording()
        {
            if (recorder.isRecording())
            {
                processor.setOutputSink (nullptr);
                recorder.stop();
                deckLog ("recording stopped: " + recorder.getFile().getFullPathName() + " " + juce::String (recorder.getSeconds(), 1)
                         + " s, peak " + juce::String (recorder.getPeak(), 4) + ", " + juce::String (recorder.getFile().getSize()) + " bytes");
                statusIsWarning = false;
                statusText = "Saved " + recorder.getFile().getFileName() + " in Documents\\Arc Blue EQ32\\Recordings";
            }
            else
            {
                const double rate = processor.getLiveSampleRate();
                if (recorder.start (rate, 2))
                {
                    processor.setOutputSink (&recorder);
                    deckLog ("recording to " + recorder.getFile().getFullPathName() + " at " + juce::String (rate, 0) + " Hz");
                    statusIsWarning = false;
                    statusText = "Recording what you hear (after the EQ and limiter)...";
                }
                else
                {
                    statusIsWarning = true;
                    statusText = "Could not start recording (no audio device running?)";
                }
            }
            recPill.on = recorder.isRecording();
            recPill.repaint();
            repaint();
        }

        void askForUrl()
        {
            if (! ready.load())
                return;

            auto* w = new juce::AlertWindow ("Play a web address",
                                             "Paste a link to an audio stream or a media file (http / https).",
                                             juce::MessageBoxIconType::NoIcon, this);
            w->addTextEditor ("url", lastUrl, "Link:");
            w->addButton ("Play", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create (
                [this, w, safe = juce::Component::SafePointer<juce::Component> (this)] (int result)
                {
                    if (safe == nullptr || result != 1)
                        return;
                    const auto url = w->getTextEditorContents ("url").trim();
                    if (url.isNotEmpty())
                    {
                        lastUrl = url;
                        openSource (url);
                    }
                }), true);
        }

        void openSource (const juce::String& src, bool asNewQueue = true)
        {
            if (asNewQueue)
            {
                // A single file / link opened directly becomes a one-item queue.
                queue.clear();
                queue.add (src);
                queueIndex = 0;
                updateQueuePill();
            }

            if (! ready.load())
            {
                pendingOpen = src;
                return;
            }

            const double rate = processor.getLiveSampleRate() > 0.0 ? processor.getLiveSampleRate() : 48000.0;
            if (engine->open (src, rate))
            {
                const bool isFile = juce::File::isAbsolutePath (src);
                fallbackTitle = isFile ? juce::File (src).getFileNameWithoutExtension() : src;
                videoAutoShown = false;
                tracksLogged = false;
                if (! src.startsWith ("dvd:") && ! src.startsWith ("dvdsimple:") && ! src.startsWith ("cdda:"))
                {
                    discActive = false;
                    updateOptionalButtons();
                    relayoutPills();
                }
                framesAtOpen = engine->getFramesDelivered();
                if (isFile)
                    for (const auto& sub : MediaEngine::findMatchingSubtitles (juce::File (src)))
                        deckLog ("subtitle file " + sub.getFileName() + (engine->addSubtitleFile (sub, true) ? " loaded" : " FAILED"));
                statusIsWarning = false;
                statusText = "Playing through the EQ";
                deckLog ("open '" + src + "' at " + juce::String (rate, 0) + " Hz");
                lastInfoPoll = 0;
            }
            else
            {
                statusIsWarning = true;
                statusText = "Could not open: " + src;
                deckLog ("open FAILED '" + src + "'");
            }
            updateButtons();
            repaint();
        }

        void updateButtons()
        {
            const bool ok = ready.load();
            const bool hasMedia = ok && engine->getState() != MediaEngine::State::idle;
            openButton.setEnabled (ok);
            linkButton.setEnabled (ok);
            playButton.setEnabled (ok);
            stopButton.setEnabled (hasMedia);
            seekBar.setEnabled (hasMedia && engine->isSeekable() && engine->getLengthSeconds() > 0.0);
        }

        void timerCallback() override
        {
            pollDrives();
            if (failed.load())
            {
                if (! reportedFailure)
                {
                    reportedFailure = true;
                    statusIsWarning = true;
                    statusText = "Media engine not found (" + engine->getLoadError() + "). The EQ still works normally.";
                    stateText = "NO ENGINE";
                    stateColour = colours::meterAmber;
                    titleText = "Media engine not found";
                    deckLog ("engine load failed: " + engine->getLoadError());
                    updateButtons();
                    repaint();
                }
                return;
            }

            if (! ready.load())
            {
                statusText = "Starting media engine...";
                return;
            }

            if (! attached)
            {
                attached = true;
                processor.setExternalSource (engine.get());
                deckLog ("engine ready: libvlc " + engine->getVersion());
                statusText = "Drop a music or video file here, or press open.";
                if (pendingOpen.isNotEmpty())
                    openSource (std::exchange (pendingOpen, {}));
                if (pendingDisc)
                {
                    pendingDisc = false;
                    const auto discs = findDiscs();
                    if (! discs.isEmpty() && discs[0].playable())
                        playDisc (discs[0]);
                }
            }

            engine->followOutputRate (processor.getLiveSampleRate());

            const auto st = engine->getState();
            const double t = engine->getTimeSeconds(), len = engine->getLengthSeconds();

            playButton.setIcon (st == MediaEngine::State::playing || st == MediaEngine::State::opening
                                    ? IconButton::Icon::pause : IconButton::Icon::play);

            switch (st)
            {
                case MediaEngine::State::playing: stateText = "PLAYING"; stateColour = colours::arc; break;
                case MediaEngine::State::opening: stateText = "OPENING..."; stateColour = colours::textSecondary; break;
                case MediaEngine::State::paused:  stateText = "PAUSED"; stateColour = colours::meterAmber; break;
                case MediaEngine::State::stopped: stateText = "STOPPED"; stateColour = colours::textSecondary; break;
                case MediaEngine::State::ended:   stateText = "ENDED"; stateColour = colours::textSecondary; break;
                case MediaEngine::State::error:   stateText = "CAN'T PLAY"; stateColour = colours::meterRed; break;
                case MediaEngine::State::noEngine:
                case MediaEngine::State::idle:    stateText = {}; break;
            }

            // DVD: if the full menu player fails, fall back to the simple one (dvdsimple://, no menus).
            if (discActive && discCurrent.kind == Disc::dvd && discAttempt == 0
                && (st == MediaEngine::State::error
                    || ((st == MediaEngine::State::ended || st == MediaEngine::State::stopped)
                        && juce::Time::getMillisecondCounter() - discOpenedAt < 6000)))
            {
                deckLog ("disc: dvd:// did not play, trying dvdsimple://");
                discAttempt = 1;
                lastState = MediaEngine::State::idle;
                startDisc();
                return;
            }

            // Auto-advance once the track has ended *and* its buffered tail has played out.
            if (st == MediaEngine::State::ended && queueIndex + 1 < queue.size() && engine->getFifoFrames() == 0)
            {
                deckLog ("auto-advance to " + juce::String (queueIndex + 2) + "/" + juce::String (queue.size())
                         + " (previous delivered " + juce::String (engine->getFramesDelivered() - framesAtOpen) + " frames)");
                lastState = st;
                playIndex (queueIndex + 1);
                return;
            }

            if (recorder.isRecording())
            {
                const bool blink = (juce::Time::getMillisecondCounter() / 500) % 2 == 0;
                if (recPill.on != blink) { recPill.on = blink; recPill.repaint(); }
                recTimeText = formatTime (recorder.getSeconds());
                repaint (recTimeArea);
            }
            else if (recTimeText.isNotEmpty())
            {
                recTimeText = {};
                recPill.on = false;
                repaint();
            }

            if (st != lastState)
            {
                deckLog ("state " + stateText + (st == MediaEngine::State::error ? " src=" + engine->getCurrentSource() : juce::String()));
                statusIsWarning = st == MediaEngine::State::error;
                switch (st)
                {
                    case MediaEngine::State::playing: statusText = "Playing through the EQ"; break;
                    case MediaEngine::State::paused:  statusText = "Paused"; break;
                    case MediaEngine::State::stopped: statusText = "Stopped. Press play to start again."; break;
                    case MediaEngine::State::ended:   statusText = "Finished. Press play to hear it again, or open something new."; break;
                    case MediaEngine::State::error:   statusText = "This file or link could not be played."; break;
                    case MediaEngine::State::opening:
                    case MediaEngine::State::noEngine:
                    case MediaEngine::State::idle:    break;
                }
                lastState = st;
                updateButtons();
            }

            if (pendingSeek >= 0.0 && st == MediaEngine::State::playing && t > 0.5)
            {
                deckLog ("test seek from " + juce::String (t, 2) + " s -> " + juce::String (pendingSeek, 1) + " s");
                engine->seekSeconds (std::exchange (pendingSeek, -1.0));
                seekCheckAt = juce::Time::getMillisecondCounter() + 1500;
            }
            if (seekCheckAt != 0 && juce::Time::getMillisecondCounter() > seekCheckAt)
            {
                seekCheckAt = 0;
                deckLog ("after test seek t=" + juce::String (t, 2) + " s frames=" + juce::String (engine->getFramesDelivered()));
            }

            if (st != MediaEngine::State::idle)
                timeText = formatTime (t) + (len > 0.0 ? " / " + formatTime (len) : juce::String());

            // Video: thumbnail in the readout; the big window only opens when the user presses VIDEO or double-clicks the thumbnail.
            const bool hasVideo = engine->hasVideo();
            if (thumb->isVisible() != (hasVideo && ! collapsed))
            {
                thumb->setVisible (hasVideo && ! collapsed);
                repaint();
            }
            if (hasVideo && ! videoAutoShown)
            {
                videoAutoShown = true;
                const auto vs = engine->getVideoSize();
                deckLog ("video " + juce::String (vs.x) + "x" + juce::String (vs.y) + " (press VIDEO for the big window)");
            }
            videoPill.setEnabled (hasVideo || (videoWindow != nullptr && videoWindow->isVisible()));
            if (videoPill.on != (videoWindow != nullptr && videoWindow->isVisible()))
            {
                videoPill.on = ! videoPill.on;
                videoPill.repaint();
            }

            if (! seeking)
                seekBar.setValue (len > 0.0 ? juce::jlimit (0.0, 1.0, t / len) : 0.0, juce::dontSendNotification);

            const auto now = juce::Time::getMillisecondCounter();
            if (now - lastInfoPoll > 1000 && st != MediaEngine::State::idle)
            {
                lastInfoPoll = now;
                const auto info = engine->getInfo();
                titleText = discActive ? fallbackTitle : (info.title.isNotEmpty() ? info.title : fallbackTitle);
                artistText = info.artist;

                juce::StringArray parts;
                if (info.codec.isNotEmpty()) parts.add (info.codec);
                if (info.sourceRate > 0)     parts.add ("SRC " + rateText (info.sourceRate));
                if (info.channels > 0)       parts.add (juce::String (info.channels) + " ch");
                if (info.kbps > 0)           parts.add (juce::String (info.kbps) + " kbps");
                parts.add ("OUT " + rateText (engine->getFormatRate()));
                formatText = parts.joinIntoString ("   ");
                updateButtons();
                tracksPill.setEnabled (st != MediaEngine::State::idle);

                if (! tracksLogged && st == MediaEngine::State::playing && engine->getTimeSeconds() > 0.8)
                {
                    tracksLogged = true;
                    juce::StringArray a, sbs;
                    for (const auto& tr : engine->getAudioTracks()) a.add (juce::String (tr.id) + ":" + tr.name);
                    for (const auto& tr : engine->getSubtitleTracks()) sbs.add (juce::String (tr.id) + ":" + tr.name);
                    deckLog ("tracks audio=[" + a.joinIntoString (", ") + "] current=" + juce::String (engine->getAudioTrack())
                             + " subs=[" + sbs.joinIntoString (", ") + "] current=" + juce::String (engine->getSubtitleTrack()));
                }
            }

            if (discActive && now - lastDiscLog > 2000 && (st == MediaEngine::State::playing || st == MediaEngine::State::paused))
            {
                lastDiscLog = now;
                deckLog ("disc: title " + juce::String (engine->getTitle() + 1) + "/" + juce::String (engine->getTitleCount())
                         + " chapter " + juce::String (engine->getChapter() + 1) + "/" + juce::String (engine->getChapterCount())
                         + " t=" + juce::String (t, 1) + " video=" + juce::String (engine->hasVideo() ? 1 : 0)
                         + " delivered=" + juce::String (engine->getFramesDelivered()));
            }

            if (st == MediaEngine::State::playing && now - lastStatsLog > 5000)
            {
                lastStatsLog = now;
                deckLog ("playing t=" + juce::String (t, 1) + "s frames=" + juce::String (engine->getFramesDelivered())
                         + " fifo=" + juce::String (engine->getFifoFrames()) + " peak=" + juce::String (engine->takePeak(), 4)
                         + " out=" + juce::String (engine->getFormatRate(), 0) + "Hz"
                         + (engine->hasVideo() ? " video=" + juce::String (engine->getVideoSize().x) + "x" + juce::String (engine->getVideoSize().y)
                                                   + " drawn=" + juce::String ((juce::int64) ((videoWindow != nullptr ? videoWindow->view->framesShown : 0) + thumb->framesShown))
                                               : juce::String()));
            }

            repaint();
        }

        ArcBlueEQ32AudioProcessor& processor;
        std::unique_ptr<MediaEngine> engine;
        std::thread loader;
        std::atomic<bool> ready { false }, failed { false };
        bool attached = false, reportedFailure = false, collapsed = false, seeking = false, statusIsWarning = false;

        IconButton openButton { "open", IconButton::Icon::open },
                   linkButton { "link", IconButton::Icon::link },
                   playButton { "play", IconButton::Icon::play, true },
                   stopButton { "stop", IconButton::Icon::stop },
                   collapseButton { "collapse", IconButton::Icon::collapse },
                   expandButton { "expand", IconButton::Icon::expand };
        IconButton prevButton { "prev", IconButton::Icon::prev },
                   nextButton { "next", IconButton::Icon::next };
        PillButton usbPill { "USB / SD" };
        PillButton videoPill { "VIDEO" }, queuePill { "QUEUE" }, tracksPill { "TRACKS" }, recPill { "REC" },
                   menuPill { "MENU" }, chPrevPill { "< CH" }, chNextPill { "CH >" };
        bool discActive = false, pendingDisc = false;
        int discAttempt = 0;
        juce::String discLabel, discDrive;
        juce::uint32 discOpenedAt = 0;
        juce::Rectangle<int> recTimeArea;
        std::unique_ptr<VideoView> thumb;
        std::unique_ptr<VideoWindow> videoWindow;
        bool videoAutoShown = false, tracksLogged = false;
        juce::int64 framesAtOpen = 0;
        juce::uint32 lastDiscLog = 0;
        juce::StringArray queue;
        int queueIndex = -1;
        Recorder recorder;
        juce::String recTimeText;
        juce::Slider seekBar, volume;
        std::unique_ptr<juce::FileChooser> chooser;
        juce::File lastDir { juce::File::getSpecialLocation (juce::File::userMusicDirectory) };
        juce::String lastUrl, pendingOpen, fallbackTitle;

        juce::Rectangle<int> readout;
        juce::String titleText, artistText, timeText, formatText, stateText, statusText;
        juce::Colour stateColour { colours::textSecondary };
        MediaEngine::State lastState = MediaEngine::State::idle;
        juce::uint32 lastInfoPoll = 0, lastStatsLog = 0, seekCheckAt = 0;
        double pendingSeek = -1.0;
    };

    std::unique_ptr<MediaDeckComponent> makeDeck (ArcBlueEQ32AudioProcessor& p) { return std::make_unique<MediaDeck> (p); }

    struct Registrar
    {
        Registrar() { MediaDeckComponent::factory = &makeDeck; }
    } registrar;
} // namespace
} // namespace arcblue
