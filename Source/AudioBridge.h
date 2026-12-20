#pragma once

#include <juce_core/juce_core.h>

#include <memory>

namespace arcblue
{
/**
    Link between the editor and the standalone app's audio device handling.
    Only the Standalone build registers a factory (see StandaloneBridge.cpp); in a VST3 host
    `factory` stays null and the editor simply shows no audio controls.
*/
class AudioBridge
{
public:
    virtual ~AudioBridge() = default;

    virtual juce::StringArray getSelectableOutputs() = 0; // real speakers / headsets (no virtual cables)
    virtual juce::String getCurrentOutput() = 0;
    virtual double getSampleRate() = 0;
    virtual juce::String getWarning() = 0;                // empty when everything is fine
    virtual void selectOutput (const juce::String& deviceName) = 0;
    virtual void showSettings() = 0;

    using Factory = std::unique_ptr<AudioBridge> (*) ();
    inline static Factory factory = nullptr;

    /** Set by the Standalone app: opens the themed audio settings dialog (else JUCE's own is used). */
    inline static void (*showSettingsHook)() = nullptr;
};
} // namespace arcblue
