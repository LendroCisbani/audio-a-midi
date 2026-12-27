#include "Editor.h"
#include "BinaryData.h"
#include "Synth.h"

namespace
{
const juce::Colour electric { 0xff0a3cff }, deep { 0xff031270 }, ink { 0xff050a2e },
                   yellow { 0xffffe11a }, cyan { 0xff5fe3ff };

juce::String utf8 (const char* text) { return juce::String::fromUTF8 (text); }
}

//==============================================================================
AtmLookAndFeel::AtmLookAndFeel()
{
    setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    setColour (juce::TextButton::textColourOnId, ink);
    setColour (juce::Label::textColourId, juce::Colours::white);
    setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, ink.withAlpha (0.8f));
    setColour (juce::ComboBox::outlineColourId, juce::Colours::white.withAlpha (0.35f));
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::arrowColourId, yellow);
    setColour (juce::PopupMenu::backgroundColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, electric);
    setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    setColour (juce::ToggleButton::tickColourId, yellow);
    setColour (juce::ScrollBar::thumbColourId, yellow.withAlpha (0.8f));
}

void AtmLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float position,
                                       float startAngle, float endAngle, juce::Slider&)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
    const float radius = std::min (area.getWidth(), area.getHeight()) * 0.5f;
    const auto centre = area.getCentre();
    const float angle = startAngle + position * (endAngle - startAngle);

    auto arc = [&] (float to, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, to, true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (endAngle, ink.withAlpha (0.8f));
    arc (angle, yellow);

    const float body = radius - 8.0f;
    g.setGradientFill ({ juce::Colour (0xff3a4578), centre.x, centre.y - body,
                         juce::Colour (0xff070b24), centre.x, centre.y + body, false });
    g.fillEllipse (centre.x - body, centre.y - body, body * 2, body * 2);
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawEllipse (centre.x - body, centre.y - body, body * 2, body * 2, 1.0f);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.75f, -body + 3.0f, 3.5f, body * 0.5f, 1.5f);
    g.setColour (juce::Colours::white);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}

// Slanted corners, following the angles of the logo.
void AtmLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const float cut = 9.0f;
    juce::Path p;
    p.startNewSubPath (r.getX() + cut, r.getY());
    p.lineTo (r.getRight(), r.getY());
    p.lineTo (r.getRight(), r.getBottom() - cut);
    p.lineTo (r.getRight() - cut, r.getBottom());
    p.lineTo (r.getX(), r.getBottom());
    p.lineTo (r.getX(), r.getY() + cut);
    p.closeSubPath();

    const bool accent = b.getToggleState();
    g.setColour (accent ? yellow : ink.withAlpha (down ? 1.0f : (over ? 0.95f : 0.75f)));
    g.fillPath (p);
    g.setColour (over ? yellow : juce::Colours::white.withAlpha (0.35f));
    g.strokePath (p, juce::PathStrokeType (1.2f));
}

//==============================================================================
void PianoRoll::refresh()
{
    notes = processor.getNotes();
    peaks = processor.getPeaks();
    if (selected >= (int) notes.size())
        selected = -1;

    double length = processor.getAudioLength();
    if (dragging < 0) // keep the rows still while the mouse is moving a note
    {
        lowest = 127;
        highest = 0;
        for (const auto& n : notes)
        {
            lowest = std::min (lowest, n.pitch - 3);
            highest = std::max (highest, n.pitch + 3);
        }
        if (notes.empty())
        {
            lowest = 48;
            highest = 72;
        }
        lowest = std::max (0, lowest);
        highest = std::min (127, highest);
    }
    for (const auto& n : notes)
        length = std::max (length, n.end);

    const int width = (int) (length * zoom) + 80;
    if (auto* parent = findParentComponentOfClass<juce::Viewport>())
        setSize (std::max (width, parent->getWidth()), parent->getMaximumVisibleHeight());
    repaint();
}

juce::Rectangle<float> PianoRoll::boundsOf (const a2m::Note& n) const
{
    const float row = rowHeight();
    return { (float) (n.start * zoom), waveHeight + (float) (highest - n.pitch) * row,
             std::max (4.0f, (float) ((n.end - n.start) * zoom)), std::max (2.0f, row - 1.0f) };
}

int PianoRoll::noteAt (juce::Point<float> p) const
{
    for (int i = (int) notes.size(); --i >= 0;)
        if (boundsOf (notes[(size_t) i]).expanded (1.0f).contains (p))
            return i;
    return -1;
}

int PianoRoll::pitchAt (float y) const
{
    return juce::jlimit (0, 127, highest - (int) std::floor ((y - waveHeight) / rowHeight()));
}

void PianoRoll::paint (juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    g.fillAll (ink.withAlpha (0.92f));
    const float row = rowHeight();

    for (int p = lowest; p <= highest; ++p)
    {
        const float y = waveHeight + (float) (highest - p) * row;
        if (juce::MidiMessage::isMidiNoteBlack (p))
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRect ((float) clip.getX(), y, (float) clip.getWidth(), row);
        }
        g.setColour (electric.withAlpha (p % 12 == 0 ? 0.7f : 0.18f));
        g.fillRect ((float) clip.getX(), y + row - 1.0f, (float) clip.getWidth(), 1.0f);
    }

    // beat grid from the tempo, stronger every bar (4/4)
    const double beat = 60.0 / processor.bpm.load();
    for (int b = (int) (clip.getX() / zoom / beat); b * beat * zoom <= clip.getRight(); ++b)
    {
        g.setColour (juce::Colours::white.withAlpha (b % 4 == 0 ? 0.28f : 0.09f));
        g.fillRect ((float) (b * beat * zoom), 0.0f, 1.0f, (float) getHeight());
        if (b % 4 == 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.setFont (11.0f);
            g.drawText (juce::String (b / 4 + 1), (int) (b * beat * zoom) + 3, 1, 30, 12, juce::Justification::left);
        }
    }

    g.setColour (cyan.withAlpha (0.75f));
    const float middle = waveHeight * 0.55f;
    for (int x = clip.getX(); x < clip.getRight(); ++x)
    {
        const auto from = (size_t) (x / zoom * Processor::peaksPerSecond);
        const auto to = std::max (from + 1, (size_t) ((x + 1) / zoom * Processor::peaksPerSecond));
        float peak = 0;
        for (auto i = from; i < std::min (to, peaks.size()); ++i)
            peak = std::max (peak, peaks[i]);
        if (peak > 0)
            g.fillRect ((float) x, middle - peak * 22.0f, 1.0f, std::max (1.0f, peak * 44.0f));
    }
    g.setColour (electric);
    g.fillRect (clip.getX(), waveHeight - 1, clip.getWidth(), 1);

    for (int i = 0; i < (int) notes.size(); ++i)
    {
        const auto& n = notes[(size_t) i];
        const auto r = boundsOf (n);
        g.setColour (yellow.withAlpha (0.45f + 0.55f * juce::jlimit (0.0f, 1.0f, n.velocity)));
        g.fillRoundedRectangle (r, 2.0f);
        if (i == selected)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r, 2.0f, 2.0f);
        }
    }

    // keyboard names stay at the left edge while scrolling
    const float left = (float) -getX();
    g.setFont (juce::Font (juce::FontOptions (std::min (12.0f, row + 1.0f))));
    for (int p = lowest; p <= highest; ++p)
        if (p % 12 == 0 || row >= 13.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (p % 12 == 0 ? 0.9f : 0.35f));
            g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3),
                        juce::Rectangle<float> (left + 3.0f, waveHeight + (float) (highest - p) * row, 34.0f, row),
                        juce::Justification::centredLeft, false);
        }

    g.setColour (juce::Colours::white);
    g.fillRect ((float) (processor.getPlayPosition() * zoom), 0.0f, 1.5f, (float) getHeight());
}

void PianoRoll::remove (int index)
{
    if (index < 0 || index >= (int) notes.size())
        return;
    processor.beginEdit();
    auto copy = notes;
    copy.erase (copy.begin() + index);
    selected = -1;
    processor.setNotes (std::move (copy));
    refresh();
}

void PianoRoll::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    dragging = -1;
    if (e.y < waveHeight)
    {
        processor.setPlayPosition (e.x / zoom);
        repaint();
        return;
    }

    const int hit = noteAt (e.position);
    if (e.mods.isPopupMenu())
        return remove (hit);

    selected = hit;
    if (hit >= 0)
    {
        dragging = hit;
        dragOrigin = notes[(size_t) hit];
        const auto r = boundsOf (dragOrigin);
        resizing = e.position.x > r.getRight() - std::min (8.0f, r.getWidth() * 0.4f);
        changed = false;
    }
    repaint();
}

void PianoRoll::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0 || dragging >= (int) notes.size() || e.getDistanceFromDragStart() < 3)
        return;
    if (! changed)
    {
        processor.beginEdit();
        changed = true;
    }

    auto copy = notes;
    auto& n = copy[(size_t) dragging];
    const double moved = e.getDistanceFromDragStartX() / zoom;
    if (resizing)
    {
        n.end = std::max (dragOrigin.start + 0.03, dragOrigin.end + moved);
    }
    else
    {
        n.start = std::max (0.0, dragOrigin.start + moved);
        n.end = n.start + (dragOrigin.end - dragOrigin.start);
        n.pitch = juce::jlimit (0, 127, dragOrigin.pitch
                                            - (int) std::lround (e.getDistanceFromDragStartY() / rowHeight()));
    }
    processor.setNotes (std::move (copy));
    refresh();
}

void PianoRoll::mouseUp (const juce::MouseEvent&)
{
    dragging = -1;
    refresh();
}

void PianoRoll::mouseMove (const juce::MouseEvent& e)
{
    const int hit = e.y < waveHeight ? -1 : noteAt (e.position);
    if (hit < 0)
        return setMouseCursor (juce::MouseCursor::NormalCursor);
    const auto r = boundsOf (notes[(size_t) hit]);
    setMouseCursor (e.position.x > r.getRight() - std::min (8.0f, r.getWidth() * 0.4f)
                        ? juce::MouseCursor::LeftRightResizeCursor
                        : juce::MouseCursor::DraggingHandCursor);
}

// Double click on empty space adds an eighth note.
void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < waveHeight || noteAt (e.position) >= 0)
        return;
    processor.beginEdit();
    auto copy = notes;
    const double start = std::max (0.0, e.x / zoom);
    copy.push_back ({ start, start + 30.0 / processor.bpm.load(), pitchAt ((float) e.y), 0.75f });
    selected = (int) copy.size() - 1;
    processor.setNotes (std::move (copy));
    refresh();
}

bool PianoRoll::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        remove (selected);
        return true;
    }
    return false;
}

void Editor::showSource()
{
    const double v = mix.slider.getValue();
    hearOriginal.setToggleState (v <= 0.0, juce::dontSendNotification);
    hearMidi.setToggleState (v >= 100.0, juce::dontSendNotification);
    hearBoth.setToggleState (v == 50.0, juce::dontSendNotification);
}

//==============================================================================
Editor::Editor (Processor& p) : AudioProcessorEditor (p), processor (p), roll (p)
{
    setLookAndFeel (&look);
    logo = juce::ImageCache::getFromMemory (BinaryData::logo_leandro_png, BinaryData::logo_leandro_pngSize);
    eris = juce::ImageCache::getFromMemory (BinaryData::logo_eris_png, BinaryData::logo_eris_pngSize);

    for (juce::Component* c : std::initializer_list<juce::Component*> { &load, &record, &play, &undo, &grid, &quantise,
                                                                        &drag, &save, &ghosts, &status, &viewport })
        addAndMakeVisible (c);

    drag.setButtonText ("Arrastrar MIDI");
    drag.setToggleState (true, juce::dontSendNotification);
    load.onClick = [this] { chooseFile(); };
    save.onClick = [this] { saveMidi(); };
    record.onClick = [this]
    {
        if (processor.isRecording())
            processor.stopRecording();
        else
            processor.startRecording();
    };
    play.onClick = [this] { processor.setPlaying (! processor.isPlaying()); };
    undo.onClick = [this] { processor.undo(); };

    const double beats[] = { 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 };
    grid.addItemList ({ "1/8", "1/16", "1/32", "1/8 tresillo", "1/4" }, 1);
    grid.setSelectedId (2, juce::dontSendNotification);
    quantise.onClick = [this, beats] { processor.quantiseNotes (beats[grid.getSelectedId() - 1]); };

    drag.onStartDrag = [this]
    {
        if (processor.getNotes().empty())
            return;
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("ATM")
                              .getChildFile ("ATM-" + juce::String (juce::Time::currentTimeMillis()) + ".mid");
        file.getParentDirectory().createDirectory();
        if (processor.writeMidi (file, tempo.slider.getValue()))
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    };

    setupKnob (amount, "Cantidad de notas", 0, 100, 1, processor.amountOfNotes);
    setupKnob (length, "Largo de nota", 0, 100, 1, processor.noteLength);
    setupKnob (minimum, "Nota m\xc3\xadnima (ms)", 20, 500, 1, processor.settings.minNoteMs);
    setupKnob (mix, "Original / MIDI", 0, 100, 1, processor.mix.load() * 100.0f);
    setupKnob (tempo, "BPM", 20, 300, 0.01, processor.bpm.load());
    setupKnob (zoom, "Zoom", 20, 600, 1, 110);
    tempo.slider.setNumDecimalPlacesToDisplay (1);

    ghosts.setButtonText (utf8 ("Quitar arm\xc3\xb3nicos falsos"));
    ghosts.setToggleState (processor.removeGhosts, juce::dontSendNotification);

    auto apply = [this] { processor.applySettings (settingsFromKnobs(), ghosts.getToggleState()); };
    amount.slider.onValueChange = length.slider.onValueChange = minimum.slider.onValueChange = apply;
    ghosts.onClick = apply;
    tempo.slider.onValueChange = [this]
    {
        processor.bpm = tempo.slider.getValue();
        roll.repaint();
    };
    zoom.slider.onValueChange = [this] { roll.setZoom (zoom.slider.getValue()); };

    // one click to compare: original only, MIDI only, or both
    const std::pair<juce::TextButton*, double> sources[] = { { &hearOriginal, 0.0 }, { &hearMidi, 100.0 }, { &hearBoth, 50.0 } };
    for (const auto& [button, value] : sources)
    {
        addAndMakeVisible (button);
        button->onClick = [this, v = value]
        {
            mix.slider.setValue (v, juce::sendNotificationSync);
            showSource();
        };
    }
    mix.slider.onValueChange = [this]
    {
        processor.mix = (float) mix.slider.getValue() / 100.0f;
        showSource();
    };
    for (int i = 0; i < synth::count; ++i)
        instrument.addItem (synth::names[i], i + 1);
    instrument.setSelectedId (processor.instrument.load() + 1, juce::dontSendNotification);
    instrument.onChange = [this] { processor.instrument = instrument.getSelectedId() - 1; };
    hearLabel.setText (utf8 ("Escuchar:"), juce::dontSendNotification);
    soundLabel.setText ("Instrumento MIDI:", juce::dontSendNotification);
    hearLabel.setJustificationType (juce::Justification::centredRight);
    soundLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (hearLabel);
    addAndMakeVisible (soundLabel);
    addAndMakeVisible (instrument);
    showSource();

    status.setJustificationType (juce::Justification::centred);
    viewport.setViewedComponent (&roll, false);
    viewport.setScrollBarsShown (false, true);
    viewport.setScrollBarThickness (10);

    processor.addChangeListener (this);
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (900, 560, 2400, 1500);
    setSize (1040, 660);
    changeListenerCallback (nullptr);
    startTimerHz (30);
}

Editor::~Editor()
{
    processor.removeChangeListener (this);
    processor.setPlaying (false);
    setLookAndFeel (nullptr);
}

// Knobs read "more = more"; the engine's thresholds work the other way round.
a2m::Settings Editor::settingsFromKnobs()
{
    processor.amountOfNotes = (float) amount.slider.getValue();
    processor.noteLength = (float) length.slider.getValue();
    return { 0.9f - 0.008f * processor.amountOfNotes,
             0.8f - 0.0075f * processor.noteLength,
             (float) minimum.slider.getValue() };
}

void Editor::setupKnob (Knob& k, const char* text, double lo, double hi, double step, double value)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 16);
    k.slider.setRange (lo, hi, step);
    k.slider.setValue (value, juce::dontSendNotification);
    k.label.setText (utf8 (text), juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    addAndMakeVisible (k.slider);
    addAndMakeVisible (k.label);
}

// Electric blue with diagonal stripes (same slant as the logo) and film grain.
juce::Image Editor::makeBackground (int w, int h) const
{
    juce::Image image (juce::Image::ARGB, std::max (1, w), std::max (1, h), true);
    juce::Graphics g (image);
    g.setGradientFill ({ electric, 0.0f, 0.0f, deep, (float) w, (float) h, false });
    g.fillAll();

    g.setColour (juce::Colours::white.withAlpha (0.045f));
    for (int x = -h; x < w; x += 14)
        g.drawLine ((float) x, (float) h, (float) (x + h), 0.0f, 2.0f);

    juce::Path shard;
    shard.addTriangle ((float) w * 0.55f, 0.0f, (float) w * 0.82f, 0.0f, (float) w * 0.38f, (float) h);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.fillPath (shard);

    juce::Random random (7);
    for (int i = w * h / 12; --i >= 0;)
    {
        g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.10f));
        g.fillRect (random.nextInt (w), random.nextInt (h), 1, 1);
    }
    return image;
}

void Editor::paint (juce::Graphics& g) { g.drawImageAt (background, 0, 0); }

void Editor::paintOverChildren (juce::Graphics& g)
{
    auto footer = getLocalBounds().reduced (16, 8).removeFromBottom (46);

    g.setColour (yellow);
    g.setFont (juce::Font (juce::FontOptions (34.0f, juce::Font::bold | juce::Font::italic)));
    g.drawText ("ATM", footer.removeFromLeft (82), juce::Justification::centredLeft);
    g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    g.drawText (juce::String ("v") + ATM_VERSION, footer.removeFromLeft (70), juce::Justification::centredLeft);

    // logos, bottom right: name first, Sala Eris smaller
    auto drawLogo = [&g] (const juce::Image& image, juce::Rectangle<int>& space, int height, juce::Colour colour)
    {
        const int width = image.getWidth() * height / std::max (1, image.getHeight());
        const auto r = space.removeFromRight (width).withSizeKeepingCentre (width, height);
        g.setColour (colour);
        g.drawImage (image, r.toFloat(), juce::RectanglePlacement::stretchToFit, true);
    };
    drawLogo (eris, footer, 26, yellow.withAlpha (0.85f));
    footer.removeFromRight (18);
    drawLogo (logo, footer, 44, yellow);
}

void Editor::resized()
{
    background = makeBackground (getWidth(), getHeight());
    auto area = getLocalBounds().reduced (16, 8);

    auto top = area.removeFromTop (32);
    auto place = [&top] (juce::Component& c, int width, int gap = 6)
    {
        c.setBounds (top.removeFromLeft (width));
        top.removeFromLeft (gap);
    };
    place (load, 112);
    place (record, 80);
    place (play, 90);
    place (undo, 88, 18);
    place (grid, 108);
    place (quantise, 92, 18);
    save.setBounds (top.removeFromRight (112));
    top.removeFromRight (6);
    drag.setBounds (top.removeFromRight (std::min (130, top.getWidth())));

    area.removeFromTop (8);
    auto knobs = area.removeFromTop (104);
    const int cell = std::min (150, knobs.getWidth() / 6);
    auto row = knobs.withSizeKeepingCentre (cell * 6, knobs.getHeight());
    for (Knob* k : { &amount, &length, &minimum, &mix, &tempo, &zoom })
    {
        auto column = row.removeFromLeft (cell);
        k->label.setBounds (column.removeFromTop (18));
        k->slider.setBounds (column);
    }

    auto listen = area.removeFromTop (34).withSizeKeepingCentre (650, 28);
    hearLabel.setBounds (listen.removeFromLeft (90));
    for (juce::TextButton* b : { &hearOriginal, &hearMidi, &hearBoth })
    {
        b->setBounds (listen.removeFromLeft (92));
        listen.removeFromLeft (4);
    }
    soundLabel.setBounds (listen.removeFromLeft (150));
    instrument.setBounds (listen.removeFromLeft (120));

    area.removeFromBottom (46); // footer, drawn in paintOverChildren
    auto info = area.removeFromBottom (24);
    ghosts.setBounds (info.removeFromLeft (210));
    info.removeFromRight (210);
    status.setBounds (info);
    viewport.setBounds (area.reduced (0, 4));
    roll.refresh();
}

void Editor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    status.setText (processor.getStatus(), juce::dontSendNotification);
    record.setButtonText (processor.isRecording() ? "Detener" : "Grabar");
    record.setToggleState (processor.isRecording(), juce::dontSendNotification);
    undo.setEnabled (processor.canUndo());
    if (! tempo.slider.isMouseButtonDown())
        tempo.slider.setValue (processor.bpm.load(), juce::dontSendNotification);
    roll.refresh();
}

void Editor::timerCallback()
{
    const bool playing = processor.isPlaying();
    play.setButtonText (playing ? "Parar" : "Escuchar");
    play.setToggleState (playing, juce::dontSendNotification);
    undo.setEnabled (processor.canUndo());

    if (playing)
    {
        const int x = (int) (processor.getPlayPosition() * roll.getZoom());
        if (x < viewport.getViewPositionX() || x > viewport.getViewPositionX() + viewport.getViewWidth() - 20)
            viewport.setViewPosition (std::max (0, x - 40), 0);
    }
    roll.repaint();
}

bool Editor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
    {
        processor.undo();
        return true;
    }
    if (key == juce::KeyPress::spaceKey && processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        processor.setPlaying (! processor.isPlaying());
        return true;
    }
    return false; // in a DAW the space bar stays with the DAW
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
                                  processor.writeMidi (c.getResult().withFileExtension ("mid"), tempo.slider.getValue());
                          });
}
