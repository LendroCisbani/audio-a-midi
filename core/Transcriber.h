#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Transcription core. No JUCE dependency.
namespace a2m
{
constexpr int modelSampleRate = 22050;

struct Note
{
    double start = 0;      // seconds
    double end = 0;        // seconds
    int pitch = 60;        // MIDI note number
    float velocity = 0.0f; // 0..1
};

struct Settings
{
    float onsetThreshold = 0.5f; // higher = fewer new notes
    float frameThreshold = 0.3f; // higher = shorter notes, fewer weak ones
    float minNoteMs = 127.7f;
};

// Row-major matrix, rows = time frames, cols = 88 piano keys.
struct Matrix
{
    int rows = 0, cols = 88;
    std::vector<float> data;
    float& at (int r, int c)       { return data[(size_t) r * (size_t) cols + (size_t) c]; }
    float  at (int r, int c) const { return data[(size_t) r * (size_t) cols + (size_t) c]; }
};

struct Activations { Matrix frames, onsets; };

std::vector<float> resample (const std::vector<float>& input, double inRate, double outRate);

// Turns network output into notes. Port of Spotify Basic Pitch's note_creation.py.
std::vector<Note> decodeNotes (const Activations&, const Settings&);

std::vector<Note> removeHarmonicGhosts (const std::vector<Note>&);

class Model
{
public:
    // runtimePath: full path of the ONNX Runtime library to load. Throws std::runtime_error.
    Model (const std::string& runtimePathUtf8, const void* modelData, size_t modelSize);
    ~Model();

    // mono22k: mono audio at 22050 Hz. progress returns false to cancel (result is then empty).
    Activations run (const std::vector<float>& mono22k,
                     const std::function<bool (float)>& progress = {});
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
