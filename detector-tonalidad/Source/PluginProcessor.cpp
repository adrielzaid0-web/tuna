#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double maxFileSeconds = 300.0;
constexpr double maxCaptureSeconds = 30.0;
}

DetectorProcessor::DetectorProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();
    snapshot.message = utf8 ("Arrastra un sample aquí");
    startTimerHz (20);
}

DetectorProcessor::~DetectorProcessor()
{
    stopTimer();
    ++latestJob;                      // los trabajos pendientes se descartan
    pool.removeAllJobs (true, -1);    // espera a que terminen antes de destruir
}

bool DetectorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == layouts.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

// El audio pasa sin cambios; solo se copia (en mono) cuando se está escuchando.
void DetectorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const int channels = getTotalNumInputChannels();
    const int n = buffer.getNumSamples();

    for (int c = channels; c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);

    if (! listening.load() || channels == 0 || n == 0 || buffer.getMagnitude (0, n) < 1.0e-4f)
        return;

    const auto scope = fifo.write (juce::jmin (n, fifo.getFreeSpace()));
    int src = 0;
    scope.forEach ([&] (int dest)
    {
        float sum = 0.0f;
        for (int c = 0; c < channels; ++c)
            sum += buffer.getSample (c, src);
        fifoData[(size_t) dest] = sum / (float) channels;
        ++src;
    });
}

void DetectorProcessor::timerCallback()
{
    {
        const auto scope = fifo.read (fifo.getNumReady());
        if (! listening.load())
            return;                   // se descarta lo que quedara en la cola

        scope.forEach ([this] (int i) { capture.push_back (fifoData[(size_t) i]); });
    }

    const double rate = currentRate.load();
    if (! juce::exactlyEqual (rate, captureRate))
    {
        capture.clear();
        captureRate = rate;
    }

    const auto maxSamples = (size_t) (rate * maxCaptureSeconds);
    if (capture.size() > maxSamples)
        capture.erase (capture.begin(), capture.end() - (std::ptrdiff_t) maxSamples);

    if (++ticks >= 20 && pool.getNumJobs() == 0)   // aprox. una vez por segundo
    {
        ticks = 0;
        const auto seconds = (int) ((double) capture.size() / rate);
        if (seconds >= 1)
            launchAnalysis (capture, rate,
                            utf8 ("Escuchando… (") + juce::String (seconds) + " s de audio)");
    }
}

void DetectorProcessor::setListening (bool shouldListen)
{
    if (shouldListen == listening.load())
        return;

    ++latestJob;

    if (shouldListen)
    {
        fifo.read (fifo.getNumReady());
        capture.clear();
        captureRate = currentRate.load();
        ticks = 0;
        const std::lock_guard<std::mutex> g (lock);
        snapshot = { {}, utf8 ("Escuchando… dale play en FL Studio") };
        lastFile.clear();
        listening.store (true);
    }
    else
    {
        listening.store (false);
        if ((double) capture.size() >= captureRate)
        {
            launchAnalysis (capture, captureRate, utf8 ("Resultado de lo escuchado"));
        }
        else
        {
            const std::lock_guard<std::mutex> g (lock);
            snapshot.message = utf8 ("No llegó suficiente audio");
        }
    }
}

void DetectorProcessor::clear()
{
    listening.store (false);
    ++latestJob;
    capture.clear();
    const std::lock_guard<std::mutex> g (lock);
    snapshot = { {}, utf8 ("Arrastra un sample aquí") };
    lastFile.clear();
}

void DetectorProcessor::analyseFile (const juce::File& file)
{
    listening.store (false);
    const int job = ++latestJob;
    {
        const std::lock_guard<std::mutex> g (lock);
        snapshot = { {}, utf8 ("Analizando ") + file.getFileName() + utf8 ("…") };
        lastFile = file.getFullPathName();
    }

    pool.addJob ([this, file, job]
    {
        if (job != latestJob.load())
            return;

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0 || reader->numChannels == 0
            || reader->lengthInSamples <= 0)
        {
            publish (job, {}, utf8 ("No pude leer ") + file.getFileName());
            return;
        }

        const auto length = (int) juce::jmin (reader->lengthInSamples,
                                              (juce::int64) (reader->sampleRate * maxFileSeconds));
        const int channels = (int) juce::jmin (2u, reader->numChannels);
        juce::AudioBuffer<float> audio (channels, length);

        if (! reader->read (&audio, 0, length, 0, true, true))
        {
            publish (job, {}, utf8 ("No pude leer ") + file.getFileName());
            return;
        }

        std::vector<float> mono ((size_t) length, 0.0f);
        for (int c = 0; c < channels; ++c)
            juce::FloatVectorOperations::addWithMultiply (mono.data(), audio.getReadPointer (c),
                                                          1.0f / (float) channels, length);

        publish (job, keydet::analyse (mono.data(), mono.size(), reader->sampleRate), file.getFileName());
    });
}

void DetectorProcessor::launchAnalysis (std::vector<float> audio, double rate, juce::String message)
{
    const int job = latestJob.load();
    pool.addJob ([this, job, rate, message, data = std::move (audio)]
    {
        if (job == latestJob.load())
            publish (job, keydet::analyse (data.data(), data.size(), rate), message);
    });
}

void DetectorProcessor::publish (int job, const keydet::Result& result, const juce::String& message)
{
    const std::lock_guard<std::mutex> g (lock);
    if (job == latestJob.load())
        snapshot = { result, message };
}

DetectorProcessor::Snapshot DetectorProcessor::getSnapshot() const
{
    const std::lock_guard<std::mutex> g (lock);
    return snapshot;
}

// El proyecto de FL guarda la ruta del último sample y lo vuelve a analizar al abrir.
void DetectorProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    const std::lock_guard<std::mutex> g (lock);
    juce::MemoryOutputStream (dest, false).writeString (lastFile);
}

void DetectorProcessor::setStateInformation (const void* data, int size)
{
    juce::MemoryInputStream in (data, (size_t) juce::jmax (0, size), false);
    const auto path = in.readString();

    if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile())
        analyseFile (juce::File (path));
}

juce::AudioProcessorEditor* DetectorProcessor::createEditor() { return new DetectorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DetectorProcessor(); }
