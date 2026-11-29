#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <limits>

namespace
{
// Mirroring suppresses only its own thread's notifications, preserving concurrent automation.
thread_local const TunedDelayAudioProcessor* mirroringProcessor = nullptr;
}

// Stable host IDs plus a versioned state keep the renamed product's automation identifiable.
juce::AudioProcessorValueTreeState::ParameterLayout TunedDelayAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto choice = [&layout](const char* id, const char* name, const juce::StringArray& values, int value)
    { layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{id, 1}, name, values, value)); };
    auto number = [&layout](const juce::String& id, const juce::String& name, float lo, float hi, float step, float value)
    { layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(lo, hi, step), value)); };
    auto toggle = [&layout](const char* id, const char* name, bool value)
    { layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id, 1}, name, value)); };
    juce::StringArray scaleNames;
    for (const auto& scale : tuned_delay::scales) scaleNames.add(scale.name);
    choice("root", "Root", {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 0);
    choice("scale", "Scale", scaleNames, 1);
    number("chord", "Chord", 0, 1, 0.001f, 0);
    number("octaveDown", "Octaves down", -1, 4, 0.001f, 0);
    choice("octaveMode", "Octave lock", {"Free", "Scale", "Octave"}, 0);
    number("detune", "Detune", 0, 5, 0.001f, 0);
    number("mix", "Wet mix", 0, 1, 0.001f, 0.5f);
    number("noise", "Pink noise", 0, 1, 0.001f, 0);
    toggle("scaleLock", "Scale lock", true);
    toggle("sync", "Sync", false);
    toggle("stereo", "Stereo", false);
    toggle("panDetune", "Pan to detune", false);
    toggle("dryEnabled", "Dry enabled", true);
    toggle("linkFeedback", "Link feedback", false);
    toggle("linkLevel", "Link levels", false);
    choice("midiMode", "MIDI mode", {"Off", "Root", "All delays"}, 0);
    for (int i = 1; i <= 3; ++i)
    {
        const auto suffix = juce::String(i), prefix = "Delay " + suffix + " ";
        number("pitch" + suffix, prefix + "pitch", -24, 24, 0.01f, 0);
        number("feedback" + suffix, prefix + "feedback", 0, 0.995f, 0.0001f, 0.9f);
        number("level" + suffix, prefix + "level", 0, 1, 0.001f, 0.8f);
        number("pan" + suffix, prefix + "pan", -1, 1, 0.001f, 0);
    }
    // Append new IDs so existing controls keep their original host ordering.
    toggle("saturationEnabled", "Saturation enabled", false);
    number("saturationDrive", "Saturation drive", 0, 36, 0.01f, 18);
    number("saturationCeiling", "Saturation headroom", 0, 24, 0.01f, 12);
    number("saturationKnee", "Saturation knee", 0, 1, 0.001f, 0.5f);
    choice("saturationCurve", "Saturation curve", {"Soft", "Tape", "Hard clip"}, 0);
    toggle("saturationClip", "Saturation clip", false);
    return layout;
}

// Matched mono/stereo audio and MIDI input allow use on audio tracks after an instrument.
TunedDelayAudioProcessor::TunedDelayAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "TimeSchismState", createParameterLayout())
{
    const auto raw = [this](const char* id) { return parameters.getRawParameterValue(id); };
    common = {raw("root"), raw("scale"), raw("chord"), raw("octaveDown"), raw("octaveMode"),
        raw("detune"), raw("mix"), raw("noise"), raw("scaleLock"), raw("sync"), raw("stereo"),
        raw("panDetune"), raw("dryEnabled"), raw("linkFeedback"), raw("linkLevel"), raw("midiMode"),
        raw("saturationEnabled"), raw("saturationDrive"), raw("saturationCeiling"), raw("saturationKnee"), raw("saturationCurve"), raw("saturationClip")};
    for (size_t i = 0; i < voicePointers.size(); ++i)
    {
        const auto suffix = juce::String(static_cast<int>(i) + 1);
        voicePointers[i] = {parameters.getRawParameterValue("pitch" + suffix), parameters.getRawParameterValue("feedback" + suffix),
            parameters.getRawParameterValue("level" + suffix), parameters.getRawParameterValue("pan" + suffix)};
        effectiveFeedback[i].store(voicePointers[i].feedback->load());
        effectiveLevel[i].store(voicePointers[i].level->load());
        feedbackParameters[i] = parameters.getParameter("feedback" + suffix);
        levelParameters[i] = parameters.getParameter("level" + suffix);
        feedbackParameters[i]->addListener(this);
        levelParameters[i]->addListener(this);
    }
    parameters.addParameterListener("linkFeedback", this);
    parameters.addParameterListener("linkLevel", this);
    parameters.state.setProperty("schemaVersion", 2, nullptr);
    setLatencySamples(0);
    startTimerHz(30);
}
TunedDelayAudioProcessor::~TunedDelayAudioProcessor()
{
    stopTimer();
    parameters.removeParameterListener("linkFeedback", this);
    parameters.removeParameterListener("linkLevel", this);
    for (int i = 1; i <= 3; ++i)
    {
        feedbackParameters[static_cast<size_t>(i - 1)]->removeListener(this);
        levelParameters[static_cast<size_t>(i - 1)]->removeListener(this);
    }
}
bool TunedDelayAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())
        && output == layouts.getMainInputChannelSet();
}

// Noise is continuous, and very high sample rates exceed VST3's signed finite-tail count.
double TunedDelayAudioProcessor::getTailLengthSeconds() const
{
    if ((common.noise != nullptr && common.noise->load() > 0.0f)
        || displaySampleRate.load() * 4800.0 > 2147483000.0)
        return std::numeric_limits<double>::infinity();
    return 4800.0;
}

// Only preparation allocates histories; reset also clears MIDI priority and sustain.
void TunedDelayAudioProcessor::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    displaySampleRate.store(std::isfinite(sampleRate) && sampleRate >= 8000.0 ? std::min(sampleRate, 768000.0) : 44100.0);
    clearMidi();
    setLatencySamples(0);
}
void TunedDelayAudioProcessor::releaseResources() { reset(); }
void TunedDelayAudioProcessor::reset() { engine.reset(); clearMidi(); }
void TunedDelayAudioProcessor::clearMidi() noexcept
{
    for (auto& channel : heldNotes) channel.fill({});
    sustain.fill(false); noteOrder = 0; activeMidiNote = -1; displayMidiNote.store(-1);
}
tuned_delay::Parameters TunedDelayAudioProcessor::readParameters() const noexcept
{
    tuned_delay::Parameters p;
    p.root = static_cast<int>(common.root->load()); p.scale = static_cast<int>(common.scale->load());
    p.chord = common.chord->load(); p.octaveDown = common.octaveDown->load();
    p.octaveMode = static_cast<int>(common.octaveMode->load()); p.detunePercent = common.detune->load();
    p.mix = common.mix->load(); p.noise = common.noise->load(); p.scaleLock = common.scaleLock->load() >= 0.5f;
    p.syncTimes = common.sync->load() >= 0.5f; p.stereo = common.stereo->load() >= 0.5f;
    p.panDetune = common.panDetune->load() >= 0.5f; p.dryEnabled = common.dryEnabled->load() >= 0.5f;
    p.linkFeedback = common.linkFeedback->load() >= 0.5f; p.linkLevel = common.linkLevel->load() >= 0.5f;
    p.midiMode = static_cast<int>(common.midiMode->load());
    p.saturationEnabled = common.saturationEnabled->load() >= 0.5f;
    p.saturationDrive = common.saturationDrive->load();
    p.saturationCeiling = common.saturationCeiling->load();
    p.saturationKnee = common.saturationKnee->load();
    p.saturationCurve = static_cast<int>(common.saturationCurve->load());
    p.saturationClip = common.saturationClip->load() >= 0.5f;
    for (size_t i = 0; i < voicePointers.size(); ++i)
    {
        const auto& v = voicePointers[i];
        p.voices[i] = {v.pitch->load(), effectiveFeedback[i].load(), effectiveLevel[i].load(), v.pan->load()};
    }
    return p;
}
tuned_delay::Parameters TunedDelayAudioProcessor::getDisplayParameters() const noexcept
{ auto p = readParameters(); p.midiNote = displayMidiNote.load(); return p; }

// Links take effect immediately in audio; GUI/host notifications run on the message thread.
void TunedDelayAudioProcessor::parameterChanged(const juce::String& id, float value)
{
    if (mirroringProcessor == this) return;
    if (id == "linkFeedback")
    {
        if (value >= 0.5f) { const auto v = effectiveFeedback[0].load(); for (auto& target : effectiveFeedback) target.store(v); }
        synchronizeParameterValues(true);
        feedbackDirty.store(true);
    }
    else if (id == "linkLevel")
    {
        if (value >= 0.5f) { const auto v = effectiveLevel[0].load(); for (auto& target : effectiveLevel) target.store(v); }
        synchronizeParameterValues(false);
        levelDirty.store(true);
    }
}

// Listen before APVTS's denormalized deduplication: repeated automation values are meaningful.
void TunedDelayAudioProcessor::parameterValueChanged(int parameterIndex, float normalized)
{
    if (mirroringProcessor == this) return;
    for (size_t i = 0; i < voicePointers.size(); ++i)
    {
        if (feedbackParameters[i]->getParameterIndex() == parameterIndex)
            updateLinkedValue(true, i, feedbackParameters[i]->convertFrom0to1(normalized));
        if (levelParameters[i]->getParameterIndex() == parameterIndex)
            updateLinkedValue(false, i, levelParameters[i]->convertFrom0to1(normalized));
    }
}
void TunedDelayAudioProcessor::updateLinkedValue(bool feedback, size_t voice, float value) noexcept
{
    auto& values = feedback ? effectiveFeedback : effectiveLevel;
    const auto linked = (feedback ? common.linkFeedback : common.linkLevel)->load() >= 0.5f;
    if (linked)
    {
        for (auto& target : values) target.store(value);
        synchronizeParameterValues(feedback);
    }
    else values[voice].store(value);
    (feedback ? feedbackDirty : levelDirty).store(true);
}
void TunedDelayAudioProcessor::synchronizeParameterValues(bool feedback) noexcept
{
    auto& values = feedback ? effectiveFeedback : effectiveLevel;
    const auto& controls = feedback ? feedbackParameters : levelParameters;
    // setValue updates each atomic parameter value without listeners or host callbacks.
    // This also prevents VST3 from rejecting a later edit as an unchanged stale value.
    for (size_t i = 0; i < controls.size(); ++i)
        controls[i]->setValue(controls[i]->convertTo0to1(values[i].load()));
}
void TunedDelayAudioProcessor::timerCallback()
{
    const auto* previous = mirroringProcessor;
    mirroringProcessor = this;
    const auto mirror = [this](const char* prefix, const std::array<std::atomic<float>, 3>& values)
    {
        for (int i = 1; i <= 3; ++i)
        {
            const auto value = values[static_cast<size_t>(i - 1)].load();
            if (auto* parameter = parameters.getParameter(juce::String(prefix) + juce::String(i)))
                if (std::abs(parameters.getRawParameterValue(juce::String(prefix) + juce::String(i))->load() - value) > 0.00001f
                    || std::abs(parameter->convertFrom0to1(parameter->getValue()) - value) > 0.00001f)
                {
                    parameter->beginChangeGesture();
                    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
                    parameter->endChangeGesture();
                }
        }
    };
    if (feedbackDirty.exchange(false)) mirror("feedback", effectiveFeedback);
    if (levelDirty.exchange(false)) mirror("level", effectiveLevel);
    mirroringProcessor = previous;
}

// Raw MIDI bytes avoid even temporary SysEx allocations in the real-time callback.
void TunedDelayAudioProcessor::refreshMidiPriority() noexcept
{
    std::uint64_t latest = 0; activeMidiNote = -1;
    for (const auto& channel : heldNotes)
        for (size_t n = 0; n < channel.size(); ++n)
            if ((channel[n].presses > 0 || channel[n].sustained) && channel[n].order > latest)
            { latest = channel[n].order; activeMidiNote = static_cast<int>(n); }
    displayMidiNote.store(activeMidiNote);
}
void TunedDelayAudioProcessor::handleMidi(const juce::uint8* data, int size) noexcept
{
    if (data == nullptr || size < 3) return;
    const auto status = data[0] & 0xf0;
    const auto channel = static_cast<size_t>(data[0] & 0x0f);
    const auto key = static_cast<size_t>(data[1] & 0x7f);
    const auto value = data[2] & 0x7f;
    auto& note = heldNotes[channel][key];
    if (status == 0x90 && value > 0)
    { ++note.presses; note.sustained = false; note.order = ++noteOrder; }
    else if (status == 0x80 || (status == 0x90 && value == 0))
    {
        if (note.presses > 0)
        {
            --note.presses;
            if (note.presses == 0) note.sustained = sustain[channel];
        }
    }
    else if (status == 0xb0 && key == 64)
    {
        sustain[channel] = value >= 64;
        if (!sustain[channel]) for (auto& held : heldNotes[channel]) if (held.presses == 0) held.sustained = false;
    }
    else if (status == 0xb0 && (key == 120 || key == 123))
    { heldNotes[channel].fill({}); sustain[channel] = false; }
    else return;
    refreshMidiPriority();
}

// Render each span before applying its event: MIDI cannot alter samples before its timestamp.
void TunedDelayAudioProcessor::renderRange(juce::AudioBuffer<float>& buffer, int start, int count, tuned_delay::Parameters& p) noexcept
{
    if (count <= 0) return;
    p.midiNote = activeMidiNote;
    float* channels[] {buffer.getWritePointer(0, start), buffer.getNumChannels() > 1 ? buffer.getWritePointer(1, start) : nullptr};
    engine.process(channels, juce::jmin(2, getTotalNumInputChannels()), count, p);
}
void TunedDelayAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, buffer.getNumSamples());
    if (buffer.getNumChannels() == 0) return;
    auto p = readParameters(); int position = 0;
    for (const auto metadata : midi)
    {
        const auto eventPosition = juce::jlimit(0, buffer.getNumSamples(), metadata.samplePosition);
        renderRange(buffer, position, eventPosition - position, p);
        handleMidi(metadata.data, metadata.numBytes);
        position = eventPosition;
    }
    renderRange(buffer, position, buffer.getNumSamples() - position, p);
    midi.clear();
}

// Save actual linked settings even if a headless host has not pumped the UI timer.
float TunedDelayAudioProcessor::stateValue(const juce::ValueTree& state, const juce::String& id, float fallback)
{
    for (const auto child : state) if (child["id"].toString() == id) return static_cast<float>(child.getProperty("value", fallback));
    return fallback;
}
void TunedDelayAudioProcessor::setStateValue(juce::ValueTree& state, const juce::String& id, float value)
{
    for (auto child : state) if (child["id"].toString() == id) { child.setProperty("value", value, nullptr); return; }
    juce::ValueTree child("PARAM"); child.setProperty("id", id, nullptr); child.setProperty("value", value, nullptr); state.appendChild(child, nullptr);
}
void TunedDelayAudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    auto state = parameters.copyState(); state.setProperty("schemaVersion", 2, nullptr);
    for (int i = 1; i <= 3; ++i)
    {
        setStateValue(state, "feedback" + juce::String(i), effectiveFeedback[static_cast<size_t>(i - 1)].load());
        setStateValue(state, "level" + juce::String(i), effectiveLevel[static_cast<size_t>(i - 1)].load());
    }
    if (const auto xml = state.createXml()) copyXmlToBinary(*xml, destination);
}
void TunedDelayAudioProcessor::resetLinkValues() noexcept
{
    for (size_t i = 0; i < voicePointers.size(); ++i)
    {
        effectiveFeedback[i].store(common.linkFeedback->load() >= 0.5f ? voicePointers[0].feedback->load() : voicePointers[i].feedback->load());
        effectiveLevel[i].store(common.linkLevel->load() >= 0.5f ? voicePointers[0].level->load() : voicePointers[i].level->load());
    }
    synchronizeParameterValues(true);
    synchronizeParameterValues(false);
    feedbackDirty.store(common.linkFeedback->load() >= 0.5f); levelDirty.store(common.linkLevel->load() >= 0.5f);
}
void TunedDelayAudioProcessor::setStateInformation(const void* data, int size)
{
    const auto xml = getXmlFromBinary(data, size);
    if (!xml || (!xml->hasTagName("TimeSchismState") && !xml->hasTagName("GeneratedDelayState"))) return;
    const auto incoming = juce::ValueTree::fromXml(*xml);
    if (!incoming.isValid()) return;
    const auto legacy = xml->hasTagName("GeneratedDelayState") || int(incoming.getProperty("schemaVersion", 1)) < 2;
    auto state = parameters.copyState();
    // Missing fields get current defaults, so old presets never inherit unrelated active controls.
    for (auto* parameter : getParameters())
        if (const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter))
            setStateValue(state, ranged->paramID, ranged->convertFrom0to1(ranged->getDefaultValue()));
    for (const auto child : incoming)
    {
        const auto id = child["id"].toString();
        if (parameters.getParameter(id) != nullptr) setStateValue(state, id, static_cast<float>(child.getProperty("value", 0.0f)));
    }
    if (legacy)
    {
        const auto root = juce::jlimit(0, 11, int(stateValue(incoming, "root", 0)));
        const auto scale = juce::jlimit(0, 16, int(stateValue(incoming, "scale1", 0)));
        setStateValue(state, "scale", static_cast<float>(scale));
        const auto chord = tuned_delay::chordNotes(root, scale, 0);
        for (int i = 0; i < 3; ++i)
        {
            const auto id = "pitch" + juce::String(i + 1);
            const auto previous = stateValue(incoming, id, 60.0f + 7.0f * static_cast<float>(i));
            setStateValue(state, id, juce::jlimit(-24.0f, 24.0f, previous - chord[static_cast<size_t>(i)]));
        }
    }
    state.setProperty("schemaVersion", 2, nullptr);
    parameters.replaceState(state); resetLinkValues();
}

// Keep the VST3 identity while exposing Time Schism and its custom editor to the host.
juce::AudioProcessorEditor* TunedDelayAudioProcessor::createEditor() { return new TunedDelayAudioProcessorEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TunedDelayAudioProcessor(); }
