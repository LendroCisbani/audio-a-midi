#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Transcriber.h"

// Owns audio, settings and results, so they survive closing the editor window.
class Processor : public juce::AudioProcessor,
                  public juce::ChangeBroadcaster,
                  private juce::Thread
{
public:
    Processor();
    ~Processor() override;

    void prepareToPlay (double rate, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ATM"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Message thread only.
    void loadFile (const juce::File&);
    void startRecording();
    void stopRecording();
    bool isRecording() const { return recording.load(); }
    void applySettings (const a2m::Settings&, bool removeGhosts);
    std::vector<a2m::Note> getNotes() const;
    // Manual editing. beginEdit() stores an undo step; setNotes() replaces the notes.
    void beginEdit();
    void setNotes (std::vector<a2m::Note>);
    void undo();
    bool canUndo() const;
    void quantiseNotes (double beats); // 0.25 = sixteenth
    double getAudioLength() const;
    std::vector<float> getPeaks() const; // waveform overview, peaksPerSecond values a second
    static constexpr double peaksPerSecond = 200.0;

    // Preview. mix: 0 = original audio only, 1 = MIDI notes only.
    void setPlaying (bool);
    bool isPlaying() const { return previewing.load(); }
    void setPlayPosition (double seconds) { playPosition = std::max (0.0, seconds); }
    double getPlayPosition() const { return playPosition.load(); }
    std::atomic<float> mix { 0.5f };
    std::atomic<int> instrument { 0 }; // see Synth.h
    juce::String getStatus() const;
    bool writeMidi (const juce::File&, double bpm) const;

    a2m::Settings settings;
    float amountOfNotes = 50.0f, noteLength = 67.0f; // knob values, 0..100
    bool removeGhosts = true;
    std::atomic<double> bpm { 120.0 };

private:
    void run() override;
    void analyse (std::vector<float> audio, double rate);
    void setStatus (const juce::String&);
    void updateNotes (const a2m::Settings&, bool ghosts);

    // recording (audio thread writes, under a try-lock)
    juce::SpinLock recordLock;
    std::vector<float> recordBuffer;
    size_t recordPosition = 0;
    std::atomic<bool> recording { false };
    double sampleRate = 44100;

    // job input, set before the worker starts
    juce::File pendingFile;
    std::vector<float> pendingAudio;
    double pendingRate = 0;

    // results
    mutable juce::CriticalSection resultLock;
    a2m::Activations activations;
    std::vector<a2m::Note> notes;
    juce::String status { "Arrastra un audio o graba la pista." };

    std::unique_ptr<a2m::Model> model;

    void renderPreview (juce::AudioBuffer<float>&);
    void publishNotes(); // copies notes for the audio thread
    std::vector<std::vector<a2m::Note>> history;
    bool edited = false;
    std::vector<float> peaks;
    double audioLength = 0;

    // shared with the audio thread, under a try-lock
    juce::SpinLock playLock;
    std::vector<float> original;
    double originalRate = 44100;
    std::vector<a2m::Note> playNotes;
    std::atomic<bool> previewing { false };
    std::atomic<double> playPosition { 0.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
