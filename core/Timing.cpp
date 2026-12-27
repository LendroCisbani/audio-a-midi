#include "Transcriber.h"
#include <algorithm>
#include <cmath>

namespace a2m
{
double estimateTempo (const Matrix& onsets)
{
    // the model keeps 142 frames for every 36164 samples of audio (see Model::run)
    const double framesPerSecond = 142.0 * modelSampleRate / 36164.0;
    if (onsets.rows < (int) (framesPerSecond * 4))
        return 0;

    std::vector<double> strength ((size_t) onsets.rows, 0.0);
    double mean = 0;
    for (int r = 1; r < onsets.rows; ++r)
    {
        for (int c = 0; c < onsets.cols; ++c)
            strength[(size_t) r] += std::max (0.0f, onsets.at (r, c) - onsets.at (r - 1, c));
        mean += strength[(size_t) r];
    }
    mean /= onsets.rows;
    for (auto& v : strength)
        v -= mean;

    // autocorrelation at a fractional lag
    auto correlation = [&strength] (double lag)
    {
        double sum = 0;
        const auto n = strength.size();
        size_t count = 0;
        for (size_t i = 0; (double) i + lag + 1 < (double) n; ++i, ++count)
        {
            const double pos = (double) i + lag;
            const auto k = (size_t) pos;
            const double f = pos - (double) k;
            sum += strength[i] * (strength[k] * (1 - f) + strength[k + 1] * f);
        }
        return count > 0 ? sum / (double) count : 0.0;
    };

    double best = 0, bestScore = 0;
    for (double bpm = 80.0; bpm <= 160.0; bpm += 0.1)
    {
        const double beat = 60.0 / bpm * framesPerSecond;
        double score = 0;
        for (double multiple : { 0.5, 1.0, 2.0, 4.0 })
            score += correlation (beat * multiple);
        const double octaves = std::log2 (bpm / 122.0);
        score *= std::exp (-0.5 * octaves * octaves / 0.16);
        if (score > bestScore)
        {
            bestScore = score;
            best = bpm;
        }
    }

    // refine with long lags: a small tempo error adds up over many beats
    const double coarse = best;
    bestScore = 0;
    for (double bpm = coarse - 2.5; bpm <= coarse + 2.5; bpm += 0.02)
    {
        const double beat = 60.0 / bpm * framesPerSecond;
        double score = 0;
        for (int multiple = 4; multiple <= 64 && beat * multiple < onsets.rows * 0.6; multiple += 4)
            score += correlation (beat * multiple);
        if (score > bestScore)
        {
            bestScore = score;
            best = bpm;
        }
    }

    const double whole = std::round (best);
    return std::abs (best - whole) <= 0.25 ? whole : best;
}

std::vector<Note> quantise (std::vector<Note> notes, double step)
{
    if (step <= 0)
        return notes;
    for (auto& n : notes)
    {
        const double start = std::round (n.start / step) * step;
        n.end = std::max (start + step, std::round (n.end / step) * step);
        n.start = start;
    }
    return notes;
}
}
