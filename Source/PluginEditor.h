#pragma once

#include "PluginProcessor.h"
#include <array>
#include <memory>

// APVTS attachments connect every control to automation; shared theory supplies the live readouts.
class TunedDelayAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer
{
public:
    explicit TunedDelayAudioProcessorEditor (TunedDelayAudioProcessor&);
    ~TunedDelayAudioProcessorEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // Angular system chrome surrounds procedural, glossy blood-drop dials.
    class SchismLookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        SchismLookAndFeel();
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                               juce::Slider::SliderStyle, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
        void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Font getTextButtonFont (juce::TextButton&, int) override;
    } lookAndFeel;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    // Voice pitch offsets stay independent of the global chord selection.
    struct VoiceControls
    {
        juce::Label title, pitchLabel, noteLabel, feedbackLabel, levelLabel, panLabel;
        juce::Slider pitch, feedback, level, pan;
        std::unique_ptr<SliderAttachment> pitchAttachment, feedbackAttachment, levelAttachment, panAttachment;
        bool showingAutomaticPan = false;
    };

    void timerCallback() override;
    void createTexture();
    void configureLabel (juce::Label&, const juce::String&, float size = 14.0f);
    void configureDial (juce::Slider&, const juce::String& id, const juce::String& tooltip);
    void configureChoice (juce::ComboBox&, const juce::String& id, const juce::String& tooltip);
    void configureToggle (juce::ToggleButton&, const juce::String& id,
                          const juce::String& name, const juce::String& tooltip);
    void setParameterValue (const juce::String&, float);
    void resetPitchOffsets();
    void updateSaturationVisibility();
    void paintSaturationTransfer (juce::Graphics&);

    TunedDelayAudioProcessor& processor;
    juce::Image texture;
    std::array<VoiceControls, 3> voices;
    juce::Label rootLabel, scaleLabel, chordLabel, midiLabel, octaveLabel, octaveModeLabel,
                detuneLabel, noiseLabel, mixLabel;
    juce::ComboBox root, scale, midiMode, octaveMode;
    juce::Slider chord, octaveDown, detune, noise, mix;
    juce::TextButton chordReset;
    juce::ToggleButton scaleLock, sync, stereo, panDetune, linkFeedback, linkLevel, dryEnabled;
    std::unique_ptr<ComboAttachment> rootAttachment, scaleAttachment, midiAttachment, octaveModeAttachment;
    std::unique_ptr<SliderAttachment> chordAttachment, octaveAttachment, detuneAttachment, noiseAttachment, mixAttachment;
    std::unique_ptr<ButtonAttachment> scaleLockAttachment, syncAttachment, stereoAttachment,
                                      panDetuneAttachment, linkFeedbackAttachment, linkLevelAttachment, dryAttachment;

    // Expansion is editor-only; the saturation parameters remain automated and serialized normally.
    bool saturationPanelOpen = false;
    juce::TextButton saturationPanel;
    juce::ToggleButton saturationEnabled, saturationClip;
    juce::ComboBox saturationCurve;
    juce::Slider saturationDrive, saturationCeiling, saturationKnee;
    juce::Label saturationCurveLabel, saturationDriveLabel, saturationCeilingLabel,
                saturationKneeLabel, saturationTransferLabel;
    std::unique_ptr<ButtonAttachment> saturationEnabledAttachment, saturationClipAttachment;
    std::unique_ptr<ComboAttachment> saturationCurveAttachment;
    std::unique_ptr<SliderAttachment> saturationDriveAttachment, saturationCeilingAttachment, saturationKneeAttachment;
    juce::TooltipWindow tooltips { this, 650 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunedDelayAudioProcessorEditor)
};
