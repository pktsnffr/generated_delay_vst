#pragma once

#include "MusicTheory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tuned_delay
{
// Deterministic Kellet pink noise: filtering white noise gives approximately -3 dB/octave.
// The bounded output establishes a fixed peak reference before the separate source gain.
class PinkNoise
{
public:
    void reset() noexcept
    {
        seed_ = 0x9e3779b9u;
        history_.fill(0.0);
    }

    double nextSample() noexcept
    {
        seed_ ^= seed_ << 13;
        seed_ ^= seed_ >> 17;
        seed_ ^= seed_ << 5;
        const auto white = double(seed_) * (2.0 / 4294967295.0) - 1.0;
        history_[0] = 0.99886 * history_[0] + white * 0.0555179;
        history_[1] = 0.99332 * history_[1] + white * 0.0750759;
        history_[2] = 0.96900 * history_[2] + white * 0.1538520;
        history_[3] = 0.86650 * history_[3] + white * 0.3104856;
        history_[4] = 0.55000 * history_[4] + white * 0.5329522;
        history_[5] = -0.7616 * history_[5] - white * 0.0168980;
        const auto pink = history_[0] + history_[1] + history_[2] + history_[3]
                          + history_[4] + history_[5] + history_[6] + white * 0.5362;
        history_[6] = white * 0.115926;
        return std::clamp(pink * 0.11, -1.0, 1.0);
    }

private:
    std::array<double, 7> history_ {};
    std::uint32_t seed_ = 0x9e3779b9u;
};

// OFF freezes generation; positive amounts rise from inaudible -96 dB to unity.
// Unity is the bounded source's 0 dBFS peak ceiling, not a promise of constant peaks.
inline double noiseGainForAmount(float amount) noexcept
{
    const auto normalized = std::clamp(std::isfinite(amount) ? double(amount) : 0.0, 0.0, 1.0);
    return normalized > 0.0 ? std::pow(10.0, (-96.0 + 96.0 * normalized) / 20.0) : 0.0;
}

// Shared with the transfer graph: these gains apply only to the optional internal stage.
inline double saturationDriveGain(float decibels) noexcept
{
    return std::pow(10.0, double(std::clamp(finiteOr(decibels, 18.0f), 0.0f, 36.0f)) / 20.0);
}

inline double saturationCeilingGain(float decibels) noexcept
{
    return std::pow(10.0, double(std::clamp(finiteOr(decibels, 12.0f), 0.0f, 24.0f)) / 20.0);
}

// Odd, monotonic write-stage curves have slope <= 1, so drive cannot increase loop gain.
// The graph passes an already-driven input here; drive/makeup are deliberately separate.
// These memoryless curves are not oversampled and can alias when driven hard.
inline double intermediateSaturation(double value, int curve, double ceilingGain, double knee) noexcept
{
    constexpr auto halfPi = 1.57079632679489661923;
    constexpr auto maximumCeiling = 15.848931924611134; // +24 dB internal headroom.
    const auto ceiling = std::clamp(std::isfinite(ceilingGain) ? ceilingGain : 1.0, 1.0, maximumCeiling);
    const auto fraction = std::clamp(std::isfinite(knee) ? knee : 0.5, 0.0, 1.0);
    if (std::isnan(value))
        return 0.0;
    const auto magnitude = std::abs(value);
    const auto start = fraction * ceiling;
    if (curve == 2 || fraction >= 1.0)
        return std::clamp(value, -ceiling, ceiling);
    if (magnitude <= start)
        return value;
    const auto remaining = ceiling - start;
    const auto excess = (magnitude - start) / remaining;
    const auto shaped = curve == 1 ? std::atan(halfPi * excess) / halfPi : std::tanh(excess);
    return std::copysign(start + remaining * shaped, value);
}

class Engine
{
public:
    // Allocate outside the callback; 2.1 seconds also covers MIDI 0 lowered four octaves.
    void prepare(double sampleRate)
    {
        sampleRate_ = std::isfinite(sampleRate) && sampleRate >= 8000.0
                          ? std::min(sampleRate, 768000.0) : 44100.0;
        const auto capacity = static_cast<std::size_t>(std::ceil(sampleRate_ * 2.1)) + 4;
        for (auto& voice : voices_)
            for (auto& channel : voice.channels)
                channel.buffer.assign(capacity, 0.0f);
        smoothing_ = 1.0 - std::exp(-1.0 / (0.02 * sampleRate_));
        for (std::size_t bin = 0; bin < spectralCosines_.size(); ++bin)
            spectralCosines_[bin] = std::cos(2.0 * halfPi * (double(bin) + 0.5)
                                             / double(spectralCosines_.size()));
        prepared_ = true;
        reset();
    }

    // Reset resonator tails and deterministic noise together without reallocating storage.
    void reset() noexcept
    {
        for (auto& voice : voices_)
            for (auto& channel : voice.channels)
            {
                std::fill(channel.buffer.begin(), channel.buffer.end(), 0.0f);
                channel.lowpass = 0.0;
            }
        position_ = 0;
        pink_.reset();
        noiseGain_ = 0.0;
        lastNoise_ = 0.0;
        initialized_ = false;
    }

    // Three parallel musical comb delays share one write clock and no lookahead latency.
    // Frequency selection (chord/key/MIDI/locks/sync/detune) has one source in MusicTheory.h.
    void process(float* const* channels, int numChannels, int numSamples,
                 const Parameters& parameters) noexcept
    {
        if (!prepared_ || channels == nullptr || numChannels <= 0 || numSamples <= 0)
            return;
        numChannels = std::min(numChannels, 2);
        std::array<Target, 3> targets {};
        int activeVoices = 0;
        const auto detune = bounded(parameters.detunePercent, 0.0, 5.0, 0.0);
        for (std::size_t v = 0; v < voices_.size(); ++v)
        {
            const auto& voice = parameters.voices[v];
            const auto& feedbackSource = parameters.voices[parameters.linkFeedback ? 0 : v];
            const auto& levelSource = parameters.voices[parameters.linkLevel ? 0 : v];
            const auto pan = !parameters.stereo ? 0.0
                : parameters.panDetune ? (double(v) - 1.0) * detune / 5.0
                                       : bounded(voice.pan, -1.0, 1.0, 0.0);
            targets[v] = { compensatedDelay(frequencyForVoice(parameters, int(v))),
                           bounded(feedbackSource.feedback, 0.0, 0.995, 0.0),
                           bounded(levelSource.level, 0.0, 1.0, 0.0), pan };
            targets[v].excitation = normalizedExcitation(targets[v].delay, targets[v].feedback);
            if (targets[v].level > 0.0)
                ++activeVoices;
        }
        const auto targetMix = bounded(parameters.mix, 0.0, 1.0, 0.5);
        const auto targetDry = parameters.dryEnabled ? 1.0 : 0.0;
        const auto targetNormalization = 1.0 / std::sqrt(double(std::max(1, activeVoices)));
        const auto noiseControl = bounded(parameters.noise, 0.0, 1.0, 0.0);
        // The positive knob range spans -96..0 dB; its zero position is exactly OFF.
        const auto targetNoiseGain = noiseGainForAmount(float(noiseControl));
        const auto targetSaturation = parameters.saturationEnabled ? 1.0 : 0.0;
        const auto targetDrive = saturationDriveGain(parameters.saturationDrive);
        const auto targetCeiling = saturationCeilingGain(parameters.saturationCeiling);
        const auto targetKnee = bounded(parameters.saturationKnee, 0.0, 1.0, 0.5);
        const auto targetCurve = parameters.saturationClip ? 2 : std::clamp(parameters.saturationCurve, 0, 2);

        // Begin on the selected musical pitch; all later edits glide over 20 ms.
        // Noise always fades in from zero, including a restored nonzero noise preset.
        if (!initialized_)
        {
            for (std::size_t v = 0; v < voices_.size(); ++v)
                voices_[v].current = targets[v];
            mix_ = targetMix;
            dryGain_ = targetDry;
            normalization_ = targetNormalization;
            saturationBlend_ = targetSaturation;
            saturationDrive_ = targetDrive;
            saturationCeiling_ = targetCeiling;
            saturationKnee_ = targetKnee;
            for (std::size_t curve = 0; curve < saturationCurves_.size(); ++curve)
                saturationCurves_[curve] = int(curve) == targetCurve ? 1.0 : 0.0;
            initialized_ = true;
        }

        const auto capacity = voices_[0].channels[0].buffer.size();
        for (int sample = 0; sample < numSamples; ++sample)
        {
            std::array<float, 2> dry {};
            std::array<double, 2> wet {};
            for (int channel = 0; channel < numChannels; ++channel)
                dry[std::size_t(channel)] = channels[channel][sample];

            // Do not advance the RNG or pink-filter state at OFF. The cached final
            // sample fades to zero; existing musical delay tails decay naturally.
            if (noiseControl > 0.0)
                lastNoise_ = pink_.nextSample();
            smooth(noiseGain_, targetNoiseGain);
            if (targetNoiseGain <= 0.0 && noiseGain_ < 1.0e-9)
                noiseGain_ = 0.0;
            const auto noise = lastNoise_ * noiseGain_;

            // Store histories in normalized units: divide out drive inside the write stage,
            // so drive automation cannot rescale a long existing tail. The D and 1/D
            // cancel in the small-signal loop gain; saturation slope never exceeds one.
            smooth(saturationBlend_, targetSaturation);
            smooth(saturationDrive_, targetDrive);
            smooth(saturationCeiling_, targetCeiling);
            smooth(saturationKnee_, targetKnee);
            for (std::size_t curve = 0; curve < saturationCurves_.size(); ++curve)
                smooth(saturationCurves_[curve], int(curve) == targetCurve ? 1.0 : 0.0);
            const auto effectiveDrive = 1.0 + saturationBlend_ * (saturationDrive_ - 1.0);
            const auto inverseDrive = 1.0 / effectiveDrive;

            for (std::size_t v = 0; v < voices_.size(); ++v)
            {
                auto& voice = voices_[v];
                smooth(voice.current.delay, targets[v].delay);
                smooth(voice.current.feedback, targets[v].feedback);
                smooth(voice.current.level, targets[v].level);
                smooth(voice.current.pan, targets[v].pan);
                smooth(voice.current.excitation, targets[v].excitation);
                const auto integerDelay = static_cast<std::size_t>(voice.current.delay);
                const auto fraction = voice.current.delay - double(integerDelay);
                const auto newer = (position_ + capacity - integerDelay) % capacity;
                const auto older = (newer + capacity - 1) % capacity;
                const auto feedback = voice.current.feedback;
                const auto excitation = voice.current.excitation;

                // Filter-aware energy normalization includes fractional-tap and LP losses.
                // With an ideal tap it becomes sqrt(1-feedback^2); compensating actual
                // filter energy keeps broadband wet level useful at long feedback.
                // A high-threshold feedback knee bounds DC and
                // coherent resonances, remaining exactly linear for ordinary signal levels.
                for (int channel = 0; channel < numChannels; ++channel)
                {
                    auto& state = voice.channels[std::size_t(channel)];
                    const auto delayed = double(state.buffer[newer])
                        + fraction * (double(state.buffer[older]) - double(state.buffer[newer]));
                    state.lowpass = zap((1.0 - dampingPole) * delayed + dampingPole * state.lowpass);
                    const auto input = std::isfinite(dry[std::size_t(channel)])
                        ? double(dry[std::size_t(channel)]) + noise : noise;
                    const auto injection = excitation * input;
                    const auto feedbackValue = feedback * state.lowpass;
                    const auto legacyWrite = injection + feedbackSaturation(feedbackValue);
                    auto write = legacyWrite;
                    if (saturationBlend_ > 0.0)
                    {
                        double saturatedWrite = 0.0;
                        for (std::size_t curve = 0; curve < saturationCurves_.size(); ++curve)
                            if (saturationCurves_[curve] > 0.0)
                                saturatedWrite += saturationCurves_[curve] * intermediateSaturation(
                                    effectiveDrive * (injection + feedbackValue), int(curve),
                                    saturationCeiling_, saturationKnee_) * inverseDrive;
                        write = saturationBlend_ >= 1.0 ? saturatedWrite
                            : (1.0 - saturationBlend_) * legacyWrite + saturationBlend_ * saturatedWrite;
                    }
                    state.buffer[position_] = float(zap(write));

                    // Stereo balance attenuates the opposite channel without crossfeed.
                    // Center is unity; mono processing deliberately ignores every pan setting.
                    const auto pan = numChannels == 2 ? voice.current.pan : 0.0;
                    const auto attenuation = channel == 0 ? std::max(0.0, pan) : std::max(0.0, -pan);
                    const auto balance = std::cos(attenuation * halfPi);
                    wet[std::size_t(channel)] += state.lowpass * voice.current.level * balance;
                }
            }
            position_ = (position_ + 1) % capacity;

            // Equal-power voice summation replaces the old fixed one-third attenuation.
            // Only the wet branch is limited; the original dry samples remain unaltered.
            smooth(mix_, targetMix);
            smooth(dryGain_, targetDry);
            smooth(normalization_, targetNormalization);
            for (int channel = 0; channel < numChannels; ++channel)
            {
                const auto dryWeight = dryGain_ * (1.0 - mix_);
                const auto wetOutput = wetSaturation(wet[std::size_t(channel)] * normalization_);
                channels[channel][sample] = float(double(dry[std::size_t(channel)]) * dryWeight + mix_ * wetOutput);
            }
        }
    }

private:
    struct Target { double delay = 100.0, feedback = 0.0, level = 0.0, pan = 0.0, excitation = 1.0; };
    struct Channel { std::vector<float> buffer; double lowpass = 0.0; };
    struct Voice { std::array<Channel, 2> channels; Target current; };

    static double bounded(float value, double minimum, double maximum, double fallback) noexcept
    {
        return std::clamp(std::isfinite(value) ? double(value) : fallback, minimum, maximum);
    }
    static double zap(double value) noexcept { return std::abs(value) < 1.0e-20 ? 0.0 : value; }
    void smooth(double& value, double target) const noexcept
    {
        value += smoothing_ * (target - value);
        if (std::abs(target - value) < 1.0e-12)
            value = target;
    }

    // Both safety knees have unity slope and exact unity transfer below their thresholds.
    static double feedbackSaturation(double value) noexcept
    {
        const auto magnitude = std::abs(value);
        return magnitude <= 2.0 ? value
            : std::copysign(2.0 + 2.0 * std::tanh((magnitude - 2.0) * 0.5), value);
    }
    static double wetSaturation(double value) noexcept
    {
        const auto magnitude = std::abs(value);
        return magnitude <= 0.9 ? value
            : std::copysign(0.9 + 0.1 * std::tanh((magnitude - 0.9) * 10.0), value);
    }

    // Average the damped loop's spectral energy, including its increasingly pink tail.
    // For an ideal tap this is exactly sqrt(1-feedback^2); integrating actual |H|^2
    // avoids the excessive attenuation that formula causes with interpolated feedback.
    double normalizedExcitation(double delay, double feedback) const noexcept
    {
        const auto fraction = delay - std::floor(delay);
        const auto complement = 1.0 - fraction;
        double energy = 0.0;
        for (const auto cosine : spectralCosines_)
        {
            const auto interpolation = complement * complement + fraction * fraction
                + 2.0 * fraction * complement * cosine;
            const auto lowpass = (1.0 - dampingPole) * (1.0 - dampingPole)
                / (1.0 + dampingPole * dampingPole - 2.0 * dampingPole * cosine);
            const auto gainSquared = interpolation * lowpass;
            energy += gainSquared / (1.0 - feedback * feedback * gainSquared);
        }
        return std::sqrt(double(spectralCosines_.size()) / energy);
    }

    // Solve the fractional tap's phase, cancelling feedback-filter phase at the note.
    // A shared write origin synchronizes identical voices without cancelling deliberate detune.
    double compensatedDelay(double frequency) const noexcept
    {
        constexpr auto pi = 3.14159265358979323846;
        frequency = std::clamp(std::isfinite(frequency) ? frequency : 261.625565, 0.5, sampleRate_ * 0.4);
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

    static constexpr double halfPi = 1.57079632679489661923;
    static constexpr double dampingPole = 0.11090127836419524;
    std::array<Voice, 3> voices_;
    std::array<double, 64> spectralCosines_ {};
    PinkNoise pink_;
    std::size_t position_ = 0;
    double sampleRate_ = 44100.0;
    double smoothing_ = 0.001;
    double mix_ = 0.5;
    double dryGain_ = 1.0;
    double normalization_ = 1.0;
    double noiseGain_ = 0.0;
    double lastNoise_ = 0.0;
    double saturationBlend_ = 0.0;
    double saturationDrive_ = 1.0;
    double saturationCeiling_ = 1.0;
    double saturationKnee_ = 0.5;
    std::array<double, 3> saturationCurves_ {{1.0, 0.0, 0.0}};
    bool prepared_ = false;
    bool initialized_ = false;
};
} // namespace tuned_delay
