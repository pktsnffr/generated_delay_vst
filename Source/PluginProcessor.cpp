#include "PluginProcessor.h"
#include "PluginEditor.h"

// Stable parameter IDs allow automation and saved Live Sets to recall each voice.
juce::AudioProcessorValueTreeState::ParameterLayout TunedDelayAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const juce::StringArray roots { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    juce::StringArray scaleNames;
    for (const auto& scale : tuned_delay::scales)
        scaleNames.add(scale.name);
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "root", 1 }, "Root", roots, 0));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "octaveDown", 1 },
        "Octaves down", juce::NormalisableRange<float>(0.0f, 3.0f, 0.001f), 0.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "detune", 1 },
        "Detune step (%)", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "mix", 1 },
        "Wet mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.35f));

    for (int i = 0; i < 3; ++i)
    {
        const auto suffix = juce::String(i + 1);
        const auto prefix = "Delay " + suffix + " ";
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "pitch" + suffix, 1 },
            prefix + "pitch", juce::NormalisableRange<float>(36.0f, 96.0f, 1.0f), 60.0f + 7.0f * static_cast<float>(i)));
        layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "scale" + suffix, 1 },
            prefix + "scale", scaleNames, 0));
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "feedback" + suffix, 1 },
            prefix + "feedback", juce::NormalisableRange<float>(0.0f, 0.97f, 0.001f), 0.75f));
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "level" + suffix, 1 },
            prefix + "level", juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.65f));
    }
    return layout;
}

// Matched mono or stereo buses make the effect usable on audio and instrument tracks.
TunedDelayAudioProcessor::TunedDelayAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "GeneratedDelayState", createParameterLayout())
{
    root = parameters.getRawParameterValue("root");
    octaveDown = parameters.getRawParameterValue("octaveDown");
    detune = parameters.getRawParameterValue("detune");
    mix = parameters.getRawParameterValue("mix");
    for (size_t i = 0; i < voicePointers.size(); ++i)
    {
        const auto suffix = juce::String(static_cast<int>(i) + 1);
        voicePointers[i] = { parameters.getRawParameterValue("pitch" + suffix),
                             parameters.getRawParameterValue("scale" + suffix),
                             parameters.getRawParameterValue("feedback" + suffix),
                             parameters.getRawParameterValue("level" + suffix) };
    }
    setLatencySamples(0);
}

bool TunedDelayAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo())
        && output == layouts.getMainInputChannelSet();
}

// Allocate buffers only when the host prepares playback, never in processBlock.
void TunedDelayAudioProcessor::prepareToPlay(double sampleRate, int)
{
    engine.prepare(sampleRate);
    setLatencySamples(0);
}
void TunedDelayAudioProcessor::releaseResources() { engine.reset(); }
void TunedDelayAudioProcessor::reset() { engine.reset(); }

tuned_delay::Parameters TunedDelayAudioProcessor::readParameters() const noexcept
{
    tuned_delay::Parameters result;
    result.root = static_cast<int>(root->load());
    result.octaveDown = octaveDown->load();
    result.detunePercent = detune->load();
    result.mix = mix->load();
    for (size_t i = 0; i < voicePointers.size(); ++i)
    {
        const auto& source = voicePointers[i];
        result.voices[i] = { source.pitch->load(), static_cast<int>(source.scale->load()),
                             source.feedback->load(), source.level->load() };
    }
    return result;
}

// Host automation is sampled per block; the engine smooths audible changes per sample.
void TunedDelayAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int channel = getTotalNumInputChannels(); channel < buffer.getNumChannels(); ++channel)
        buffer.clear(channel, 0, buffer.getNumSamples());
    engine.process(buffer.getArrayOfWritePointers(), juce::jmin(2, getTotalNumInputChannels()),
                   buffer.getNumSamples(), readParameters());
}

// Only parameter state is persisted; audio history is transient and not serialized.
void TunedDelayAudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    const auto state = parameters.copyState();
    if (const auto xml = state.createXml())
        copyXmlToBinary(*xml, destination);
}
void TunedDelayAudioProcessor::setStateInformation(const void* data, int size)
{
    if (const auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(parameters.state.getType()))
            parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

// JUCE's VST3 wrapper calls this factory; Live receives the custom minimal editor.
juce::AudioProcessorEditor* TunedDelayAudioProcessor::createEditor()
{
    return new TunedDelayAudioProcessorEditor(*this);
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TunedDelayAudioProcessor(); }
