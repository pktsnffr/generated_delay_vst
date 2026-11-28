#include "PluginEditor.h"
#include "TunedDelayDSP.h"
#include <cmath>

namespace
{
// A restrained palette makes the three equal voice strips easy to scan.
const juce::Colour background { 0xff15191f };
const juce::Colour panel { 0xff20262e };
const juce::Colour ink { 0xffe7edf1 };
const juce::Colour subdued { 0xff9eabb7 };
const juce::Colour accent { 0xff8bdbc6 };

// Set percentage formatting after attachment creation, which installs its own converters.
void formatPercentage (juce::Slider& slider)
{
    slider.textFromValueFunction = [] (double value) { return juce::String (value * 100.0, 0) + " %"; };
    slider.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue() / 100.0; };
    slider.updateText();
}
}

// Draw compact, high-contrast dials without loading images or a custom font.
TunedDelayAudioProcessorEditor::DialLookAndFeel::DialLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, ink);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, panel.brighter (0.08f));
    setColour (juce::ComboBox::textColourId, ink);
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff3b4652));
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.darker (0.5f));
    setColour (juce::Label::textColourId, subdued);
}

void TunedDelayAudioProcessorEditor::DialLookAndFeel::drawRotarySlider (
    juce::Graphics& g, int x, int y, int width, int height, float position,
    float startAngle, float endAngle, juce::Slider& slider)
{
    auto bounds = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                         static_cast<float> (width), static_cast<float> (height))
                      .reduced (7.0f);
    const auto radius = juce::jmax (1.0f, juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f);
    const auto centre = bounds.getCentre();
    const auto angle = startAngle + position * (endAngle - startAngle);
    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f,
                        0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, radius - 2.0f, radius - 2.0f,
                        0.0f, startAngle, angle, true);
    const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved,
                                       juce::PathStrokeType::rounded);
    g.setColour (juce::Colour (0xff3b4652));
    g.strokePath (track, stroke);
    g.setColour (slider.isEnabled() ? accent : subdued);
    g.strokePath (value, stroke);
    g.setColour (panel.brighter (0.14f));
    g.fillEllipse (juce::Rectangle<float> (radius * 1.45f, radius * 1.45f).withCentre (centre));
    const juce::Point<float> pointer (centre.x + std::sin (angle) * radius * 0.56f,
                                     centre.y - std::cos (angle) * radius * 0.56f);
    g.setColour (ink);
    g.drawLine (centre.x, centre.y, pointer.x, pointer.y, 2.0f);
}

// Build the controls once; attachments provide host automation and state recall.
TunedDelayAudioProcessorEditor::TunedDelayAudioProcessorEditor (TunedDelayAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lookAndFeel);
    configureLabel (rootLabel, "ROOT");
    addAndMakeVisible (root);
    populateChoices (root, "root");
    root.setName ("Scale root");
    root.setTooltip ("Common root note for all three voice scales.");
    rootAttachment = std::make_unique<ComboAttachment> (processor.parameters, "root", root);

    for (size_t i = 0; i < voices.size(); ++i)
    {
        auto& voice = voices[i];
        const auto suffix = juce::String (static_cast<int> (i) + 1);
        configureLabel (voice.title, "DELAY " + suffix, 16.0f);
        voice.title.setColour (juce::Label::textColourId, ink);
        configureLabel (voice.pitchLabel, "PITCH / MIDI NOTE");
        configureLabel (voice.noteLabel, "", 15.0f);
        voice.noteLabel.setColour (juce::Label::textColourId, accent);
        voice.noteLabel.setTooltip ("Snapped scale note before offsets, followed by actual frequency. MIDI 60 is C4.");
        configureLabel (voice.feedbackLabel, "FEEDBACK");
        configureLabel (voice.levelLabel, "LEVEL");
        configureDial (voice.pitch, "Target MIDI note. Snaps to the selected root and scale.");
        configureDial (voice.feedback, "Resonance and decay length. High values ring longer.");
        configureDial (voice.level, "Output level of this voice.");
        addAndMakeVisible (voice.scale);
        populateChoices (voice.scale, "scale" + suffix);
        voice.scale.setTooltip ("Allowed notes before octave-down and detune offsets.");
        voice.scale.setJustificationType (juce::Justification::centred);
        voice.pitch.setName ("Delay " + suffix + " pitch");
        voice.scale.setName ("Delay " + suffix + " scale");
        voice.feedback.setName ("Delay " + suffix + " feedback");
        voice.level.setName ("Delay " + suffix + " level");
        voice.pitchAttachment = std::make_unique<SliderAttachment> (processor.parameters, "pitch" + suffix, voice.pitch);
        voice.feedbackAttachment = std::make_unique<SliderAttachment> (processor.parameters, "feedback" + suffix, voice.feedback);
        voice.levelAttachment = std::make_unique<SliderAttachment> (processor.parameters, "level" + suffix, voice.level);
        voice.scaleAttachment = std::make_unique<ComboAttachment> (processor.parameters, "scale" + suffix, voice.scale);
        voice.pitch.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (value)); };
        voice.pitch.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue(); };
        voice.pitch.updateText();
        formatPercentage (voice.feedback);
        formatPercentage (voice.level);
    }

    configureLabel (octaveLabel, "OCTAVES DOWN");
    configureLabel (detuneLabel, "DETUNE STEP");
    configureLabel (mixLabel, "DRY / WET");
    configureDial (octaveDown, "Lower all voices by 0 to 3 octaves, including fractional octaves.");
    octaveDown.setNumDecimalPlacesToDisplay (2);
    configureDial (detune, "Speed offset per voice: 0%, +step%, +2 x step%. Higher speed raises pitch.");
    detune.setNumDecimalPlacesToDisplay (2);
    detune.setTextValueSuffix (" %");
    configureDial (mix, "Blend the immediate dry input with the three resonant delays.");
    octaveDown.setName ("Octaves down");
    detune.setName ("Detune step percent");
    mix.setName ("Dry wet mix");
    octaveAttachment = std::make_unique<SliderAttachment> (processor.parameters, "octaveDown", octaveDown);
    detuneAttachment = std::make_unique<SliderAttachment> (processor.parameters, "detune", detune);
    mixAttachment = std::make_unique<SliderAttachment> (processor.parameters, "mix", mix);
    formatPercentage (mix);

    setSize (800, 600);
    timerCallback();
    startTimerHz (12);
}

TunedDelayAudioProcessorEditor::~TunedDelayAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

// Labels and parameter value formatting share a single setup path.
void TunedDelayAudioProcessorEditor::configureLabel (juce::Label& label, const juce::String& text, float size)
{
    addAndMakeVisible (label);
    label.setText (text, juce::dontSendNotification);
    label.setFont (juce::Font (juce::FontOptions (size)));
    label.setJustificationType (juce::Justification::centred);
}

void TunedDelayAudioProcessorEditor::configureDial (juce::Slider& slider, const juce::String& tooltip)
{
    addAndMakeVisible (slider);
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 20);
    slider.setTooltip (tooltip);
    slider.setNumDecimalPlacesToDisplay (2);
}

void TunedDelayAudioProcessorEditor::populateChoices (juce::ComboBox& combo, const juce::String& id)
{
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.parameters.getParameter (id)))
        combo.addItemList (choice->choices, 1);
}

float TunedDelayAudioProcessorEditor::parameterValue (const juce::String& id) const
{
    if (const auto* value = processor.parameters.getRawParameterValue (id))
        return value->load();
    return 0.0f;
}

// Readouts show the snapped scale note and the actual frequency after global offsets.
void TunedDelayAudioProcessorEditor::timerCallback()
{
    static const char* noteNames[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto rootNote = juce::roundToInt (parameterValue ("root"));
    for (size_t i = 0; i < voices.size(); ++i)
    {
        const auto suffix = juce::String (static_cast<int> (i) + 1);
        const auto midi = parameterValue ("pitch" + suffix);
        const auto scale = juce::roundToInt (parameterValue ("scale" + suffix));
        const auto note = tuned_delay::quantizeMidi (midi, rootNote, scale);
        const auto frequency = tuned_delay::frequencyForVoice (midi, rootNote, scale,
                                                              parameterValue ("octaveDown"),
                                                              parameterValue ("detune"), static_cast<int> (i));
        const auto pitchClass = ((note % 12) + 12) % 12;
        const auto text = juce::String (noteNames[pitchClass]) + juce::String (note / 12 - 1)
                          + "  |  " + juce::String (frequency, 1) + " Hz";
        voices[i].noteLabel.setText (text, juce::dontSendNotification);
    }
}

// Paint only the fixed visual structure; controls retain native keyboard and mouse handling.
void TunedDelayAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (ink);
    g.setFont (juce::Font (juce::FontOptions (26.0f).withStyle ("Bold")));
    g.drawText ("TUNED DELAY", 24, 15, 390, 34, juce::Justification::centredLeft);
    g.setColour (subdued);
    g.setFont (juce::Font (juce::FontOptions (13.0f)));
    g.drawText ("THREE VOICES / CHROMATIC RESONANCE", 26, 50, 420, 20, juce::Justification::centredLeft);
    for (int i = 0; i < 3; ++i)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (24.0f + static_cast<float> (i) * 256.0f, 86.0f, 240.0f, 350.0f, 8.0f);
    }
    g.setColour (juce::Colour (0xff35404a));
    g.drawHorizontalLine (450, 24.0f, 776.0f);
    g.setColour (subdued);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText ("Octave and detune offsets shift the scale tuning.", 24, 575, 752, 18,
                juce::Justification::centred);
}

// Equal columns keep all voices visually equivalent and the global controls separate.
void TunedDelayAudioProcessorEditor::resized()
{
    rootLabel.setBounds (594, 14, 62, 24);
    root.setBounds (666, 16, 110, 30);
    for (int i = 0; i < 3; ++i)
    {
        auto& voice = voices[static_cast<size_t> (i)];
        const auto x = 24 + i * 256;
        voice.title.setBounds (x + 12, 98, 216, 24);
        voice.pitchLabel.setBounds (x + 12, 129, 216, 19);
        voice.pitch.setBounds (x + 58, 150, 124, 121);
        voice.noteLabel.setBounds (x + 12, 274, 216, 22);
        voice.scale.setBounds (x + 16, 304, 208, 28);
        voice.feedbackLabel.setBounds (x + 10, 341, 108, 18);
        voice.levelLabel.setBounds (x + 122, 341, 108, 18);
        voice.feedback.setBounds (x + 17, 360, 94, 72);
        voice.level.setBounds (x + 129, 360, 94, 72);
    }
    octaveLabel.setBounds (122, 461, 140, 19);
    detuneLabel.setBounds (330, 461, 140, 19);
    mixLabel.setBounds (538, 461, 140, 19);
    octaveDown.setBounds (143, 481, 98, 90);
    detune.setBounds (351, 481, 98, 90);
    mix.setBounds (559, 481, 98, 90);
}
