# Time Schism

## Basic development environment

Use **VS Code on Windows x64** with:

- [VS Code](https://code.visualstudio.com/) and its **C/C++** (`ms-vscode.cpptools`) and **CMake Tools** (`ms-vscode.cmake-tools`) extensions.
- Standalone [Microsoft C++ Build Tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/): select **Desktop development with C++**, including the **MSVC v143 x64/x86 build tools** and a **Windows 10 or Windows 11 SDK**. Build Tools supplies the compiler; VS Code remains the editor. No full IDE installation is required.
- [CMake 3.22 or newer](https://cmake.org/download/), [Ninja](https://github.com/ninja-build/ninja/releases), and [Git](https://git-scm.com/download/win), available on `PATH`.
- An Internet connection for the first download of the pinned **JUCE 8.0.6** dependency.

Restart VS Code after installing tools. The Windows helper prepares the x64 compiler environment automatically.

## Open, build, and install

In PowerShell:

```powershell
git clone https://github.com/pktsnffr/generated_delay_vst.git
cd generated_delay_vst
code .
```

In VS Code, press **Ctrl+Shift+P**, choose **Tasks: Run Task**, then run these tasks in order:

1. **VST3: configure** — prepare the Ninja Release build.
2. **VST3: build** — compile the effect and tests.
3. **VST3: test** — run the DSP, VST3 audio, and custom-editor construction tests.
4. **VST3: package** — export a ZIP containing the complete VST3 bundle.
5. **VST3: install** — copy the bundle into your user-local VST3 folder. Unload the plug-in or close Live before replacing an installed build.

The same actions are available from the repository's PowerShell terminal:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Configure
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Build
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Test
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Package
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Install
```

The execution-policy option applies only to that PowerShell process. Each action refreshes configuration and reuses incremental build outputs; package and install also run the tests before exporting or copying. Build output is `build/windows-release/TimeSchism_artefacts/Release/VST3/Time Schism.vst3`; the ZIP is `dist/Time-Schism-Windows-x64.zip`. A `.vst3` bundle is a directory: keep all its contents together.

In **Ableton Live 10.1 or newer, 64-bit**, enable **Use VST3 Plug-In Custom Folder**, select `%LOCALAPPDATA%\Programs\Common\VST3`, and rescan. Add **Time Schism** to a track and click its wrench button to open the custom window.

See [the VS Code development walkthrough](docs/DEVELOPMENT.md) for your first source edit, rebuilding, exporting, and troubleshooting. See [using the plug-in in Live](docs/USING_IN_LIVE.md) for installation, the interface, and a first sound recipe.

## The effect

![Time Schism's Windows 95 inspired interface, with stereo and saturation controls shown](docs/images/time-schism.png)

Time Schism is a three-voice resonant delay with an angular gray, chartreuse, and maroon interface and blood-drop dials. Choose a global root, one of 17 scales, and a chord degree; the three voices follow the chord automatically. Each pitch knob offsets its chord tone by **−24 to +24 semitones**. The dynamic chord button restores those offsets to zero while keeping your selected key and chord.

The large octave control ranges from **one octave up to four down**, with Free, Scale, and Octave target locks. Add **0–5% detune**, stereo pan or detune-linked spread, linked feedback/levels, a dry toggle, or MIDI root/all-delay control. A pink-noise exciter starts near inaudible and reaches a **0 dBFS source peak ceiling** at maximum, so the delays can ring without external audio. [The Live guide](docs/USING_IN_LIVE.md) covers routing, sound recipes, and each control.

Open **SATURATION** for optional distortion inside the delay stages: enable it, then shape the sound with Drive, internal Headroom, Soft/Tape/Hard clip curves, and Knee. **CLIP** temporarily overrides the chosen curve with hard clipping. Saturation starts bypassed and retains the existing wet gain and output ceiling. See [the saturation recipe](docs/USING_IN_LIVE.md#saturate-the-delay-stages).

This effect colors audio through tuned resonance. It does not detect or correct the input's pitch. [Control details and tuning behavior](docs/USING_IN_LIVE.md#controls-and-tuning) explain the scale and offset order.

## Tests and platform validation

The Linux x64 Release build and all five DSP, VST3, MIDI, editor, and processor checks pass. The Windows tasks and CI workflow use MSVC and Ninja to build, test, and package the bundle. Native Windows and Ableton behavior remain unverified here. See [development checks and their scope](docs/DEVELOPMENT.md#development-checks).

## Licensing

Original project code uses the [MIT license](LICENSE). JUCE is a separate dependency with commercial/AGPLv3 terms. Review JUCE and other third-party licenses before distribution; the project's MIT license does not replace their requirements.
