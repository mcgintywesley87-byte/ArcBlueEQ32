#pragma once

#include "ParametricEq.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <atomic>
#include <functional>

namespace arcblue
{
/** Neon-blue 20 Hz–20 kHz log response overlay for Parametric 6.
    Coalesces APVTS updates via a 30 Hz timer so knob drags rebuild once per frame. */
class ParametricCurveOverlay final : public juce::Component,
                                     private juce::AudioProcessorValueTreeState::Listener,
                                     private juce::Timer
{
public:
    ParametricCurveOverlay (juce::AudioProcessorValueTreeState& apvts,
                            std::function<double()> getSampleRateFn);
    ~ParametricCurveOverlay() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    /** Force a curve rebuild on the next timer tick (e.g. after a host sample-rate change). */
    void markDirty() noexcept { needsRebuild.store (true, std::memory_order_relaxed); }

private:
    static constexpr float minFreq = kPeqMinHz;
    static constexpr float maxFreq = kPeqMaxHz;
    static constexpr float maxDb = 18.0f; // display headroom; gain range remains ±12 dB

    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void timerCallback() override;
    void rebuildGridCache();
    void rebuildCurvePath();

    float freqToX (float freq, float width) const;
    float xToFreq (float x, float width) const;
    float dbToY (float db, float height) const;

    juce::AudioProcessorValueTreeState& state;
    std::function<double()> sampleRateProvider;
    std::atomic<bool> needsRebuild { true };

    juce::Image gridCache;
    juce::Path responseCurve;
    juce::Path responseFill;
    std::array<juce::Point<float>, kNumPeqBands> bandNodes {};
    std::array<bool, kNumPeqBands> bandOn {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParametricCurveOverlay)
};
}
