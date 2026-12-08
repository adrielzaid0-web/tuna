#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "KeyDetector.h"
#include <atomic>
#include <mutex>

// Convierte literales con acentos (UTF-8) a juce::String.
inline juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

class DetectorProcessor : public juce::AudioProcessor,
                          private juce::Timer
{
public:
    struct Snapshot
    {
        keydet::Result result;
        juce::String message;   // estado o nombre del archivo
    };

    DetectorProcessor();
    ~DetectorProcessor() override;

    // Se llaman desde la interfaz (hilo de mensajes).
    void analyseFile (const juce::File&);
    void setListening (bool);
    bool isListening() const { return listening.load(); }
    void clear();
    Snapshot getSnapshot() const;
    juce::String getFileWildcard() const { return formats.getWildcardForAllFormats(); }

    void prepareToPlay (double sampleRate, int) override { currentRate.store (sampleRate); }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    void timerCallback() override;
    void launchAnalysis (std::vector<float> audio, double rate, juce::String message);
    void publish (int job, const keydet::Result&, const juce::String&);

    juce::AudioFormatManager formats;
    juce::ThreadPool pool { 1 };

    mutable std::mutex lock;        // protege snapshot y lastFile
    Snapshot snapshot;
    juce::String lastFile;
    std::atomic<int> latestJob { 0 };

    // Captura en vivo: el hilo de audio escribe en la cola, el temporizador la vacía.
    static constexpr int fifoSize = 1 << 18;
    juce::AbstractFifo fifo { fifoSize };
    std::vector<float> fifoData = std::vector<float> (fifoSize, 0.0f);
    std::vector<float> capture;
    std::atomic<bool> listening { false };
    std::atomic<double> currentRate { 44100.0 };
    double captureRate = 44100.0;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DetectorProcessor)
};
