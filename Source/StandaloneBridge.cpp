// Standalone-only: keeps the Arc Blue EQ32 app's sound output on a real speaker / headset.
//
// Why: the standalone saves its output device by name. If that device is missing or fails to
// open (headset asleep, re-plugged under a slightly different name, wrong sample rate) JUCE falls
// back to the Windows default output. In our setup the Windows default is "CABLE Input" (the
// virtual cable the app listens to), so the app ended up playing into its own input = silence.
// This guard (a) never leaves the output on a virtual cable, (b) re-opens the output at another
// sample rate if the first attempt fails, (c) switches back to the user's preferred device when it
// returns, and (d) writes a small log so a future problem can be diagnosed.

#include "AudioBridge.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

#include <regex>

namespace arcblue
{
namespace
{
    bool isVirtualDevice (const juce::String& n)
    {
        return n.containsIgnoreCase ("cable") || n.containsIgnoreCase ("vb-audio")
            || n.containsIgnoreCase ("voicemeeter");
    }

    // Windows adds "2- " style prefixes inside the brackets when a name is used twice.
    juce::String normalise (const juce::String& n)
    {
        return juce::String (std::regex_replace (n.toStdString(), std::regex (R"(\(\d+- )"), "("))
            .trim().toLowerCase();
    }

    juce::File dataDir()
    {
        auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Arc Blue EQ32");
        d.createDirectory();
        return d;
    }

    void logLine (const juce::String& text)
    {
        auto f = dataDir().getChildFile ("audio-guard.log");
        if (f.getSize() > 200 * 1024)
            f.deleteFile();
        f.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + text + "\n");
    }

    class StandaloneAudioBridge final : public AudioBridge,
                                        private juce::Timer
    {
    public:
        StandaloneAudioBridge()
        {
            prefFile = dataDir().getChildFile ("preferred-output.txt");
            preferred = prefFile.loadFileAsString().trim();

            if (preferred.isEmpty())
                if (auto* holder = juce::StandalonePluginHolder::getInstance())
                    if (holder->settings != nullptr)
                        if (auto saved = holder->settings->getXmlValue ("audioSetup"))
                            if (auto* setup = saved->getChildByName ("DEVICESETUP"))
                            {
                                const auto n = setup->getStringAttribute ("audioOutputDeviceName");
                                if (! isVirtualDevice (n))
                                    preferred = n;
                            }
            inPrefFile = dataDir().getChildFile ("preferred-input.txt");
            preferredInput = inPrefFile.loadFileAsString().trim();

            if (preferredInput.isEmpty())
                if (auto* holder = juce::StandalonePluginHolder::getInstance())
                    if (holder->settings != nullptr)
                        if (auto saved = holder->settings->getXmlValue ("audioSetup"))
                            if (auto* setup = saved->getChildByName ("DEVICESETUP"))
                                preferredInput = setup->getStringAttribute ("audioInputDeviceName");

            logLine ("guard started; preferred output = '" + preferred + "', preferred input = '" + preferredInput + "'");
            startTimer (1000);
        }

        ~StandaloneAudioBridge() override { stopTimer(); }

        juce::StringArray getSelectableOutputs() override
        {
            juce::StringArray out;
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                if (auto* type = holder->deviceManager.getCurrentDeviceTypeObject())
                    for (auto& n : type->getDeviceNames (false))
                        if (! isVirtualDevice (n))
                            out.addIfNotAlreadyThere (n);
            return out;
        }

        juce::String getCurrentOutput() override
        {
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                return holder->deviceManager.getAudioDeviceSetup().outputDeviceName;
            return {};
        }

        double getSampleRate() override
        {
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                if (auto* dev = holder->deviceManager.getCurrentAudioDevice())
                    return dev->getCurrentSampleRate();
            return 0.0;
        }

        juce::String getWarning() override { return warning; }

        void selectOutput (const juce::String& name) override
        {
            userChoice = true;
            if (applyOutput (name))
                remember (name);
        }

        void showSettings() override
        {
            if (AudioBridge::showSettingsHook != nullptr)
            {
                AudioBridge::showSettingsHook();
                return;
            }
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                holder->showAudioSettingsDialog();
        }

    private:
        void remember (const juce::String& name)
        {
            if (name == preferred)
                return;
            preferred = name;
            prefFile.replaceWithText (name);
            logLine ("preferred output = '" + name + "'");
        }

        void rememberInput (const juce::String& name)
        {
            if (name.isEmpty() || name == preferredInput)
                return;
            preferredInput = name;
            inPrefFile.replaceWithText (name);
            logLine ("preferred input = '" + name + "'");
        }

        juce::String findPresent (const juce::String& wanted, const juce::StringArray& outs) const
        {
            if (wanted.isEmpty())
                return {};
            for (auto& o : outs)
                if (o == wanted)
                    return o;
            for (auto& o : outs)
                if (normalise (o) == normalise (wanted))
                    return o;
            return {};
        }

        bool applyOutput (const juce::String& name, bool restoreInput = false)
        {
            auto* holder = juce::StandalonePluginHolder::getInstance();
            if (holder == nullptr)
                return false;

            auto& dm = holder->deviceManager;
            auto setup = dm.getAudioDeviceSetup();
            setup.outputDeviceName = name;
            setup.useDefaultOutputChannels = true;

            // When JUCE falls back to the Windows defaults it also swaps the input (e.g. to the
            // headset microphone). Put the input back on the one the user had (CABLE Output).
            if (restoreInput && preferredInput.isNotEmpty())
                if (auto* type = dm.getCurrentDeviceTypeObject())
                {
                    const auto inName = findPresent (preferredInput, type->getDeviceNames (true));
                    if (inName.isNotEmpty() && inName != setup.inputDeviceName)
                    {
                        logLine ("input '" + setup.inputDeviceName + "' -> '" + inName + "'");
                        setup.inputDeviceName = inName;
                        setup.useDefaultInputChannels = true;
                    }
                }

            const double rates[] = { setup.sampleRate, 48000.0, 44100.0, 0.0 };
            for (double r : rates)
            {
                setup.sampleRate = r;
                auto err = dm.setAudioDeviceSetup (setup, true);
                if (err.isEmpty())
                {
                    auto* dev = dm.getCurrentAudioDevice();
                    logLine ("output -> '" + name + "' ok at " + juce::String (dev != nullptr ? dev->getCurrentSampleRate() : 0.0) + " Hz");
                    return true;
                }
                logLine ("output -> '" + name + "' failed at " + juce::String (r) + " Hz: " + err);
            }
            return false;
        }

        void timerCallback() override
        {
            auto* holder = juce::StandalonePluginHolder::getInstance();
            if (holder == nullptr)
                return;

            auto& dm = holder->deviceManager;
            const auto cur = dm.getAudioDeviceSetup().outputDeviceName;
            auto* dev = dm.getCurrentAudioDevice();
            const bool open = dev != nullptr && dev->isOpen();
            const auto outs = getSelectableOutputs();
            const bool curPresent = findPresent (cur, outs).isNotEmpty();
            const bool curGood = open && ! cur.isEmpty() && ! isVirtualDevice (cur) && curPresent;

            if (curGood)
            {
                warning = {};
                if (! fallbackActive)
                {
                    remember (cur);
                    rememberInput (dm.getAudioDeviceSetup().inputDeviceName);
                }

                // The preferred device came back after a fallback: return to it.
                if (fallbackActive && ! userChoice)
                {
                    const auto back = findPresent (preferred, outs);
                    if (back.isNotEmpty() && back != cur && nowOk())
                    {
                        logLine ("preferred output is back, switching to '" + back + "'");
                        if (applyOutput (back, true))
                            fallbackActive = false;
                    }
                }
                else if (userChoice)
                {
                    fallbackActive = false;
                }
                return;
            }

            // Output is unusable (closed, virtual cable, or the device vanished).
            if (! nowOk())
                return;

            auto target = findPresent (preferred, outs);

            if (target.isEmpty())
                if (auto* type = dm.getCurrentDeviceTypeObject())
                {
                    const int idx = type->getDefaultDeviceIndex (false);
                    const auto names = type->getDeviceNames (false);
                    if (idx >= 0 && idx < names.size() && ! isVirtualDevice (names[idx]))
                        target = names[idx];
                }

            if (target.isEmpty() && outs.size() > 0)
                target = outs[0];

            if (target.isEmpty())
            {
                warning = "No speakers or headset found";
                if (! warnedNone)
                {
                    logLine ("no real output device available (current '" + cur + "', open=" + juce::String ((int) open) + ")");
                    warnedNone = true;
                }
                return;
            }

            warnedNone = false;
            logLine ("output '" + cur + "' unusable (open=" + juce::String ((int) open) + ", virtual=" + juce::String ((int) isVirtualDevice (cur)) + "); falling back to '" + target + "'");
            userChoice = false;
            fallbackActive = true;
            if (! applyOutput (target, true))
                warning = "Could not open " + target;
        }

        // Do not retry more often than every 4 seconds.
        bool nowOk()
        {
            const auto t = juce::Time::getMillisecondCounter();
            if (t - lastAttempt < 4000)
                return false;
            lastAttempt = t;
            return true;
        }

        juce::File prefFile, inPrefFile;
        juce::String preferred, preferredInput, warning;
        bool userChoice = false, fallbackActive = false, warnedNone = false;
        juce::uint32 lastAttempt = 0;
    };

    std::unique_ptr<AudioBridge> makeBridge() { return std::make_unique<StandaloneAudioBridge>(); }

    struct Registrar
    {
        Registrar() { AudioBridge::factory = &makeBridge; }
    } registrar;
} // namespace
} // namespace arcblue
