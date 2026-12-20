#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

namespace arcblue
{
inline constexpr int kNumPeqBands = 6;
inline constexpr float kPeqGainRangeDb = 12.0f;
inline constexpr float kPeqMinHz = 20.0f;
inline constexpr float kPeqMaxHz = 20000.0f;
inline constexpr float kPeqMinQ = 0.10f;
inline constexpr float kPeqMaxQ = 10.0f;
inline constexpr double kModeCrossfadeSeconds = 0.015;

enum class PeqBandType { lowShelf, peak, highShelf };

inline constexpr std::array<PeqBandType, kNumPeqBands> kPeqBandTypes {
    PeqBandType::lowShelf, PeqBandType::peak, PeqBandType::peak,
    PeqBandType::peak, PeqBandType::peak, PeqBandType::highShelf
};

inline constexpr std::array<float, kNumPeqBands> kPeqDefaultHz {
    80.0f, 250.0f, 800.0f, 2500.0f, 6000.0f, 12000.0f
};

inline constexpr std::array<float, kNumPeqBands> kPeqDefaultQ {
    0.707f, 1.0f, 1.0f, 1.0f, 1.0f, 0.707f
};

juce::String formatPeqFrequency (float hz);
juce::String formatPeqQ (float q);
float parsePeqFrequency (const juce::String& text);

inline const char* peqBandName (int bandIndex) noexcept
{
    static constexpr const char* names[kNumPeqBands] {
        "LOW SHELF", "PEAK 1", "PEAK 2", "PEAK 3", "PEAK 4", "HIGH SHELF"
    };
    return names[juce::jlimit (0, kNumPeqBands - 1, bandIndex)];
}

namespace peqIds
{
    inline const juce::String eqMode { "eq_mode" }; // false = Graphic 32, true = Parametric 6
    juce::String freq (int bandIndex);
    juce::String gain (int bandIndex);
    juce::String q (int bandIndex);
    juce::String on (int bandIndex);
}

/** RBJ biquad (peak / low shelf / high shelf), transposed direct form II. */
struct EqBiquad
{
    void setPeak (double sampleRate, double freq, double q, double gainDb) noexcept;
    void setLowShelf (double sampleRate, double freq, double q, double gainDb) noexcept;
    void setHighShelf (double sampleRate, double freq, double q, double gainDb) noexcept;
    void setIdentity() noexcept;
    void reset() noexcept { z1 = z2 = 0.0; }

    inline double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    double magnitudeDb (double freqHz, double sampleRate) const noexcept;

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;
};

void setPeqBandCoefficients (EqBiquad& filter, PeqBandType type, double sampleRate,
                             double freq, double q, double gainDb) noexcept;
}
