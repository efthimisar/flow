#pragma once
// Ο ήχος του μετρονόμου: ένα μπιπ φτιαγμένο με κώδικα (το «Click 3 Beep»). Το 1 είναι μια πέμπτη πιο ψηλό και πιο δυνατό.
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <vector>

namespace flow
{
inline std::vector<float> clickSound (bool accent, double sr)
{
    const double pi = juce::MathConstants<double>::pi, hz = accent ? 1500.0 : 1000.0, gain = accent ? 0.60 : 0.375, attack = 0.0004;
    const int n = juce::jmax (16, (int) (0.07 * sr)), fade = juce::jmax (1, (int) (0.004 * sr));
    std::vector<float> out ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        double x = std::sin (2.0 * pi * hz * t) * std::exp (-45.0 * t);
        if (t < attack) x *= t / attack;
        if (i >= n - fade) x *= (double) (n - 1 - i) / fade;
        out[(size_t) i] = (float) (x * gain);
    }
    return out;
}
}
