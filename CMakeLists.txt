cmake_minimum_required(VERSION 3.22)

project(Imp VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "" FORCE)
endif()

if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(IMP_BUILD_TESTS "Build the headless test runner" ON)

set(TE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/tracktion_engine)

# Fixes Imp needs in Tracktion Engine, applied to the submodule's files here
# (patches/README.md says what each one does). Already-applied patches are skipped.
file(GLOB IMP_TE_PATCHES ${CMAKE_CURRENT_SOURCE_DIR}/patches/tracktion-*.patch)
if (IMP_TE_PATCHES)
    find_package(Git REQUIRED)
    foreach(patch ${IMP_TE_PATCHES})
        execute_process(COMMAND ${GIT_EXECUTABLE} apply --reverse --check --ignore-whitespace ${patch}
                        WORKING_DIRECTORY ${TE_DIR} RESULT_VARIABLE notApplied OUTPUT_QUIET ERROR_QUIET)
        if (notApplied)
            execute_process(COMMAND ${GIT_EXECUTABLE} apply --ignore-whitespace ${patch}
                            WORKING_DIRECTORY ${TE_DIR} RESULT_VARIABLE failed ERROR_VARIABLE err)
            if (failed)
                message(FATAL_ERROR "Could not apply ${patch} to Tracktion Engine (was the submodule updated?):\n${err}")
            endif()
            message(STATUS "Tracktion Engine: applied ${patch}")
        endif()
    endforeach()
endif()

add_subdirectory(${TE_DIR}/modules/juce ${CMAKE_BINARY_DIR}/juce)
add_subdirectory(${TE_DIR}/modules ${CMAKE_BINARY_DIR}/tracktion)

# Ableton Link (GPLv2+): tempo and beat sync with other apps on the network, through Tracktion
include(${CMAKE_CURRENT_SOURCE_DIR}/libs/link/AbletonLinkConfig.cmake)

# Stem separation: demucs.cpp (MIT) on Eigen (MPL2), built with its own flags behind a plain API
file(GLOB IMP_DEMUCS_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/libs/demucs/*.cpp)
add_library(imp_demucs STATIC ${IMP_DEMUCS_SOURCES})
target_include_directories(imp_demucs PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/libs/demucs)
target_include_directories(imp_demucs SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/libs/eigen)
target_compile_features(imp_demucs PRIVATE cxx_std_17)
set_target_properties(imp_demucs PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(imp_demucs PRIVATE EIGEN_MPL2_ONLY NDEBUG)
if (MSVC)
    target_compile_definitions(imp_demucs PRIVATE _USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS)
    target_compile_options(imp_demucs PRIVATE /bigobj /W0 $<$<CONFIG:Release>:/O2>)
else()
    target_compile_options(imp_demucs PRIVATE -w $<$<CONFIG:Release>:-O3 -fno-math-errno -freciprocal-math -fno-signed-zeros>)
endif()
if (APPLE)
    # Eigen's matrix products go through Accelerate's BLAS
    target_compile_definitions(imp_demucs PRIVATE EIGEN_USE_BLAS)
    target_link_libraries(imp_demucs PUBLIC "-framework Accelerate")
endif()

# ASIO on Windows (low latency with audio interfaces). Steinberg's ASIO SDK is GPLv3 since
# 2025-10; CI downloads it to libs/asiosdk. Without it the Windows build uses WASAPI only.
set(IMP_ASIO_SDK "${CMAKE_CURRENT_SOURCE_DIR}/libs/asiosdk" CACHE PATH "Folder of Steinberg's ASIO SDK (with common/iasiodrv.h)")
if (WIN32 AND EXISTS "${IMP_ASIO_SDK}/common/iasiodrv.h")
    set(IMP_WITH_ASIO ON)
    message(STATUS "Imp: ASIO enabled (${IMP_ASIO_SDK})")
else()
    set(IMP_WITH_ASIO OFF)
endif()

# Shared compile settings for every target that uses the engine
function(imp_configure target)
    if (IMP_WITH_ASIO)
        target_compile_definitions(${target} PRIVATE JUCE_ASIO=1)
        target_include_directories(${target} PRIVATE "${IMP_ASIO_SDK}/common")
    endif()
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(${target} PRIVATE
        JUCE_PLUGINHOST_AU=1
        JUCE_PLUGINHOST_VST3=1
        $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LADSPA=1>
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_USE_LAME_AUDIO_FORMAT=1
        JUCE_WEB_BROWSER=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
        TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1
        TRACKTION_ENABLE_ABLETON_LINK=1)
    target_link_libraries(${target} PRIVATE
        Ableton::Link
        "$<$<PLATFORM_ID:Windows>:ws2_32;iphlpapi;winmm>"
        imp_demucs
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_recommended_config_flags)
    set_target_properties(${target} PROPERTIES C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
    if (APPLE)
        target_compile_options(${target} PRIVATE "-fno-aligned-allocation")
    endif()
    if (CMAKE_CXX_COMPILER_ID MATCHES "GNU")
        target_compile_options(${target} PRIVATE "-Wno-unknown-pragmas")
    endif()
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(${target} PRIVATE "-latomic")
    endif()
endfunction()

set(CORE_SOURCES
    src/model/DrumKit.cpp
    src/model/Project.cpp
    src/model/SynthPresets.cpp
    src/model/Automation.cpp
    src/model/Session.cpp
    src/model/AudioClips.cpp
    src/model/Exporter.cpp
    src/model/LimiterPlugin.cpp
    src/model/SamplerInstrument.cpp
    src/model/MidiLearn.cpp
    src/model/MidiEffects.cpp
    src/model/DrumPads.cpp
    src/model/Grooves.cpp
    src/model/MidiTools.cpp
    src/model/ClipEnvelopes.cpp
    src/model/AudioWarp.cpp
    src/model/Spectrum.cpp
    src/model/Patterns.cpp
    src/model/ClipEdit.cpp
    src/model/Takes.cpp
    src/model/Language.cpp
    src/model/SampleLibrary.cpp
    src/model/Manual.cpp
    src/model/Assistant.cpp
    src/model/Updater.cpp
    src/model/CrashReports.cpp
    src/model/ClipOps.cpp
    src/model/ProjectFiles.cpp
    src/model/PluginGuard.cpp
    src/model/PluginSandbox.cpp
    src/model/SandboxOS.cpp
    src/model/MidiEdit.cpp
    src/model/Timeline.cpp
    src/model/Shortcuts.cpp
    src/model/PitchDetect.cpp
    src/model/VocalTuner.cpp
    src/model/PitchShift.cpp
    src/model/PitchEdit.cpp
    src/model/VocalEffects.cpp
    src/model/Loudness.cpp
    src/model/Mastering.cpp
    src/model/AudioToMidi.cpp
    src/model/LoopSlicer.cpp
    src/model/AudioQuantize.cpp
    src/model/Templates.cpp
    src/model/InstrumentLibrary.cpp
    src/model/ImpEffects.cpp
    src/model/MixEffects.cpp
    src/model/ModEffects.cpp
    src/model/ConvolutionReverb.cpp
    src/model/Vocoder.cpp
    src/model/UndoHistory.cpp
    src/model/CpuUsage.cpp
    src/model/StemSeparator.cpp
    src/model/ImpSynth.cpp
    src/model/WavetableSynth.cpp
    src/model/GranularSynth.cpp
    src/model/LinkSync.cpp
    src/model/PadController.cpp
    src/model/Controllers.cpp
    src/model/Scales.cpp
    src/model/NoteExpression.cpp
    src/model/Notation.cpp
    src/model/ScoreLayout.cpp
    src/model/MusicXml.cpp
    src/model/Racks.cpp
    src/model/Modulation.cpp
    src/model/Surround.cpp
    src/model/AtmosExport.cpp
)

set(UI_SOURCES
    src/Main.cpp
    src/ui/Theme.cpp
    src/ui/Translations.cpp
    src/ui/WelcomeScreen.cpp
    src/ui/PitchEditorView.cpp
    src/ui/MasterView.cpp
    src/ui/SpectrumView.cpp
    src/ui/WarpView.cpp
    src/ui/UndoHistoryPanel.cpp
    src/ui/TransportBar.cpp
    src/ui/ArrangementView.cpp
    src/ui/SessionView.cpp
    src/ui/AudioClipEditor.cpp
    src/ui/BrowserPanel.cpp
    src/ui/SampleLibraryView.cpp
    src/ui/ManualView.cpp
    src/ui/AssistantView.cpp
    src/ui/UpdateView.cpp
    src/ui/Tutorial.cpp
    src/ui/Tutorials.cpp
    src/ui/PianoRoll.cpp
    src/ui/StepSequencerView.cpp
    src/ui/MixerView.cpp
    src/ui/DeviceChainView.cpp
    src/ui/MainComponent.cpp
    src/ui/ShortcutEditor.cpp
    src/ui/NotationView.cpp
    src/ui/ModulationUI.cpp
    src/ui/RackPanel.cpp
    src/ui/LfoCard.cpp
    src/ui/SurroundUI.cpp
    src/ui/UiSelfTest.cpp
)

juce_add_gui_app(Imp
    PRODUCT_NAME "Imp"
    COMPANY_NAME "Imp"
    BUNDLE_ID "io.github.jpmvale.imp"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "O Imp usa o microfone para gravar audio. / Imp uses the microphone to record audio."
    NEEDS_CURL TRUE          # Linux downloads (the stem separation model) go through curl
    NEEDS_WEB_BROWSER FALSE
    # macOS 15+ asks before an app talks to the local network (Ableton Link uses it)
    PLIST_TO_MERGE "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>O Imp usa a rede local para o Ableton Link: tocar no mesmo andamento que outros apps. / Imp uses the local network for Ableton Link: playing in time with other apps.</string></dict></plist>"
    PLUGINHOST_AU TRUE)

juce_generate_juce_header(Imp)
juce_add_binary_data(ImpAssets SOURCES resources/icon.png resources/fonts/Bravura.otf resources/lang/en.txt
                     resources/manual/manual-pt.md resources/manual/manual-en.md)
target_sources(Imp PRIVATE ${CORE_SOURCES} ${UI_SOURCES})
target_link_libraries(Imp PRIVATE ImpAssets)
imp_configure(Imp)
target_link_libraries(Imp PRIVATE juce::juce_recommended_warning_flags)

if (IMP_BUILD_TESTS)
    juce_add_console_app(ImpTests PRODUCT_NAME "ImpTests" NEEDS_CURL TRUE)
    juce_generate_juce_header(ImpTests)
    target_sources(ImpTests PRIVATE ${CORE_SOURCES} tests/TestMain.cpp)
    target_link_libraries(ImpTests PRIVATE ImpAssets)
    target_compile_definitions(ImpTests PRIVATE IMP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}" IMP_BINARY_DIR="${CMAKE_BINARY_DIR}")
    imp_configure(ImpTests)
    if (MSVC)
        # Symbols, so a crash in the tests prints function names (crash handler in TestMain)
        target_compile_options(ImpTests PRIVATE /Z7)
        target_link_options(ImpTests PRIVATE /DEBUG)
    endif()

    # A VST3 that crashes and hangs on purpose, for the plugin sandbox test
    juce_add_plugin(ImpTestPlugin
        PRODUCT_NAME "Imp Teste"
        COMPANY_NAME "Imp"
        BUNDLE_ID "io.github.jpmvale.imp.teste"
        PLUGIN_MANUFACTURER_CODE Impd
        PLUGIN_CODE ImpT
        FORMATS VST3
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        VST3_CATEGORIES Fx
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(ImpTestPlugin PRIVATE tests/TestPlugin/TestPlugin.cpp)
    target_compile_features(ImpTestPlugin PRIVATE cxx_std_20)
    target_compile_definitions(ImpTestPlugin PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)
    target_link_libraries(ImpTestPlugin PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
    add_dependencies(ImpTests ImpTestPlugin_VST3)
    enable_testing()
    add_test(NAME ImpTests COMMAND ImpTests)
endif()
