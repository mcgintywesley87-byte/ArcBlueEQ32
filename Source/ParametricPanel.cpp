#include "ParametricPanel.h"
#include "PluginEditor.h"

#include <cmath>

namespace arcblue
{
namespace
{
    constexpr float kCurveMinDb = -18.0f;
    constexpr float kCurveMaxDb = 18.0f;

    juce::String formatHz (float hz) { return formatPeqFrequency (hz); }
}

ParametricPanel::ParametricPanel (ArcBlueEQ32AudioProcessor& p)
    : processor (p),
      curveOverlay (p.apvts, [this]
      {
          const double live = processor.getLiveSampleRate();
          return live > 0.0 ? live : juce::jmax (44100.0, processor.getSampleRate());
      })
{
    addAndMakeVisible (curveOverlay);

    for (int b = 0; b < kNumPeqBands; ++b)
    {
        auto& c = bands[(size_t) b];

        c.title.setText (peqBandName (b), juce::dontSendNotification);
        c.title.setJustificationType (juce::Justification::centred);
        c.title.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        c.title.setColour (juce::Label::textColourId, colours::arc);
        addAndMakeVisible (c.title);

        c.onButton.setClickingTogglesState (true);
        c.onButton.setTooltip (juce::String (peqBandName (b)) + " on / off");
        addAndMakeVisible (c.onButton);
        c.onAtt = std::make_unique<ButtonAttachment> (processor.apvts, peqIds::on (b), c.onButton);

        auto setupSlider = [this] (juce::Slider& s, const juce::String& suffix)
        {
            s.setSliderStyle (juce::Slider::LinearHorizontal);
            s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 68, 16);
            s.setTextValueSuffix (suffix);
            s.setPopupDisplayEnabled (true, true, this);
            addAndMakeVisible (s);
        };

        setupSlider (c.freq, {});
        c.freq.setSkewFactorFromMidPoint (1000.0);
        c.freq.setDoubleClickReturnValue (true, kPeqDefaultHz[(size_t) b]);
        c.freqAtt = std::make_unique<SliderAttachment> (processor.apvts, peqIds::freq (b), c.freq);
        c.freq.textFromValueFunction = [] (double v) { return formatHz ((float) v); };
        c.freq.updateText();

        setupSlider (c.gain, {});
        c.gain.setDoubleClickReturnValue (true, 0.0);
        c.gainAtt = std::make_unique<SliderAttachment> (processor.apvts, peqIds::gain (b), c.gain);
        c.gain.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
        c.gain.updateText();

        setupSlider (c.q, {});
        c.q.setSkewFactorFromMidPoint (1.0);
        c.q.setDoubleClickReturnValue (true, kPeqDefaultQ[(size_t) b]);
        c.qAtt = std::make_unique<SliderAttachment> (processor.apvts, peqIds::q (b), c.q);
        c.q.textFromValueFunction = [] (double v) { return formatPeqQ ((float) v); };
        c.q.updateText();

        auto setupCap = [this] (juce::Label& l, const juce::String& text)
        {
            l.setText (text, juce::dontSendNotification);
            l.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            l.setColour (juce::Label::textColourId, colours::textSecondary);
            l.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (l);
        };
        setupCap (c.freqLabel, "FREQ");
        setupCap (c.gainLabel, "GAIN");
        setupCap (c.qLabel, "Q");
    }
}

juce::Rectangle<float> ParametricPanel::curveBounds() const
{
    return curveArea.toFloat().reduced (8.0f, 6.0f);
}

float ParametricPanel::freqToX (float hz, juce::Rectangle<float> area) const noexcept
{
    const float t = std::log (juce::jlimit (kPeqMinHz, kPeqMaxHz, hz) / kPeqMinHz)
                  / std::log (kPeqMaxHz / kPeqMinHz);
    return area.getX() + t * area.getWidth();
}

float ParametricPanel::dbToY (float db, juce::Rectangle<float> area) const noexcept
{
    const float t = (kCurveMaxDb - juce::jlimit (kCurveMinDb, kCurveMaxDb, db)) / (kCurveMaxDb - kCurveMinDb);
    return area.getY() + t * area.getHeight();
}

float ParametricPanel::xToFreq (float x, juce::Rectangle<float> area) const noexcept
{
    const float t = juce::jlimit (0.0f, 1.0f, (x - area.getX()) / juce::jmax (1.0f, area.getWidth()));
    return kPeqMinHz * std::pow (kPeqMaxHz / kPeqMinHz, t);
}

float ParametricPanel::yToDb (float y, juce::Rectangle<float> area) const noexcept
{
    const float t = juce::jlimit (0.0f, 1.0f, (y - area.getY()) / juce::jmax (1.0f, area.getHeight()));
    return kCurveMaxDb - t * (kCurveMaxDb - kCurveMinDb);
}

void ParametricPanel::paint (juce::Graphics& g)
{
    ArcBlueLookAndFeel::fillGlossyPanel (g, getLocalBounds().toFloat().reduced (0.5f), 8.0f, true);
}

void ParametricPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    curveArea = area.removeFromTop (juce::jmax (96, area.getHeight() * 42 / 100));
    curveOverlay.setBounds (curveArea);
    area.removeFromTop (6);

    const int colW = area.getWidth() / kNumPeqBands;
    for (int b = 0; b < kNumPeqBands; ++b)
    {
        auto col = area.removeFromLeft (b == kNumPeqBands - 1 ? area.getWidth() : colW).reduced (4, 0);
        auto& c = bands[(size_t) b];
        auto header = col.removeFromTop (18);
        c.onButton.setBounds (header.removeFromRight (36));
        header.removeFromRight (4);
        c.title.setBounds (header);

        auto place = [&col] (juce::Label& cap, juce::Slider& s)
        {
            auto row = col.removeFromTop (22);
            cap.setBounds (row.removeFromLeft (34));
            s.setBounds (row);
            col.removeFromTop (2);
        };
        place (c.freqLabel, c.freq);
        place (c.gainLabel, c.gain);
        place (c.qLabel, c.q);
    }
}

int ParametricPanel::hitBand (juce::Point<float> p) const
{
    const auto area = curveBounds();
    int best = -1;
    float bestD = 12.0f;
    for (int b = 0; b < kNumPeqBands; ++b)
    {
        const bool on = processor.apvts.getRawParameterValue (peqIds::on (b))->load() > 0.5f;
        const float hz = processor.apvts.getRawParameterValue (peqIds::freq (b))->load();
        const float gain = on ? processor.apvts.getRawParameterValue (peqIds::gain (b))->load() : 0.0f;
        const float d = p.getDistanceFrom ({ freqToX (hz, area), dbToY (gain, area) });
        if (d < bestD)
        {
            bestD = d;
            best = b;
        }
    }
    return best;
}

void ParametricPanel::setParam (const juce::String& id, float value)
{
    if (auto* param = processor.apvts.getParameter (id))
        param->setValueNotifyingHost (param->convertTo0to1 (value));
}

void ParametricPanel::beginGesture (const juce::String& id)
{
    if (auto* param = processor.apvts.getParameter (id))
        param->beginChangeGesture();
}

void ParametricPanel::endGesture (const juce::String& id)
{
    if (auto* param = processor.apvts.getParameter (id))
        param->endChangeGesture();
}

void ParametricPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! curveBounds().contains (e.position))
        return;

    dragBand = hitBand (e.position);
    if (dragBand < 0)
        return;

    dragFreqId = peqIds::freq (dragBand);
    dragGainId = peqIds::gain (dragBand);
    beginGesture (dragFreqId);
    beginGesture (dragGainId);
    mouseDrag (e);
}

void ParametricPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBand < 0)
        return;

    const auto area = curveBounds();
    setParam (dragFreqId, xToFreq (e.position.x, area));
    setParam (dragGainId, juce::jlimit (-kPeqGainRangeDb, kPeqGainRangeDb, yToDb (e.position.y, area)));
    curveOverlay.markDirty();
}

void ParametricPanel::mouseUp (const juce::MouseEvent&)
{
    if (dragBand < 0)
        return;
    endGesture (dragFreqId);
    endGesture (dragGainId);
    dragBand = -1;
}
}
