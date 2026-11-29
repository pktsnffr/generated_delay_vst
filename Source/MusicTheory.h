#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace tuned_delay
{
// Scales contain pitch classes relative to the root, with MIDI 60 representing C4.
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
    { "Chromatic",                 scaleMask({ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }) },
    { "Major (Ionian)",            scaleMask({ 0, 2, 4, 5, 7, 9, 11 }) },
    { "Natural Minor (Aeolian)",   scaleMask({ 0, 2, 3, 5, 7, 8, 10 }) },
    { "Harmonic Minor",            scaleMask({ 0, 2, 3, 5, 7, 8, 11 }) },
    { "Melodic Minor (ascending)", scaleMask({ 0, 2, 3, 5, 7, 9, 11 }) },
    { "Major Pentatonic",          scaleMask({ 0, 2, 4, 7, 9 }) },
    { "Minor Pentatonic",          scaleMask({ 0, 3, 5, 7, 10 }) },
    { "Blues",                     scaleMask({ 0, 3, 5, 6, 7, 10 }) },
    { "Dorian",                    scaleMask({ 0, 2, 3, 5, 7, 9, 10 }) },
    { "Phrygian",                  scaleMask({ 0, 1, 3, 5, 7, 8, 10 }) },
    { "Lydian",                    scaleMask({ 0, 2, 4, 6, 7, 9, 11 }) },
    { "Mixolydian",                scaleMask({ 0, 2, 4, 5, 7, 9, 10 }) },
    { "Locrian",                   scaleMask({ 0, 1, 3, 5, 6, 8, 10 }) },
    { "Whole Tone",                scaleMask({ 0, 2, 4, 6, 8, 10 }) },
    { "Diminished (half-whole)",   scaleMask({ 0, 1, 3, 4, 6, 7, 9, 10 }) },
    { "Diminished (whole-half)",   scaleMask({ 0, 2, 3, 5, 6, 8, 9, 11 }) },
    { "Harmonic Major",            scaleMask({ 0, 2, 4, 5, 7, 8, 11 }) }
}};

inline float finiteOr(float value, float fallback) noexcept
{
    return std::isfinite(value) ? value : fallback;
}

inline int pitchClass(int note) noexcept { return ((note % 12) + 12) % 12; }
inline int validScale(int scale) noexcept { return std::clamp(scale, 0, int(scales.size()) - 1); }

// Parameters are plain values so the engine and editor can share exactly the same tuning.
struct VoiceParameters
{
    float pitchOffset = 0.0f;
    float feedback = 0.9f;
    float level = 0.8f;
    float pan = 0.0f;
};

struct Parameters
{
    int root = 0;
    int scale = 1;
    float chord = 0.0f;
    float octaveDown = 0.0f;
    int octaveMode = 0; // 0: continuous, 1: scale intervals, 2: whole octaves.
    bool scaleLock = true;
    bool syncTimes = false;
    bool stereo = false;
    bool panDetune = false;
    bool dryEnabled = true;
    bool linkFeedback = false;
    bool linkLevel = false;
    float detunePercent = 0.0f;
    float mix = 0.5f;
    float noise = 0.0f;
    bool saturationEnabled = false;
    float saturationDrive = 18.0f;
    float saturationCeiling = 12.0f;
    float saturationKnee = 0.5f;
    int saturationCurve = 0;
    bool saturationClip = false;
    int midiNote = -1;
    int midiMode = 0; // 0: off, 1: key root, 2: all delay notes.
    std::array<VoiceParameters, 3> voices {};
};

// Search nearby legal notes in ascending order; an exact midpoint chooses the lower note.
// Extended note numbers allow octave lowering below MIDI 0 without losing scale membership.
inline int quantizeMidi(float midi, int root, int scale) noexcept
{
    const auto requested = std::clamp(finiteOr(midi, 60.0f), -96.0f, 192.0f);
    const auto rootClass = pitchClass(root);
    const auto mask = scales[std::size_t(validScale(scale))].mask;
    const auto centre = int(std::floor(requested));
    auto bestNote = centre;
    auto bestDistance = 100.0f;
    for (int note = centre - 12; note <= centre + 12; ++note)
    {
        if ((mask & (1u << pitchClass(note - rootClass))) == 0)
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

inline int scaleNoteCount(int scale) noexcept
{
    const auto mask = scales[std::size_t(validScale(scale))].mask;
    int count = 0;
    for (int interval = 0; interval < 12; ++interval)
        if ((mask & (1u << interval)) != 0)
            ++count;
    return count;
}

// A normalized chord selector covers every degree exactly once, regardless of scale size.
inline int chordDegree(const Parameters& parameters) noexcept
{
    const auto position = std::clamp(finiteOr(parameters.chord, 0.0f), 0.0f, 1.0f);
    return int(std::round(position * float(scaleNoteCount(parameters.scale) - 1)));
}

inline std::array<float, 3> chordNotes(int root, int scale, float chord) noexcept
{
    std::array<int, 12> intervals {};
    int count = 0;
    const auto mask = scales[std::size_t(validScale(scale))].mask;
    for (int interval = 0; interval < 12; ++interval)
        if ((mask & (1u << interval)) != 0)
            intervals[std::size_t(count++)] = interval;

    const auto position = std::clamp(finiteOr(chord, 0.0f), 0.0f, 1.0f);
    const auto degree = int(std::round(position * float(count - 1)));
    std::array<float, 3> notes {};
    for (int voice = 0; voice < 3; ++voice)
    {
        const auto scaleDegree = degree + voice * 2;
        notes[std::size_t(voice)] = float(60 + pitchClass(root)
            + intervals[std::size_t(scaleDegree % count)] + 12 * (scaleDegree / count));
    }
    return notes;
}

// MIDI-root mode changes the key; all-delay mode also follows the received note's octave.
inline int rootForParameters(const Parameters& parameters) noexcept
{
    if (parameters.midiMode != 0 && parameters.midiNote >= 0)
        return std::clamp(parameters.midiNote, 0, 127) % 12;
    return pitchClass(parameters.root);
}

inline std::array<float, 3> chordNotes(const Parameters& parameters) noexcept
{
    return chordNotes(rootForParameters(parameters), parameters.scale, parameters.chord);
}

// Per-voice offsets remain relative to their chord tones when the key or degree changes.
// Sync uses voice one's base note before adding each voice's independent detune ratio.
inline float baseMidiForVoice(const Parameters& parameters, int voice) noexcept
{
    if (parameters.midiMode == 2 && parameters.midiNote >= 0)
        return float(std::clamp(parameters.midiNote, 0, 127));
    const auto selectedVoice = parameters.syncTimes ? 0 : std::clamp(voice, 0, 2);
    const auto notes = chordNotes(parameters);
    auto note = notes[std::size_t(selectedVoice)]
        + std::clamp(finiteOr(parameters.voices[std::size_t(selectedVoice)].pitchOffset, 0.0f), -24.0f, 24.0f);
    if (parameters.scaleLock)
        note = float(quantizeMidi(note, rootForParameters(parameters), parameters.scale));
    return note;
}

// Octave locks choose targets only; the audio engine can still glide between those targets.
inline float midiForVoice(const Parameters& parameters, int voice) noexcept
{
    const auto base = baseMidiForVoice(parameters, voice);
    auto octaves = std::clamp(finiteOr(parameters.octaveDown, 0.0f), -1.0f, 4.0f);
    if (parameters.octaveMode == 2)
        octaves = std::round(octaves);
    const auto shifted = base - 12.0f * octaves;
    if (parameters.octaveMode == 1)
        return float(quantizeMidi(shifted, rootForParameters(parameters), parameters.scale));
    return shifted;
}

inline double frequencyForVoice(const Parameters& parameters, int voice) noexcept
{
    const auto detune = std::clamp(finiteOr(parameters.detunePercent, 0.0f), 0.0f, 5.0f);
    return 440.0 * std::exp2((double(midiForVoice(parameters, voice)) - 69.0) / 12.0)
        * (1.0 + double(std::clamp(voice, 0, 2)) * double(detune) / 100.0);
}

// Describe familiar triads; unusual scales retain an honest generic chord description.
inline const char* chordQuality(const std::array<float, 3>& notes) noexcept
{
    const auto root = int(std::lround(finiteOr(notes[0], 60.0f)));
    const auto third = pitchClass(int(std::lround(finiteOr(notes[1], 64.0f))) - root);
    const auto fifth = pitchClass(int(std::lround(finiteOr(notes[2], 67.0f))) - root);
    if (third == 4 && fifth == 7) return "major";
    if (third == 3 && fifth == 7) return "minor";
    if (third == 3 && fifth == 6) return "diminished";
    if (third == 4 && fifth == 8) return "augmented";
    if (third == 2 && fifth == 7) return "sus2";
    if (third == 5 && fifth == 7) return "sus4";
    return "scale chord";
}
} // namespace tuned_delay
