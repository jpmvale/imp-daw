cmake_minimum_required(VERSION 3.22)

project(Imp VERSION 0.1.0 LANGUAGES C CXX)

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
add_subdirectory(${TE_DIR}/modules/juce ${CMAKE_BINARY_DIR}/juce)
add_subdirectory(${TE_DIR}/modules ${CMAKE_BINARY_DIR}/tracktion)

# Shared compile settings for every target that uses the engine
function(imp_configure target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(${target} PRIVATE
        JUCE_PLUGINHOST_AU=1
        JUCE_PLUGINHOST_VST3=1
        $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LADSPA=1>
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_USE_CURL=0
        JUCE_USE_LAME_AUDIO_FORMAT=1
        JUCE_WEB_BROWSER=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
        TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1)
    target_link_libraries(${target} PRIVATE
        tracktion::tracktion_core
        tracktion::tracktion_engine
        tracktion::tracktion_graph
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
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
    src/model/Patterns.cpp
    src/model/ClipEdit.cpp
    src/model/Takes.cpp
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
)

set(UI_SOURCES
    src/Main.cpp
    src/ui/Theme.cpp
    src/ui/Translations.cpp
    src/ui/WelcomeScreen.cpp
    src/ui/PitchEditorView.cpp
    src/ui/MasterView.cpp
    src/ui/TransportBar.cpp
    src/ui/ArrangementView.cpp
    src/ui/SessionView.cpp
    src/ui/AudioClipEditor.cpp
    src/ui/BrowserPanel.cpp
    src/ui/PianoRoll.cpp
    src/ui/StepSequencerView.cpp
    src/ui/MixerView.cpp
    src/ui/DeviceChainView.cpp
    src/ui/MainComponent.cpp
    src/ui/ShortcutEditor.cpp
)

juce_add_gui_app(Imp
    PRODUCT_NAME "Imp"
    COMPANY_NAME "Imp"
    BUNDLE_ID "io.github.jpmvale.imp"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "O Imp usa o microfone para gravar audio."
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    PLUGINHOST_AU TRUE)

juce_generate_juce_header(Imp)
juce_add_binary_data(ImpAssets SOURCES resources/icon.png)
target_sources(Imp PRIVATE ${CORE_SOURCES} ${UI_SOURCES})
target_link_libraries(Imp PRIVATE ImpAssets)
imp_configure(Imp)
target_link_libraries(Imp PRIVATE juce::juce_recommended_warning_flags)

if (IMP_BUILD_TESTS)
    juce_add_console_app(ImpTests PRODUCT_NAME "ImpTests")
    juce_generate_juce_header(ImpTests)
    target_sources(ImpTests PRIVATE ${CORE_SOURCES} tests/TestMain.cpp)
    target_compile_definitions(ImpTests PRIVATE IMP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    imp_configure(ImpTests)
    enable_testing()
    add_test(NAME ImpTests COMMAND ImpTests)
endif()
