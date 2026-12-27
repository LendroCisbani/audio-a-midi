#pragma once
#include "Plugin.h"

class AtmLookAndFeel : public juce::LookAndFeel_V4
{
public:
    AtmLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
};

// Ruler + waveform on top, editable notes below, shared time axis.
class PianoRoll : public juce::Component
{
public:
    explicit PianoRoll (Processor& p) : processor (p) { setWantsKeyboardFocus (true); }
    void refresh();
    void setZoom (double pixelsPerSecond) { zoom = pixelsPerSecond; refresh(); }
    double getZoom() const { return zoom; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    static constexpr int waveHeight = 56;
    float rowHeight() const { return (float) (getHeight() - waveHeight) / (float) (highest - lowest + 1); }
    juce::Rectangle<float> boundsOf (const a2m::Note&) const;
    int noteAt (juce::Point<float>) const;
    int pitchAt (float y) const;
    void remove (int index);

    Processor& processor;
    std::vector<a2m::Note> notes;
    std::vector<float> peaks;
    double zoom = 100;
    int lowest = 36, highest = 84;

    int selected = -1, dragging = -1;
    bool resizing = false, changed = false;
    a2m::Note dragOrigin;
};

class Editor : public juce::AudioProcessorEditor,
               public juce::FileDragAndDropTarget,
               public juce::DragAndDropContainer,
               private juce::ChangeListener,
               private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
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

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void setupKnob (Knob&, const char* text, double lo, double hi, double step, double value);
    a2m::Settings settingsFromKnobs();
    juce::Image makeBackground (int w, int h) const;
    void chooseFile();
    void saveMidi();

    AtmLookAndFeel look;
    Processor& processor;
    juce::TextButton load { "Cargar audio" }, record { "Grabar" }, play { "Escuchar" },
                     undo { "Deshacer" }, quantise { "Cuantizar" }, save { "Guardar MIDI" };
    DragButton drag;
    juce::ComboBox grid, instrument;
    juce::TextButton hearOriginal { "Original" }, hearMidi { "MIDI" }, hearBoth { "Ambos" };
    juce::Label hearLabel, soundLabel;
    void showSource();
    Knob amount, length, minimum, mix, tempo, zoom;
    juce::Label status;
    juce::ToggleButton ghosts;
    juce::Viewport viewport;
    PianoRoll roll;
    juce::Image background, logo, eris;
    std::unique_ptr<juce::FileChooser> chooser;
};
