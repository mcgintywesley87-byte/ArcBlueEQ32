#pragma once

#include "PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>

namespace arcblue
{
/** Glossy parametric faceplate: live log response curve plus Freq / Gain / Q / ON per band. */
class ParametricPanel final : public juce::Component,
                              private juce::Timer
{
public:
    explicit ParametricPanel (ArcBlueEQ32AudioProcessor&);
    ~ParametricPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void refreshCurve();
    juce::Rectangle<float> curveBounds() const;
    float freqToX (float hz, juce::Rectangle<float> area) const noexcept;
    float dbToY (float db, juce::Rectangle<float> area) const noexcept;
    float xToFreq (float x, juce::Rectangle<float> area) const noexcept;
    float yToDb (float y, juce::Rectangle<float> area) const noexcept;
    int hitBand (juce::Point<float> p) const;
    void setParam (const juce::String& id, float value);
    void beginGesture (const juce::String& id);
    void endGesture (const juce::String& id);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    ArcBlueEQ32AudioProcessor& processor;

    struct BandControls
    {
        juce::Label title;
        juce::TextButton onButton { "ON" };
        juce::Slider freq, gain, q;
        juce::Label freqLabel, gainLabel, qLabel;
        std::unique_ptr<SliderAttachment> freqAtt, gainAtt, qAtt;
        std::unique_ptr<ButtonAttachment> onAtt;
    };

    std::array<BandControls, kNumPeqBands> bands;
    juce::Path curvePath;
    juce::Rectangle<int> curveArea;
    int dragBand = -1;
    juce::String dragFreqId, dragGainId;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParametricPanel)
};
}
