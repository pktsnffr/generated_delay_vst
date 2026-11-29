#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "TunedDelayDSP.h"

// The audio effect owns its real-time engine, MIDI note priority, and host-visible controls.
class TunedDelayAudioProcessor final : public juce::AudioProcessor,
    private juce::AudioProcessorValueTreeState::Listener,
    private juce::AudioProcessorParameter::Listener, private juce::Timer
{
public:
    TunedDelayAudioProcessor();
    ~TunedDelayAudioProcessor() override;
    void prepareToPlay(double, int) override;
    void releaseResources() override;
    void reset() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;
    tuned_delay::Parameters getDisplayParameters() const noexcept;
    double getDisplaySampleRate() const noexcept { return displaySampleRate.load(); }
    juce::AudioProcessorValueTreeState parameters;
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    tuned_delay::Parameters readParameters() const noexcept;
    void parameterChanged(const juce::String&, float) override;
    void parameterValueChanged(int parameterIndex, float normalized) override;
    void parameterGestureChanged(int, bool) override {}
    void updateLinkedValue(bool feedback, size_t voice, float value) noexcept;
    void synchronizeParameterValues(bool feedback) noexcept;
    void timerCallback() override;
    void clearMidi() noexcept;
    void handleMidi(const juce::uint8*, int) noexcept;
    void refreshMidiPriority() noexcept;
    void renderRange(juce::AudioBuffer<float>&, int, int, tuned_delay::Parameters&) noexcept;
    static void setStateValue(juce::ValueTree&, const juce::String&, float);
    static float stateValue(const juce::ValueTree&, const juce::String&, float);
    void resetLinkValues() noexcept;

    // Parameter pointers are cached once; the callback never searches a value tree.
    struct VoicePointers { std::atomic<float> *pitch, *feedback, *level, *pan; };
    struct CommonPointers
    {
        std::atomic<float> *root, *scale, *chord, *octaveDown, *octaveMode, *detune, *mix, *noise;
        std::atomic<float> *scaleLock, *sync, *stereo, *panDetune, *dryEnabled, *linkFeedback, *linkLevel, *midiMode;
        std::atomic<float> *saturationEnabled, *saturationDrive, *saturationCeiling, *saturationKnee, *saturationCurve;
        std::atomic<float>* saturationClip;
    } common {};
    std::array<VoicePointers, 3> voicePointers {};
    std::array<juce::RangedAudioParameter*, 3> feedbackParameters {}, levelParameters {};
    tuned_delay::Engine engine;
    std::array<std::atomic<float>, 3> effectiveFeedback {}, effectiveLevel {};
    std::atomic<bool> feedbackDirty { false }, levelDirty { false };
    std::atomic<double> displaySampleRate { 44100.0 };

    // Per-channel held/sustained notes provide last-note priority without heap allocations.
    struct HeldNote { unsigned int presses = 0; bool sustained = false; std::uint64_t order = 0; };
    std::array<std::array<HeldNote, 128>, 16> heldNotes {};
    std::array<bool, 16> sustain {};
    std::uint64_t noteOrder = 0;
    int activeMidiNote = -1;
    std::atomic<int> displayMidiNote { -1 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TunedDelayAudioProcessor)
};
