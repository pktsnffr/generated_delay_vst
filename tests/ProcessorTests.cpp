#include "PluginProcessor.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace
{
// These checks remain enabled in Release, including when called by the Windows pipeline.
void require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float actual, float expected, float tolerance = 0.0002f)
{
    return std::abs(actual - expected) <= tolerance;
}

void set(TunedDelayAudioProcessor& processor, const juce::String& id, float value)
{
    auto* parameter = processor.parameters.getParameter(id);
    require(parameter != nullptr, "Missing parameter " + id.toStdString());
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

float raw(const TunedDelayAudioProcessor& processor, const juce::String& id)
{
    const auto* value = processor.parameters.getRawParameterValue(id);
    require(value != nullptr, "Missing raw parameter " + id.toStdString());
    return value->load();
}

void allFeedback(const TunedDelayAudioProcessor& processor, float expected, const char* message)
{
    for (const auto& voice : processor.getDisplayParameters().voices)
        require(near(voice.feedback, expected), message);
}

void allLevels(const TunedDelayAudioProcessor& processor, float expected, const char* message)
{
    for (const auto& voice : processor.getDisplayParameters().voices)
        require(near(voice.level, expected), message);
}

void saturationDefaults(const tuned_delay::Parameters& parameters, const char* message)
{
    require(!parameters.saturationEnabled && !parameters.saturationClip && near(parameters.saturationDrive, 18.0f)
            && near(parameters.saturationCeiling, 12.0f) && near(parameters.saturationKnee, 0.5f)
            && parameters.saturationCurve == 0, message);
}

// Linked controls must work in a headless/offline host without waiting for UI timer callbacks.
void testImmediateLinksAndUnlink()
{
    TunedDelayAudioProcessor processor;
    set(processor, "feedback1", 0.75f);
    set(processor, "feedback2", 0.65f);
    set(processor, "feedback3", 0.55f);
    set(processor, "linkFeedback", 1);
    allFeedback(processor, 0.75f, "Enabling feedback link adopts voice one's current setting");
    set(processor, "feedback3", 0.98f);
    allFeedback(processor, 0.98f, "Moving voice three immediately controls all linked feedback");
    // The host may send the exact pre-link raw value before the UI has mirrored it.
    set(processor, "feedback1", 0.75f);
    allFeedback(processor, 0.75f, "A same-as-stale-raw feedback edit still controls linked voices");
    set(processor, "feedback3", 0.98f);
    allFeedback(processor, 0.98f, "The linked feedback master follows the latest edited voice");

    set(processor, "level1", 0.1f);
    set(processor, "level2", 0.2f);
    set(processor, "level3", 0.3f);
    set(processor, "linkLevel", 1);
    allLevels(processor, 0.1f, "Enabling level link adopts voice one's setting");
    set(processor, "level2", 0.42f);
    allLevels(processor, 0.42f, "Moving voice two immediately controls all linked levels");

    // Releasing a link cannot resurrect stale pre-link values in an offline render.
    set(processor, "linkFeedback", 0);
    allFeedback(processor, 0.98f, "Unlink preserves the last common feedback without a message pump");
    set(processor, "feedback2", 0.65f);
    auto parameters = processor.getDisplayParameters();
    require(near(parameters.voices[0].feedback, 0.98f)
            && near(parameters.voices[1].feedback, 0.65f)
            && near(parameters.voices[2].feedback, 0.98f),
            "After unlink, an edit equal to the old raw feedback affects only that voice");
    set(processor, "linkLevel", 0);
    allLevels(processor, 0.42f, "Unlink preserves the last common level without a message pump");
    set(processor, "level2", 0.2f);
    parameters = processor.getDisplayParameters();
    require(near(parameters.voices[0].level, 0.42f)
            && near(parameters.voices[1].level, 0.2f)
            && near(parameters.voices[2].level, 0.42f),
            "After unlink, an edit equal to the old raw level affects only that voice");
    set(processor, "level1", 0.7f);
    parameters = processor.getDisplayParameters();
    require(near(parameters.voices[0].level, 0.7f)
            && near(parameters.voices[1].level, 0.2f)
            && near(parameters.voices[2].level, 0.42f),
            "After unlink, a level move affects only that voice");
}

// Serialization records effective linked settings, even if no editor was ever opened.
void testStateRoundTrip()
{
    TunedDelayAudioProcessor source, restored;
    set(source, "root", 9);
    set(source, "scale", 3);
    set(source, "chord", 0.62f);
    set(source, "octaveDown", -0.7f);
    set(source, "octaveMode", 1);
    set(source, "detune", 4.32f);
    set(source, "mix", 0.77f);
    set(source, "noise", 0.4f);
    set(source, "scaleLock", 0);
    set(source, "sync", 1);
    set(source, "stereo", 1);
    set(source, "panDetune", 1);
    set(source, "dryEnabled", 0);
    set(source, "midiMode", 2);
    set(source, "saturationEnabled", 1);
    set(source, "saturationClip", 1);
    set(source, "saturationDrive", 24);
    set(source, "saturationCeiling", 6);
    set(source, "saturationKnee", 0.8f);
    set(source, "saturationCurve", 2);
    set(source, "pitch1", -1.25f);
    set(source, "pitch2", 3.5f);
    set(source, "pitch3", 8.75f);
    set(source, "pan1", -0.73f);
    set(source, "pan2", 0.16f);
    set(source, "pan3", 0.83f);
    set(source, "linkFeedback", 1);
    set(source, "feedback3", 0.995f);
    set(source, "linkLevel", 1);
    set(source, "level2", 0.42f);

    juce::MemoryBlock data;
    source.getStateInformation(data);
    require(data.getSize() > 0, "State serialization produced bytes");
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize()));
    require(xml != nullptr && xml->hasTagName("TimeSchismState")
            && xml->getIntAttribute("schemaVersion") == 2, "State stores the versioned Time Schism schema");
    restored.setStateInformation(data.getData(), int(data.getSize()));
    for (auto* parameter : source.getParameters())
    {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
        require(ranged != nullptr, "All project parameters expose stable host IDs");
        if (ranged->paramID.startsWith("feedback") || ranged->paramID.startsWith("level"))
            continue;
        require(near(raw(restored, ranged->paramID), raw(source, ranged->paramID)),
                "State roundtrip preserved " + ranged->paramID.toStdString());
    }
    allFeedback(restored, 0.995f, "Restored feedback uses the saved linked value");
    allLevels(restored, 0.42f, "Restored levels use the saved linked value");
    for (int voice = 1; voice <= 3; ++voice)
    {
        require(near(raw(restored, "feedback" + juce::String(voice)), 0.995f),
                "Saved linked feedback updates every serialized voice");
        require(near(raw(restored, "level" + juce::String(voice)), 0.42f),
                "Saved linked level updates every serialized voice");
    }
    require(restored.getDisplayParameters().midiNote == -1, "Transient MIDI notes are not preset state");
    const auto restoredParameters = restored.getDisplayParameters();
    require(restoredParameters.saturationEnabled && restoredParameters.saturationClip
            && near(restoredParameters.saturationDrive, 24)
            && near(restoredParameters.saturationCeiling, 6) && near(restoredParameters.saturationKnee, 0.8f)
            && restoredParameters.saturationCurve == 2,
            "Restored saturation controls reach the processor's DSP-facing parameter snapshot");
}

void addLegacyValue(juce::ValueTree& state, const char* id, float value)
{
    juce::ValueTree parameter("PARAM");
    parameter.setProperty("id", id, nullptr);
    parameter.setProperty("value", value, nullptr);
    state.appendChild(parameter, nullptr);
}

// An old D-major preset maps absolute MIDI targets to the new chord-relative offsets once.
void testLegacyMigration()
{
    TunedDelayAudioProcessor processor;
    set(processor, "noise", 0.7f);
    set(processor, "stereo", 1);
    set(processor, "linkFeedback", 1);
    set(processor, "linkLevel", 1);
    set(processor, "sync", 1);
    set(processor, "chord", 1);
    set(processor, "octaveMode", 2);
    set(processor, "midiMode", 2);
    set(processor, "saturationEnabled", 1);
    set(processor, "saturationClip", 1);
    set(processor, "saturationDrive", 30);
    set(processor, "saturationCeiling", 4);
    set(processor, "saturationKnee", 0.9f);
    set(processor, "saturationCurve", 2);
    juce::ValueTree legacy("GeneratedDelayState");
    addLegacyValue(legacy, "root", 2);
    addLegacyValue(legacy, "scale1", 1);
    addLegacyValue(legacy, "scale2", 2);
    addLegacyValue(legacy, "scale3", 0);
    addLegacyValue(legacy, "pitch1", 62);
    addLegacyValue(legacy, "pitch2", 66);
    addLegacyValue(legacy, "pitch3", 69);
    addLegacyValue(legacy, "feedback1", 0.6f);
    addLegacyValue(legacy, "feedback2", 0.7f);
    addLegacyValue(legacy, "feedback3", 0.8f);
    addLegacyValue(legacy, "level1", 0.3f);
    addLegacyValue(legacy, "level2", 0.4f);
    addLegacyValue(legacy, "level3", 0.5f);
    addLegacyValue(legacy, "octaveDown", 2.375f);
    addLegacyValue(legacy, "detune", 0.8f);
    addLegacyValue(legacy, "mix", 0.64f);
    juce::MemoryBlock data;
    const auto xml = legacy.createXml();
    juce::AudioProcessor::copyXmlToBinary(*xml, data);
    processor.setStateInformation(data.getData(), int(data.getSize()));
    const auto parameters = processor.getDisplayParameters();
    require(parameters.root == 2 && parameters.scale == 1, "Legacy voice-one scale becomes the global scale");
    for (size_t voice = 0; voice < parameters.voices.size(); ++voice)
    {
        require(near(parameters.voices[voice].pitchOffset, 0), "Legacy chord notes migrate to zero offsets");
        require(near(parameters.voices[voice].feedback, 0.6f + 0.1f * float(voice))
                && near(parameters.voices[voice].level, 0.3f + 0.1f * float(voice)),
                "Legacy independent feedback and level values survive migration");
    }
    require(near(parameters.octaveDown, 2.375f) && near(parameters.detunePercent, 0.8f)
            && near(parameters.mix, 0.64f), "Legacy shared tuning and mix survive migration");
    require(parameters.noise == 0 && !parameters.stereo && !parameters.linkFeedback
            && !parameters.linkLevel && !parameters.syncTimes && parameters.chord == 0
            && parameters.octaveMode == 0 && parameters.midiMode == 0,
            "Legacy presets use defaults for new controls rather than inheriting current settings");
    saturationDefaults(parameters, "Legacy presets leave saturation off with factory curve settings");

    // A second save/load follows schema two and must not apply the MIDI-to-offset conversion again.
    processor.getStateInformation(data);
    TunedDelayAudioProcessor roundTrip;
    roundTrip.setStateInformation(data.getData(), int(data.getSize()));
    for (const auto& voice : roundTrip.getDisplayParameters().voices)
        require(near(voice.pitchOffset, 0), "Migrated presets do not migrate twice");
}

// Earlier Time Schism presets already use schema two but contain no saturation parameters.
void testExistingStateWithoutSaturation()
{
    TunedDelayAudioProcessor processor;
    set(processor, "root", 4);
    set(processor, "scale", 2);
    set(processor, "noise", 0.23f);
    set(processor, "saturationEnabled", 1);
    set(processor, "saturationClip", 1);
    set(processor, "saturationDrive", 36);
    set(processor, "saturationCeiling", 24);
    set(processor, "saturationKnee", 1);
    set(processor, "saturationCurve", 2);
    juce::MemoryBlock data;
    processor.getStateInformation(data);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), int(data.getSize()));
    require(xml != nullptr, "Current state can be decoded for an earlier-schema-two fixture");
    auto oldState = juce::ValueTree::fromXml(*xml);
    int removed = 0;
    for (int index = oldState.getNumChildren() - 1; index >= 0; --index)
    {
        if (oldState.getChild(index)["id"].toString().startsWith("saturation"))
        {
            oldState.removeChild(index, nullptr);
            ++removed;
        }
    }
    require(removed == 6, "Earlier Time Schism fixture omits exactly the six new saturation controls");
    const auto oldXml = oldState.createXml();
    juce::AudioProcessor::copyXmlToBinary(*oldXml, data);
    processor.setStateInformation(data.getData(), int(data.getSize()));
    const auto restored = processor.getDisplayParameters();
    saturationDefaults(restored, "Existing Time Schism presets do not inherit an active saturation effect");
    require(restored.root == 4 && restored.scale == 2 && near(restored.noise, 0.23f),
            "Adding saturation does not alter existing saved musical and noise controls");
}

// Feed actual JUCE MIDI buffers to cover channel priority, pedal state, and consumed input.
void midi(TunedDelayAudioProcessor& processor, std::initializer_list<juce::MidiMessage> messages)
{
    juce::AudioBuffer<float> audio(2, 256);
    audio.clear();
    juce::MidiBuffer input;
    int position = 0;
    for (const auto& message : messages)
    {
        input.addEvent(message, position);
        position += 17;
    }
    processor.processBlock(audio, input);
    require(input.isEmpty(), "The effect consumes input MIDI without forwarding it");
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
            require(std::isfinite(audio.getSample(channel, sample)), "MIDI rendering produces finite audio");
}

void expectMidi(const TunedDelayAudioProcessor& processor, int note, const char* message)
{
    require(processor.getDisplayParameters().midiNote == note, message);
}

void testMidiPriorityAndModes()
{
    using juce::MidiMessage;
    TunedDelayAudioProcessor processor;
    processor.prepareToPlay(48000, 256);
    set(processor, "midiMode", 1);
    midi(processor, {MidiMessage::noteOn(1, 60, juce::uint8(100)),
                     MidiMessage::noteOn(2, 67, juce::uint8(100)),
                     MidiMessage::noteOn(1, 63, juce::uint8(100))});
    expectMidi(processor, 63, "Latest held note wins across MIDI channels");
    require(tuned_delay::rootForParameters(processor.getDisplayParameters()) == 3,
            "Root mode derives the chord key from the incoming pitch class");
    midi(processor, {MidiMessage::noteOff(1, 63)});
    expectMidi(processor, 67, "Releasing the newest note returns to the previous held note");
    midi(processor, {MidiMessage::noteOff(2, 67), MidiMessage::noteOff(2, 60)});
    expectMidi(processor, 60, "A note-off on another channel cannot release the held note");
    midi(processor, {MidiMessage::controllerEvent(1, 64, 127), MidiMessage::noteOff(1, 60)});
    expectMidi(processor, 60, "Sustain pedal holds the released note");
    midi(processor, {MidiMessage::controllerEvent(2, 123, 0)});
    expectMidi(processor, 60, "All-notes-off applies only to its MIDI channel");
    midi(processor, {MidiMessage::controllerEvent(1, 64, 0)});
    expectMidi(processor, -1, "Releasing sustain clears the unheld note");

    midi(processor, {MidiMessage::noteOn(1, 45, juce::uint8(100)),
                     MidiMessage::noteOn(2, 64, juce::uint8(100))});
    midi(processor, {MidiMessage::controllerEvent(2, 123, 0)});
    expectMidi(processor, 45, "Channel all-notes-off falls back to another channel's held note");
    midi(processor, {MidiMessage::controllerEvent(1, 120, 0)});
    expectMidi(processor, -1, "All-sound-off clears that channel's held and sustained notes");

    midi(processor, {MidiMessage::noteOn(1, 60, juce::uint8(100)), MidiMessage::noteOn(1, 60, juce::uint8(100)),
                     MidiMessage::noteOff(1, 60)});
    expectMidi(processor, 60, "Repeated same-note presses require corresponding releases");
    midi(processor, {MidiMessage::noteOff(1, 60)});
    expectMidi(processor, -1, "Final repeated-note release clears priority");
    midi(processor, {MidiMessage::controllerEvent(1, 64, 127), MidiMessage::noteOff(1, 60)});
    expectMidi(processor, -1, "A stale unmatched note-off cannot resurrect an old note under sustain");
    midi(processor, {MidiMessage::controllerEvent(1, 64, 0)});

    set(processor, "root", 5);
    set(processor, "midiMode", 0);
    midi(processor, {MidiMessage::noteOn(1, 73, juce::uint8(100))});
    auto parameters = processor.getDisplayParameters();
    require(tuned_delay::rootForParameters(parameters) == 5,
            "MIDI Off mode leaves the manual key in control");
    set(processor, "midiMode", 2);
    parameters = processor.getDisplayParameters();
    for (int voice = 0; voice < 3; ++voice)
        require(near(tuned_delay::baseMidiForVoice(parameters, voice), 73),
                "All-delays MIDI mode tunes all three voices to the received note");
    processor.reset();
    expectMidi(processor, -1, "Host reset clears held MIDI priority and pedal state");
}

// The chord display button must voice the chosen key, not reset the instrument to C major.
juce::Component* findComponent(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findComponent(*child, id))
            return found;
    return nullptr;
}

void testCurrentChordButton()
{
    TunedDelayAudioProcessor processor;
    set(processor, "root", 7);
    set(processor, "scale", 2);
    set(processor, "chord", 0.5f);
    set(processor, "pitch1", -3);
    set(processor, "pitch2", 5);
    set(processor, "pitch3", 9);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    require(editor != nullptr, "Processor supplies its custom editor");
    auto* button = dynamic_cast<juce::TextButton*>(findComponent(*editor, "chordReset"));
    require(button != nullptr && bool(button->onClick), "The current chord control exposes its action");
    button->onClick();
    const auto parameters = processor.getDisplayParameters();
    require(parameters.root == 7 && parameters.scale == 2 && near(parameters.chord, 0.5f),
            "Voicing a chord preserves the active root, global scale, and degree");
    for (const auto& voice : parameters.voices)
        require(near(voice.pitchOffset, 0), "Voicing the selected chord clears independent voice offsets");
}

// Opening the extra section changes the window, while its controls automate real DSP parameters.
void testSaturationPanel()
{
    TunedDelayAudioProcessor processor;
    set(processor, "saturationDrive", 9.5f);
    set(processor, "saturationCeiling", 20);
    set(processor, "saturationKnee", 0.23f);
    set(processor, "saturationCurve", 1);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    require(editor != nullptr && editor->getWidth() == 1100 && editor->getHeight() == 820,
            "The saturation section starts collapsed at the original window size");
    auto* panel = dynamic_cast<juce::TextButton*>(findComponent(*editor, "saturationPanel"));
    require(panel != nullptr && bool(panel->onClick), "Saturation section has a working disclosure button");
    for (const auto* id : {"saturationEnabled", "saturationClip", "saturationDrive", "saturationCeiling", "saturationKnee", "saturationCurve"})
    {
        const auto* control = findComponent(*editor, id);
        require(control != nullptr && !control->isVisible(), "Collapsed saturation controls are hidden");
    }
    panel->onClick();
    require(editor->getWidth() == 1100 && editor->getHeight() == 1000,
            "Opening saturation reveals a full-height 1100 by 1000 editor");
    for (const auto* id : {"saturationEnabled", "saturationClip", "saturationDrive", "saturationCeiling", "saturationKnee", "saturationCurve"})
        require(findComponent(*editor, id)->isVisible(), "Opening saturation reveals every control");
    auto parameters = processor.getDisplayParameters();
    require(!parameters.saturationEnabled && !parameters.saturationClip && near(parameters.saturationDrive, 9.5f)
            && near(parameters.saturationCeiling, 20) && near(parameters.saturationKnee, 0.23f)
            && parameters.saturationCurve == 1, "Showing saturation neither enables nor resets the effect");

    auto* drive = dynamic_cast<juce::Slider*>(findComponent(*editor, "saturationDrive"));
    auto* curve = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "saturationCurve"));
    auto* enabled = dynamic_cast<juce::Button*>(findComponent(*editor, "saturationEnabled"));
    auto* clip = dynamic_cast<juce::Button*>(findComponent(*editor, "saturationClip"));
    require(drive != nullptr && curve != nullptr && enabled != nullptr && clip != nullptr,
            "Saturation exposes its attached dial, curve menu, enable switch, and independent clip switch");
    drive->setValue(12.5, juce::sendNotificationSync);
    curve->setSelectedId(3, juce::sendNotificationSync);
    enabled->setToggleState(true, juce::sendNotificationSync);
    parameters = processor.getDisplayParameters();
    require(parameters.saturationEnabled && near(parameters.saturationDrive, 12.5f)
            && parameters.saturationCurve == 2, "Saturation GUI controls update their host parameters");
    curve->setSelectedId(2, juce::sendNotificationSync);
    clip->setToggleState(true, juce::sendNotificationSync);
    parameters = processor.getDisplayParameters();
    require(parameters.saturationClip && parameters.saturationCurve == 1,
            "Enabling internal clipping preserves the selected Tape curve");
    clip->setToggleState(false, juce::sendNotificationSync);
    parameters = processor.getDisplayParameters();
    require(!parameters.saturationClip && parameters.saturationCurve == 1,
            "Disabling internal clipping restores the selected Tape curve");
    clip->setToggleState(true, juce::sendNotificationSync);
    panel->onClick();
    require(editor->getWidth() == 1100 && editor->getHeight() == 820,
            "Closing saturation restores the original editor height");
    require(!drive->isVisible() && !curve->isVisible() && !enabled->isVisible() && !clip->isVisible(),
            "Closing saturation hides its controls");
    parameters = processor.getDisplayParameters();
    require(parameters.saturationEnabled && parameters.saturationClip && near(parameters.saturationDrive, 12.5f)
            && parameters.saturationCurve == 1, "Collapsing saturation preserves the active sound");
}

// An explicit development-only snapshot mode renders the real editor without changing tests.
void writeEditorSnapshot(const juce::String& path)
{
    TunedDelayAudioProcessor processor;
    set(processor, "stereo", 1);
    set(processor, "saturationEnabled", 1);
    set(processor, "saturationClip", 0);
    set(processor, "saturationDrive", 24);
    set(processor, "saturationCeiling", 6);
    set(processor, "saturationKnee", 0.5f);
    set(processor, "saturationCurve", 0);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    require(editor != nullptr, "Snapshot requires the real plug-in editor");
    auto* panel = dynamic_cast<juce::TextButton*>(findComponent(*editor, "saturationPanel"));
    require(panel != nullptr && bool(panel->onClick), "Snapshot can open the real saturation section");
    panel->onClick();
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true);
    require(image.isValid(), "Editor snapshot contains pixels");
    juce::File destination(path);
    require(destination.getParentDirectory().createDirectory().wasOk(), "Snapshot directory is writable");
    juce::FileOutputStream stream(destination);
    require(stream.openedOk(), "Snapshot file is writable");
    stream.setPosition(0);
    require(stream.truncate().wasOk(), "Snapshot file can be truncated");
    juce::PNGImageFormat png;
    require(png.writeImageToStream(image, stream), "Actual editor snapshot encodes as PNG");
    std::cout << "Saved actual editor snapshot: " << destination.getFullPathName() << '\n';
}
} // namespace

// Run processor-level behavior separately from the pure DSP and exported VST3 tests.
int main(int argc, char** argv)
{
    try
    {
        juce::ScopedJuceInitialiser_GUI initialiser;
        if (argc == 3 && std::string(argv[1]) == "--snapshot")
        {
            writeEditorSnapshot(juce::String::fromUTF8(argv[2]));
            return EXIT_SUCCESS;
        }
        require(argc == 1, "Usage: ProcessorTests [--snapshot /absolute/path/editor.png]");
        testImmediateLinksAndUnlink();
        testStateRoundTrip();
        testLegacyMigration();
        testExistingStateWithoutSaturation();
        testMidiPriorityAndModes();
        testCurrentChordButton();
        testSaturationPanel();
        std::cout << "PASS: immediate links/unlink, versioned and legacy state, saturation compatibility/panel, MIDI priority/modes, current chord GUI action\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
