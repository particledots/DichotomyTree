// The Dichotomy Tree plugin: an AU MIDI effect (type aumi) for Logic's MIDI FX slot. No audio.
// The wrapper hands the engine the notes, the transport and the control values; the engine hands notes back.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <dichotomy/Engine.h>
#include <atomic>

// What the panel shows (written by the audio thread, read by the panel).
struct DtDisplay
{
    std::atomic<bool> on[dichotomy::kNumOutputs] {};      // the output is on now
    std::atomic<int>  hits[dichotomy::kNumOutputs] {};    // counts up with every trigger (so short ones still blink)
    std::atomic<float> cv[dichotomy::kNumGates] {};       // the CV controller's value, 0..1
};

class DichotomyAudioProcessor final : public juce::AudioProcessor
{
public:
    DichotomyAudioProcessor();
    ~DichotomyAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Dichotomy Tree"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    const DtDisplay& getDisplay() const { return display; }

    // The panel's zoom (saved with the project). Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

private:
    juce::AudioProcessorValueTreeState apvts;
    dichotomy::NoteEngine engine;     // used by the audio thread only
    juce::MidiBuffer out;
    std::atomic<bool> pendingAllOff { false };
    std::atomic<int> zoom { kDefaultZoom };
    double sampleRate = 44100.0;
    DtDisplay display;

    void process (juce::MidiBuffer& midi, int numSamples, bool bypassed);
    dichotomy::Transport readTransport();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DichotomyAudioProcessor)
};
