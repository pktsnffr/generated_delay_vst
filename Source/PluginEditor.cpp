#include "PluginEditor.h"
#include "TunedDelayDSP.h"
#include <cmath>

namespace
{
// Middle gray, chartreuse, and dried-blood maroon echo early desktop chrome.
const juce::Colour grey { 0xff96988f }, light { 0xffd9dbce }, dark { 0xff55594f };
const juce::Colour maroon { 0xff350d1d }, chartreuse { 0xffd0f229 }, field { 0xffd9dfa5 };

juce::Font systemFont (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions ("Tahoma", size, bold ? juce::Font::bold : juce::Font::plain));
}

// One-pixel bevels and offset block shadows replace rounded modern containers.
void systemFrame (juce::Graphics& g, juce::Rectangle<int> bounds, bool pressed = false, bool shadow = true)
{
    if (shadow)
    {
        g.setColour (maroon.withAlpha (0.75f));
        g.fillRect (bounds.translated (5, 5));
    }
    g.setColour (grey.withAlpha (0.86f));
    g.fillRect (bounds);
    g.setColour (maroon);
    g.drawRect (bounds, 1);
    bounds.reduce (1, 1);
    g.setColour (pressed ? dark : light);
    g.fillRect (bounds.getX(), bounds.getY(), bounds.getWidth(), 2);
    g.fillRect (bounds.getX(), bounds.getY(), 2, bounds.getHeight());
    g.setColour (pressed ? light : dark);
    g.fillRect (bounds.getX(), bounds.getBottom() - 2, bounds.getWidth(), 2);
    g.fillRect (bounds.getRight() - 2, bounds.getY(), 2, bounds.getHeight());
}

void formatPercentage (juce::Slider& slider, int decimals = 0)
{
    slider.textFromValueFunction = [decimals] (double value) { return juce::String (value * 100.0, decimals) + " %"; };
    slider.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue() / 100.0; };
    slider.updateText();
}

juce::String noteName (int note)
{
    static const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[tuned_delay::pitchClass (note)]);
}
}

// Theme JUCE's native accessible controls without external image or font assets.
TunedDelayAudioProcessorEditor::SchismLookAndFeel::SchismLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, maroon);
    setColour (juce::Slider::textBoxBackgroundColourId, field);
    setColour (juce::Slider::textBoxOutlineColourId, dark);
    setColour (juce::ComboBox::backgroundColourId, field);
    setColour (juce::ComboBox::textColourId, maroon);
    setColour (juce::ComboBox::outlineColourId, maroon);
    setColour (juce::PopupMenu::backgroundColourId, light);
    setColour (juce::PopupMenu::textColourId, maroon);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, maroon);
    setColour (juce::PopupMenu::highlightedTextColourId, chartreuse);
    setColour (juce::Label::textColourId, maroon);
    setColour (juce::TextButton::textColourOffId, maroon);
    setColour (juce::TextButton::textColourOnId, maroon);
    setColour (juce::TextEditor::backgroundColourId, field);
    setColour (juce::TextEditor::textColourId, maroon);
    setColour (juce::TextEditor::highlightColourId, chartreuse);
}

juce::Font TunedDelayAudioProcessorEditor::SchismLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return systemFont (14.0f);
}

juce::Font TunedDelayAudioProcessorEditor::SchismLookAndFeel::getTextButtonFont (juce::TextButton&, int)
{
    return systemFont (15.0f, true);
}

// The drop rotates inside its square bezel; a chartreuse tip marks the parameter position.
void TunedDelayAudioProcessorEditor::SchismLookAndFeel::drawRotarySlider (
    juce::Graphics& g, int x, int y, int width, int height, float position,
    float startAngle, float endAngle, juce::Slider& slider)
{
    const auto size = juce::jmax (8, juce::jmin (width, height) - 8);
    const juce::Rectangle<int> bezel (x + (width - size) / 2, y + (height - size) / 2, size, size);
    systemFrame (g, bezel, true, false);
    const auto centre = bezel.toFloat().getCentre();
    const auto radius = static_cast<float> (size) * 0.35f;
    const auto angle = startAngle + position * (endAngle - startAngle);
    const auto enabled = slider.isEnabled();
    for (int tick = 0; tick <= 12; ++tick)
    {
        const auto tickAngle = startAngle + static_cast<float> (tick) / 12.0f * (endAngle - startAngle);
        g.setColour (enabled && position >= static_cast<float> (tick) / 12.0f ? maroon : dark);
        g.drawLine (centre.x + std::sin (tickAngle) * radius * 1.13f, centre.y - std::cos (tickAngle) * radius * 1.13f,
                    centre.x + std::sin (tickAngle) * radius * 1.26f, centre.y - std::cos (tickAngle) * radius * 1.26f, 2.0f);
    }
    juce::Path drop;
    drop.startNewSubPath (0.0f, -1.0f);
    drop.cubicTo (-0.25f, -0.45f, -0.88f, -0.12f, -0.88f, 0.34f);
    drop.cubicTo (-0.88f, 0.82f, -0.48f, 1.0f, 0.0f, 1.0f);
    drop.cubicTo (0.48f, 1.0f, 0.88f, 0.82f, 0.88f, 0.34f);
    drop.cubicTo (0.88f, -0.12f, 0.25f, -0.45f, 0.0f, -1.0f);
    drop.closeSubPath();
    const auto transform = juce::AffineTransform::scale (radius).rotated (angle).translated (centre.x, centre.y);
    drop.applyTransform (transform);
    g.setColour (maroon.withAlpha (0.8f));
    g.fillPath (drop, juce::AffineTransform::translation (3.0f, 4.0f));
    juce::ColourGradient shine (enabled ? juce::Colour (0xffff3a4e) : dark,
                                centre.x - radius * 0.5f, centre.y - radius * 0.6f,
                                maroon, centre.x + radius, centre.y + radius, false);
    shine.addColour (0.45, enabled ? juce::Colour (0xffac0625) : grey);
    g.setGradientFill (shine);
    g.fillPath (drop);
    g.setColour (maroon);
    g.strokePath (drop, juce::PathStrokeType (1.0f));
    juce::Path reflection;
    reflection.addEllipse (-0.43f, -0.03f, 0.25f, 0.57f);
    g.setColour (light.withAlpha (enabled ? 0.7f : 0.25f));
    g.fillPath (reflection, transform);
    g.setColour (enabled ? chartreuse : light);
    g.fillRect (juce::roundToInt (centre.x + std::sin (angle) * radius * 1.15f) - 2,
                juce::roundToInt (centre.y - std::cos (angle) * radius * 1.15f) - 2, 4, 4);
    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (chartreuse);
        g.drawRect (bezel.reduced (3), 1);
    }
}

// Optional pan is a straight system-style track, reducing rotary clutter in each voice.
void TunedDelayAudioProcessorEditor::SchismLookAndFeel::drawLinearSlider (
    juce::Graphics& g, int x, int y, int width, int height, float position,
    float, float, juce::Slider::SliderStyle, juce::Slider& slider)
{
    const auto centreY = y + height / 2;
    g.setColour (maroon);
    g.fillRect (x, centreY - 3, width, 6);
    g.setColour (chartreuse.withAlpha (slider.isEnabled() ? 1.0f : 0.3f));
    const auto middle = x + width / 2;
    g.fillRect (juce::jmin (middle, juce::roundToInt (position)), centreY - 2,
                juce::jmax (1, std::abs (juce::roundToInt (position) - middle)), 4);
    const juce::Rectangle<int> thumb (juce::roundToInt (position) - 5, centreY - 10, 10, 20);
    systemFrame (g, thumb, false, false);
    g.setColour (maroon);
    g.fillRect (thumb.reduced (3, 4));
}

void TunedDelayAudioProcessorEditor::SchismLookAndFeel::drawButtonBackground (
    juce::Graphics& g, juce::Button& button, const juce::Colour&, bool over, bool down)
{
    systemFrame (g, button.getLocalBounds().reduced (1), down, false);
    if (over || button.hasKeyboardFocus (true))
    {
        g.setColour (chartreuse);
        g.drawRect (button.getLocalBounds().reduced (4), 2);
    }
}

void TunedDelayAudioProcessorEditor::SchismLookAndFeel::drawToggleButton (
    juce::Graphics& g, juce::ToggleButton& button, bool over, bool down)
{
    const auto box = juce::Rectangle<int> (3, (button.getHeight() - 20) / 2, 20, 20);
    systemFrame (g, box, true, false);
    if (button.getToggleState())
    {
        g.setColour (chartreuse.withAlpha (button.isEnabled() ? 1.0f : 0.35f));
        g.fillRect (box.reduced (3));
        g.setColour (maroon);
        g.drawLine (static_cast<float> (box.getX() + 5), static_cast<float> (box.getCentreY()),
                    static_cast<float> (box.getX() + 9), static_cast<float> (box.getBottom() - 5), 2.0f);
        g.drawLine (static_cast<float> (box.getX() + 9), static_cast<float> (box.getBottom() - 5),
                    static_cast<float> (box.getRight() - 4), static_cast<float> (box.getY() + 4), 2.0f);
    }
    g.setFont (systemFont (14.0f, true));
    g.setColour (button.isEnabled() ? maroon : dark);
    g.drawText (button.getButtonText(), 30, 0, button.getWidth() - 31, button.getHeight(), juce::Justification::centredLeft);
    if (over || down || button.hasKeyboardFocus (true))
    {
        g.setColour (maroon);
        g.drawRect (button.getLocalBounds().reduced (1), 1);
    }
}

void TunedDelayAudioProcessorEditor::SchismLookAndFeel::drawComboBox (
    juce::Graphics& g, int width, int height, bool down, int, int, int, int, juce::ComboBox&)
{
    g.setColour (field);
    g.fillRect (0, 0, width, height);
    g.setColour (maroon);
    g.drawRect (0, 0, width, height, 1);
    systemFrame (g, { width - 25, 1, 24, height - 2 }, down, false);
    juce::Path triangle;
    triangle.addTriangle (static_cast<float> (width - 18), static_cast<float> (height / 2 - 2),
                          static_cast<float> (width - 8), static_cast<float> (height / 2 - 2),
                          static_cast<float> (width - 13), static_cast<float> (height / 2 + 4));
    g.setColour (maroon);
    g.fillPath (triangle);
}

// Create subtle skin-like grain once, then blit it at an integer two-times pixel scale.
void TunedDelayAudioProcessorEditor::createTexture()
{
    texture = juce::Image (juce::Image::RGB, 550, 500, false);
    juce::Image::BitmapData pixels (texture, juce::Image::BitmapData::writeOnly);
    std::uint32_t state = 0x51c715u;
    for (int y = 0; y < texture.getHeight(); ++y)
        for (int x = 0; x < texture.getWidth(); ++x)
        {
            state = state * 1664525u + 1013904223u;
            const auto grain = static_cast<int> ((state >> 25) & 7u) - 3;
            const auto vein = std::sin (static_cast<double> (x) * 0.049
                                        + std::sin (static_cast<double> (y) * 0.041) * 2.8) > 0.991;
            const auto shade = vein ? -9 : 0;
            pixels.setPixelColour (x, y, juce::Colour::fromRGB (
                static_cast<juce::uint8> (151 + grain + shade),
                static_cast<juce::uint8> (152 + grain + shade * 2),
                static_cast<juce::uint8> (142 + grain + shade * 2)));
        }
}

// Bind the global controls first; MIDI affects sounding readouts without rewriting manual root state.
TunedDelayAudioProcessorEditor::TunedDelayAudioProcessorEditor (TunedDelayAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lookAndFeel);
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
    createTexture();
    configureLabel (rootLabel, "ROOT");
    configureLabel (scaleLabel, "SCALE");
    configureLabel (chordLabel, "CHORD");
    configureLabel (midiLabel, "MIDI MODE");
    configureLabel (octaveLabel, "OCTAVES DOWN", 17.0f);
    configureLabel (octaveModeLabel, "OCTAVE LOCK");
    configureLabel (detuneLabel, "DETUNE");
    configureLabel (noiseLabel, "PINK NOISE");
    configureLabel (mixLabel, "DRY / WET");
    configureChoice (root, "root", "Manual key root. Incoming MIDI overrides the sounding key when a MIDI mode is active.");
    configureChoice (scale, "scale", "Shared Western scale for chord generation and scale locking.");
    configureChoice (midiMode, "midiMode", "Off: manual tuning. Root key: MIDI changes the key. All delays: every voice follows the received MIDI note and octave.");
    configureChoice (octaveMode, "octaveMode", "Free: continuous octave shifts. Scale: snap shifted notes to the scale. Octaves: whole-octave targets.");
    rootAttachment = std::make_unique<ComboAttachment> (processor.parameters, "root", root);
    scaleAttachment = std::make_unique<ComboAttachment> (processor.parameters, "scale", scale);
    midiAttachment = std::make_unique<ComboAttachment> (processor.parameters, "midiMode", midiMode);
    octaveModeAttachment = std::make_unique<ComboAttachment> (processor.parameters, "octaveMode", octaveMode);
    configureDial (chord, "chord", "Select a scale-degree triad. The current-chord button restores the three pitch offsets without changing the key, scale, or degree.");
    configureDial (octaveDown, "octaveDown", "Lower all notes by fractional octaves. Negative values raise pitch. Octave lock determines the tuning targets.");
    configureDial (detune, "detune", "Speed step from 0 to 5 percent. Voice offsets are 0%, +step%, and +2 x step%. Type 0.10 for 0.10%.");
    configureDial (noise, "noise", "Pink noise level: inaudible near zero, 0 dBFS peak ceiling at full; zero switches off. Feeds the wet delays.");
    configureDial (mix, "mix", "Wet proportion from 0 to 100%. Dry can be muted independently with the Dry switch.");
    chordAttachment = std::make_unique<SliderAttachment> (processor.parameters, "chord", chord);
    octaveAttachment = std::make_unique<SliderAttachment> (processor.parameters, "octaveDown", octaveDown);
    detuneAttachment = std::make_unique<SliderAttachment> (processor.parameters, "detune", detune);
    noiseAttachment = std::make_unique<SliderAttachment> (processor.parameters, "noise", noise);
    mixAttachment = std::make_unique<SliderAttachment> (processor.parameters, "mix", mix);
    chord.textFromValueFunction = [this] (double value)
    {
        auto current = processor.getDisplayParameters();
        current.chord = static_cast<float> (value);
        return "DEG " + juce::String (tuned_delay::chordDegree (current) + 1);
    };
    chord.valueFromTextFunction = [this] (const juce::String& text)
    {
        const auto count = tuned_delay::scaleNoteCount (processor.getDisplayParameters().scale);
        return juce::jlimit (0.0, 1.0, (text.retainCharacters ("0123456789.").getDoubleValue() - 1.0)
                            / static_cast<double> (juce::jmax (1, count - 1)));
    };
    octaveDown.textFromValueFunction = [] (double value) { return juce::String (value, 2); };
    octaveDown.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue(); };
    detune.textFromValueFunction = [] (double value) { return juce::String (value, 2) + " %"; };
    detune.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue(); };
    noise.textFromValueFunction = [] (double value) { return value <= 0.0 ? juce::String ("OFF") : juce::String (-96.0 + 96.0 * value, 1) + " dBFS"; };
    noise.valueFromTextFunction = [] (const juce::String& text) { return text.trim().equalsIgnoreCase ("OFF") ? 0.0 : (text.getDoubleValue() + 96.0) / 96.0; };
    formatPercentage (mix);
    addAndMakeVisible (chordReset);
    chordReset.setComponentID ("chordReset");
    chordReset.setName ("Restore current chord pitches");
    chordReset.setTooltip ("Restore all three pitch offsets to zero. Keep the current root, scale, chord, octave shift, and other settings.");
    chordReset.setWantsKeyboardFocus (true);
    chordReset.onClick = [this] { resetPitchOffsets(); };

    // Each strip uses the same parameter ranges and shows the resolved note, cents, and frequency.
    for (size_t i = 0; i < voices.size(); ++i)
    {
        auto& voice = voices[i];
        const auto suffix = juce::String (static_cast<int> (i) + 1);
        configureLabel (voice.title, "DELAY " + suffix, 17.0f);
        voice.title.setColour (juce::Label::textColourId, chartreuse);
        configureLabel (voice.pitchLabel, "PITCH OFFSET");
        configureLabel (voice.noteLabel, "", 15.0f);
        voice.noteLabel.setColour (juce::Label::textColourId, chartreuse);
        voice.noteLabel.setTooltip ("Target after scale, octave, MIDI, and detune. C4 is MIDI 60; cents show fractional-note tuning. * marks a sample-rate delay limit.");
        configureLabel (voice.feedbackLabel, "FEEDBACK");
        configureLabel (voice.levelLabel, "LEVEL");
        configureLabel (voice.panLabel, "PAN");
        configureDial (voice.pitch, "pitch" + suffix, "Offset this chord tone by -24 to +24 semitones. Scale lock snaps to the chosen scale; Sync uses delay one's base note.");
        configureDial (voice.feedback, "feedback" + suffix, "Feedback from 0 to 99.5%. High values ring longer. Link feedback makes the last edited voice update all three.");
        configureDial (voice.level, "level" + suffix, "Output level from 0 to 100%. Link level makes the last edited voice update all three.");
        configureDial (voice.pan, "pan" + suffix, "Stereo pan: type -100 for left, 0 for center, or 100 for right. Pan <> detune controls panning automatically.");
        voice.pan.setSliderStyle (juce::Slider::LinearHorizontal);
        voice.pan.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 20);
        voice.pitchAttachment = std::make_unique<SliderAttachment> (processor.parameters, "pitch" + suffix, voice.pitch);
        voice.feedbackAttachment = std::make_unique<SliderAttachment> (processor.parameters, "feedback" + suffix, voice.feedback);
        voice.levelAttachment = std::make_unique<SliderAttachment> (processor.parameters, "level" + suffix, voice.level);
        voice.panAttachment = std::make_unique<SliderAttachment> (processor.parameters, "pan" + suffix, voice.pan);
        voice.pitch.textFromValueFunction = [] (double value) { return (value > 0.0 ? "+" : "") + juce::String (value, 1) + " st"; };
        voice.pitch.valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue(); };
        formatPercentage (voice.feedback, 1);
        formatPercentage (voice.level);
        formatPercentage (voice.pan);
        voice.pitch.updateText();
    }

    // Independent switches expose routing, target locks, and the processor's linked-value behavior.
    configureToggle (scaleLock, "scaleLock", "Scale lock", "Snap each pitch offset to a note in the selected root and scale.");
    configureToggle (sync, "sync", "Sync", "Use delay one's base tuning for all voices before octave shifting and individual detune ratios.");
    configureToggle (stereo, "stereo", "Stereo", "Enable stereo positioning and show pan controls. When off, every voice is centered.");
    configureToggle (panDetune, "panDetune", "Pan <> detune", "Spread stereo voices automatically as detune increases; disable manual pan while active.");
    configureToggle (linkFeedback, "linkFeedback", "Link feedback", "Copy the last feedback value edited to all three voices.");
    configureToggle (linkLevel, "linkLevel", "Link level", "Copy the last level edited to all three voices.");
    configureToggle (dryEnabled, "dryEnabled", "Dry", "Include immediate dry input. Turn off to mute dry independently of the wet mix.");
    scaleLockAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "scaleLock", scaleLock);
    syncAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "sync", sync);
    stereoAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "stereo", stereo);
    panDetuneAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "panDetune", panDetune);
    linkFeedbackAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "linkFeedback", linkFeedback);
    linkLevelAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "linkLevel", linkLevel);
    dryAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "dryEnabled", dryEnabled);

    // Optional excitation saturation has a separate enable switch; opening its panel changes no sound.
    addAndMakeVisible (saturationPanel);
    saturationPanel.setComponentID ("saturationPanel");
    saturationPanel.setName ("Show or hide saturation controls");
    saturationPanel.setTooltip ("Open or close the saturation controls. This button does not enable or disable saturation.");
    saturationPanel.setWantsKeyboardFocus (true);
    saturationPanel.onClick = [this]
    {
        saturationPanelOpen = !saturationPanelOpen;
        updateSaturationVisibility();
        setSize (1100, saturationPanelOpen ? 1000 : 820);
        timerCallback();
        repaint();
    };
    configureToggle (saturationEnabled, "saturationEnabled", "Enable", "Saturate each delay's internal write signal. The final wet ceiling stays fixed.");
    configureToggle (saturationClip, "saturationClip", "Clip", "While Enable is on, override the curve with hard clipping at Headroom. Turn off to restore the retained curve and knee settings.");
    configureChoice (saturationCurve, "saturationCurve", "Soft uses tanh, Tape uses atan, and Hard clip has a strict internal ceiling.");
    configureDial (saturationDrive, "saturationDrive", "Drive the internal write signal from 0 to +36 dB into the curve. Reciprocal level makeup preserves the linear gain before storing the delay history.");
    configureDial (saturationCeiling, "saturationCeiling", "Internal headroom from 0 to +24 dBFS. Higher headroom delays saturation; it does not raise the final wet ceiling.");
    configureDial (saturationKnee, "saturationKnee", "Knee hardness: 0% is fully soft, 100% is hard clipping. The Hard clip curve ignores this setting.");
    configureLabel (saturationCurveLabel, "CURVE");
    configureLabel (saturationDriveLabel, "DRIVE");
    configureLabel (saturationCeilingLabel, "HEADROOM");
    configureLabel (saturationKneeLabel, "KNEE");
    configureLabel (saturationTransferLabel, "INTERNAL TRANSFER", 13.0f);
    saturationTransferLabel.setTooltip ("Actual intermediate transfer. Axes are already-driven input and output divided by internal headroom. Drive moves audio along this curve; the final wet limiter is not shown.");
    saturationEnabledAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "saturationEnabled", saturationEnabled);
    saturationClipAttachment = std::make_unique<ButtonAttachment> (processor.parameters, "saturationClip", saturationClip);
    saturationCurveAttachment = std::make_unique<ComboAttachment> (processor.parameters, "saturationCurve", saturationCurve);
    saturationDriveAttachment = std::make_unique<SliderAttachment> (processor.parameters, "saturationDrive", saturationDrive);
    saturationCeilingAttachment = std::make_unique<SliderAttachment> (processor.parameters, "saturationCeiling", saturationCeiling);
    saturationKneeAttachment = std::make_unique<SliderAttachment> (processor.parameters, "saturationKnee", saturationKnee);
    for (auto* slider : { &saturationDrive, &saturationCeiling })
    {
        slider->textFromValueFunction = [] (double value) { return "+" + juce::String (value, 1) + " dB"; };
        slider->valueFromTextFunction = [] (const juce::String& text) { return text.getDoubleValue(); };
        slider->updateText();
    }
    formatPercentage (saturationKnee);
    updateSaturationVisibility();
    for (auto* slider : { &octaveDown, &detune, &noise })
        slider->updateText();
    setSize (1100, 820);
    timerCallback();
    startTimerHz (15);
}

TunedDelayAudioProcessorEditor::~TunedDelayAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

// Stable IDs make host/editor integration checks independent of painted labels.
void TunedDelayAudioProcessorEditor::configureLabel (juce::Label& label, const juce::String& text, float size)
{
    addAndMakeVisible (label);
    label.setText (text, juce::dontSendNotification);
    label.setFont (systemFont (size, true));
    label.setJustificationType (juce::Justification::centred);
}

void TunedDelayAudioProcessorEditor::configureDial (juce::Slider& slider, const juce::String& id, const juce::String& tooltip)
{
    addAndMakeVisible (slider);
    slider.setComponentID (id);
    slider.setName (id);
    slider.setTooltip (tooltip + " Double-click restores its factory default.");
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 92, 21);
    slider.setWantsKeyboardFocus (true);
    slider.setScrollWheelEnabled (false);
}

void TunedDelayAudioProcessorEditor::configureChoice (juce::ComboBox& combo, const juce::String& id, const juce::String& tooltip)
{
    addAndMakeVisible (combo);
    combo.setComponentID (id);
    combo.setName (id);
    combo.setTooltip (tooltip);
    combo.setWantsKeyboardFocus (true);
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.parameters.getParameter (id)))
        combo.addItemList (choice->choices, 1);
}

void TunedDelayAudioProcessorEditor::configureToggle (juce::ToggleButton& button, const juce::String& id,
                                                     const juce::String& name, const juce::String& tooltip)
{
    addAndMakeVisible (button);
    button.setButtonText (name);
    button.setName (name);
    button.setComponentID (id);
    button.setTooltip (tooltip);
    button.setWantsKeyboardFocus (true);
}

// This one-click action restores only offsets and preserves the current musical context.
void TunedDelayAudioProcessorEditor::setParameterValue (const juce::String& id, float value)
{
    if (auto* parameter = processor.parameters.getParameter (id))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        parameter->endChangeGesture();
    }
}

void TunedDelayAudioProcessorEditor::resetPitchOffsets()
{
    for (int voice = 1; voice <= 3; ++voice)
        setParameterValue ("pitch" + juce::String (voice), 0.0f);
    timerCallback();
}

// Keep panel visibility out of the audio state while retaining every attached parameter value.
void TunedDelayAudioProcessorEditor::updateSaturationVisibility()
{
    for (auto* component : std::array<juce::Component*, 11> {
             &saturationEnabled, &saturationClip, &saturationCurve, &saturationDrive, &saturationCeiling, &saturationKnee,
             &saturationCurveLabel, &saturationDriveLabel, &saturationCeilingLabel, &saturationKneeLabel,
             &saturationTransferLabel })
        component->setVisible (saturationPanelOpen);
}

// Resolve live MIDI and all tuning modes with the exact same helpers used by the audio engine.
void TunedDelayAudioProcessorEditor::timerCallback()
{
    const auto parameters = processor.getDisplayParameters();
    static const char* degrees[] { "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X", "XI", "XII" };
    const auto notes = tuned_delay::chordNotes (parameters);
    const auto degree = tuned_delay::chordDegree (parameters);
    const auto description = noteName (tuned_delay::rootForParameters (parameters)) + " / "
        + tuned_delay::scales[static_cast<size_t> (tuned_delay::validScale (parameters.scale))].name
        + " / " + degrees[juce::jlimit (0, 11, degree)] + " / "
        + noteName (juce::roundToInt (notes[0])) + " " + tuned_delay::chordQuality (notes);
    if (chordReset.getButtonText() != description)
    {
        chordReset.setButtonText (description);
        chord.updateText();
    }
    rootLabel.setText (parameters.midiMode != 0 && parameters.midiNote >= 0 ? "ROOT / MIDI" : "ROOT", juce::dontSendNotification);
    for (size_t i = 0; i < voices.size(); ++i)
    {
        auto& voice = voices[i];
        const auto requested = tuned_delay::frequencyForVoice (parameters, static_cast<int> (i));
        const auto frequency = std::clamp (requested, 0.5, processor.getDisplaySampleRate() * 0.4);
        const auto soundingMidi = 69.0 + 12.0 * std::log2 (frequency / 440.0);
        const auto nearest = juce::roundToInt (soundingMidi);
        const auto cents = juce::roundToInt ((soundingMidi - static_cast<double> (nearest)) * 100.0);
        const auto octave = static_cast<int> (std::floor (static_cast<double> (nearest) / 12.0)) - 1;
        const auto text = noteName (nearest) + juce::String (octave) + " "
            + (cents >= 0 ? "+" : "") + juce::String (cents) + "c / " + juce::String (frequency, 1) + " Hz"
            + (std::abs (frequency - requested) > 0.000001 ? " *" : "");
        voice.noteLabel.setText (text, juce::dontSendNotification);
        voice.pan.setVisible (parameters.stereo);
        voice.panLabel.setVisible (parameters.stereo);
        voice.pan.setEnabled (parameters.stereo && !parameters.panDetune);
        // Show automatic balance without overwriting the retained manual pan parameter.
        if (parameters.stereo && parameters.panDetune)
        {
            const auto amount = juce::jlimit (0.0f, 1.0f, parameters.detunePercent / 5.0f);
            const auto balance = i == 0 ? -amount : (i == 1 ? 0.0f : amount);
            voice.pan.setValue (balance, juce::dontSendNotification);
            voice.showingAutomaticPan = true;
        }
        else if (voice.showingAutomaticPan && !voice.pan.isMouseButtonDown (true))
        {
            voice.pan.setValue (parameters.voices[i].pan, juce::dontSendNotification);
            voice.showingAutomaticPan = false;
        }
    }
    panDetune.setEnabled (parameters.stereo);
    const auto saturationCaption = juce::String ("SATURATION: ")
        + (parameters.saturationEnabled ? "ON" : "OFF") + (saturationPanelOpen ? " v" : " >");
    if (saturationPanel.getButtonText() != saturationCaption)
        saturationPanel.setButtonText (saturationCaption);
    saturationCurve.setEnabled (!parameters.saturationClip);
    saturationKnee.setEnabled (!parameters.saturationClip && parameters.saturationCurve != 2);
    const auto transferCaption = !parameters.saturationEnabled ? "INTERNAL TRANSFER / BYPASS"
        : (parameters.saturationClip ? "INTERNAL TRANSFER / HARD CLIP" : "INTERNAL TRANSFER");
    saturationTransferLabel.setText (transferCaption, juce::dontSendNotification);
    if (saturationPanelOpen)
        repaint (716, 848, 350, 124);
}

// Plot the real shared waveshaper in normalized internal units; bypass shows its actual straight path.
void TunedDelayAudioProcessorEditor::paintSaturationTransfer (juce::Graphics& g)
{
    const auto parameters = processor.getDisplayParameters();
    const juce::Rectangle<int> plot (724, 852, 332, 100);
    g.setColour (maroon);
    g.fillRect (plot);
    g.setColour (light.withAlpha (0.25f));
    for (int grid = 1; grid < 6; ++grid)
        g.drawVerticalLine (plot.getX() + plot.getWidth() * grid / 6,
                            static_cast<float> (plot.getY()), static_cast<float> (plot.getBottom()));
    g.drawHorizontalLine (plot.getCentreY(), static_cast<float> (plot.getX()), static_cast<float> (plot.getRight()));
    const auto ceiling = tuned_delay::saturationCeilingGain (parameters.saturationCeiling);
    juce::Path response;
    for (int point = 0; point <= 160; ++point)
    {
        const auto x = static_cast<double> (point) / 160.0 * 3.0 - 1.5;
        const auto y = parameters.saturationEnabled
            ? tuned_delay::intermediateSaturation (x * ceiling, parameters.saturationClip ? 2 : parameters.saturationCurve,
                                                   ceiling, parameters.saturationKnee) / ceiling : x;
        const auto px = static_cast<float> (plot.getX()) + static_cast<float> (point) / 160.0f * static_cast<float> (plot.getWidth());
        const auto py = static_cast<float> (plot.getCentreY()) - static_cast<float> (y) / 1.6f * static_cast<float> (plot.getHeight()) * 0.5f;
        if (point == 0) response.startNewSubPath (px, py); else response.lineTo (px, py);
    }
    g.setColour (parameters.saturationEnabled ? chartreuse : light);
    g.strokePath (response, juce::PathStrokeType (2.0f));
    g.setColour (maroon);
    g.setFont (systemFont (10.0f));
    g.drawText ("-1.5", 724, 954, 45, 14, juce::Justification::centredLeft);
    g.drawText ("DRIVEN INPUT / HEADROOM", 778, 954, 224, 14, juce::Justification::centred);
    g.drawText ("+1.5", 1010, 954, 46, 14, juce::Justification::centredRight);
}

// Fixed integer geometry keeps the system chrome crisp and prevents control overlap.
void TunedDelayAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImage (texture, juce::Rectangle<float> (0.0f, 0.0f, 1100.0f, 1000.0f));
    g.setColour (maroon);
    g.fillRect (12, 12, 1076, 34);
    g.setColour (chartreuse);
    g.setFont (systemFont (24.0f, true));
    g.drawText ("Time Schism", 24, 12, 620, 34, juce::Justification::centredLeft);
    systemFrame (g, { 16, 58, 1068, 138 });
    systemFrame (g, { 16, 210, 224, 410 });
    for (int voice = 0; voice < 3; ++voice)
    {
        const auto x = 256 + voice * 276;
        systemFrame (g, { x, 210, 260, 410 });
        g.setColour (maroon);
        g.fillRect (x + 8, 218, 244, 28);
        g.fillRect (x + 12, 380, 236, 30);
    }
    systemFrame (g, { 16, 636, 1068, 158 });
    if (saturationPanelOpen)
    {
        systemFrame (g, { 16, 814, 1068, 160 });
        paintSaturationTransfer (g);
    }
    g.setColour (maroon);
    g.setFont (systemFont (12.0f));
    g.drawText ("Drag knobs / click values to type / double-click knobs for factory defaults", 24, getHeight() - 20, 1052, 17,
                juce::Justification::centred);
}

void TunedDelayAudioProcessorEditor::resized()
{
    rootLabel.setBounds (28, 68, 110, 20);
    root.setBounds (28, 94, 110, 28);
    scaleLabel.setBounds (158, 68, 236, 20);
    scale.setBounds (158, 94, 236, 28);
    chordLabel.setBounds (414, 66, 100, 20);
    chord.setBounds (418, 88, 96, 100);
    chordReset.setBounds (540, 77, 526, 43);
    midiLabel.setBounds (540, 140, 110, 28);
    midiMode.setBounds (656, 140, 172, 28);
    saturationPanel.setBounds (860, 140, 206, 28);
    root.setExplicitFocusOrder (1);
    scale.setExplicitFocusOrder (2);
    chord.setExplicitFocusOrder (3);
    chordReset.setExplicitFocusOrder (4);
    midiMode.setExplicitFocusOrder (5);
    octaveLabel.setBounds (28, 234, 200, 24);
    octaveDown.setBounds (30, 274, 196, 204);
    octaveModeLabel.setBounds (36, 500, 184, 22);
    octaveMode.setBounds (36, 530, 184, 28);
    octaveDown.setExplicitFocusOrder (6);
    octaveMode.setExplicitFocusOrder (7);
    for (int i = 0; i < 3; ++i)
    {
        auto& voice = voices[static_cast<size_t> (i)];
        const auto x = 256 + i * 276;
        voice.title.setBounds (x + 10, 220, 240, 24);
        voice.pitchLabel.setBounds (x + 18, 252, 224, 20);
        voice.pitch.setBounds (x + 74, 276, 112, 100);
        voice.noteLabel.setBounds (x + 14, 382, 232, 25);
        voice.feedbackLabel.setBounds (x + 10, 422, 112, 20);
        voice.levelLabel.setBounds (x + 138, 422, 112, 20);
        voice.feedback.setBounds (x + 18, 447, 100, 100);
        voice.level.setBounds (x + 144, 447, 100, 100);
        voice.panLabel.setBounds (x + 14, 555, 46, 26);
        voice.pan.setBounds (x + 66, 556, 180, 25);
        voice.pitch.setExplicitFocusOrder (8 + i * 4);
        voice.feedback.setExplicitFocusOrder (9 + i * 4);
        voice.level.setExplicitFocusOrder (10 + i * 4);
        voice.pan.setExplicitFocusOrder (11 + i * 4);
    }
    scaleLock.setBounds (28, 654, 180, 30);
    sync.setBounds (232, 654, 170, 30);
    stereo.setBounds (434, 654, 180, 30);
    panDetune.setBounds (28, 698, 180, 30);
    linkFeedback.setBounds (232, 698, 180, 30);
    linkLevel.setBounds (434, 698, 180, 30);
    dryEnabled.setBounds (28, 742, 180, 30);
    noiseLabel.setBounds (658, 648, 118, 22);
    detuneLabel.setBounds (796, 648, 118, 22);
    mixLabel.setBounds (934, 648, 118, 22);
    noise.setBounds (660, 675, 112, 108);
    detune.setBounds (798, 675, 112, 108);
    mix.setBounds (936, 675, 112, 108);
    scaleLock.setExplicitFocusOrder (20);
    sync.setExplicitFocusOrder (21);
    stereo.setExplicitFocusOrder (22);
    panDetune.setExplicitFocusOrder (23);
    linkFeedback.setExplicitFocusOrder (24);
    linkLevel.setExplicitFocusOrder (25);
    dryEnabled.setExplicitFocusOrder (26);
    noise.setExplicitFocusOrder (27);
    detune.setExplicitFocusOrder (28);
    mix.setExplicitFocusOrder (29);
    saturationPanel.setExplicitFocusOrder (30);
    saturationEnabled.setBounds (28, 830, 180, 30);
    saturationCurveLabel.setBounds (28, 870, 180, 22);
    saturationCurve.setBounds (28, 902, 112, 28);
    saturationClip.setBounds (148, 901, 80, 30);
    saturationDriveLabel.setBounds (234, 829, 118, 22);
    saturationCeilingLabel.setBounds (394, 829, 118, 22);
    saturationKneeLabel.setBounds (554, 829, 118, 22);
    saturationDrive.setBounds (238, 856, 112, 108);
    saturationCeiling.setBounds (398, 856, 112, 108);
    saturationKnee.setBounds (558, 856, 112, 108);
    saturationTransferLabel.setBounds (716, 824, 350, 22);
    saturationEnabled.setExplicitFocusOrder (31);
    saturationCurve.setExplicitFocusOrder (32);
    saturationClip.setExplicitFocusOrder (33);
    saturationDrive.setExplicitFocusOrder (34);
    saturationCeiling.setExplicitFocusOrder (35);
    saturationKnee.setExplicitFocusOrder (36);
}
