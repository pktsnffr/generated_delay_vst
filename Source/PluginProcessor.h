#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "TunedDelayDSP.h"

// The processor owns host-visible parameters and the allocation-free delay engine.
class TunedDelayAudioProcessor final : public juce::AudioProcessor
{
public:
    TunedDelayAudioProcessor();
    ~TunedDelayAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 40.0; }

    // Programs are stored through Ableton's normal parameter/state mechanism.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    tuned_delay::Parameters readParameters() const noexcept;
    tuned_delay::Engine engine;

    // Cache atomic parameter pointers once; the audio callback never searches a tree.
    struct VoicePointers
    {
        std::atomic<float>* pitch = nullptr;
        std::atomic<float>* scale = nullptr;
        std::atomic<float>* feedback = nullptr;
        std::atomic<float>* level = nullptr;
    };
    std::array<VoicePointers, 3> voicePointers;
    std::atomic<float>* root = nullptr;
    std::atomic<float>* octaveDown = nullptr;
    std::atomic<float>* detune = nullptr;
    std::atomic<float>* mix = nullptr;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TunedDelayAudioProcessor)
};
