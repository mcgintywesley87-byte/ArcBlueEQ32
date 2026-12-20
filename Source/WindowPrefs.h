#pragma once
// Small window-level preferences kept in the Standalone's settings file (next to windowX / windowY).
#include <juce_core/juce_core.h>

namespace arcblue::windowprefs
{
    inline constexpr const char* alwaysOnTopKey = "alwaysOnTop";

    /** Default: off. */
    inline bool getAlwaysOnTop (juce::PropertySet* props)
    {
        return props != nullptr && props->getBoolValue (alwaysOnTopKey, false);
    }

    inline void setAlwaysOnTop (juce::PropertySet* props, bool on)
    {
        if (props == nullptr)
            return;
        props->setValue (alwaysOnTopKey, on);
        if (auto* file = dynamic_cast<juce::PropertiesFile*> (props))
            file->saveIfNeeded();
    }
}
