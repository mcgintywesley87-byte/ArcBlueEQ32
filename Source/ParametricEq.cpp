#include "ParametricEq.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace arcblue
{
juce::String formatPeqFrequency (float hz)
{
    if (hz >= 1000.0f)
        return juce::String (hz / 1000.0f, 1) + " kHz";

    if (std::abs (hz - std::round (hz)) < 0.05f)
        return juce::String (juce::roundToInt (hz)) + " Hz";

    return juce::String (hz, 1) + " Hz";
}

juce::String formatPeqQ (float q)
{
    return juce::String (q, 2);
}

float parsePeqFrequency (const juce::String& text)
{
    auto t = text.trim().toLowerCase();
    const bool kilo = t.contains ("k");
    t = t.retainCharacters ("0123456789.");
    const float v = t.getFloatValue();
    return kilo ? v * 1000.0f : v;
}

namespace peqIds
{
    juce::String freq (int bandIndex)
    {
        return "peq" + juce::String (bandIndex + 1) + "_freq";
    }

    juce::String gain (int bandIndex)
    {
        return "peq" + juce::String (bandIndex + 1) + "_gain";
    }

    juce::String q (int bandIndex)
    {
        return "peq" + juce::String (bandIndex + 1) + "_q";
    }

    juce::String on (int bandIndex)
    {
        return "peq" + juce::String (bandIndex + 1) + "_on";
    }
}

namespace
{
    void normalise (EqBiquad& f, double b0, double b1, double b2, double a0, double a1, double a2) noexcept
    {
        const double inv = 1.0 / a0;
        f.b0 = b0 * inv;
        f.b1 = b1 * inv;
        f.b2 = b2 * inv;
        f.a1 = a1 * inv;
        f.a2 = a2 * inv;
    }

    bool usable (double sampleRate, double freq, double q) noexcept
    {
        return sampleRate > 0.0 && freq > 0.0 && q > 0.0 && freq < sampleRate * 0.49;
    }
}

void EqBiquad::setIdentity() noexcept
{
    b0 = 1.0;
    b1 = b2 = a1 = a2 = 0.0;
}

void EqBiquad::setPeak (double sampleRate, double freq, double q, double gainDb) noexcept
{
    if (! usable (sampleRate, freq, q) || std::abs (gainDb) < 1.0e-6)
    {
        setIdentity();
        return;
    }

    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const double cosW0 = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * q);

    normalise (*this,
               1.0 + alpha * A, -2.0 * cosW0, 1.0 - alpha * A,
               1.0 + alpha / A, -2.0 * cosW0, 1.0 - alpha / A);
}

void EqBiquad::setLowShelf (double sampleRate, double freq, double q, double gainDb) noexcept
{
    if (! usable (sampleRate, freq, q) || std::abs (gainDb) < 1.0e-6)
    {
        setIdentity();
        return;
    }

    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const double cosW0 = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * q);
    const double twoSqrtAAlpha = 2.0 * std::sqrt (A) * alpha;

    normalise (*this,
               A * ((A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha),
               2.0 * A * ((A - 1.0) - (A + 1.0) * cosW0),
               A * ((A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha),
               (A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha,
               -2.0 * ((A - 1.0) + (A + 1.0) * cosW0),
               (A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha);
}

void EqBiquad::setHighShelf (double sampleRate, double freq, double q, double gainDb) noexcept
{
    if (! usable (sampleRate, freq, q) || std::abs (gainDb) < 1.0e-6)
    {
        setIdentity();
        return;
    }

    const double A = std::pow (10.0, gainDb / 40.0);
    const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const double cosW0 = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * q);
    const double twoSqrtAAlpha = 2.0 * std::sqrt (A) * alpha;

    normalise (*this,
               A * ((A + 1.0) + (A - 1.0) * cosW0 + twoSqrtAAlpha),
               -2.0 * A * ((A - 1.0) + (A + 1.0) * cosW0),
               A * ((A + 1.0) + (A - 1.0) * cosW0 - twoSqrtAAlpha),
               (A + 1.0) - (A - 1.0) * cosW0 + twoSqrtAAlpha,
               2.0 * ((A - 1.0) - (A + 1.0) * cosW0),
               (A + 1.0) - (A - 1.0) * cosW0 - twoSqrtAAlpha);
}

double EqBiquad::magnitudeDb (double freqHz, double sampleRate) const noexcept
{
    if (sampleRate <= 0.0)
        return 0.0;

    const double w = juce::MathConstants<double>::twoPi * freqHz / sampleRate;
    const double c1 = std::cos (w), s1 = std::sin (w);
    const double c2 = std::cos (2.0 * w), s2 = std::sin (2.0 * w);

    const double nr = b0 + b1 * c1 + b2 * c2;
    const double ni = -(b1 * s1 + b2 * s2);
    const double dr = 1.0 + a1 * c1 + a2 * c2;
    const double di = -(a1 * s1 + a2 * s2);
    const double mag2 = (nr * nr + ni * ni) / juce::jmax (1.0e-24, dr * dr + di * di);
    return 10.0 * std::log10 (juce::jmax (1.0e-24, mag2));
}

void setPeqBandCoefficients (EqBiquad& filter, PeqBandType type, double sampleRate,
                             double freq, double q, double gainDb) noexcept
{
    switch (type)
    {
        case PeqBandType::lowShelf:  filter.setLowShelf (sampleRate, freq, q, gainDb); break;
        case PeqBandType::highShelf: filter.setHighShelf (sampleRate, freq, q, gainDb); break;
        case PeqBandType::peak:
        default:                     filter.setPeak (sampleRate, freq, q, gainDb); break;
    }
}
}
