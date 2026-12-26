#include "Plugin.h"
#include "Editor.h"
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

// Audio passes through untouched. No allocation, files or blocking here.
void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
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

    a2m::Settings s;
    bool ghosts;
    {
        const juce::ScopedLock lock (resultLock);
        activations = std::move (result);
        s = settings;
        ghosts = removeGhosts;
    }
    updateNotes (s, ghosts);
}

void Processor::updateNotes (const a2m::Settings& s, bool ghosts)
{
    {
        const juce::ScopedLock lock (resultLock);
        notes = a2m::decodeNotes (activations, s);
        if (ghosts)
            notes = a2m::removeHarmonicGhosts (notes);
        status = juce::String ((int) notes.size()) + " notas. Clic derecho sobre una nota para borrarla.";
    }
    sendChangeMessage();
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

void Processor::removeNote (int index)
{
    {
        const juce::ScopedLock lock (resultLock);
        if (index < 0 || index >= (int) notes.size())
            return;
        notes.erase (notes.begin() + index);
    }
    sendChangeMessage();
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
        settings.onsetThreshold = (float) xml->getDoubleAttribute ("onset", 0.5);
        settings.frameThreshold = (float) xml->getDoubleAttribute ("frame", 0.3);
        settings.minNoteMs = (float) xml->getDoubleAttribute ("minMs", 127.7);
        removeGhosts = xml->getBoolAttribute ("ghosts", true);
        bpm = xml->getDoubleAttribute ("bpm", 120.0);
    }
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
