#pragma once
#include <algorithm>
#include <cmath>

// Preview sounds. Everything is computed from the note's age, so there is no voice state.
namespace synth
{
inline const char* const names[] = { "Piano", "Pluck", "Bajo", "Lead", "Pad", "Seno" };
constexpr int count = 6;

inline double releaseSeconds (int instrument)
{
    constexpr double r[count] = { 0.12, 0.08, 0.06, 0.05, 0.35, 0.03 };
    return r[std::clamp (instrument, 0, count - 1)];
}

// age: seconds since the note began; hz: its pitch. Returns roughly -1..1.
inline double sample (int instrument, double hz, double age, double sampleRate)
{
    constexpr double twoPi = 6.283185307179586;
    const double phase = twoPi * hz * age;

    auto harmonics = [&] (int howMany, auto level)
    {
        double sum = 0;
        for (int h = 1; h <= howMany && hz * h < sampleRate * 0.45; ++h)
            sum += level (h) * std::sin (phase * h);
        return sum;
    };
    auto attack = [age] (double seconds) { return std::min (1.0, age / seconds); };

    switch (instrument)
    {
        case 0: // piano: upper harmonics die first
            return 0.8 * attack (0.004) * harmonics (6, [age] (int h) { return std::exp (-age * (0.8 + 0.9 * h)) / h; });
        case 1: // pluck
            return attack (0.002) * harmonics (8, [age] (int h) { return std::exp (-age * (3.0 + 2.5 * h)) / std::sqrt ((double) h); });
        case 2: // bass: square-ish, with weight in the low end
            return 0.8 * attack (0.006) * harmonics (7, [age] (int h) { return h % 2 == 1 ? std::exp (-age * 0.4 * h) / h
                                                                                         : 0.25 * std::exp (-age * 3.0) / h; });
        case 3: // lead: saw
            return 0.55 * attack (0.008) * harmonics (10, [] (int h) { return 1.0 / h; });
        case 4: // pad: slow attack, two slightly detuned layers
        {
            const double detuned = phase * 1.004;
            return 0.4 * attack (0.25) * (std::sin (phase) + std::sin (detuned) + 0.3 * std::sin (2 * phase)
                                              + 0.2 * std::sin (3 * detuned));
        }
        default:
            return attack (0.005) * std::sin (phase);
    }
}
}
