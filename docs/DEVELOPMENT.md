# Develop Time Schism in VS Code

## 1. Install the Windows tools

Use the prerequisites in the [README](../README.md#basic-development-environment): VS Code, the C/C++ and CMake Tools extensions, standalone Microsoft C++ Build Tools with the Desktop development with C++ workload and Windows SDK, CMake 3.22+, Ninja, and Git. The compiler is MSVC; the editor and task interface are VS Code.

Open a new PowerShell terminal after installing. Check the tools on `PATH`:

```powershell
git --version
cmake --version
ninja --version
```

The helper script discovers the installed Build Tools and loads their **x64** compiler environment. You do not need to open a developer command prompt. The first configuration downloads a checksummed, pinned JUCE 8.0.6 archive.

## 2. Open the checkout

```powershell
git clone https://github.com/pktsnffr/generated_delay_vst.git
cd generated_delay_vst
code .
```

Alternatively use **File → Open Folder** in VS Code and select `generated_delay_vst`. Install the recommended extensions if prompted. Open the repository root, where `CMakeLists.txt`, `.vscode`, and `scripts` live.

Use **Ctrl+Shift+P → Tasks: Run Task** for the tasks below. These tasks invoke the Windows helper and prepare its compiler environment. Use them for the documented workflow even if the CMake Tools extension also offers its own buttons.

## 3. Make a visible first edit

1. Open `Source/PluginEditor.cpp`.
2. Search for the text `Time Schism` in the title drawing code.
3. Change the title string to `MY TIME SCHISM` and save the file with **Ctrl+S**.

This changes the heading inside the custom plug-in window. It leaves the host's **Time Schism** product name and existing parameter IDs intact. Use the same edit/build/install loop for later UI or DSP work; major code blocks contain comments explaining their purpose.

## 4. Configure, build, and test

Run **VST3: configure**, then **VST3: build**, then **VST3: test**, waiting for each task to finish. A failed task prints the command output in VS Code's terminal; fix its reported error before proceeding.

Configuration uses the **windows-release** CMake preset, **Ninja**, **MSVC x64**, and the `build/windows-release` directory. Build compiles the VST3 and test executables. Test runs DSP and processor regressions, plus a small native host that loads the VST3 to check stereo audio, MIDI tuning, and custom-editor construction.

You can run any action from VS Code's PowerShell terminal with:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Configure
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Build
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Test
```

The execution-policy option affects only the new PowerShell process, without changing the machine's saved policy. Every action refreshes configuration; build, test, package, and install reuse incremental build outputs. Test also builds, and package/install also build and test, so after setup you can run the action you need without repeating the full task sequence. Keep your source in the checkout and generated files in `build/`.

## 5. Export and install the complete bundle

Run **VST3: package** to create:

```text
dist/Time-Schism-Windows-x64.zip
```

The bundle itself is:

```text
build/windows-release/TimeSchism_artefacts/Release/VST3/Time Schism.vst3
```

Keep the whole `.vst3` directory, including its internal `Contents` directory. Use the ZIP when transferring the build to another Windows x64 machine; extract it before installation.

Unload Time Schism from Live, or close Live completely, before running **VST3: install**. The default install destination is:

```text
%LOCALAPPDATA%\Programs\Common\VST3\Time Schism.vst3
```

This is a user-local custom VST3 location and normally requires no administrator permission. Follow [the Live setup guide](USING_IN_LIVE.md#install-and-open-the-window), rescan, reload the effect, and click its wrench button. The heading should now read **MY TIME SCHISM**. Revert that one string when you finish the exercise, then rebuild and reinstall if desired.

For an existing custom VST3 folder, pass its parent path to the helper; it appends `Time Schism.vst3`:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\scripts\windows.ps1 -Action Install -Destination 'D:\Audio\VST3'
```

## 6. Repeat the development loop

Save an edit, build, and test. Before replacing the installed bundle, unload the effect or close Live; then install and reopen it. Package when you need a distributable ZIP. Reconfigure after changing CMake options, dependencies, or build configuration. Existing Live Sets store parameters, so use a fresh instance when you want to check changed defaults.

| File | Purpose |
| --- | --- |
| `Source/PluginEditor.cpp` and `.h` | Custom window, layout, labels, dials, and readouts |
| `Source/PluginProcessor.cpp` and `.h` | Host parameters, audio buses, automation, and saved state |
| `Source/MusicTheory.h` | Shared scales, chord voicing, pitch offsets, octave locks, and tuning calculations |
| `Source/TunedDelayDSP.h` | Resonant delays, wet gain, stereo processing, and pink-noise excitation |
| `tests/DspTests.cpp` | Framework-free DSP tests |
| `tests/Vst3SmokeTest.cpp` | Native VST3 loading, audio rendering, and lifecycle checks |
| `tests/ProcessorTests.cpp` | Processor parameters, MIDI, links, and legacy-state regression checks |
| `CMakeLists.txt` and `CMakePresets.json` | Targets, dependencies, and build presets |
| `scripts/windows.ps1` and `.vscode/tasks.json` | Windows configure/build/test/package/install workflow |

## Development checks

For DSP work without downloading or compiling JUCE, use the portable preset in an environment with CMake, Ninja, and an initialized native C++17 compiler:

```sh
cmake --preset dsp-release
cmake --build --preset dsp-release
ctest --preset dsp-release
```

On Windows, use **VST3: test** for the main workflow: its helper initializes the compiler automatically. The standalone DSP preset needs that compiler environment to be initialized already. Its generated files go into `build/dsp-release`.

The DSP suite covers music theory and rendered audio behavior. Native Windows/Linux plug-in configurations register five CTest checks: `TunedDelayDSP`, `Vst3Bundle` for audio rendering, `Vst3Editor` for controller/editor construction and native view support, `Vst3Midi` for plug-in MIDI tuning, and `TimeSchismProcessor` for processor regressions. The editor starts at **1100 × 820**; opening its saturation panel expands it to **1100 × 1000**.

Saturation checks cover generated harmonics, internal headroom, final wet bounds, exact dry/bypass behavior, Drive changes during long tails, allocation-free processing, saved controls, preset defaults, and the expandable GUI with its Clip toggle.

Validated here: the Linux x64 Release build and all five CTest checks pass. DSP tests also pass AddressSanitizer/UndefinedBehaviorSanitizer checks. The README preview is a PNG rendered from the actual editor; its optional capture command is `build-linux/TimeSchismProcessorTests --snapshot /tmp/time-schism-editor.png` in this Linux build.

The editor check constructs the custom editor without attaching a visible host window; it does not verify mouse interactions or Live's embedding. Windows actions and native Windows/Ableton behavior have not been run in this Linux cloud environment. The Windows CI workflow provides a native build/test path when it runs on GitHub. JUCE 8.0.6 requires the supported MSVC toolchain on Windows; MinGW is not supported.

## Troubleshooting

| Problem | Action |
| --- | --- |
| `cmake`, `ninja`, or `git` cannot be found | Install the missing tool, enable its `PATH` option, and fully restart VS Code. Check the version commands above. |
| MSVC/compiler or Windows SDK missing | Open the standalone Build Tools installer, add Desktop development with C++, MSVC v143 x64/x86 tools, and a Windows 10/11 SDK. Restart VS Code and rerun configure. |
| Architecture mismatch | Use the helper tasks, which select x64 MSVC. The plug-in and Live must both be 64-bit. |
| Generator/cache mismatch | Use `build/windows-release` for this Ninja preset. If it contains an incompatible old cache, close build processes and remove only that generated directory, then configure again. Keep source files. |
| Dependency download fails | Check Internet access to GitHub and retry configure after resolving the reported connection error. Preserve the archive's checksum verification. |
| Old UI or code still appears in Live | Save the source, rebuild, unload the old instance or close Live, reinstall, and reload. Check for duplicate installed copies and the custom folder selected in Live. |
| Installation cannot replace a file | Close Live and any other host using the plug-in, then rerun install. |
| No plug-in or no sound | Follow the [Live installation and audio checks](USING_IN_LIVE.md#troubleshooting). |
