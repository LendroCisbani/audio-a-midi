#include "Transcriber.h"
#include <algorithm>
#include <cmath>

namespace a2m
{
// Windowed-sinc resampler with anti-aliasing. Offline use only.
std::vector<float> resample (const std::vector<float>& in, double inRate, double outRate)
{
    if (in.empty() || inRate <= 0 || outRate <= 0 || inRate == outRate)
        return in;

    constexpr double pi = 3.14159265358979323846;
    const double step = inRate / outRate;
    const double cutoff = std::min (1.0, outRate / inRate) * 0.95;
    const double half = 24.0 / cutoff;
    const auto n = (long long) in.size();
    std::vector<float> out ((size_t) std::ceil ((double) n / step));

    for (size_t i = 0; i < out.size(); ++i)
    {
        const double centre = (double) i * step;
        const auto first = std::max (0LL, (long long) std::ceil (centre - half));
        const auto last = std::min (n - 1, (long long) std::floor (centre + half));
        double sum = 0;

        for (auto k = first; k <= last; ++k)
        {
            const double x = (double) k - centre;
            const double t = pi * cutoff * x;
            const double sinc = std::abs (t) < 1e-9 ? 1.0 : std::sin (t) / t;
            const double window = 0.5 + 0.5 * std::cos (pi * x / half);
            sum += in[(size_t) k] * cutoff * sinc * window;
        }
        out[i] = (float) sum;
    }
    return out;
}
}
