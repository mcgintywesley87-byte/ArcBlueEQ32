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
    : processor (p)
{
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

    startTimerHz (30);
}

ParametricPanel::~ParametricPanel()
{
    stopTimer();
}

void ParametricPanel::visibilityChanged()
{
    if (isVisible())
        refreshCurve();
}

void ParametricPanel::timerCallback()
{
    if (isShowing())
        refreshCurve();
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

void ParametricPanel::refreshCurve()
{
    const auto area = curveBounds();
    curvePath.clear();
    if (area.getWidth() < 4.0f || area.getHeight() < 4.0f)
        return;

    const int n = juce::jmax (64, (int) area.getWidth());
    for (int i = 0; i < n; ++i)
    {
        const float t = (float) i / (float) (n - 1);
        const float hz = kPeqMinHz * std::pow (kPeqMaxHz / kPeqMinHz, t);
        const float db = processor.getParametricResponseDb (hz);
        const float x = area.getX() + t * area.getWidth();
        const float y = dbToY (db, area);
        if (i == 0)
            curvePath.startNewSubPath (x, y);
        else
            curvePath.lineTo (x, y);
    }

    repaint (curveArea);
}

void ParametricPanel::paint (juce::Graphics& g)
{
    ArcBlueLookAndFeel::fillGlossyPanel (g, getLocalBounds().toFloat().reduced (0.5f), 8.0f, true);

    const auto area = curveBounds();
    g.setColour (colours::glass);
    g.fillRoundedRectangle (area.expanded (4.0f, 3.0f), 6.0f);

    const float gridHz[] { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    g.setFont (juce::FontOptions (9.0f));
    for (float hz : gridHz)
    {
        const float x = freqToX (hz, area);
        g.setColour (colours::steel.withAlpha (0.85f));
        g.drawVerticalLine (juce::roundToInt (x), area.getY(), area.getBottom());
        g.setColour (colours::textSecondary.withAlpha (0.8f));
        const auto label = hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f ? 0 : 0) + "k"
                                         : juce::String ((int) hz);
        g.drawText (label, juce::Rectangle<float> (x - 14.0f, area.getBottom() - 12.0f, 28.0f, 12.0f),
                    juce::Justification::centred);
    }

    for (float db : { -12.0f, 0.0f, 12.0f })
    {
        const float y = dbToY (db, area);
        g.setColour (db == 0.0f ? colours::arc.withAlpha (0.35f) : colours::steel.withAlpha (0.8f));
        g.drawHorizontalLine (juce::roundToInt (y), area.getX(), area.getRight());
        g.setColour (colours::textSecondary.withAlpha (0.75f));
        g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db),
                    juce::Rectangle<float> (area.getX() + 2.0f, y - 10.0f, 28.0f, 10.0f),
                    juce::Justification::centredLeft);
    }

    if (! curvePath.isEmpty())
    {
        juce::Path fill = curvePath;
        fill.lineTo (area.getRight(), dbToY (0.0f, area));
        fill.lineTo (area.getX(), dbToY (0.0f, area));
        fill.closeSubPath();
        g.setColour (colours::arc.withAlpha (0.12f));
        g.fillPath (fill);

        g.setColour (colours::arc.withAlpha (0.28f));
        g.strokePath (curvePath, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::arc);
        g.strokePath (curvePath, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    for (int b = 0; b < kNumPeqBands; ++b)
    {
        const bool on = processor.apvts.getRawParameterValue (peqIds::on (b))->load() > 0.5f;
        const float hz = processor.apvts.getRawParameterValue (peqIds::freq (b))->load();
        const float gain = on ? processor.apvts.getRawParameterValue (peqIds::gain (b))->load() : 0.0f;
        const float x = freqToX (hz, area);
        const float y = dbToY (gain, area);
        const float r = dragBand == b ? 6.5f : 5.0f;
        g.setColour (colours::arc.withAlpha (on ? 0.28f : 0.10f));
        g.fillEllipse (x - r - 3.0f, y - r - 3.0f, (r + 3.0f) * 2.0f, (r + 3.0f) * 2.0f);
        g.setColour (on ? colours::arc : colours::steel);
        g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);
        g.setColour (colours::chrome);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (juce::String (b + 1), juce::Rectangle<float> (x - 8.0f, y - 18.0f, 16.0f, 10.0f),
                    juce::Justification::centred);
    }

    g.setColour (colours::textSecondary);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("20 Hz  -  20 kHz", curveArea.reduced (10, 4), juce::Justification::topRight);
}

void ParametricPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    curveArea = area.removeFromTop (juce::jmax (96, area.getHeight() * 42 / 100));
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

    refreshCurve();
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
    refreshCurve();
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
