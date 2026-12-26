// Port of parts of Spotify Basic Pitch (Apache-2.0), basic_pitch/note_creation.py.
#include "Transcriber.h"
#include <algorithm>
#include <cmath>

namespace a2m
{
namespace
{
constexpr int fftHop = 256;
constexpr int windowSamples = modelSampleRate * 2 - fftHop; // 43844
constexpr int framesPerWindow = 172;
constexpr int midiOffset = 21;
constexpr int energyTolerance = 11;

double frameToSeconds (int frame)
{
    const double perWindow = (double) fftHop / modelSampleRate
                                 * (framesPerWindow - (double) windowSamples / fftHop) + 0.0018;
    return (double) frame * fftHop / modelSampleRate - perWindow * (frame / framesPerWindow);
}

Matrix inferOnsets (const Matrix& onsets, const Matrix& frames)
{
    Matrix diff { frames.rows, frames.cols, std::vector<float> (frames.data.size(), 0.0f) };
    float maxDiff = 0, maxOnset = 0;

    for (float v : onsets.data)
        maxOnset = std::max (maxOnset, v);

    for (int r = 2; r < frames.rows; ++r)
        for (int c = 0; c < frames.cols; ++c)
        {
            const float d = std::min (frames.at (r, c) - frames.at (r - 1, c),
                                      frames.at (r, c) - frames.at (r - 2, c));
            diff.at (r, c) = std::max (0.0f, d);
            maxDiff = std::max (maxDiff, diff.at (r, c));
        }

    Matrix out = onsets;
    if (maxDiff > 0)
        for (size_t i = 0; i < out.data.size(); ++i)
            out.data[i] = std::max (out.data[i], maxOnset * diff.data[i] / maxDiff);
    return out;
}
}

std::vector<Note> decodeNotes (const Activations& act, const Settings& s)
{
    const Matrix& frames = act.frames;
    const int nFrames = frames.rows, nKeys = frames.cols;
    std::vector<Note> notes;
    if (nFrames < 3)
        return notes;

    const Matrix onsets = inferOnsets (act.onsets, frames);
    const int minFrames = (int) std::lround (s.minNoteMs / 1000.0 * modelSampleRate / fftHop);
    Matrix energy = frames;

    auto clear = [&energy, nKeys] (int r, int c)
    {
        energy.at (r, c) = 0;
        if (c + 1 < nKeys) energy.at (r, c + 1) = 0;
        if (c > 0)         energy.at (r, c - 1) = 0;
    };

    auto add = [&] (int from, int to, int key)
    {
        double sum = 0;
        for (int r = from; r < to; ++r)
            sum += frames.at (r, key);
        notes.push_back ({ frameToSeconds (from), frameToSeconds (to), key + midiOffset,
                           (float) (sum / (to - from)) });
    };

    // Pass 1: follow each onset peak, newest first.
    for (int start = nFrames - 2; start >= 1; --start)
        for (int key = nKeys - 1; key >= 0; --key)
        {
            const float v = onsets.at (start, key);
            if (v < s.onsetThreshold || v <= onsets.at (start - 1, key) || v <= onsets.at (start + 1, key))
                continue;

            int i = start + 1, below = 0;
            while (i < nFrames - 1 && below < energyTolerance)
            {
                below = energy.at (i, key) < s.frameThreshold ? below + 1 : 0;
                ++i;
            }
            i -= below;

            if (i - start <= minFrames)
                continue;

            for (int r = start; r < i; ++r)
                clear (r, key);
            add (start, i, key);
        }

    // Pass 2: recover sustained energy that had no clear onset.
    for (;;)
    {
        const auto peak = std::max_element (energy.data.begin(), energy.data.end());
        if (*peak <= s.frameThreshold)
            break;

        const int index = (int) (peak - energy.data.begin());
        const int mid = index / nKeys, key = index % nKeys;
        energy.at (mid, key) = 0;

        int i = mid + 1, below = 0;
        while (i < nFrames - 1 && below < energyTolerance)
        {
            below = energy.at (i, key) < s.frameThreshold ? below + 1 : 0;
            clear (i, key);
            ++i;
        }
        const int end = i - 1 - below;

        i = mid - 1;
        below = 0;
        while (i > 0 && below < energyTolerance)
        {
            below = energy.at (i, key) < s.frameThreshold ? below + 1 : 0;
            clear (i, key);
            --i;
        }
        const int start = i + 1 + below;

        if (end - start > minFrames)
            add (start, end, key);
    }

    std::sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
    {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });
    return notes;
}
}
