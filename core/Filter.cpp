#include "Transcriber.h"
#include <algorithm>
#include <cmath>

namespace a2m
{
// Heuristic: drops a weak note that starts together with a much stronger one located
// exactly on one of its lower harmonics. It can also drop a real, very quiet note.
std::vector<Note> removeHarmonicGhosts (const std::vector<Note>& notes)
{
    std::vector<Note> kept;
    for (const auto& n : notes)
    {
        const bool ghost = std::any_of (notes.begin(), notes.end(), [&n] (const Note& base)
        {
            const int gap = n.pitch - base.pitch;
            return (gap == 12 || gap == 19 || gap == 24 || gap == 28 || gap == 31)
                && std::abs (n.start - base.start) < 0.1
                && n.end <= base.end + 0.05
                && n.velocity < 0.55f * base.velocity;
        });
        if (! ghost)
            kept.push_back (n);
    }
    return kept;
}
}
