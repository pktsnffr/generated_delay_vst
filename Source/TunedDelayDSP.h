#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace tuned_delay
{
// Scale intervals are relative to the selected root; MIDI note 60 is middle C.
struct Scale
{
    const char* name;
    std::uint16_t mask;
};

constexpr std::uint16_t scaleMask(std::initializer_list<int> intervals)
{
    std::uint16_t result = 0;
    for (const auto interval : intervals)
        result = static_cast<std::uint16_t>(result | (1u << interval));
    return result;
}

inline constexpr std::array<Scale, 17> scales {{
    { "Chromatic",             scaleMask({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }) },
    { "Major (Ionian)",        scaleMask({ 0, 2, 4, 5, 7, 9, 11 }) },
    { "Natural Minor (Aeolian)", scaleMask({ 0, 2, 3, 5, 7, 8, 10 }) },
    { "Harmonic Minor",        scaleMask({ 0, 2, 3, 5, 7, 8, 11 }) },
    { "Melodic Minor (ascending)", scaleMask({ 0, 2, 3, 5, 7, 9, 11 }) },
    { "Major Pentatonic",      scaleMask({ 0, 2, 4, 7, 9 }) },
    { "Minor Pentatonic",      scaleMask({ 0, 3, 5, 7, 10 }) },
    { "Blues",                 scaleMask({ 0, 3, 5, 6, 7, 10 }) },
    { "Dorian",                scaleMask({ 0, 2, 3, 5, 7, 9, 10 }) },
    { "Phrygian",              scaleMask({ 0, 1, 3, 5, 7, 8, 10 }) },
    { "Lydian",                scaleMask({ 0, 2, 4, 6, 7, 9, 11 }) },
    { "Mixolydian",            scaleMask({ 0, 2, 4, 5, 7, 9, 10 }) },
    { "Locrian",               scaleMask({ 0, 1, 3, 5, 6, 8, 10 }) },
    { "Whole Tone",            scaleMask({ 0, 2, 4, 6, 8, 10 }) },
    { "Diminished (half-whole)", scaleMask({ 0, 1, 3, 4, 6, 7, 9, 10 }) },
    { "Diminished (whole-half)", scaleMask({ 0, 2, 3, 5, 6, 8, 9, 11 }) },
    { "Harmonic Major",        scaleMask({ 0, 2, 4, 5, 7, 8, 11 }) }
}};

inline float finiteOr(float value, float fallback) noexcept
{
    return std::isfinite(value) ? value : fallback;
}

// Search actual scale notes so gaps, root transposition and ties behave predictably.
inline int quantizeMidi(float midi, int root, int scale) noexcept
{
    const auto requested = std::clamp(finiteOr(midi, 60.0f), 0.0f, 127.0f);
    const auto rootClass = ((root % 12) + 12) % 12;
    const auto mask = scales[static_cast<std::size_t>(std::clamp(scale, 0, int(scales.size()) - 1))].mask;
    auto bestNote = 0;
    auto bestDistance = 128.0f;
    for (int note = 0; note <= 127; ++note)
    {
        const auto interval = (note - rootClass + 132) % 12;
        if ((mask & (1u << interval)) == 0)
            continue;
        const auto distance = std::abs(float(note) - requested);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestNote = note;
        }
    }
    return bestNote;
}

// Fractional octaves are applied after scale snapping; detune is a playback-speed ratio.
inline double frequencyForVoice(float midi, int root, int scale, float octaveDown,
                                float detunePercent, int voice) noexcept
{
    const auto note = quantizeMidi(std::clamp(finiteOr(midi, 60.0f), 36.0f, 96.0f), root, scale);
    const auto octaves = std::clamp(finiteOr(octaveDown, 0.0f), 0.0f, 3.0f);
    const auto detune = std::clamp(finiteOr(detunePercent, 0.0f), 0.0f, 1.0f);
    return 440.0 * std::exp2((double(note) - 69.0) / 12.0 - double(octaves))
           * (1.0 + double(std::clamp(voice, 0, 2)) * double(detune) / 100.0);
}

// Each voice has the same controls and processing; only its settings differ.
struct VoiceParameters
{
    float midi = 60.0f;
    int scale = 0;
    float feedback = 0.75f;
    float level = 0.5f;
};

struct Parameters
{
    int root = 0;
    float octaveDown = 0.0f;
    float detunePercent = 0.1f;
    float mix = 0.5f;
    std::array<VoiceParameters, 3> voices {};
};

class Engine
{
public:
    // Allocate only during host preparation; process() never resizes or allocates.
    void prepare(double sampleRate)
    {
        sampleRate_ = std::isfinite(sampleRate) && sampleRate >= 8000.0
                          ? std::min(sampleRate, 768000.0) : 44100.0;
        const auto capacity = static_cast<std::size_t>(std::ceil(sampleRate_ * 0.5)) + 4;
        for (auto& voice : voices_)
            for (auto& channel : voice.channels)
                channel.buffer.assign(capacity, 0.0f);
        smoothing_ = 1.0 - std::exp(-1.0 / (0.02 * sampleRate_));
        prepared_ = true;
        reset();
    }

    // Clear delay tails when the host resets playback without reallocating storage.
    void reset() noexcept
    {
        for (auto& voice : voices_)
        {
            voice.position = 0;
            for (auto& channel : voice.channels)
            {
                std::fill(channel.buffer.begin(), channel.buffer.end(), 0.0f);
                channel.lowpass = 0.0;
            }
        }
        initialized_ = false;
    }

    // Three parallel short comb delays resonate at the selected musical frequencies.
    // The input's dry path has no lookahead; stereo histories remain independent.
    void process(float* const* channels, int numChannels, int numSamples,
                 const Parameters& parameters) noexcept
    {
        if (!prepared_ || channels == nullptr || numChannels <= 0 || numSamples <= 0)
            return;
        numChannels = std::min(numChannels, 2);
        std::array<Target, 3> targets {};
        for (std::size_t v = 0; v < voices_.size(); ++v)
        {
            const auto& settings = parameters.voices[v];
            const auto frequency = frequencyForVoice(settings.midi, parameters.root, settings.scale,
                                                      parameters.octaveDown, parameters.detunePercent, int(v));
            targets[v] = { compensatedDelay(frequency),
                           std::clamp(double(finiteOr(settings.feedback, 0.0f)), 0.0, 0.97),
                           std::clamp(double(finiteOr(settings.level, 0.0f)), 0.0, 1.0) };
        }
        const auto targetMix = std::clamp(double(finiteOr(parameters.mix, 0.0f)), 0.0, 1.0);

        // Start on the requested note; smooth subsequent automation over 20 ms.
        if (!initialized_)
        {
            for (std::size_t v = 0; v < voices_.size(); ++v)
                voices_[v].current = targets[v];
            mix_ = targetMix;
            initialized_ = true;
        }

        for (int sample = 0; sample < numSamples; ++sample)
        {
            std::array<float, 2> dry {};
            std::array<double, 2> wet {};
            for (int channel = 0; channel < numChannels; ++channel)
                dry[std::size_t(channel)] = channels[channel][sample];

            for (std::size_t v = 0; v < voices_.size(); ++v)
            {
                auto& voice = voices_[v];
                smooth(voice.current.delay, targets[v].delay);
                smooth(voice.current.feedback, targets[v].feedback);
                smooth(voice.current.level, targets[v].level);
                const auto integerDelay = static_cast<std::size_t>(voice.current.delay);
                const auto fraction = voice.current.delay - double(integerDelay);
                const auto capacity = voice.channels[0].buffer.size();
                const auto newer = (voice.position + capacity - integerDelay) % capacity;
                const auto older = (newer + capacity - 1) % capacity;

                // Interpolation and a gentle low-pass damp high-frequency repeats.
                // The target delay compensates both filters' phase at the fundamental.
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto& state = voice.channels[std::size_t(channel)];
                    const auto delayed = double(state.buffer[newer])
                                         + fraction * (double(state.buffer[older]) - double(state.buffer[newer]));
                    state.lowpass = zap((1.0 - dampingPole) * delayed + dampingPole * state.lowpass);
                    // Normalize excitation so sustained resonant input does not gain 1/(1-feedback).
                    state.buffer[voice.position] = float(zap((1.0 - voice.current.feedback)
                                                            * double(dry[std::size_t(channel)])
                                                            + voice.current.feedback * state.lowpass));
                    wet[std::size_t(channel)] += state.lowpass * voice.current.level / 3.0;
                }
                voice.position = (voice.position + 1) % capacity;
            }

            // Normalize the parallel wet sum; preserve an exact unity-gain dry setting.
            smooth(mix_, targetMix);
            for (int channel = 0; channel < numChannels; ++channel)
                channels[channel][sample] = float(double(dry[std::size_t(channel)])
                    + mix_ * (wet[std::size_t(channel)] - double(dry[std::size_t(channel)])));
        }
    }

private:
    struct Target { double delay = 100.0, feedback = 0.0, level = 0.0; };
    struct Channel { std::vector<float> buffer; double lowpass = 0.0; };
    struct Voice
    {
        std::array<Channel, 2> channels;
        std::size_t position = 0;
        Target current;
    };

    // Remove denormals without altering audible samples or clipping the dry path.
    static double zap(double value) noexcept { return std::abs(value) < 1.0e-20 ? 0.0 : value; }
    void smooth(double& value, double target) const noexcept
    {
        value += smoothing_ * (target - value);
        if (std::abs(target - value) < 1.0e-12)
            value = target;
    }

    // Solve the fractional tap's phase rather than assuming it is an ideal delay.
    // This cancels the feedback low-pass phase at the note and avoids tuning drift.
    double compensatedDelay(double frequency) const noexcept
    {
        constexpr auto pi = 3.14159265358979323846;
        frequency = std::clamp(frequency, 2.1, sampleRate_ * 0.2);
        const auto omega = 2.0 * pi * frequency / sampleRate_;
        const auto dampingPhase = std::atan2(dampingPole * std::sin(omega),
                                             1.0 - dampingPole * std::cos(omega));
        const auto desired = sampleRate_ / frequency - dampingPhase / omega;
        const auto whole = std::floor(desired);
        const auto phase = (desired - whole) * omega;
        const auto a = std::sin(phase);
        const auto b = std::sin(omega - phase);
        return std::clamp(whole + a / (a + b), 2.0,
                          double(voices_[0].channels[0].buffer.size() - 3));
    }

    // A 0.35*sample-rate one-pole cutoff gently reduces feedback brightness.
    static constexpr double dampingPole = 0.11090127836419524;
    std::array<Voice, 3> voices_;
    double sampleRate_ = 44100.0;
    double smoothing_ = 0.001;
    double mix_ = 0.5;
    bool prepared_ = false;
    bool initialized_ = false;
};
} // namespace tuned_delay
