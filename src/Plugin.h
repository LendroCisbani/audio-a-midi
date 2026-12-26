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
    const juce::String getName() const override { return "Audio a MIDI"; }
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
    void removeNote (int index);
    juce::String getStatus() const;
    bool writeMidi (const juce::File&, double bpm) const;

    a2m::Settings settings;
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
    juce::String status { "Carga un audio o graba la pista." };

    std::unique_ptr<a2m::Model> model;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
