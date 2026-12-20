#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace arcblue
{
class ArcBlueEQ32AudioProcessor;

/**
    Top-bay "Integrated Hi-Res Media Deck".
    Only the Standalone build registers a factory (see MediaDeck.cpp); inside a VST3 host `factory`
    stays null, so the deck is hidden and no media engine is ever loaded.
*/
class MediaDeckComponent : public juce::Component
{
public:
    ~MediaDeckComponent() override = default;

    /** Height the deck wants right now (expanded or collapsed). */
    virtual int getPreferredHeight() const = 0;

    /** Called when the deck expands / collapses so the editor can re-layout. */
    std::function<void()> onPreferredHeightChanged;

    //==========================================================================
    // Remote control for the editor's COMPACT strip (the deck keeps running while it is hidden).
    enum class Transport { playPause, stop, previous, next };
    virtual void transport (Transport) {}
    virtual bool isPlaying() const { return false; }
    virtual bool hasMedia() const { return false; }
    /** Title (and artist) of what is loaded, or a short status when nothing is. */
    virtual juce::String getNowPlayingText() const { return {}; }
    /** "01:23 / 04:56" style time, empty when idle. */
    virtual juce::String getTimeText() const { return {}; }

    using Factory = std::unique_ptr<MediaDeckComponent> (*) (ArcBlueEQ32AudioProcessor&);
    inline static Factory factory = nullptr;
};
} // namespace arcblue
