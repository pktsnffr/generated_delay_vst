#pragma once

#include "PluginProcessor.h"
#include <array>
#include <memory>

// The editor owns every attachment, so automation and saved state stay in sync with controls.
class TunedDelayAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit TunedDelayAudioProcessorEditor (TunedDelayAudioProcessor&);
    ~TunedDelayAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // A local look and feel keeps the interface self-contained and independent of assets.
    class DialLookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        DialLookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                               float position, float startAngle, float endAngle,
                               juce::Slider&) override;
    } lookAndFeel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    // All three strips expose the same independent voice parameters.
    struct VoiceControls
    {
        juce::Label title, pitchLabel, noteLabel, scaleLabel, feedbackLabel, levelLabel;
        juce::Slider pitch, feedback, level;
        juce::ComboBox scale;
        std::unique_ptr<SliderAttachment> pitchAttachment, feedbackAttachment, levelAttachment;
        std::unique_ptr<ComboAttachment> scaleAttachment;
    };

    void timerCallback() override;
    void configureDial (juce::Slider&, const juce::String& tooltip);
    void configureLabel (juce::Label&, const juce::String&, float fontSize = 13.0f);
    void populateChoices (juce::ComboBox&, const juce::String& parameterID);
    void applyCMajorPreset();
    void setParameterValue (const juce::String& parameterID, float value);
    float parameterValue (const juce::String& parameterID) const;

    TunedDelayAudioProcessor& processor;
    std::array<VoiceControls, 3> voices;
    juce::TextButton cMajorButton { "C MAJOR" };
    juce::ComboBox root;
    juce::Label rootLabel, octaveLabel, detuneLabel, mixLabel;
    juce::Slider octaveDown, detune, mix;
    std::unique_ptr<ComboAttachment> rootAttachment;
    std::unique_ptr<SliderAttachment> octaveAttachment, detuneAttachment, mixAttachment;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunedDelayAudioProcessorEditor)
};
