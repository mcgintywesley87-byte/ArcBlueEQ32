#include "ParametricCurveOverlay.h"
#include "PluginEditor.h"

#include <cmath>

namespace arcblue
{
ParametricCurveOverlay::ParametricCurveOverlay (juce::AudioProcessorValueTreeState& apvts,
                                                std::function<double()> getSampleRateFn)
    : state (apvts),
      sampleRateProvider (std::move (getSampleRateFn))
{
    setOpaque (false);
    setInterceptsMouseClicks (false, false);

    state.addParameterListener (peqIds::eqMode, this);
    for (int b = 0; b < kNumPeqBands; ++b)
    {
        state.addParameterListener (peqIds::freq (b), this);
        state.addParameterListener (peqIds::gain (b), this);
        state.addParameterListener (peqIds::q (b), this);
        state.addParameterListener (peqIds::on (b), this);
    }

    startTimerHz (30);
}

ParametricCurveOverlay::~ParametricCurveOverlay()
{
    stopTimer();

    state.removeParameterListener (peqIds::eqMode, this);
    for (int b = 0; b < kNumPeqBands; ++b)
    {
        state.removeParameterListener (peqIds::freq (b), this);
        state.removeParameterListener (peqIds::gain (b), this);
        state.removeParameterListener (peqIds::q (b), this);
        state.removeParameterListener (peqIds::on (b), this);
    }
}

void ParametricCurveOverlay::parameterChanged (const juce::String&, float)
{
    needsRebuild.store (true, std::memory_order_relaxed);
}

void ParametricCurveOverlay::timerCallback()
{
    if (! needsRebuild.exchange (false, std::memory_order_relaxed))
        return;

    rebuildCurvePath();
    repaint();
}

float ParametricCurveOverlay::xToFreq (float x, float width) const
{
    const float norm = juce::jlimit (0.0f, 1.0f, x / juce::jmax (1.0f, width));
    return minFreq * std::pow (maxFreq / minFreq, norm);
}

float ParametricCurveOverlay::freqToX (float freq, float width) const
{
    const float clamped = juce::jlimit (minFreq, maxFreq, freq);
    return width * (std::log (clamped / minFreq) / std::log (maxFreq / minFreq));
}

float ParametricCurveOverlay::dbToY (float db, float height) const
{
    return juce::jmap (db, -maxDb, maxDb, height, 0.0f);
}

void ParametricCurveOverlay::rebuildGridCache()
{
    const auto bounds = getLocalBounds();
    if (bounds.isEmpty())
    {
        gridCache = {};
        return;
    }

    float scale = 1.0f;
    if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
        scale = (float) display->scale;
    const int w = juce::jmax (1, juce::roundToInt ((float) bounds.getWidth() * scale));
    const int h = juce::jmax (1, juce::roundToInt ((float) bounds.getHeight() * scale));

    gridCache = juce::Image (juce::Image::ARGB, w, h, true);
    juce::Graphics g (gridCache);
    g.addTransform (juce::AffineTransform::scale (scale));

    const auto area = bounds.toFloat().reduced (8.0f, 6.0f);
    g.setColour (colours::glass);
    g.fillRoundedRectangle (area.expanded (4.0f, 3.0f), 6.0f);

    const float gridHz[] { 50.0f, 100.0f, 500.0f, 1000.0f, 5000.0f, 10000.0f };
    g.setFont (juce::FontOptions (9.0f));
    for (float hz : gridHz)
    {
        const float x = area.getX() + freqToX (hz, area.getWidth());
        g.setColour (colours::steel.withAlpha (0.85f));
        g.drawVerticalLine (juce::roundToInt (x), area.getY(), area.getBottom());
        g.setColour (colours::textSecondary.withAlpha (0.8f));
        const auto label = hz >= 1000.0f
                             ? juce::String (hz / 1000.0f, hz >= 10000.0f ? 0 : 0) + "k"
                             : juce::String ((int) hz);
        g.drawText (label, juce::Rectangle<float> (x - 14.0f, area.getBottom() - 12.0f, 28.0f, 12.0f),
                    juce::Justification::centred);
    }

    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        const float y = area.getY() + dbToY (db, area.getHeight());
        g.setColour (db == 0.0f ? colours::arc.withAlpha (0.35f) : colours::steel.withAlpha (0.75f));
        g.drawHorizontalLine (juce::roundToInt (y), area.getX(), area.getRight());
        g.setColour (colours::textSecondary.withAlpha (0.75f));
        g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db),
                    juce::Rectangle<float> (area.getX() + 2.0f, y - 10.0f, 28.0f, 10.0f),
                    juce::Justification::centredLeft);
    }

    g.setColour (colours::textSecondary);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("20 Hz  -  20 kHz", area.reduced (2.0f, 2.0f), juce::Justification::topRight);
}

void ParametricCurveOverlay::rebuildCurvePath()
{
    const auto bounds = getLocalBounds().toFloat();
    const auto area = bounds.reduced (8.0f, 6.0f);
    if (area.getWidth() < 4.0f || area.getHeight() < 4.0f)
        return;

    const double sr = juce::jmax (44100.0, sampleRateProvider ? sampleRateProvider() : 48000.0);

    std::array<EqBiquad, kNumPeqBands> filters {};
    for (int b = 0; b < kNumPeqBands; ++b)
    {
        const float freq = state.getRawParameterValue (peqIds::freq (b))->load();
        const float gain = state.getRawParameterValue (peqIds::gain (b))->load();
        const float q = state.getRawParameterValue (peqIds::q (b))->load();
        const bool on = state.getRawParameterValue (peqIds::on (b))->load() > 0.5f;
        bandOn[(size_t) b] = on;

        const float plotGain = on ? gain : 0.0f;
        setPeqBandCoefficients (filters[(size_t) b], kPeqBandTypes[(size_t) b], sr,
                                (double) freq, (double) q, (double) plotGain);

        bandNodes[(size_t) b] = { area.getX() + freqToX (freq, area.getWidth()),
                                  area.getY() + dbToY (plotGain, area.getHeight()) };
    }

    responseCurve.clear();
    responseFill.clear();

    const float zeroY = area.getY() + dbToY (0.0f, area.getHeight());
    const int widthPx = juce::jmax (1, (int) std::ceil (area.getWidth()));

    for (int px = 0; px <= widthPx; px += 2)
    {
        const float localX = (float) px;
        const float freq = xToFreq (localX, area.getWidth());
        double totalDb = 0.0;
        for (const auto& f : filters)
            totalDb += f.magnitudeDb ((double) freq, sr);

        const float db = juce::jlimit (-maxDb, maxDb, (float) totalDb);
        const float y = area.getY() + dbToY (db, area.getHeight());
        const float x = area.getX() + localX;

        if (px == 0)
        {
            responseCurve.startNewSubPath (x, y);
            responseFill.startNewSubPath (x, zeroY);
            responseFill.lineTo (x, y);
        }
        else
        {
            responseCurve.lineTo (x, y);
            responseFill.lineTo (x, y);
        }
    }

    responseFill.lineTo (area.getRight(), zeroY);
    responseFill.closeSubPath();
}

void ParametricCurveOverlay::paint (juce::Graphics& g)
{
    if (gridCache.isValid())
        g.drawImage (gridCache, getLocalBounds().toFloat(),
                     juce::RectanglePlacement::stretchToFit, false);

    // Subtle translucent blue fill between curve and 0 dB line
    g.setColour (juce::Colour::fromRGBA (0, 180, 255, 38));
    g.fillPath (responseFill);

    // 3-layer neon plasma glow (outer halo -> mid glow -> hot core)
    g.setColour (juce::Colour::fromRGBA (0, 140, 255, 55));
    g.strokePath (responseCurve, juce::PathStrokeType (7.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    g.setColour (juce::Colour::fromRGBA (30, 200, 255, 130));
    g.strokePath (responseCurve, juce::PathStrokeType (3.2f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    g.setColour (juce::Colour::fromRGB (185, 240, 255));
    g.strokePath (responseCurve, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));

    for (int b = 0; b < kNumPeqBands; ++b)
    {
        const auto pt = bandNodes[(size_t) b];
        const bool on = bandOn[(size_t) b];
        g.setColour (juce::Colour::fromRGBA (0, 190, 255, on ? 90 : 40));
        g.fillEllipse (pt.x - 6.0f, pt.y - 6.0f, 12.0f, 12.0f);
        g.setColour (on ? juce::Colour::fromRGB (210, 248, 255) : colours::steel);
        g.fillEllipse (pt.x - 2.5f, pt.y - 2.5f, 5.0f, 5.0f);
        g.setColour (colours::chrome);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (juce::String (b + 1), juce::Rectangle<float> (pt.x - 8.0f, pt.y - 18.0f, 16.0f, 10.0f),
                    juce::Justification::centred);
    }
}

void ParametricCurveOverlay::resized()
{
    rebuildGridCache();
    needsRebuild.store (true, std::memory_order_relaxed);
    rebuildCurvePath();
}
}
