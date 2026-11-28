# Generated Delay

## Basic development environment

For a Windows x64 VST3 build, install:

- **Visual Studio 2022** with the **Desktop development with C++** workload and a Windows 10 or Windows 11 SDK.
- **CMake 3.22 or newer**. Visual Studio's bundled CMake is suitable when it meets this version.
- **Git** and an Internet connection for the initial JUCE download.

Clone the project and open a terminal in its directory:

```powershell
git clone https://github.com/pktsnffr/generated_delay_vst.git
cd generated_delay_vst
```

CMake downloads the pinned **JUCE 8.0.6** dependency automatically. To use an existing copy of that JUCE version, add `-DJUCE_SOURCE_DIR="C:/path/to/JUCE"` to the configure command.

## Build the Windows VST3

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target GeneratedDelay_VST3
```

The export is the complete bundle directory:

```text
build/GeneratedDelay_artefacts/Release/VST3/Generated Delay.vst3
```

Copy **the whole `Generated Delay.vst3` directory**, including its contents, to:

```text
C:\Program Files\Common Files\VST3\
```

Writing there may require administrator permission. In **Ableton Live 10.1 or newer (64-bit)**, open **Preferences → Plug-Ins**, enable **Use VST3 Plug-In System Folders**, and rescan. Add **Generated Delay** as an audio effect on an audio or instrument track. Close or unload the plug-in before replacing an installed bundle, then reopen it after copying the new build.

The included Windows GitHub Actions workflow also builds x64, runs the DSP and VST3 bundle tests, and packages the complete bundle as a ZIP artifact when run on GitHub.

## Edit, rebuild, export, and use

Open the checkout folder in Visual Studio or your preferred editor. Major code blocks contain comments explaining their role.

| File | What to edit |
| --- | --- |
| `Source/TunedDelayDSP.h` | Scale catalog, note quantization, delay tuning, feedback, and audio processing |
| `Source/PluginProcessor.cpp` and `.h` | Host parameters, audio buses, automation, and saved state |
| `Source/PluginEditor.cpp` and `.h` | The plug-in window, layout, labels, and controls |
| `tests/DspTests.cpp` | Framework-free audio engine checks |
| `tests/Vst3SmokeTest.cpp` | VST3 loading, stereo rendering, and lifecycle checks |
| `CMakeLists.txt` | Build targets, source list, and JUCE dependency |

After editing, run the same build command:

```powershell
cmake --build build --config Release --target GeneratedDelay_VST3
```

If you change CMake configuration or add source files, rerun the configure command first. Copy the rebuilt VST3 bundle to the system folder and rescan or reload it in Live. Keep generated files in `build/`; edit the source files in the checkout.

## Controls and sound

Generated Delay runs **three parallel short resonant comb delays**. Each delay's time follows a musical period: `period seconds = 1 / frequency Hz`. The engine compensates the delay tap for the feedback filter's phase to keep the resonance tuned. Feedback creates a tuned resonance, while each voice's level controls its contribution.

- **Root:** the shared scale root, chosen from **C through B**, including sharps.
- **Pitch:** an independent target for each voice, covering MIDI notes **36–96**. The target snaps to the nearest note in that voice's selected scale; equally near notes snap downward. The note-label convention is **C4 = MIDI 60**; Live's octave labels may differ. This is a tuning control; it does not detect the input's pitch.
- **Scale:** selected independently for each voice, relative to the shared root.
- **Feedback:** adjusts resonance independently for each voice, from **0–97%**. Higher settings sustain the resonance longer; the engine reduces input excitation as feedback rises to keep resonant gain controlled.
- **Voice level:** sets each delay voice's output level.
- **Octave down:** continuously lowers all three voices by **0–3 octaves**. Fractional octave settings intentionally move the absolute pitches between the selected scale's original notes.
- **Detune:** sets a frequency step from **0–1%**. Voice 1 stays at its base frequency, voice 2 uses `base × (1 + step)`, and voice 3 uses `base × (1 + 2 × step)`. For example, a 1% setting adds 1% and 2% to voices 2 and 3. Raising frequency shortens the delay and raises its tuning.
- **Wet mix:** blends from the unprocessed dry signal to the combined delay voices. The three wet voices are summed with a fixed one-third gain per voice.

Each voice offers these **17 scales**: Chromatic; Major (Ionian); Natural Minor (Aeolian); Harmonic Minor; Melodic Minor (ascending); Major Pentatonic; Minor Pentatonic; Blues; Dorian; Phrygian; Lydian; Mixolydian; Locrian; Whole Tone; Diminished (half-whole); Diminished (whole-half); and Harmonic Major. Scale snapping happens first, then the shared octave offset and detune are applied.

To start, feed a drum loop, pluck, or other short sound into the effect. Select root C, Major on all three voices, and pitches 60, 64, and 67 for a C-major chord resonance. Try 85% feedback and 35% wet mix, with octave down and detune at zero; then raise detune slightly for beating between the resonances. Controls support host automation and Live Set recall. Pitch changes glide briefly to avoid abrupt delay jumps.

This is a resonant delay effect. There is no tempo sync, pitch shifter, or audio-to-MIDI conversion. Tuning changes the comb's resonance and coloration; it does not guarantee that arbitrary incoming audio becomes a corrected musical note. The dry path has no added processing latency and the plug-in reports zero additional latency; the wet signal necessarily arrives after its selected delay time.

## Run the tests

With the Windows plug-in build configured:

```powershell
cmake --build build --config Release --target TunedDelayTests Vst3SmokeTests
ctest --test-dir build -C Release --output-on-failure
```

For a framework-free DSP test build that does not download or compile JUCE:

```powershell
cmake -S . -B build-dsp -DBUILD_PLUGIN=OFF
cmake --build build-dsp --config Release --target TunedDelayTests
ctest --test-dir build-dsp -C Release --output-on-failure
```

The native test suite checks rendered tuning across 44.1–192 kHz, scale snapping, stereo isolation, block continuity, feedback stability, and actual VST3 loading and stereo rendering. The DSP-only configuration is also suitable for supported Linux or macOS C++ development environments with CMake. Windows VST3 loading and Ableton behavior require validation on Windows with Live installed; this cloud machine runs Linux. Use the documented MSVC build on Windows; JUCE 8.0.6 does not support MinGW.

Validated in the cloud: Linux x64 Release VST3 build and both CTest tests (`TunedDelayDSP` and `Vst3Bundle`) passed. The DSP suite also passed AddressSanitizer/UndefinedBehaviorSanitizer checks. The Windows CI workflow has been added but has not been run here.

## Licensing

Original project code is provided under the [MIT license](LICENSE). JUCE is a separate third-party dependency with its own commercial/AGPLv3 licensing terms. Review JUCE's current terms and any other bundled third-party licenses before distributing a plug-in; this repository's MIT license does not replace those obligations.
