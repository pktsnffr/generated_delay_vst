#include "TunedDelayDSP.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace
{
constexpr double pi = 3.14159265358979323846;

// Explicit checks remain active in Release builds, unlike the C assert macro.
void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool close(double a, double b, double tolerance = 1.0e-6)
{
    return std::abs(a - b) <= tolerance;
}

void process(tuned_delay::Engine& engine, std::vector<float>& left,
             const tuned_delay::Parameters& parameters, int blockSize = 127,
             std::vector<float>* right = nullptr)
{
    for (std::size_t start = 0; start < left.size(); start += std::size_t(blockSize))
    {
        float* channels[] { left.data() + start, right ? right->data() + start : nullptr };
        engine.process(channels, right ? 2 : 1,
                       int(std::min(std::size_t(blockSize), left.size() - start)), parameters);
    }
}

tuned_delay::Parameters singleVoice()
{
    tuned_delay::Parameters parameters;
    parameters.mix = 1.0f;
    parameters.detunePercent = 0.0f;
    for (auto& voice : parameters.voices)
    {
        voice.level = 0.0f;
        voice.feedback = 0.0f;
    }
    parameters.voices[0].level = 1.0f;
    return parameters;
}

// Every scale/root combination must select a legal nearest note with lower tie-breaking.
void testScalesAndFrequency()
{
    using namespace tuned_delay;
    require(scales.size() == 17, "expected common Western scale catalog");
    require(quantizeMidi(61.0f, 0, 1) == 60, "C major midpoint snaps down to C");
    require(quantizeMidi(61.1f, 0, 1) == 62, "C major nearest D");
    require(quantizeMidi(60.0f, 2, 1) == 59, "D major excludes C natural");
    for (int root = 0; root < 12; ++root)
        for (int scale = 0; scale < int(scales.size()); ++scale)
            for (float requested = 0.0f; requested <= 127.0f; requested += 0.25f)
            {
                const auto note = quantizeMidi(requested, root, scale);
                const auto mask = scales[std::size_t(scale)].mask;
                require((mask & (1u << ((note - root + 132) % 12))) != 0,
                        "quantized note belongs to selected root and scale");
                for (int alternative = std::max(0, note - 6);
                     alternative <= std::min(127, note + 6); ++alternative)
                    if ((mask & (1u << ((alternative - root + 132) % 12))) != 0)
                        require(std::abs(float(note) - requested) <= std::abs(float(alternative) - requested),
                                "quantization selects nearest legal note");
            }
    require(close(frequencyForVoice(69, 0, 0, 0, 0, 0), 440.0), "A4 reference");
    require(close(frequencyForVoice(69, 0, 0, 1, 0, 0), 220.0), "one octave down");
    require(close(frequencyForVoice(69, 0, 0, 0.5f, 0, 0), 440.0 / std::sqrt(2.0)),
            "fractional octave down is continuous exponential pitch ratio");
    require(close(frequencyForVoice(69, 0, 0, 0, 1, 0), 440.0), "first voice is detune reference");
    require(close(frequencyForVoice(69, 0, 0, 0, 1, 1), 444.4), "voice two +1 percent speed");
    require(close(frequencyForVoice(69, 0, 0, 0, 1, 2), 448.8), "voice three +2 percent speed");
}

// An impulse must first emerge near the requested period, without dry leakage at 100% wet.
void testImpulseAndDry()
{
    tuned_delay::Engine engine;
    engine.prepare(48000.0);
    auto parameters = singleVoice();
    parameters.voices[0].midi = 69;
    std::vector<float> impulse(1000, 0.0f);
    impulse[0] = 1.0f;
    process(engine, impulse, parameters);
    const auto first = std::find_if(impulse.begin(), impulse.end(), [](float sample) { return std::abs(sample) > 1.0e-6f; });
    require(first != impulse.end(), "wet impulse is audible");
    const auto firstSample = std::distance(impulse.begin(), first);
    require(firstSample >= 108 && firstSample <= 110, "A4 repeat starts near 48000/440 samples");
    require(impulse[0] == 0.0f, "100% wet has no zero-time dry impulse");

    engine.reset();
    parameters.mix = 0.0f;
    std::vector<float> dry { 2.0f, -3.0f, 0.2f, 0.0f, 0.99f };
    const auto original = dry;
    process(engine, dry, parameters);
    require(dry == original, "dry path preserves every sample, including signals above unity");
    engine.reset();
    parameters.mix = 1.0f;
    std::vector<float> silence(1000, 0.0f);
    process(engine, silence, parameters);
    require(std::all_of(silence.begin(), silence.end(), [](float sample) { return sample == 0.0f; }),
            "reset clears all delay and damping history");
}

// A direct Fourier evaluation of the impulse response verifies the compensated loop.
std::complex<double> responseAt(const std::vector<float>& signal, double frequency, double sampleRate)
{
    const auto step = std::polar(1.0, -2.0 * pi * frequency / sampleRate);
    std::complex<double> rotation { 1.0, 0.0 };
    std::complex<double> sum {};
    for (const auto sample : signal)
    {
        sum += double(sample) * rotation;
        rotation *= step;
    }
    return sum;
}

void testResonanceTuning()
{
    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (const auto midi : { 45.0f, 69.0f, 84.0f, 96.0f })
        {
            tuned_delay::Engine engine;
            engine.prepare(sampleRate);
            auto parameters = singleVoice();
            parameters.voices[0].midi = midi;
            parameters.voices[0].feedback = 0.97f;
            std::vector<float> impulse(std::size_t(sampleRate * 2.0), 0.0f);
            impulse[0] = 1.0f;
            process(engine, impulse, parameters);
            const auto frequency = tuned_delay::frequencyForVoice(midi, 0, 0, 0, 0, 0);
            const auto response = responseAt(impulse, frequency, sampleRate);
            require(std::abs(response.imag()) / std::abs(response) < 0.003,
                    "resonator phase closes at selected fundamental, sample rate " + std::to_string(sampleRate)
                    + ", MIDI " + std::to_string(midi));
            require(std::abs(response) > std::abs(responseAt(impulse, frequency * 0.98, sampleRate)) * 1.15,
                    "selected fundamental is stronger than a frequency 2% below");
            require(std::abs(response) > std::abs(responseAt(impulse, frequency * 1.02, sampleRate)) * 1.15,
                    "selected fundamental is stronger than a frequency 2% above");
        }

    // Render every voice independently to verify octave and ordered speed offsets reach the delays.
    for (int voice = 0; voice < 3; ++voice)
    {
        tuned_delay::Engine engine;
        engine.prepare(48000.0);
        auto parameters = singleVoice();
        parameters.voices[0].level = 0.0f;
        parameters.voices[std::size_t(voice)].level = 1.0f;
        parameters.voices[std::size_t(voice)].feedback = 0.97f;
        parameters.voices[std::size_t(voice)].midi = 69;
        parameters.octaveDown = 0.37f;
        parameters.detunePercent = 0.8f;
        std::vector<float> impulse(96000, 0.0f);
        impulse[0] = 1.0f;
        process(engine, impulse, parameters);
        const auto frequency = tuned_delay::frequencyForVoice(69, 0, 0, 0.37f, 0.8f, voice);
        const auto response = responseAt(impulse, frequency, 48000.0);
        require(std::abs(response.imag()) / std::abs(response) < 0.003,
                "fractional-octave and detune offsets tune the rendered voice " + std::to_string(voice + 1));
    }
}

// Separate channel memories prevent unintended crossfeed; call size cannot change the sound.
void testStereoAndBlockContinuity()
{
    tuned_delay::Engine first, second;
    first.prepare(48000.0);
    second.prepare(48000.0);
    tuned_delay::Parameters parameters;
    parameters.mix = 1.0f;
    parameters.voices[0].midi = 48;
    parameters.voices[1].midi = 55;
    parameters.voices[2].midi = 60;
    std::vector<float> left(12000, 0.0f), right(12000, 0.0f);
    left[0] = 1.0f;
    auto otherLeft = left;
    auto otherRight = right;
    process(first, left, parameters, 127, &right);
    process(second, otherLeft, parameters, 511, &otherRight);
    require(left == otherLeft && right == otherRight, "audio is invariant to host block boundaries");
    require(std::all_of(right.begin(), right.end(), [](float sample) { return sample == 0.0f; }),
            "left impulse does not leak into the right channel");

    // Apply the same automation boundary with differing subsequent host block sizes.
    parameters.mix = 0.25f;
    parameters.octaveDown = 0.37f;
    parameters.detunePercent = 0.8f;
    parameters.voices[1].midi = 87;
    std::fill(left.begin(), left.end(), 0.0f);
    std::fill(otherLeft.begin(), otherLeft.end(), 0.0f);
    process(first, left, parameters, 31, &right);
    process(second, otherLeft, parameters, 1024, &otherRight);
    require(left == otherLeft && right == otherRight, "smoothed automation is block-size independent");
}

// Host-facing bounds must stay finite under edge settings, long tails and bad parameter values.
void testStabilityAndBounds()
{
    tuned_delay::Engine engine;
    engine.prepare(8000.0);
    tuned_delay::Parameters parameters;
    parameters.mix = 1.0f;
    parameters.octaveDown = 3.0f;
    parameters.detunePercent = 1.0f;
    parameters.root = -2147483647;
    for (auto& voice : parameters.voices)
    {
        voice.midi = 36;
        voice.feedback = 1.5f;
        voice.level = 1.0f;
    }
    std::vector<float> signal(8000, 0.0f);
    signal[0] = 1.0f;
    double previousEnergy = 1.0e9;
    for (int second = 0; second < 30; ++second)
    {
        process(engine, signal, parameters);
        double energy = 0.0;
        for (const auto sample : signal)
        {
            require(std::isfinite(sample) && std::abs(sample) < 2.0f, "feedback remains bounded at extreme settings");
            energy += double(sample) * double(sample);
        }
        if (second > 2)
            require(energy < previousEnergy * 1.01 + 1.0e-18, "tail energy decays with no input");
        previousEnergy = energy;
        std::fill(signal.begin(), signal.end(), 0.0f);
    }
    require(previousEnergy < 1.0e-6, "bounded feedback tail decays");

    // Normalized excitation prevents high feedback and parallel voices amplifying DC.
    engine.prepare(48000.0);
    parameters.octaveDown = 0.0f;
    std::vector<float> dc(48000, 1.0f);
    process(engine, dc, parameters);
    require(std::all_of(dc.begin(), dc.end(), [](float sample) { return sample >= 0.0f && sample <= 1.00001f; }),
            "maximum feedback and three full-level voices do not amplify unit DC");
    require(dc.back() > 0.8f, "normalization still allows sustained input to excite the delays");

    engine.prepare(std::numeric_limits<double>::quiet_NaN());
    parameters.mix = std::numeric_limits<float>::quiet_NaN();
    parameters.octaveDown = std::numeric_limits<float>::infinity();
    parameters.detunePercent = -1000.0f;
    parameters.voices[0].scale = 100000;
    parameters.voices[0].midi = std::numeric_limits<float>::quiet_NaN();
    parameters.voices[1].feedback = std::numeric_limits<float>::infinity();
    process(engine, signal, parameters);
    require(std::all_of(signal.begin(), signal.end(), [](float sample) { return std::isfinite(sample); }),
            "invalid host parameter values and sample rate are sanitized");
    engine.process(nullptr, 0, 0, parameters);
}
} // namespace

// Run real rendering and spectral checks rather than merely testing parameter plumbing.
int main()
{
    testScalesAndFrequency();
    testImpulseAndDry();
    testResonanceTuning();
    testStereoAndBlockContinuity();
    testStabilityAndBounds();
    std::cout << "PASS: scale/frequency, impulse/dry/reset, spectral tuning, stereo/block continuity, stability/bounds\n";
    return EXIT_SUCCESS;
}
