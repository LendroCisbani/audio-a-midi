// Usage: test_core <onnxruntime library> <model.onnx> [raw f32 mono 22050 Hz file]
#include "Transcriber.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

int main (int argc, char** argv)
{
    if (argc < 3) { std::puts ("uso: test_core runtime model [audio.f32]"); return 2; }

    std::ifstream file (argv[2], std::ios::binary);
    std::string bytes ((std::istreambuf_iterator<char> (file)), {});
    a2m::Model model (argv[1], bytes.data(), bytes.size());

    if (argc > 3 && std::string (argv[3]) == "--tempo")
    {
        std::ifstream raw (argv[4], std::ios::binary);
        std::string r ((std::istreambuf_iterator<char> (raw)), {});
        const auto* f = reinterpret_cast<const float*> (r.data());
        std::printf ("%.2f\n", a2m::estimateTempo (model.run ({ f, f + r.size() / 4 }).onsets));
        return 0;
    }

    if (argc > 3) // print notes of a raw file, for comparison with the Python reference
    {
        std::ifstream raw (argv[3], std::ios::binary);
        std::string r ((std::istreambuf_iterator<char> (raw)), {});
        const auto* f = reinterpret_cast<const float*> (r.data());
        for (auto& n : a2m::decodeNotes (model.run ({ f, f + r.size() / 4 }), {}))
            std::printf ("%.6f %.6f %d %.5f\n", n.start, n.end, n.pitch, n.velocity);
        return 0;
    }

    // Three separate notes with harmonics, generated at 44.1 kHz.
    const double rate = 44100, pi = 3.14159265358979323846;
    const int pitches[] = { 48, 55, 64 };
    std::vector<float> audio ((size_t) (rate * 4), 0.0f);
    for (int n = 0; n < 3; ++n)
    {
        const double hz = 440.0 * std::pow (2.0, (pitches[n] - 69) / 12.0);
        const auto from = (size_t) (rate * (0.5 + n));
        for (size_t i = 0; i < (size_t) (rate * 0.7); ++i)
        {
            const double t = i / rate, env = std::exp (-2.0 * t) * std::min (1.0, t * 200);
            double v = 0;
            for (int h = 1; h <= 6; ++h)
                v += std::sin (2 * pi * hz * h * t) / h;
            audio[from + i] = (float) (0.3 * env * v);
        }
    }

    const auto notes = a2m::decodeNotes (model.run (a2m::resample (audio, rate, a2m::modelSampleRate)), {});
    for (auto& n : notes)
        std::printf ("nota %d  %.3f - %.3f s  vel %.2f\n", n.pitch, n.start, n.end, n.velocity);

    const auto filtered = a2m::removeHarmonicGhosts (notes);
    std::printf ("con filtro de armonicos: %d notas\n", (int) filtered.size());

    bool ok = filtered.size() == 3;
    for (int n = 0; n < 3; ++n)
    {
        bool found = false;
        for (auto& note : filtered)
            found = found || (note.pitch == pitches[n] && std::abs (note.start - (0.5 + n)) < 0.06);
        ok = ok && found;
    }
    const auto snapped = a2m::quantise ({ { 0.26, 0.49, 60, 1.0f } }, 0.25);
    ok = ok && std::abs (snapped[0].start - 0.25) < 1e-9 && std::abs (snapped[0].end - 0.5) < 1e-9;

    // eight seconds of eighth notes at 123 BPM
    std::vector<float> loop ((size_t) (a2m::modelSampleRate * 16), 0.0f);
    const int scale[] = { 57, 59, 50, 55, 62, 67 };
    const double step = 60.0 / 123.0 / 2.0;
    for (int k = 0; (k + 1) * step < 16.0; ++k)
    {
        const double hz = 440.0 * std::pow (2.0, (scale[k % 6] - 69) / 12.0);
        const auto from = (size_t) (k * step * a2m::modelSampleRate);
        for (size_t i = 0; i < (size_t) (step * 0.9 * a2m::modelSampleRate); ++i)
        {
            const double t = i / (double) a2m::modelSampleRate;
            loop[from + i] = (float) (0.4 * std::exp (-6.0 * t) * std::min (1.0, t * 300) * std::sin (2 * pi * hz * t));
        }
    }
    const double tempo = a2m::estimateTempo (model.run (loop).onsets);
    std::printf ("tempo estimado: %.2f BPM\n", tempo);
    ok = ok && std::abs (tempo - 123.0) < 0.5;

    std::puts (ok ? "OK: las tres notas fueron detectadas" : "FALLO: notas incorrectas");
    return ok ? 0 : 1;
}
