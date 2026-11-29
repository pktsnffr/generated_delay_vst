cmake_minimum_required(VERSION 3.22)
project(TimeSchism VERSION 2.0.0 LANGUAGES C CXX)

# Keep the audio engine tests usable without downloading a plug-in framework.
option(BUILD_PLUGIN "Build the JUCE VST3 plug-in" ON)
option(BUILD_TESTING "Build DSP and native VST3 smoke tests" ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ship the MSVC runtime inside the binary rather than requiring a separate installer.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(BUILD_TESTING)
    enable_testing()
    add_executable(TunedDelayTests tests/DspTests.cpp)
    target_include_directories(TunedDelayTests PRIVATE Source)
    if(MSVC)
        target_compile_options(TunedDelayTests PRIVATE /W4)
    else()
        target_compile_options(TunedDelayTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME TunedDelayDSP COMMAND TunedDelayTests)
endif()

if(BUILD_PLUGIN)
    # Windows distribution uses x64; reject accidental Win32 configurations.
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Time Schism requires a 64-bit toolchain. On Windows use the windows-release preset with an x64 MSVC Build Tools environment.")
    endif()

    # Pin JUCE 8.0.6 to an exact commit, or use an explicitly supplied local copy.
    set(JUCE_SOURCE_DIR "" CACHE PATH "Optional local JUCE source directory")
    if(JUCE_SOURCE_DIR)
        add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
    else()
        include(FetchContent)
        if(POLICY CMP0135)
            cmake_policy(SET CMP0135 NEW)
        endif()
        FetchContent_Declare(JUCE
            URL https://github.com/juce-framework/JUCE/archive/51a8a6d7aeae7326956d747737ccf1575e61e209.tar.gz
            URL_HASH SHA256=20b740351cc030086951d87614bc08b42d072f1e4db68db1ef1d988e66dbbdbe)
        FetchContent_MakeAvailable(JUCE)
    endif()

    # Cross-compilation cannot run the target's optional VST3 metadata generator.
    set(_generate_vst3_manifest TRUE)
    if(CMAKE_CROSSCOMPILING)
        set(_generate_vst3_manifest FALSE)
    endif()

    # Build only the effect format needed by Ableton Live; installation is explicit.
    juce_add_plugin(TimeSchism
        COMPANY_NAME "pktsnffr"
        # Preserve the released plug-in identity so existing Live Sets can find it.
        BUNDLE_ID "com.pktsnffr.generateddelay"
        PLUGIN_MANUFACTURER_CODE Pkts
        PLUGIN_CODE Gdly
        PRODUCT_NAME "Time Schism"
        FORMATS VST3
        VST3_CATEGORIES Fx Delay
        VST3_AUTO_MANIFEST ${_generate_vst3_manifest}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(TimeSchism PRIVATE
        Source/PluginProcessor.cpp Source/PluginProcessor.h
        Source/PluginEditor.cpp Source/PluginEditor.h
        Source/MusicTheory.h
        Source/TunedDelayDSP.h)
    target_compile_definitions(TimeSchism PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(TimeSchism PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    # Load the actual bundle through VST3's factory and render stereo audio in a test host.
    if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
        add_executable(Vst3SmokeTests tests/Vst3SmokeTest.cpp)
        target_link_libraries(Vst3SmokeTests PRIVATE juce::juce_vst3_headers ${CMAKE_DL_LIBS})
        add_dependencies(Vst3SmokeTests TimeSchism_VST3)
        add_test(NAME Vst3Bundle COMMAND Vst3SmokeTests "$<TARGET_FILE:TimeSchism_VST3>")
        add_test(NAME Vst3Editor COMMAND Vst3SmokeTests "$<TARGET_FILE:TimeSchism_VST3>" --editor)
        add_test(NAME Vst3Midi COMMAND Vst3SmokeTests "$<TARGET_FILE:TimeSchism_VST3>" --midi)
        set_tests_properties(Vst3Bundle PROPERTIES TIMEOUT 30)
        set_tests_properties(Vst3Editor PROPERTIES TIMEOUT 30)
        set_tests_properties(Vst3Midi PROPERTIES TIMEOUT 60)

        # Reuse the plug-in's compiled JUCE code while testing processor-level state and MIDI.
        add_executable(TimeSchismProcessorTests tests/ProcessorTests.cpp)
        target_include_directories(TimeSchismProcessorTests PRIVATE Source
            "$<TARGET_PROPERTY:TimeSchism,INCLUDE_DIRECTORIES>")
        target_compile_definitions(TimeSchismProcessorTests PRIVATE
            "$<TARGET_PROPERTY:TimeSchism,COMPILE_DEFINITIONS>")
        target_link_libraries(TimeSchismProcessorTests PRIVATE TimeSchism)
        add_test(NAME TimeSchismProcessor COMMAND TimeSchismProcessorTests)
        set_tests_properties(TimeSchismProcessor PROPERTIES TIMEOUT 30)
    endif()
endif()
