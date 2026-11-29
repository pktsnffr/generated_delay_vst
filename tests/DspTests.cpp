#include "TunedDelayDSP.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <random>
#include <string>
#include <vector>

// Track callback allocations without involving the host or changing production DSP code.
namespace allocation_probe
{
bool enabled = false;
std::size_t count = 0;
}

// Keep the replacement allocator boundary visible to optimizers and sanitizers.
#ifdef _MSC_VER
 #define TIME_SCHISM_TEST_NOINLINE __declspec(noinline)
#else
 #define TIME_SCHISM_TEST_NOINLINE __attribute__((noinline))
#endif

TIME_SCHISM_TEST_NOINLINE void* operator new(std::size_t size)
{
    if (allocation_probe::enabled) ++allocation_probe::count;
    if (auto* result = std::malloc(size == 0 ? 1 : size)) return result;
    throw std::bad_alloc();
}
TIME_SCHISM_TEST_NOINLINE void* operator new[](std::size_t size) { return ::operator new(size); }
TIME_SCHISM_TEST_NOINLINE void operator delete(void* pointer) noexcept { std::free(pointer); }
TIME_SCHISM_TEST_NOINLINE void operator delete[](void* pointer) noexcept { std::free(pointer); }
TIME_SCHISM_TEST_NOINLINE void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
TIME_SCHISM_TEST_NOINLINE void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }
#undef TIME_SCHISM_TEST_NOINLINE

namespace
{
constexpr double pi = 3.14159265358979323846;

// Explicit checks stay enabled in Release; every failure reports the behavior it exercises.
void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool close(double a, double b, double tolerance = 1.0e-6) { return std::abs(a - b) <= tolerance; }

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

tuned_delay::Parameters singleVoice(int voice = 0)
{
    tuned_delay::Parameters parameters;
    parameters.mix = 1.0f;
    parameters.midiMode = 2;
    parameters.midiNote = 69;
    for (auto& settings : parameters.voices)
    {
        settings.level = 0.0f;
        settings.feedback = 0.0f;
    }
    parameters.voices[std::size_t(voice)].level = 1.0f;
    return parameters;
}

double rms(const std::vector<float>& samples, std::size_t start = 0)
{
    double energy = 0.0;
    for (std::size_t n = start; n < samples.size(); ++n)
        energy += double(samples[n]) * double(samples[n]);
    return std::sqrt(energy / double(samples.size() - start));
}

// Cover all roots, scale degrees and triad qualities, not only a few hardcoded presets.
void testMusicTheory()
{
    using namespace tuned_delay;
    Parameters p;
    require(scales.size() == 17, "common Western scale catalog");
    require(chordNotes(p) == std::array<float, 3>{60, 64, 67}, "default C major tonic triad");
    require(std::strcmp(chordQuality(chordNotes(p)), "major") == 0, "major quality readout");
    p.chord = 1.0f / 6.0f;
    require(chordNotes(p) == std::array<float, 3>{62, 65, 69}, "major-key ii chord");
    require(std::strcmp(chordQuality(chordNotes(p)), "minor") == 0, "minor quality readout");
    p.chord = 1.0f;
    require(chordNotes(p) == std::array<float, 3>{71, 74, 77}, "leading-tone triad");
    require(std::strcmp(chordQuality(chordNotes(p)), "diminished") == 0, "diminished quality readout");
    for (int root = 0; root < 12; ++root)
        for (int scale = 0; scale < int(scales.size()); ++scale)
        {
            const auto count = scaleNoteCount(scale);
            for (int degree = 0; degree < count; ++degree)
            {
                const auto notes = chordNotes(root, scale, float(degree) / float(count - 1));
                require(notes[0] < notes[1] && notes[1] < notes[2], "chord voices ascend");
                for (const auto note : notes)
                    require(quantizeMidi(note, root, scale) == int(note), "each chord tone belongs to its key");
            }
            for (float requested = -24.0f; requested < 130.0f; requested += 0.5f)
            {
                const auto note = quantizeMidi(requested, root, scale);
                const auto mask = scales[std::size_t(scale)].mask;
                require((mask & (1u << pitchClass(note - root))) != 0, "quantized note belongs to key");
                for (int alternative = note - 12; alternative <= note + 12; ++alternative)
                    if ((mask & (1u << pitchClass(alternative - root))) != 0)
                        require(std::abs(float(note) - requested) <= std::abs(float(alternative) - requested),
                                "quantization picks nearest legal note");
            }
        }
    require(quantizeMidi(61.0f, 0, 1) == 60 && quantizeMidi(-11.0f, 0, 1) == -12,
            "scale midpoint ties choose lower note across octaves");

    // Relative voice offsets survive global key/chord edits; the locks select different targets.
    p = Parameters{};
    p.scaleLock = false;
    p.voices[0].pitchOffset = 0.4f;
    require(close(baseMidiForVoice(p, 0), 60.4, 1.0e-4), "free fractional voice pitch");
    p.root = 2;
    require(close(baseMidiForVoice(p, 0), 62.4, 1.0e-4), "global key revoices relative pitch");
    p.root = 0;
    p.scaleLock = true;
    require(baseMidiForVoice(p, 0) == 60, "voice scale lock");
    p.octaveDown = 0.28f;
    p.octaveMode = 0;
    require(close(midiForVoice(p, 0), 56.64, 1.0e-4), "free fractional octave");
    p.octaveMode = 1;
    require(midiForVoice(p, 0) == 57, "scale-locked octave selection");
    p.octaveMode = 2;
    require(midiForVoice(p, 0) == 60, "whole-octave lock");
    p.octaveDown = -1;
    require(midiForVoice(p, 0) == 72, "negative lowering raises one octave");
    p.octaveDown = 4;
    require(midiForVoice(p, 0) == 12, "four-octave lower bound");
    p = Parameters{};
    p.syncTimes = true;
    p.voices[1].pitchOffset = 17;
    p.detunePercent = 5;
    require(close(frequencyForVoice(p, 1) / frequencyForVoice(p, 0), 1.05), "sync base plus 5 percent speed");
    require(close(frequencyForVoice(p, 2) / frequencyForVoice(p, 0), 1.10), "sync base plus 10 percent speed");
    p.midiMode = 1;
    p.midiNote = 62;
    require(rootForParameters(p) == 2 && chordNotes(p)[0] == 62, "MIDI root changes key");
    p.midiMode = 2;
    p.midiNote = 45;
    p.syncTimes = false;
    for (int voice = 0; voice < 3; ++voice)
        require(baseMidiForVoice(p, voice) == 45, "MIDI all mode follows received octave");
    p.midiNote = 0;
    p.octaveDown = 4;
    require(close(frequencyForVoice(p, 0), 0.51098743), "lowest MIDI/four-octave frequency remains supported");
}

// The dry signal has no lookahead, while the first wet repeat occurs at one musical period.
void testImpulseDryAndReset()
{
    tuned_delay::Engine engine;
    engine.prepare(48000.0);
    auto parameters = singleVoice();
    std::vector<float> impulse(1000, 0.0f);
    impulse[0] = 0.1f;
    process(engine, impulse, parameters);
    const auto first = std::find_if(impulse.begin(), impulse.end(), [](float x) { return std::abs(x) > 1.0e-7f; });
    require(first != impulse.end(), "wet impulse exists");
    const auto firstSample = std::distance(impulse.begin(), first);
    require(firstSample >= 108 && firstSample <= 110, "A4 wet period is 48000/440 samples");
    require(impulse[0] == 0.0f, "wet branch has no zero-time leakage");
    engine.reset();
    parameters.mix = 0.0f;
    parameters.noise = 1.0f;
    std::vector<float> dry {2.0f, -3.0f, 0.2f, 0.0f, 0.99f};
    const auto original = dry;
    process(engine, dry, parameters);
    require(dry == original, "dry samples remain exact even above unity and with exciter enabled");
    engine.reset();
    parameters.noise = 0;
    parameters.dryEnabled = false;
    process(engine, dry, parameters);
    require(std::all_of(dry.begin(), dry.end(), [](float x) { return x == 0; }), "Dry OFF mutes only dry branch");
    engine.reset();
    parameters.mix = 1.0f;
    std::vector<float> silence(1000, 0.0f);
    process(engine, silence, parameters);
    require(rms(silence) == 0, "reset clears all histories");
}

std::complex<double> responseAt(const std::vector<float>& signal, double frequency, double sampleRate)
{
    const auto step = std::polar(1.0, -2.0 * pi * frequency / sampleRate);
    std::complex<double> rotation {1.0, 0.0}, sum {};
    for (const auto sample : signal)
    {
        sum += double(sample) * rotation;
        rotation *= step;
    }
    return sum;
}

// Fourier evaluation validates actual loop phase, including very short high-note taps.
void testRenderedTuning()
{
    for (const auto sampleRate : {44100.0, 48000.0, 96000.0, 192000.0})
        for (const auto midi : {45, 69, 96, 111, 124})
        {
            tuned_delay::Engine engine;
            engine.prepare(sampleRate);
            auto p = singleVoice();
            p.midiNote = midi;
            p.voices[0].feedback = 0.97f;
            std::vector<float> impulse(std::size_t(sampleRate * 2.0), 0.0f);
            impulse[0] = 0.001f;
            process(engine, impulse, p);
            const auto frequency = tuned_delay::frequencyForVoice(p, 0);
            const auto response = responseAt(impulse, frequency, sampleRate);
            require(std::abs(response.imag()) / std::abs(response) < 0.003,
                    "loop phase closes at requested note: rate=" + std::to_string(sampleRate)
                    + ", MIDI=" + std::to_string(midi));
            if (midi <= 96)
            {
                require(std::abs(response) > std::abs(responseAt(impulse, frequency * 0.98, sampleRate)) * 1.15,
                        "selected fundamental exceeds note two percent below");
                require(std::abs(response) > std::abs(responseAt(impulse, frequency * 1.02, sampleRate)) * 1.15,
                        "selected fundamental exceeds note two percent above");
            }
        }
    for (int voice = 0; voice < 3; ++voice)
    {
        tuned_delay::Engine engine;
        engine.prepare(48000.0);
        auto p = singleVoice(voice);
        p.voices[std::size_t(voice)].feedback = 0.97f;
        p.octaveDown = 0.37f;
        p.detunePercent = 5.0f;
        std::vector<float> impulse(96000, 0.0f);
        impulse[0] = 0.001f;
        process(engine, impulse, p);
        const auto response = responseAt(impulse, tuned_delay::frequencyForVoice(p, voice), 48000.0);
        require(std::abs(response.imag()) / std::abs(response) < 0.003,
                "rendered fractional-octave/detune voice " + std::to_string(voice + 1));
    }

    // A genuine two-second sub-audio delay verifies capacity rather than merely checking math.
    tuned_delay::Engine engine;
    engine.prepare(8000.0);
    auto p = singleVoice();
    p.midiNote = 0;
    p.octaveDown = 4;
    std::vector<float> impulse(17000, 0.0f);
    impulse[0] = 0.1f;
    process(engine, impulse, p);
    const auto first = std::find_if(impulse.begin(), impulse.end(), [](float x) { return std::abs(x) > 1.0e-7f; });
    require(first != impulse.end(), "lowest note fits allocated delay memory");
    require(std::abs(double(std::distance(impulse.begin(), first)) - 8000.0 / tuned_delay::frequencyForVoice(p, 0)) < 2.0,
            "lowest MIDI/four-octave rendered time equals displayed frequency");
}

// Stereo OFF preserves source channels; Stereo ON enables independent wet balance only.
void testPanningAndLinks()
{
    auto render = [](tuned_delay::Parameters p, std::vector<float>& left, std::vector<float>& right)
    {
        tuned_delay::Engine engine;
        engine.prepare(48000.0);
        process(engine, left, p, 127, &right);
    };
    auto p = singleVoice();
    p.voices[0].pan = 1.0f;
    std::vector<float> left(4000, 0.0f), right(4000, 0.0f);
    left[0] = right[0] = 0.1f;
    render(p, left, right);
    require(left == right, "Stereo OFF ignores manual pan and preserves center");
    p.stereo = true;
    left.assign(4000, 0.0f); right.assign(4000, 0.0f);
    left[0] = right[0] = 0.1f;
    render(p, left, right);
    require(rms(left) < 1.0e-12 && rms(right) > 1.0e-4, "hard-right wet pan attenuates left");
    p.panDetune = true;
    p.detunePercent = 5;
    left.assign(4000, 0.0f); right.assign(4000, 0.0f);
    left[0] = right[0] = 0.1f;
    render(p, left, right);
    require(rms(right) < 1.0e-12 && rms(left) > 1.0e-4, "pan-detune overrides manual pan with voice-one left");
    p.panDetune = false;
    p.voices[0].pan = 0;
    left.assign(4000, 0.0f); right.assign(4000, 0.0f);
    left[0] = 0.1f;
    render(p, left, right);
    require(rms(right) == 0, "center stereo balance has no crossfeed");
    tuned_delay::Engine monoA, monoB;
    monoA.prepare(48000); monoB.prepare(48000);
    p.voices[0].pan = 1;
    left.assign(4000, 0.0f); left[0] = 0.1f;
    auto reference = left;
    process(monoA, left, p);
    p.stereo = false;
    process(monoB, reference, p);
    require(left == reference, "mono output is unaffected by pan or Stereo switch");

    // Links also work in the engine when a non-GUI caller supplies mismatched voice values.
    tuned_delay::Parameters linked;
    linked.mix = 1;
    linked.linkFeedback = linked.linkLevel = true;
    linked.voices[0].feedback = 0.2f;
    linked.voices[0].level = 0.3f;
    auto explicitValues = linked;
    explicitValues.linkFeedback = explicitValues.linkLevel = false;
    for (auto& voice : explicitValues.voices)
    {
        voice.feedback = linked.voices[0].feedback;
        voice.level = linked.voices[0].level;
    }
    monoA.reset(); monoB.reset();
    left.assign(8000, 0.0f); left[0] = 0.1f;
    reference = left;
    process(monoA, left, linked);
    process(monoB, reference, explicitValues);
    require(left == reference, "linked feedback and level use voice-one values");
}

// A radix-two FFT measures band energy, avoiding a brittle single-bin noise assertion.
void fft(std::vector<std::complex<double>>& data)
{
    const auto size = data.size();
    for (std::size_t i = 1, j = 0; i < size; ++i)
    {
        auto bit = size >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(data[i], data[j]);
    }
    for (std::size_t length = 2; length <= size; length <<= 1)
    {
        const auto step = std::polar(1.0, -2.0 * pi / double(length));
        for (std::size_t start = 0; start < size; start += length)
        {
            std::complex<double> rotation {1.0, 0.0};
            for (std::size_t i = 0; i < length / 2; ++i)
            {
                const auto a = data[start + i];
                const auto b = data[start + i + length / 2] * rotation;
                data[start + i] = a + b;
                data[start + i + length / 2] = a - b;
                rotation *= step;
            }
        }
    }
}

void testPinkExciter()
{
    constexpr std::size_t size = 262144;
    tuned_delay::PinkNoise pink;
    std::vector<std::complex<double>> spectrum(size);
    for (std::size_t n = 0; n < size; ++n)
    {
        const auto sample = pink.nextSample();
        require(std::abs(sample) <= 1.0, "pink source respects its fixed peak reference");
        spectrum[n] = sample * (0.5 - 0.5 * std::cos(2.0 * pi * double(n) / double(size - 1)));
    }
    fft(spectrum);
    const auto band = [&](double low, double high)
    {
        const auto first = std::size_t(low * double(size) / 48000.0);
        const auto last = std::size_t(high * double(size) / 48000.0);
        double power = 0;
        for (auto bin = first; bin < last; ++bin) power += std::norm(spectrum[bin]);
        return power / double(last - first);
    };
    const auto slope = band(100, 200) / band(800, 1600);
    require(slope > 4 && slope < 16, "pink spectrum falls approximately 3 dB/octave");

    // The source starts inaudibly and reaches unity gain, with a 0 dBFS peak ceiling.
    require(tuned_delay::noiseGainForAmount(0) == 0, "noise zero is exactly OFF");
    require(tuned_delay::noiseGainForAmount(0.000001f) < 0.000016,
            "positive noise range begins near inaudible -96 dB");
    require(tuned_delay::noiseGainForAmount(1) == 1, "maximum noise source gain is unity, not +24 dB");
    std::array<double, 4> rawRMS {}, renderedRMS {};
    std::array<float, 4> amounts {{0.25f, 0.5f, 0.75f, 1.0f}};
    for (std::size_t index = 0; index < amounts.size(); ++index)
    {
        // Measure the bounded source before the wet safety limiter can change its peaks.
        pink.reset();
        double energy = 0;
        const auto gain = tuned_delay::noiseGainForAmount(amounts[index]);
        for (int sample = 0; sample < 48000; ++sample)
        {
            const auto value = pink.nextSample() * gain;
            require(std::abs(value) <= 1.0, "noise source never exceeds its 0 dBFS ceiling");
            energy += value * value;
        }
        rawRMS[index] = std::sqrt(energy / 48000.0);
        tuned_delay::Engine engine;
        engine.prepare(48000);
        auto settings = singleVoice();
        settings.noise = amounts[index];
        std::vector<float> rendered(48000, 0.0f);
        process(engine, rendered, settings);
        renderedRMS[index] = rms(rendered, 24000);
        require(renderedRMS[index] > 1.0e-6, "noise excites wet output without an audio input");
        require(std::all_of(rendered.begin(), rendered.end(), [](float x) { return std::isfinite(x) && std::abs(x) <= 1; }),
                "maximum noise remains wet-bounded");
        if (index > 0)
        {
            require(std::abs(20.0 * std::log10(rawRMS[index] / rawRMS[index - 1]) - 24.0) < 0.001,
                    "quarter-turn source gain increments are 24 dB");
            require(renderedRMS[index] > renderedRMS[index - 1], "rendered noise volume increases monotonically");
        }
    }
    require(std::abs(20.0 * std::log10(renderedRMS[2] / renderedRMS[0]) - 48.0) < 0.001,
            "small-signal rendered noise rises 48 dB between 25 and 75 percent");

    // Warm a maximum-gain source before checking the OFF transition and frozen sequence.
    auto p = singleVoice();
    p.noise = 1;
    tuned_delay::Engine boosted;
    boosted.prepare(48000);
    std::vector<float> high(48000, 0.0f);
    process(boosted, high, p);

    // OFF both silences the source and freezes its random/filter sequence: after a pause,
    // resumed samples match an engine that did not process during that same pause.
    p.noise = 0;
    std::vector<float> pause(48000, 0.0f);
    process(boosted, pause, p);
    require(std::all_of(pause.begin() + 24000, pause.end(), [](float x) { return x == 0; }),
            "noise OFF becomes exactly silent after its ramp with feedback zero");
    tuned_delay::Engine pausedReference;
    pausedReference.prepare(48000);
    p.noise = 1;
    std::vector<float> warm(48000, 0.0f);
    process(pausedReference, warm, p);
    std::vector<float> resumed(48000, 0.0f), unpaused = resumed;
    process(boosted, resumed, p);
    process(pausedReference, unpaused, p);
    require(std::equal(resumed.begin() + 36000, resumed.end(), unpaused.begin() + 36000),
            "OFF does not advance RNG or pink-filter state");
}

// Compare rendered broadband RMS, including the highest feedback, against the original dry input.
void testWetLoudnessAndStability()
{
    std::mt19937 random(42);
    std::uniform_real_distribution<float> distribution(-0.2f, 0.2f);
    std::vector<float> source(240000);
    for (auto& sample : source) sample = distribution(random);
    for (const auto feedback : {0.9f, 0.995f})
    {
        tuned_delay::Parameters p;
        p.mix = 1;
        for (auto& voice : p.voices) voice.feedback = feedback;
        tuned_delay::Engine engine;
        engine.prepare(48000);
        auto wet = source;
        process(engine, wet, p);
        const auto ratio = rms(wet, 48000) / rms(source, 48000);
        require(ratio > 0.65 && ratio < 1.35, "wet RMS stays comparable to dry at feedback " + std::to_string(feedback));
        std::cout << "Wet/dry RMS at feedback " << feedback << ": " << ratio << '\n';
    }

    // Coherent DC is a worst-case comb excitation: safety knees bound it without touching dry.
    tuned_delay::Engine engine;
    engine.prepare(8000);
    tuned_delay::Parameters p;
    p.mix = 1;
    p.syncTimes = true;
    for (auto& voice : p.voices) { voice.feedback = 1.5f; voice.level = 1; }
    std::vector<float> dc(80000, 1.0f);
    process(engine, dc, p);
    require(std::all_of(dc.begin(), dc.end(), [](float x) { return std::isfinite(x) && std::abs(x) <= 1.0f; }),
            "maximum feedback and coherent voices remain finite and wet-bounded");
    std::vector<float> silence(8000, 0.0f);
    for (int second = 0; second < 20; ++second)
    {
        process(engine, silence, p);
        require(std::all_of(silence.begin(), silence.end(), [](float x) { return std::isfinite(x); }), "tail stays finite");
        std::fill(silence.begin(), silence.end(), 0.0f);
    }
    process(engine, silence, p);
    require(rms(silence) < 1.0e-5, "normal-pitch high-feedback tail decays after input stops");
}

// Host block size cannot affect smoothing, linked controls, pan, or deterministic noise.
void testBlockContinuityAndBounds()
{
    tuned_delay::Engine first, second;
    first.prepare(48000); second.prepare(48000);
    tuned_delay::Parameters p;
    p.mix = 1;
    p.noise = 0.6f;
    p.stereo = p.panDetune = true;
    p.detunePercent = 3;
    std::vector<float> left(12000, 0.0f), right = left;
    left[0] = 0.1f;
    auto otherLeft = left, otherRight = right;
    process(first, left, p, 31, &right);
    process(second, otherLeft, p, 1024, &otherRight);
    require(left == otherLeft && right == otherRight, "noise/stereo rendering is host-block invariant");
    p.noise = 0;
    p.mix = 0.2f;
    p.chord = 0.62f;
    p.octaveDown = 0.37f;
    p.root = 7;
    p.voices[1].pitchOffset = -3.2f;
    p.voices[2].level = 0;
    p.stereo = false;
    std::fill(left.begin(), left.end(), 0.0f); otherLeft = left;
    std::fill(right.begin(), right.end(), 0.0f); otherRight = right;
    process(first, left, p, 127, &right);
    process(second, otherLeft, p, 511, &otherRight);
    require(left == otherLeft && right == otherRight, "all control glides remain block-size independent");

    // Invalid host parameters and unusual low sample rates must stay finite and in bounds.
    first.prepare(std::numeric_limits<double>::quiet_NaN());
    p.mix = std::numeric_limits<float>::quiet_NaN();
    p.noise = std::numeric_limits<float>::infinity();
    p.octaveDown = std::numeric_limits<float>::infinity();
    p.detunePercent = -1000;
    p.scale = 100000;
    p.root = std::numeric_limits<int>::min();
    p.voices[0].feedback = std::numeric_limits<float>::infinity();
    p.voices[1].level = std::numeric_limits<float>::quiet_NaN();
    process(first, left, p);
    require(std::all_of(left.begin(), left.end(), [](float x) { return std::isfinite(x); }), "nonfinite parameters sanitize");
    first.prepare(8000);
    p = singleVoice();
    p.midiNote = 127;
    p.octaveDown = -1;
    process(first, left, p);
    require(std::all_of(left.begin(), left.end(), [](float x) { return std::isfinite(x); }), "out-of-band pitch clamps safely");
    first.process(nullptr, 0, 0, p);
}

// The shared graph transfer must be bounded, odd, monotonic and nonexpansive.
void testSaturationTransfers()
{
    using namespace tuned_delay;
    require(close(saturationDriveGain(0), 1) && close(saturationDriveGain(36), 63.095734448), "drive decibel conversion");
    require(close(saturationCeilingGain(0), 1) && close(saturationCeilingGain(24), 15.848931925), "internal ceiling conversion");
    require(intermediateSaturation(8.0, 2, saturationCeilingGain(24), 1) == 8.0,
            "intermediate ceiling can exceed the old fixed feedback limit of four");
    for (int curve = 0; curve < 3; ++curve)
        for (const auto ceilingDB : {0.0f, 12.0f, 24.0f})
            for (const auto knee : {0.0, 0.5, 1.0})
            {
                const auto ceiling = saturationCeilingGain(ceilingDB);
                auto previous = intermediateSaturation(-4.0 * ceiling, curve, ceiling, knee);
                const auto step = ceiling * 0.002;
                for (int sample = 1; sample <= 4000; ++sample)
                {
                    const auto input = -4.0 * ceiling + double(sample) * step;
                    const auto output = intermediateSaturation(input, curve, ceiling, knee);
                    require(std::abs(output) <= ceiling + 1.0e-12, "curve stays inside adjustable ceiling");
                    require(output >= previous - 1.0e-12 && output - previous <= step + 1.0e-10,
                            "curve is monotonic with slope no greater than one");
                    require(close(output, -intermediateSaturation(-input, curve, ceiling, knee), 1.0e-10), "curve is odd");
                    if (std::abs(input) < knee * ceiling)
                        require(output == input, "knee preserves exact linear region");
                    previous = output;
                }
                require(intermediateSaturation(0, curve, ceiling, knee) == 0, "saturation adds no DC offset");
                require(close(intermediateSaturation(0.000001, curve, ceiling, knee), 0.000001, 1.0e-12),
                        "saturation has unity small-signal slope");
            }
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    require(std::isfinite(intermediateSaturation(100, 999, nan, nan)), "transfer sanitizes invalid shape values");
}

// Actual audio must acquire new harmonics while inverse-drive makeup preserves linear gain.
void testRenderedSaturation()
{
    constexpr double sampleRate = 48000.0;
    constexpr double frequency = 375.0; // Whole cycles over the measured one-second window.
    auto render = [&](tuned_delay::Parameters settings, float amplitude)
    {
        tuned_delay::Engine engine;
        engine.prepare(sampleRate);
        std::vector<float> audio(96000);
        for (std::size_t n = 0; n < audio.size(); ++n)
            audio[n] = amplitude * float(std::sin(2.0 * pi * frequency * double(n) / sampleRate));
        process(engine, audio, settings);
        return std::vector<float>(audio.begin() + 48000, audio.end());
    };
    auto p = singleVoice();
    const auto clean = render(p, 0.1f);
    const auto cleanFundamental = std::abs(responseAt(clean, frequency, sampleRate));
    const auto cleanThird = std::abs(responseAt(clean, frequency * 3, sampleRate)) / cleanFundamental;
    p.saturationEnabled = true;
    p.saturationDrive = 36;
    p.saturationCeiling = 0;
    p.saturationKnee = 0.5f;
    for (int curve = 0; curve < 3; ++curve)
    {
        p.saturationCurve = curve;
        const auto distorted = render(p, 0.1f);
        const auto third = std::abs(responseAt(distorted, frequency * 3, sampleRate))
            / std::abs(responseAt(distorted, frequency, sampleRate));
        require(third > 0.1 && third > cleanThird * 1000,
                "enabled curve creates substantial third harmonic: curve " + std::to_string(curve));
        require(std::all_of(distorted.begin(), distorted.end(), [](float x) { return std::abs(x) <= 1; }),
                "distorted wet output retains final ceiling");
    }

    // A wide linear knee proves the drive is applied to excitation rather than loop gain.
    p.saturationCeiling = 24;
    p.saturationKnee = 1;
    const auto smallClean = render(singleVoice(), 0.00001f);
    for (int curve = 0; curve < 3; ++curve)
    {
        p.saturationCurve = curve;
        const auto smallDriven = render(p, 0.00001f);
        require(std::abs(rms(smallDriven) / rms(smallClean) - 1.0) < 0.00001,
                "inverse drive preserves linear-region gain");
    }

    // Clip temporarily overrides the selected soft curve and knee without changing them.
    p.saturationCeiling = 0;
    p.saturationKnee = 0;
    p.saturationCurve = 0;
    p.saturationClip = true;
    const auto clipOverride = render(p, 0.1f);
    p.saturationClip = false;
    p.saturationCurve = 2;
    p.saturationKnee = 0.9f;
    require(clipOverride == render(p, 0.1f), "Clip override exactly matches hard clipping regardless of soft curve or knee");
    p.saturationCurve = 0;
    require(clipOverride != render(p, 0.1f), "turning Clip off restores the selected soft curve");

    // Saturation OFF makes every new control acoustically irrelevant, preserving old Sets.
    auto bypass = p;
    bypass.saturationEnabled = false;
    bypass.saturationDrive = 0;
    bypass.saturationCeiling = 0;
    bypass.saturationKnee = 0;
    bypass.saturationCurve = 0;
    const auto oldPath = render(bypass, 0.2f);
    bypass.saturationDrive = 36;
    bypass.saturationCeiling = 24;
    bypass.saturationKnee = 1;
    bypass.saturationCurve = 2;
    require(oldPath == render(bypass, 0.2f), "bypassed new parameters leave legacy output sample-identical");
}

// Extreme drive, feedback and every curve/knee stay finite across automation without allocation.
void testSaturationAutomationAndSafety()
{
    tuned_delay::Engine engine;
    engine.prepare(8000);
    auto p = singleVoice();
    p.syncTimes = true;
    p.saturationEnabled = true;
    p.noise = 1;
    p.stereo = p.panDetune = true;
    p.detunePercent = 5;
    for (auto& voice : p.voices) { voice.feedback = 0.995f; voice.level = 1; }
    std::array<float, 256> left {}, right {};
    std::array<float*, 2> channels {{left.data(), right.data()}};
    allocation_probe::count = 0;
    for (int curve = 0; curve < 3; ++curve)
        for (const auto drive : {0.0f, 36.0f})
            for (const auto ceiling : {0.0f, 24.0f})
                for (const auto knee : {0.0f, 1.0f})
                    for (int block = 0; block < 30; ++block)
                    {
                        p.saturationCurve = curve;
                        p.saturationDrive = drive;
                        p.saturationCeiling = ceiling;
                        p.saturationKnee = knee;
                        p.saturationEnabled = block < 20;
                        p.saturationClip = block >= 10 && block < 15;
                        left.fill(2.0f);
                        right.fill(-2.0f);
                        allocation_probe::enabled = true;
                        engine.process(channels.data(), 2, int(left.size()), p);
                        allocation_probe::enabled = false;
                        for (const auto* audio : channels)
                            for (std::size_t sample = 0; sample < left.size(); ++sample)
                                require(std::isfinite(audio[sample]) && std::abs(audio[sample]) <= 1.0f,
                                        "automated saturation and high feedback retain final wet bound");
                    }
    require(allocation_probe::count == 0, "saturation and control automation allocate no audio-callback memory");

    // Even the maximum driven exciter cannot affect a zero-Mix dry path.
    engine.reset();
    p.mix = 0;
    p.saturationEnabled = true;
    p.saturationClip = false;
    p.saturationDrive = 36;
    left.fill(3.0f); right.fill(-4.0f);
    engine.process(channels.data(), 2, int(left.size()), p);
    require(std::all_of(left.begin(), left.end(), [](float x) { return x == 3; })
            && std::all_of(right.begin(), right.end(), [](float x) { return x == -4; }),
            "driven saturation leaves exact dry samples unchanged");

    // The enabled processing and curve-morph glides retain sample/block determinism.
    tuned_delay::Engine first, second;
    first.prepare(48000); second.prepare(48000);
    p.mix = 1;
    std::vector<float> a(12000, 0.0f), b = a;
    process(first, a, p, 31);
    process(second, b, p, 511);
    require(a == b, "saturation rendering is block-size invariant");
    p.saturationCurve = 1;
    p.saturationKnee = 0.15f;
    p.saturationCeiling = 7;
    p.saturationDrive = 12;
    std::fill(a.begin(), a.end(), 0.0f); b = a;
    process(first, a, p, 127);
    process(second, b, p, 1024);
    require(a == b, "saturation automation and curve morph are block-size invariant");
}

// Tail histories use normalized units, so changing drive cannot pump old delayed samples.
void testSaturationTailAutomation()
{
    tuned_delay::Engine reference, automated;
    reference.prepare(8000); automated.prepare(8000);
    auto p = singleVoice();
    p.midiNote = 0;
    p.octaveDown = 4; // A 1.957-second delay makes stored-history gain changes observable.
    p.voices[0].feedback = 0.995f;
    p.saturationEnabled = true;
    p.saturationDrive = 36;
    p.saturationCeiling = 24;
    p.saturationKnee = 1;
    p.saturationCurve = 2;
    auto changing = p;
    for (int phase = 0; phase < 4; ++phase)
    {
        std::vector<float> baseline(32000, 0.0f), actual = baseline;
        if (phase == 0) baseline[0] = actual[0] = 0.0001f;
        if (phase == 1) changing.saturationDrive = 0;
        if (phase == 2) changing.saturationEnabled = false;
        if (phase == 3)
        {
            changing.saturationEnabled = true;
            changing.saturationDrive = 36;
        }
        process(reference, baseline, p, 127);
        process(automated, actual, changing, 511);
        require(rms(baseline) > 1.0e-9, "long delayed history is present during drive automation");
        double maximumDifference = 0;
        for (std::size_t sample = 0; sample < actual.size(); ++sample)
            maximumDifference = std::max(maximumDifference, std::abs(double(actual[sample]) - double(baseline[sample])));
        require(maximumDifference < 1.0e-9,
                "linear long tail stays invariant through drive/enable changes, phase " + std::to_string(phase));
    }
}
} // namespace

// Run music, actual audio, spectral, gain and lifecycle checks in every build configuration.
int main()
{
    testMusicTheory();
    testImpulseDryAndReset();
    testRenderedTuning();
    testPanningAndLinks();
    testPinkExciter();
    testWetLoudnessAndStability();
    testBlockContinuityAndBounds();
    testSaturationTransfers();
    testRenderedSaturation();
    testSaturationAutomationAndSafety();
    testSaturationTailAutomation();
    std::cout << "PASS: music/chords/MIDI/locks, tuning, dry/reset, stereo/pan/links, pink exciter, wet gain/stability, block/bounds, saturation/THD/automation/no-allocation\n";
    return EXIT_SUCCESS;
}
