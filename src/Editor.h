#pragma once
#include "Plugin.h"

class PianoRoll : public juce::Component
{
public:
    explicit PianoRoll (Processor& p) : processor (p) {}
    void refresh();
    void setZoom (double pixelsPerSecond) { zoom = pixelsPerSecond; refresh(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> boundsOf (const a2m::Note&) const;
    Processor& processor;
    std::vector<a2m::Note> notes;
    double zoom = 100;
    int lowest = 36, highest = 84;
};

class Editor : public juce::AudioProcessorEditor,
               public juce::FileDragAndDropTarget,
               public juce::DragAndDropContainer,
               private juce::ChangeListener
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    // Drag this onto a DAW track to drop the MIDI file there.
    struct DragButton : juce::TextButton
    {
        std::function<void()> onStartDrag;
        bool dragging = false;
        void mouseDown (const juce::MouseEvent& e) override { dragging = false; juce::TextButton::mouseDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragging && e.getDistanceFromDragStart() > 5 && onStartDrag)
            {
                dragging = true;
                onStartDrag();
            }
        }
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void setupSlider (juce::Slider&, juce::Label&, const juce::String&, double lo, double hi, double step, double value);
    void chooseFile();
    void saveMidi();

    Processor& processor;
    juce::TextButton load { "Cargar audio" }, record { "Grabar" }, save { "Guardar MIDI" };
    DragButton drag;
    juce::Slider onset, frame, length, tempo, zoom;
    juce::Label onsetLabel, frameLabel, lengthLabel, tempoLabel, zoomLabel, status;
    juce::ToggleButton ghosts { "Quitar armonicos falsos" };
    juce::Viewport viewport;
    PianoRoll roll;
    std::unique_ptr<juce::FileChooser> chooser;
};
