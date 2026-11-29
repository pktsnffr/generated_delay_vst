# Use Time Schism in Ableton Live

## Install and open the window

1. Build and test the plug-in with [the VS Code workflow](DEVELOPMENT.md), then unload its old instances or close Live.
2. Run **VST3: install** in VS Code. It installs the complete `Time Schism.vst3` bundle to `%LOCALAPPDATA%\Programs\Common\VST3` by default. If you received `Time-Schism-Windows-x64.zip`, extract it and copy the entire `.vst3` directory into that folder.
3. Open **Ableton Live 10.1 or newer, 64-bit**. Open **Preferences → Plug-Ins**, or **Settings → Plug-Ins** in newer Live versions.
4. Enable **Use VST3 Plug-In Custom Folder** and choose the actual folder corresponding to `%LOCALAPPDATA%\Programs\Common\VST3`. In Explorer, paste that path into the address bar to open it, then select that location in Live's folder picker.
5. Click **Rescan**. Search **Plug-Ins → VST3** for the host product **Time Schism** and drag it onto an audio track, or after an instrument on a MIDI track.
6. Click the device's **wrench** button. The custom **Time Schism** window has three voice columns, blood-drop dials, a large octave control, and an angular gray, chartreuse, and maroon skin. Live's small device panel is separate from this window.

The install location is a custom VST3 folder; enabling only system folders does not scan it. Keep the entire bundle together. If you already use another custom VST3 folder, install into that existing folder instead; see [the destination override](DEVELOPMENT.md#5-export-and-install-the-complete-bundle).

After upgrading from the previous product name, close Live, remove its obsolete installed bundle if it creates a duplicate, install Time Schism, and rescan. The plug-in keeps its underlying host identity and attempts to migrate legacy parameter state. Save a backup of important Sets and check their tuning and automation after upgrading; exact reproduction of every old state is not guaranteed.

## Make a first sound

1. Play a drum loop, pluck, or another short sound through the effect. On a MIDI instrument track, place Time Schism after the instrument so it receives audio.
2. Choose **ROOT C**, **SCALE Major (Ionian)**, and the first **CHORD** degree. The chord is C/E/G, with **C4 = MIDI 60**. Live's octave labels may differ.
3. Click the dynamic chord button to reset all three **PITCH OFFSET** controls to **0**. Its label follows the selected root, scale, degree, and chord quality. It changes only those offsets; it keeps your key, chord, and other controls.
4. Enable **Scale lock**; leave **Sync**, **Stereo**, and **Pan <> detune** off. Set **OCTAVES DOWN** to **0** with **OCTAVE LOCK Free**, **DETUNE** to **0%**, and **PINK NOISE** to **OFF**.
5. Try **85% FEEDBACK**, **80% LEVEL**, **Dry on**, and **DRY / WET 50%**. Enable **Link feedback** or **Link level** when you want one knob to change all three voices.
6. Turn **CHORD** to move through the selected scale's triads. Change **ROOT** to transpose the chord automatically. Turn **OCTAVES DOWN** toward **1** for one octave lower, or add a little detune for movement.

Drag a dial, or type an exact value in its field. Double-click restores a dial's default. Use **Tab** to move keyboard focus and hover controls for tooltips. Readouts reflect the current tuning and global offsets.

### Ring the delays without incoming audio

Keep the track and plug-in active. Set **Dry off**, **DRY / WET 100%**, and raise **PINK NOISE** gradually from **OFF** until the resonators become audible. The beginning of its travel is intentionally near inaudible. Pink noise excites the resonators internally; no audio input is needed. Turn it back to **OFF** to stop the generator and let existing feedback tails decay.

At exactly **0**, the noise control is **OFF**: its generator stops advancing and its last sample fades out briefly. Positive knob positions map from **−96 to 0 dBFS** using `dBFS = −96 + 96 × position`, with position from 0 to 1. At maximum the readout is **0.0 dBFS**, the bounded pink-noise source's peak ceiling; the generated noise's RMS is naturally lower. Gain changes are smoothed. Noise feeds only the wet resonators, and the final output also depends on mix, voice levels, and feedback.

## Controls and tuning

Time Schism uses three parallel short resonant comb delays. A musical frequency defines a period, `period seconds = 1 / frequency Hz`; the engine compensates the delay tap for feedback-filter phase. The controls choose the resonance, rather than detecting or correcting the pitch of incoming sound.

| Control | Behavior |
| --- | --- |
| **ROOT** | Global scale root C through B, including sharps. Changing it revoices the current chord automatically. MIDI Root mode temporarily follows the incoming note's pitch class. |
| **SCALE** | One global selection from the 17 scales below. It governs chord construction and scale-locked targets. |
| **CHORD** | Selects a degree of the current scale. Each triad stacks every other scale note from that degree; the number of degrees follows the scale's note count. |
| Dynamic chord button | Shows the current key/scale, degree, and chord quality. Resets all three pitch offsets to zero while keeping the selected key and chord. |
| Per-voice **PITCH OFFSET** | **−24 to +24 semitones** relative to that voice's chord tone, with zero following the chord. These are offsets, not absolute MIDI-note targets. |
| **Scale lock** | Snaps the individual offset notes to the global root/scale. Turn it off for free offsets; an octave mode can still snap the final target separately. Equal-distance scale ties choose the lower note. |
| Per-voice **FEEDBACK** | **0–99.5%**; higher values ring longer. Very high settings can retain tails for a long time. |
| **Link feedback / Link level** | Copy a changed feedback or level value across all voices, including host automation. Turn the link off to edit voices independently. |
| Per-voice **LEVEL** | Controls that voice's wet contribution. Equal-power voice summation and feedback makeup compensate damping/interpolation losses to restore useful wet loudness. |
| **Sync** | Uses voice 1's base note for all three voices, ignoring voices 2 and 3's offsets while enabled, before each voice's independent detune ratio. With detune above zero the final delays still differ. |
| **OCTAVES DOWN** | **−1 to +4 octaves**: positive values lower the voices; negative values raise them. Thus −1 is one octave up and +4 is four down. |
| **OCTAVE LOCK** | **Free** allows continuous offsets; **Scale** snaps the final shifted note to the selected scale; **Octave** rounds the octave control to whole octaves. |
| **DETUNE** | **0–5%** step: voice 1 uses ×1, voice 2 uses ×(1 + step/100), voice 3 uses ×(1 + 2 × step/100). Higher frequency gives a shorter delay and higher tuning. |
| **Stereo** | Shows/enables the three wet **PAN** controls. When off, manual pan has no effect and the input's stereo image is preserved at centered wet pan. Mono operation ignores pan. |
| **Pan <> detune** | Overrides manual pan: voice 1 goes left by detune/5, voice 2 stays centered, and voice 3 goes right by detune/5. At 0% all are centered; 5% gives full outside spread. Enable Stereo to hear it. |
| **Dry** | Removes only the dry contribution when off. It does not change the wet-mix setting, so choose 100% wet for the full wet output alone. |
| **DRY / WET** | Sets the dry/wet blend; with Dry off, the existing wet amount remains. |
| **MIDI MODE** | **Off**, **Root**, or **All delays**; see [MIDI routing and note priority](#route-midi-to-the-effect). |
| **PINK NOISE** | OFF at zero; positive positions map from −96 to 0 dBFS, with a 0 dBFS source peak ceiling at maximum. Feeds only the wet resonators. |

The tuning order is **key/scale/chord → voice offsets and Scale lock → Sync base selection → octave target mode → independent detune**. In All delays MIDI mode, a held note replaces the chord/offset base. Target locks choose destinations; the engine still smooths changes over about **20 ms**, so pitch can glide between locked targets. Free fractional octave settings intentionally shift pitches between scale notes.

For example, **DETUNE 5%** multiplies voice 2's own base frequency by **1.05** and voice 3's by **1.10**. Different chord tones still have different bases. Enable Sync for a common base, then add detune for close moving resonances. Normalization cannot prevent every cancellation: different notes and detune intentionally change phase relationships over time.

The audio engine limits requested frequencies to **0.5 Hz through 0.4 × the current sample rate**. The interface shows the actual limited note/cents/frequency; an **asterisk (`*`)** marks a request that reached this boundary.

There is no tempo sync, audio-to-MIDI conversion, input pitch detection, or corrective pitch shifter. The dry path has no added processing latency and the plug-in reports zero extra latency; wet audio necessarily arrives after its delay time.

## Saturate the delay stages

Click **SATURATION** in the header to expand the controls; the button also shows the stage's ON/OFF status. Opening the panel does not turn saturation on: the separate **Enable** control starts **off**, preserving the unsaturated behavior for older settings. The window grows from **1100 × 820** to **1100 × 1000** while the panel is open.

| Control | Range and behavior |
| --- | --- |
| **Enable** | Off by default; enables the nonlinear stage inside each delay. |
| **Drive** | **0–36 dB**, default **18 dB**. Pushes the internal waveshaper harder. Reciprocal makeup restores the linear-region gain before samples enter the delay history, so the net linear feedback gain is not multiplied. |
| **HEADROOM** | **0–24 dB**, default **12 dB**. Sets the internal stage's symmetric ceiling, from amplitude 1 to about 15.85. Internal signals may exceed 0 dBFS before output normalization. |
| **Curve** | **Soft**, **Tape**, or **Hard clip**. Soft rounds with a tanh-shaped curve; Tape uses a different, atan-shaped rounding; Hard clip cuts at the internal ceiling. |
| **CLIP** | Off by default. While on, overrides the selected curve with hard clipping at the HEADROOM limit and disables Curve/Knee editing without changing their values. Turning it off restores the selected Curve. |
| **Knee** | **0–100%**, default **50%**. Chooses where the unity-slope linear region ends as a percentage of the internal ceiling. A higher value leaves less room for rounding; 100% becomes hard clipping. Knee has no effect with CLIP on or the Hard clip curve selected. |

To try it, play audio or activate pink noise, set **Dry off** and **DRY / WET 100%**, open SATURATION, and enable the stage. Choose **Drive 24 dB**, **Headroom 6 dB**, **Knee 50%**, and **Soft**, with **CLIP off**. Raise feedback to hear distorted repeats accumulate, then toggle **CLIP** to compare hard clipping with one button. Turn CLIP off to return to Soft, or bypass saturation to compare with the original resonator sound.

Each delay write follows **Drive × (new excitation + filtered feedback) → bounded curve → divide by Drive → delay history**. The drive and reciprocal makeup cancel in the linear region; changing Drive does not rescale audio already stored in the tail. Heavy clipping can still reduce output level and change perceived loudness.

The existing feedback makeup, equal-power voice summation, and final wet peak ceiling remain in place. Internal headroom above 0 dBFS therefore does not mean the final wet output exceeds its **0 dBFS peak ceiling**. The dry path is unchanged, so incoming dry audio already above 0 dBFS is not limited by this feature.

The transfer graph shows the curve relative to internal headroom; Drive changes how hard audio hits it rather than the normalized curve's outline. Drive, headroom, knee, bypass, and curve changes are smoothed. Stronger nonlinear shaping adds harmonics and can alias; this stage does **not** use oversampling.

## Route MIDI to the effect

MIDI controls tuning while audio continues through the effect track. In Live, use an extra MIDI track:

1. Put **Time Schism** on the audio/effect track that already receives your sound, or after an instrument on its track.
2. Create a separate MIDI track. Select your keyboard under **MIDI From**, or place a MIDI clip on this track.
3. Set its **MIDI To** first chooser to the track holding Time Schism. If Live offers a second device chooser, select the **Time Schism** plug-in as the MIDI destination. Plug-in MIDI targeting depends on the Live/device routing options available; selecting only the destination track may not select the effect.
4. For a keyboard, set the sending MIDI track's **Monitor** to **In**, or use **Auto** and arm it. For a clip, play the clip with monitoring configured so clip MIDI reaches the chosen destination.
5. Select **Root** or **All delays** in the plug-in. Keep the audio routing on the destination track; this MIDI route does not supply or replace its audio input. Alternatively, use the internal pink-noise exciter for the sound source.

**Root** takes the pitch class of the last held note as the scale root; its octave does not replace the chord register. **All delays** uses the held MIDI note including its octave as all three base notes, overriding chord tones and pitch offsets while held. The global octave mode and independent detune still apply.

Notes use **last-note priority**. Releasing the newest note returns to the next held note; releasing all notes returns to the manual key/chord settings. Sustain holds notes until released. MIDI CC **123** (All Notes Off) or **120** (All Sound Off) clears held notes on its MIDI channel; notes held on other channels remain. In Off mode, incoming MIDI does not control tuning.

## Available scales

The global scale has these 17 choices, all relative to ROOT:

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

Save your Live Set to recall plug-in parameters. Use Live's device **Configure** mode to expose parameters by moving plug-in controls, then automate them with Live's envelopes. Feedback and level links also apply to parameter automation. The dynamic chord button changes the three offset parameters; it is a reset action rather than a separate sound generator.

Saved state retains parameter values, not audio already ringing in the delay buffers or held MIDI notes. When checking new defaults, use a fresh instance rather than a Set that restores older values.

For code changes, save and build in VS Code, run the tests, unload the plug-in or close Live, install the new bundle, then reopen and rescan/reload as needed. Open the wrench window to inspect UI edits.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Time Schism is missing | Use 64-bit Live 10.1+, enable the VST3 custom folder, check its path, and rescan. Hold Alt while clicking Rescan for a full plug-in rescan. |
| Old product name or wrong build opens | Close Live, remove obsolete duplicate bundles, install the full Time Schism bundle, and rescan. Keep backups of important Sets before upgrading. |
| Only Live's small device panel appears | Click its wrench button to open the custom Time Schism window. |
| No sound | Check track audio/monitoring, voice levels, and wet amount. On an instrument track, place the effect after the instrument. For no-input sound, activate pink noise and use wet output. |
| MIDI changes nothing | Check the sending track's MIDI To track/device choosers, monitoring/arm state, and the plug-in's MIDI MODE. Audio still needs its own route or the noise exciter. |
| Pitch is different from the selected chord | Check offsets, Scale lock, Sync, octave mode, detune, and held MIDI. Compare MIDI numbers if Live uses different octave labels. |
| Pan knobs are missing or ignored | Enable Stereo; disable Pan <> detune to use manual pan. |
| Noise is inaudible near the start of the knob | Expected: the active range starts near −96 dBFS. Raise it gradually; maximum is a 0 dBFS source peak ceiling, and wet output also depends on levels, feedback, and mix. |
| Tails continue after noise is OFF | Noise excitation stops at zero, but existing resonator energy decays according to feedback. |
| File replacement fails | Unload all instances or close Live and other hosts, then install again. |

Native Windows and Ableton behavior needs checking on your Windows machine; the cloud development environment is Linux.
