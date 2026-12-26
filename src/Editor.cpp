#include "Editor.h"

void PianoRoll::refresh()
{
    notes = processor.getNotes();
    lowest = 127;
    highest = 0;
    double length = 0;
    for (const auto& n : notes)
    {
        lowest = std::min (lowest, n.pitch - 2);
        highest = std::max (highest, n.pitch + 2);
        length = std::max (length, n.end);
    }
    if (notes.empty())
    {
        lowest = 36;
        highest = 84;
    }
    const int width = (int) (length * zoom) + 80;
    if (auto* parent = getParentComponent())
        setSize (std::max (width, parent->getWidth()), parent->getHeight());
    repaint();
}

juce::Rectangle<float> PianoRoll::boundsOf (const a2m::Note& n) const
{
    const float row = (float) getHeight() / (float) (highest - lowest + 1);
    return { (float) (n.start * zoom), (float) (highest - n.pitch) * row,
             std::max (3.0f, (float) ((n.end - n.start) * zoom)), std::max (2.0f, row - 1.0f) };
}

void PianoRoll::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff17191d));
    const float row = (float) getHeight() / (float) (highest - lowest + 1);

    for (int p = lowest; p <= highest; ++p)
    {
        const float y = (float) (highest - p) * row;
        if (juce::MidiMessage::isMidiNoteBlack (p))
        {
            g.setColour (juce::Colour (0xff111316));
            g.fillRect (0.0f, y, (float) getWidth(), row);
        }
        if (p % 12 == 0)
        {
            g.setColour (juce::Colours::grey);
            g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3),
                        juce::Rectangle<float> (2.0f, y, 40.0f, row), juce::Justification::centredLeft);
        }
    }

    g.setColour (juce::Colour (0xff2b2f36));
    for (int s = 0; s * zoom < getWidth(); ++s)
        g.fillRect ((float) (s * zoom), 0.0f, 1.0f, (float) getHeight());

    for (const auto& n : notes)
    {
        g.setColour (juce::Colour (0xff4fd1a5).withAlpha (0.35f + 0.65f * juce::jlimit (0.0f, 1.0f, n.velocity)));
        g.fillRoundedRectangle (boundsOf (n), 2.0f);
    }
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        return;
    for (int i = (int) notes.size(); --i >= 0;)
        if (boundsOf (notes[(size_t) i]).expanded (1.0f).contains (e.position))
        {
            processor.removeNote (i);
            return;
        }
}

Editor::Editor (Processor& p) : AudioProcessorEditor (p), processor (p), roll (p)
{
    for (juce::Component* c : std::initializer_list<juce::Component*> { &load, &record, &save, &drag, &ghosts, &status, &viewport })
        addAndMakeVisible (c);

    drag.setButtonText ("Arrastrar MIDI");
    load.onClick = [this] { chooseFile(); };
    save.onClick = [this] { saveMidi(); };
    record.onClick = [this]
    {
        if (processor.isRecording())
            processor.stopRecording();
        else
            processor.startRecording();
    };
    drag.onStartDrag = [this]
    {
        if (processor.getNotes().empty())
            return;
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("audio-a-midi")
                              .getChildFile ("notas-" + juce::String (juce::Time::currentTimeMillis()) + ".mid");
        file.getParentDirectory().createDirectory();
        if (processor.writeMidi (file, tempo.getValue()))
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    };

    setupSlider (onset, onsetLabel, "Exigencia para nota nueva", 0.1, 0.9, 0.01, processor.settings.onsetThreshold);
    setupSlider (frame, frameLabel, "Exigencia para sostener", 0.05, 0.8, 0.01, processor.settings.frameThreshold);
    setupSlider (length, lengthLabel, "Nota minima (ms)", 20, 500, 1, processor.settings.minNoteMs);
    setupSlider (tempo, tempoLabel, "BPM del proyecto", 20, 300, 0.01, processor.bpm.load());
    setupSlider (zoom, zoomLabel, "Zoom", 20, 500, 1, 100);
    ghosts.setToggleState (processor.removeGhosts, juce::dontSendNotification);

    auto apply = [this]
    {
        processor.applySettings ({ (float) onset.getValue(), (float) frame.getValue(), (float) length.getValue() },
                                 ghosts.getToggleState());
    };
    onset.onValueChange = frame.onValueChange = length.onValueChange = apply;
    ghosts.onClick = apply;
    tempo.onValueChange = [this] { processor.bpm = tempo.getValue(); };
    zoom.onValueChange = [this] { roll.setZoom (zoom.getValue()); };

    viewport.setViewedComponent (&roll, false);
    viewport.setScrollBarsShown (false, true);

    processor.addChangeListener (this);
    setResizable (true, true);
    setResizeLimits (720, 420, 2400, 1400);
    setSize (900, 560);
    changeListenerCallback (nullptr);
}

Editor::~Editor() { processor.removeChangeListener (this); }

void Editor::setupSlider (juce::Slider& s, juce::Label& label, const juce::String& text,
                          double lo, double hi, double step, double value)
{
    s.setRange (lo, hi, step);
    s.setValue (value, juce::dontSendNotification);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
    label.setText (text, juce::dontSendNotification);
    addAndMakeVisible (s);
    addAndMakeVisible (label);
}

void Editor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff22252b)); }

void Editor::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (30);
    for (juce::TextButton* b : { &load, &record, static_cast<juce::TextButton*> (&drag), &save })
    {
        b->setBounds (top.removeFromLeft (130));
        top.removeFromLeft (8);
    }
    ghosts.setBounds (top);

    area.removeFromTop (8);
    auto row = [&area] (juce::Label& label, juce::Slider& slider)
    {
        auto line = area.removeFromTop (24);
        label.setBounds (line.removeFromLeft (200));
        slider.setBounds (line);
    };
    row (onsetLabel, onset);
    row (frameLabel, frame);
    row (lengthLabel, length);
    row (tempoLabel, tempo);
    row (zoomLabel, zoom);

    status.setBounds (area.removeFromBottom (24));
    viewport.setBounds (area.reduced (0, 6));
    roll.refresh();
}

void Editor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    status.setText (processor.getStatus(), juce::dontSendNotification);
    record.setButtonText (processor.isRecording() ? "Detener" : "Grabar");
    if (! tempo.isMouseButtonDown())
        tempo.setValue (processor.bpm.load(), juce::dontSendNotification);
    roll.refresh();
}

void Editor::filesDropped (const juce::StringArray& files, int, int)
{
    if (! files.isEmpty())
        processor.loadFile (juce::File (files[0]));
}

void Editor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Elegir audio", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c)
                          {
                              if (c.getResult().existsAsFile())
                                  processor.loadFile (c.getResult());
                          });
}

void Editor::saveMidi()
{
    chooser = std::make_unique<juce::FileChooser> ("Guardar MIDI", juce::File(), "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& c)
                          {
                              if (c.getResult() != juce::File())
                                  processor.writeMidi (c.getResult().withFileExtension ("mid"), tempo.getValue());
                          });
}
