# Use Generated Delay in Ableton Live

## Install and open the window

1. Build and test the plug-in with [the VS Code workflow](DEVELOPMENT.md), then unload any old Generated Delay instance or close Live.
2. Run **VST3: install** in VS Code. It installs the complete `Generated Delay.vst3` bundle to `%LOCALAPPDATA%\Programs\Common\VST3` by default. If you received a ZIP, extract it and copy the entire `.vst3` directory into that folder.
3. Open **Ableton Live 10.1 or newer, 64-bit**. Open **Preferences → Plug-Ins**; in newer Live versions this may be under **Settings → Plug-Ins**.
4. Enable **Use VST3 Plug-In Custom Folder** and choose the actual folder corresponding to `%LOCALAPPDATA%\Programs\Common\VST3`. In Explorer, paste that path into the address bar to open it, then use that location in Live's folder picker.
5. Click **Rescan**. Search Live's browser under **Plug-Ins → VST3** for **Generated Delay** and drag it onto an audio track, or after an instrument on a MIDI track.
6. Click the plug-in device's **wrench** button to open its custom window. You should see three voice columns with pitch, scale, feedback, and level controls, plus the shared root and lower-row controls. The device's small host panel is separate from this custom window.

The install folder is user-local; enabling only VST3 system folders does not scan it. Keep the full bundle structure together rather than copying just the binary inside it. If you already use another VST3 custom folder, keep that setting and place the complete bundle in your existing folder instead.

## Make a first sound

For a quick start, play audio through the effect and click **C MAJOR**. This replaces **all current settings** with the C/E/G recipe below, including root, scales, pitches, levels, feedback, octave offset, detune, and mix. Set it manually instead if you want to learn each control:

1. Play a drum loop, a pluck, or another short sound through the track. An instrument track needs an instrument before Generated Delay; the effect does not generate sound by itself.
2. Set **ROOT** to **C** and choose **Major (Ionian)** on all three voices.
3. Set the three **PITCH / MIDI NOTE** knobs to **60**, **64**, and **67** for C, E, and G. The readouts show C4, E4, and G4 before offsets; this project uses **C4 = MIDI 60**, while Live's octave labels may differ.
4. Set each **FEEDBACK** to about **85%** and each **LEVEL** to about **65%**.
5. Set **OCTAVES DOWN** and **DETUNE STEP** to **0**, and **DRY / WET** to **35%**. Listen for a short chord-like resonance around the input.
6. Lower the tuning by turning **OCTAVES DOWN** upward toward **1.00**, or add a small **DETUNE STEP** for beating between nearby resonances. Try the same target pitch on all voices to hear detune more clearly.

Drag a dial to adjust it; click its value field to type an exact number. Double-click a dial to restore its default. Use **Tab** to move keyboard focus between controls, and hover for tooltips. Scale and root changes update the snapped note, while the frequency readout includes the octave and detune offsets.

## Controls and tuning

The effect has three parallel resonant comb delays. A musical frequency defines a period, `period seconds = 1 / frequency Hz`; the engine compensates the delay tap for feedback-filter phase to keep its resonance tuned. The same input feeds each voice, with independent stereo histories.

| Control | Behavior |
| --- | --- |
| **ROOT** | Shared scale root C through B, including sharps. |
| Per-voice **PITCH / MIDI NOTE** | Target MIDI note from 36 to 96. It snaps to the nearest note in that voice's selected scale and shared root; equal-distance ties choose the lower note. The readout shows the snapped note before offsets. |
| Per-voice **Scale** | Chooses that voice's allowed notes from the 17 scales below. |
| Per-voice **FEEDBACK** | 0–97%; higher values ring longer. Input excitation decreases as feedback rises to control resonant gain. |
| Per-voice **LEVEL** | 0–100% of that voice's contribution. The wet sum has a fixed one-third gain per voice. |
| **OCTAVES DOWN** | Continuous 0–3 octave lowering, applied to all voices after scale snapping. Fractional values intentionally shift the absolute pitches away from the original scale notes. |
| **DETUNE STEP** | 0–1% frequency step: voice 1 gets 0%, voice 2 gets +step%, voice 3 gets +2 × step%. Each offset multiplies that voice's own base frequency. Higher frequency means a shorter delay and higher tuning. |
| **DRY / WET** | Blends from immediate unprocessed input at 0% to only the three delay voices at 100%. |

For example, at **DETUNE STEP = 1%**, voice 2 uses its base frequency × 1.01 and voice 3 uses its base frequency × 1.02. If their pitch or scale settings differ, their base frequencies differ too. The tuning order is **pitch target → root/scale snap → octave down → detune**. Parameter changes are smoothed briefly to reduce abrupt delay jumps; pitch automation glides between settings.

The pitch knob's 36–96 target range is separate from the resulting tuning: nearest-scale snapping can select an adjacent note just outside that target range, and octave down can lower the result further. Frequency readouts show the final requested tuning. This is a resonant audio effect, with no tempo sync, pitch shifter, audio-to-MIDI conversion, or pitch detection. It colors existing sound and does not guarantee pitch correction of arbitrary input. The dry path has no added processing latency and the plug-in reports zero extra latency; wet audio necessarily arrives after its delay time.

## Available scales

Every voice has the same 17 choices, relative to the shared root:

- Chromatic
- Major (Ionian)
- Natural Minor (Aeolian)
- Harmonic Minor
- Melodic Minor (ascending)
- Major Pentatonic
- Minor Pentatonic
- Blues
- Dorian
- Phrygian
- Lydian
- Mixolydian
- Locrian
- Whole Tone
- Diminished (half-whole)
- Diminished (whole-half)
- Harmonic Major

## Save, automate, and iterate

Save your Live Set to recall plug-in parameters. Use Live's device **Configure** mode to expose parameters by moving the corresponding plug-in controls, then automate them with Live's usual automation envelopes. Root, scale, pitch, feedback, level, octave down, detune, and mix are host parameters. Saved state contains their values; it does not preserve the audio already ringing inside the delay buffers.

When testing a code change, save and build in VS Code, run the tests, unload the plug-in or close Live, install the new bundle, then reopen and rescan/reload as needed. Open the wrench window to check a UI edit. Use a fresh instance when checking new defaults, because an existing Set recalls its saved values.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Generated Delay is missing | Use 64-bit Live 10.1+, enable the VST3 **custom** folder, confirm its path, and rescan. Hold **Alt** while clicking Rescan for Live's full plug-in rescan. |
| Wrong version opens | Remove duplicate installed copies, verify the selected folder, close Live before installation, and reopen a fresh instance. |
| Only Live's small device panel appears | Click the device's wrench button to show the custom plug-in window. |
| No sound | Confirm the track receives audio, its device is enabled, and an instrument precedes the effect on a MIDI track. Check voice levels when using 100% wet. |
| Sound stays unpitched | Try a short, broad-spectrum input, increase feedback, and compare wet/dry settings. Resonance adds coloration; it does not retune every part of the input. |
| Pitch differs from the selected note | Check root, scale, octave down, and detune. Compare MIDI numbers if Live uses a different octave naming convention. |
| File replacement fails | Unload all instances or close Live and any other plug-in hosts, then install again. |

Native Windows and Ableton behavior needs checking on your Windows machine; the cloud development environment is Linux.
