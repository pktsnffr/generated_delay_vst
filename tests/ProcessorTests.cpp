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

    // A second save/load follows schema two and must not apply the MIDI-to-offset conversion again.
    processor.getStateInformation(data);
    TunedDelayAudioProcessor roundTrip;
    roundTrip.setStateInformation(data.getData(), int(data.getSize()));
    for (const auto& voice : roundTrip.getDisplayParameters().voices)
        require(near(voice.pitchOffset, 0), "Migrated presets do not migrate twice");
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

// An explicit development-only snapshot mode renders the real editor without changing tests.
void writeEditorSnapshot(const juce::String& path)
{
    TunedDelayAudioProcessor processor;
    set(processor, "stereo", 1);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
    require(editor != nullptr, "Snapshot requires the real plug-in editor");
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
        testMidiPriorityAndModes();
        testCurrentChordButton();
        std::cout << "PASS: immediate links/unlink, versioned and legacy state, MIDI priority/modes, current chord GUI action\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
