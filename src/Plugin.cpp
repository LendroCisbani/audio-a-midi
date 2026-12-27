#include "Plugin.h"
#include "Editor.h"
#include "Synth.h"
#include "BinaryData.h"

namespace
{
constexpr double maxSeconds = 600.0;

juce::File runtimeLibrary()
{
    // The installer puts the runtime next to this binary.
    const auto here = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
   #if JUCE_WINDOWS
    return here.getChildFile ("onnxruntime.dll");
   #else
    return here.getChildFile ("libonnxruntime.so");
   #endif
}
}

Processor::Processor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("transcription")
{
}

Processor::~Processor() { stopThread (-1); }

void Processor::prepareToPlay (double rate, int)
{
    const juce::SpinLock::ScopedLockType lock (recordLock);
    if (rate != sampleRate)
    {
        recording = false;
        recordPosition = 0;
    }
    sampleRate = rate;
}

bool Processor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto out = layout.getMainOutputChannelSet();
    return out == layout.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

// Plays the analysed audio and the detected notes with a simple synth. No allocation.
void Processor::renderPreview (juce::AudioBuffer<float>& buffer)
{
    buffer.clear();
    const juce::SpinLock::ScopedTryLockType lock (playLock);
    if (! lock.isLocked())
        return;

    const double start = playPosition.load(), step = 1.0 / sampleRate;
    const int count = buffer.getNumSamples();
    const double end = start + count * step;
    const float blend = mix.load();
    const float dry = std::min (1.0f, 2.0f * (1.0f - blend)), wet = std::min (1.0f, 2.0f * blend);
    const int sound = instrument.load();
    const double release = synth::releaseSeconds (sound);

    const a2m::Note* active[64];
    double frequency[64];
    int voices = 0;
    double lastEnd = 0;
    for (const auto& n : playNotes)
    {
        lastEnd = std::max (lastEnd, n.end);
        if (n.start < end && n.end + release > start && voices < 64)
        {
            active[voices] = &n;
            frequency[voices++] = 440.0 * std::pow (2.0, (n.pitch - 69) / 12.0);
        }
    }

    for (int i = 0; i < count; ++i)
    {
        const double t = start + i * step;
        float sample = 0;

        const double index = t * originalRate;
        const auto k = (size_t) index;
        if (k + 1 < original.size())
        {
            const float f = (float) (index - (double) k);
            sample = dry * (original[k] * (1.0f - f) + original[k + 1] * f);
        }

        for (int v = 0; v < voices; ++v)
        {
            const double age = t - active[v]->start, left = active[v]->end + release - t;
            if (age < 0 || left <= 0)
                continue;
            const double envelope = std::min ({ 1.0, age / 0.005, left / release });
            sample += wet * (float) (envelope * (0.3 + 0.7 * active[v]->velocity) * 0.2
                                         * synth::sample (sound, frequency[v], age, sampleRate));
        }

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            buffer.setSample (ch, i, juce::jlimit (-1.0f, 1.0f, sample));
    }

    playPosition = end;
    if (end >= std::max (lastEnd, (double) original.size() / originalRate))
    {
        previewing = false;
        playPosition = 0.0;
    }
}

void Processor::setPlaying (bool shouldPlay)
{
    if (shouldPlay && (isRecording() || getAudioLength() <= 0))
        return;
    previewing = shouldPlay;
}

// Audio passes through untouched. No allocation, files or blocking here.
void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    if (previewing.load() && ! recording.load())
    {
        renderPreview (buffer);
        return;
    }

    bool playing = true;
    if (auto* head = getPlayHead())
        if (auto position = head->getPosition())
        {
            if (auto hostBpm = position->getBpm())
                bpm = *hostBpm;
            playing = position->getIsPlaying();
        }

    // Inside a DAW, capture only while the transport runs, so bar positions match.
    if (! recording.load() || (! playing && wrapperType != wrapperType_Standalone))
        return;

    const juce::SpinLock::ScopedTryLockType lock (recordLock);
    const int channels = getTotalNumInputChannels();
    if (! lock.isLocked() || channels == 0)
        return;

    for (int i = 0; i < buffer.getNumSamples() && recordPosition < recordBuffer.size(); ++i)
    {
        float sum = 0;
        for (int c = 0; c < channels; ++c)
            sum += buffer.getSample (c, i);
        recordBuffer[recordPosition++] = sum / (float) channels;
    }
}

void Processor::startRecording()
{
    if (isThreadRunning())
        return;

    previewing = false;
    std::vector<float> fresh ((size_t) (sampleRate * maxSeconds), 0.0f);
    {
        const juce::SpinLock::ScopedLockType lock (recordLock);
        recordBuffer.swap (fresh);
        recordPosition = 0;
        recording = true;
    }
    setStatus (wrapperType == wrapperType_Standalone ? "Grabando..."
                                                     : "Esperando: dale play en tu DAW para grabar.");
}

void Processor::stopRecording()
{
    std::vector<float> taken, old;
    {
        const juce::SpinLock::ScopedLockType lock (recordLock);
        recording = false;
        old.swap (recordBuffer);
    }
    old.resize (std::min (recordPosition, old.size()));

    if (old.empty())
    {
        setStatus ("No se grabo audio.");
        return;
    }

    pendingFile = juce::File();
    pendingAudio = std::move (old);
    pendingRate = sampleRate;
    startThread();
}

void Processor::loadFile (const juce::File& file)
{
    if (isThreadRunning() || isRecording())
        return;

    previewing = false;
    pendingFile = file;
    pendingAudio.clear();
    startThread();
}

void Processor::run()
{
    try
    {
        if (pendingFile != juce::File())
        {
            setStatus ("Leyendo " + pendingFile.getFileName() + "...");
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (pendingFile));

            if (reader == nullptr)
                return setStatus ("No puedo leer ese archivo. Proba con WAV.");
            if ((double) reader->lengthInSamples > reader->sampleRate * maxSeconds)
                return setStatus ("El audio supera los 10 minutos.");

            const int length = (int) reader->lengthInSamples;
            const int channels = (int) reader->numChannels;
            juce::AudioBuffer<float> buffer (channels, length);
            reader->read (buffer.getArrayOfWritePointers(), channels, 0, length);

            std::vector<float> mono ((size_t) length, 0.0f);
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < length; ++i)
                    mono[(size_t) i] += buffer.getSample (c, i) / (float) channels;

            analyse (std::move (mono), reader->sampleRate);
        }
        else
        {
            analyse (std::move (pendingAudio), pendingRate);
        }
    }
    catch (const std::exception& e)
    {
        setStatus (juce::String ("Error: ") + e.what());
    }
}

void Processor::analyse (std::vector<float> audio, double rate)
{
    setStatus ("Preparando el audio...");

    std::vector<float> overview;
    const double perPeak = rate / peaksPerSecond;
    for (double at = 0; at < (double) audio.size(); at += perPeak)
    {
        float peak = 0;
        for (auto i = (size_t) at; i < std::min (audio.size(), (size_t) (at + perPeak)); ++i)
            peak = std::max (peak, std::abs (audio[i]));
        overview.push_back (peak);
    }

    auto resampled = a2m::resample (audio, rate, a2m::modelSampleRate);

    if (model == nullptr)
        model = std::make_unique<a2m::Model> (runtimeLibrary().getFullPathName().toStdString(),
                                              BinaryData::basic_pitch_onnx,
                                              (size_t) BinaryData::basic_pitch_onnxSize);

    int shown = -1;
    auto result = model->run (resampled, [this, &shown] (float p)
    {
        const int percent = (int) (p * 100);
        if (percent != shown)
            setStatus ("Analizando... " + juce::String (shown = percent) + "%");
        return ! threadShouldExit();
    });

    if (threadShouldExit())
        return;

    const bool detectTempo = wrapperType == wrapperType_Standalone;
    if (detectTempo)
        if (const double found = a2m::estimateTempo (result.onsets); found > 0)
            bpm = found;

    {
        const juce::SpinLock::ScopedLockType lock (playLock);
        original.swap (audio);
        originalRate = rate;
    }

    a2m::Settings s;
    bool ghosts;
    {
        const juce::ScopedLock lock (resultLock);
        activations = std::move (result);
        peaks = std::move (overview);
        audioLength = (double) original.size() / originalRate;
        history.clear();
        edited = false;
        notes.clear();
        playPosition = 0.0;
        s = settings;
        ghosts = removeGhosts;
    }
    updateNotes (s, ghosts);
}

void Processor::updateNotes (const a2m::Settings& s, bool ghosts)
{
    {
        const juce::ScopedLock lock (resultLock);
        if (edited)
            history.push_back (notes); // manual work can be recovered with Undo
        edited = false;
        notes = a2m::decodeNotes (activations, s);
        if (ghosts)
            notes = a2m::removeHarmonicGhosts (notes);
        status = juce::String ((int) notes.size()) + " notas";
    }
    publishNotes();
    sendChangeMessage();
}

void Processor::publishNotes()
{
    auto copy = getNotes();
    const juce::SpinLock::ScopedLockType lock (playLock);
    playNotes.swap (copy);
}

void Processor::beginEdit()
{
    const juce::ScopedLock lock (resultLock);
    history.push_back (notes);
    if (history.size() > 100)
        history.erase (history.begin());
    edited = true;
}

void Processor::setNotes (std::vector<a2m::Note> fresh)
{
    {
        const juce::ScopedLock lock (resultLock);
        notes = std::move (fresh);
        status = juce::String ((int) notes.size()) + " notas";
    }
    publishNotes();
    sendChangeMessage();
}

void Processor::undo()
{
    std::vector<a2m::Note> previous;
    {
        const juce::ScopedLock lock (resultLock);
        if (history.empty())
            return;
        previous = std::move (history.back());
        history.pop_back();
    }
    setNotes (std::move (previous));
}

bool Processor::canUndo() const
{
    const juce::ScopedLock lock (resultLock);
    return ! history.empty();
}

void Processor::quantiseNotes (double beats)
{
    if (getNotes().empty())
        return;
    beginEdit();
    setNotes (a2m::quantise (getNotes(), beats * 60.0 / bpm.load()));
}

double Processor::getAudioLength() const
{
    const juce::ScopedLock lock (resultLock);
    return audioLength;
}

std::vector<float> Processor::getPeaks() const
{
    const juce::ScopedLock lock (resultLock);
    return peaks;
}

// Re-reads the stored network output, so it is fast. Manual deletions are reset.
void Processor::applySettings (const a2m::Settings& s, bool ghosts)
{
    bool hasResult;
    {
        const juce::ScopedLock lock (resultLock);
        settings = s;
        removeGhosts = ghosts;
        hasResult = activations.frames.rows > 0;
    }
    if (hasResult && ! isThreadRunning())
        updateNotes (s, ghosts);
}

void Processor::setStatus (const juce::String& text)
{
    {
        const juce::ScopedLock lock (resultLock);
        status = text;
    }
    sendChangeMessage();
}

juce::String Processor::getStatus() const
{
    const juce::ScopedLock lock (resultLock);
    return status;
}

std::vector<a2m::Note> Processor::getNotes() const
{
    const juce::ScopedLock lock (resultLock);
    return notes;
}

bool Processor::writeMidi (const juce::File& file, double tempo) const
{
    constexpr int ticksPerQuarter = 960;
    const double ticksPerSecond = ticksPerQuarter * tempo / 60.0;

    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / tempo)), 0);

    for (const auto& n : getNotes())
    {
        const auto velocity = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f));
        track.addEvent (juce::MidiMessage::noteOn (1, n.pitch, velocity),
                        std::round (std::max (0.0, n.start) * ticksPerSecond));
        track.addEvent (juce::MidiMessage::noteOff (1, n.pitch),
                        std::round (std::max (0.0, n.end) * ticksPerSecond));
    }
    track.sort();
    track.updateMatchedPairs();

    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (ticksPerQuarter);
    midi.addTrack (track);

    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && midi.writeTo (out);
}

void Processor::getStateInformation (juce::MemoryBlock& data)
{
    juce::XmlElement xml ("A2M");
    xml.setAttribute ("amount", amountOfNotes);
    xml.setAttribute ("length", noteLength);
    xml.setAttribute ("mix", mix.load());
    xml.setAttribute ("instrument", instrument.load());
    xml.setAttribute ("onset", settings.onsetThreshold);
    xml.setAttribute ("frame", settings.frameThreshold);
    xml.setAttribute ("minMs", settings.minNoteMs);
    xml.setAttribute ("ghosts", removeGhosts);
    xml.setAttribute ("bpm", bpm.load());
    copyXmlToBinary (xml, data);
}

void Processor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        const juce::ScopedLock lock (resultLock);
        amountOfNotes = (float) xml->getDoubleAttribute ("amount", 50.0);
        noteLength = (float) xml->getDoubleAttribute ("length", 67.0);
        mix = (float) xml->getDoubleAttribute ("mix", 0.5);
        instrument = juce::jlimit (0, synth::count - 1, xml->getIntAttribute ("instrument", 0));
        settings.onsetThreshold = (float) xml->getDoubleAttribute ("onset", 0.5);
        settings.frameThreshold = (float) xml->getDoubleAttribute ("frame", 0.3);
        settings.minNoteMs = (float) xml->getDoubleAttribute ("minMs", 127.7);
        removeGhosts = xml->getBoolAttribute ("ghosts", true);
        bpm = xml->getDoubleAttribute ("bpm", 120.0);
    }
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
