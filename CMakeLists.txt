cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "macOS architectures to build")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project(GrainShaper VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(GS_BUILD_TESTS "Build the command-line self-test" OFF)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

set(GS_CORE_SOURCES Source/SampleData.cpp Source/GrainEngine.cpp Source/Rhythm.cpp Source/Interp.cpp)

# --- Grain Shaper: the instrument (MIDI tracks, plays a loaded sample)
juce_add_plugin(GrainShaper
    PRODUCT_NAME "Grain Shaper"
    COMPANY_NAME "dgussmann"
    BUNDLE_ID com.dgussmann.grainshaper
    PLUGIN_MANUFACTURER_CODE Dgsm
    PLUGIN_CODE Grsh
    FORMATS VST3 AU Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)

option(GS_FX_STANDALONE "Also build Grain Shaper FX as a standalone app (local testing)" OFF)
set(GS_FX_FORMATS VST3 AU)
if(GS_FX_STANDALONE)
    list(APPEND GS_FX_FORMATS Standalone)
endif()

# --- Grain Shaper FX: the audio effect (audio or MIDI tracks, processes the track's own sound)
juce_add_plugin(GrainShaperFX
    PRODUCT_NAME "Grain Shaper FX"
    COMPANY_NAME "dgussmann"
    BUNDLE_ID com.dgussmann.grainshaperfx
    PLUGIN_MANUFACTURER_CODE Dgsm
    PLUGIN_CODE Grfx
    FORMATS ${GS_FX_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx
    AU_MAIN_TYPE kAudioUnitType_Effect)

foreach(target GrainShaper GrainShaperFX)
    target_sources(${target} PRIVATE
        ${GS_CORE_SOURCES}
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/RhythmView.cpp)
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${target}
        PRIVATE juce::juce_audio_utils juce::juce_dsp
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
endforeach()

if(GS_BUILD_TESTS)
    juce_add_console_app(GrainShaperTests PRODUCT_NAME "GrainShaperTests")
    target_sources(GrainShaperTests PRIVATE Tests/SelfTest.cpp ${GS_CORE_SOURCES})
    target_compile_definitions(GrainShaperTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(GrainShaperTests PRIVATE juce::juce_audio_formats juce::juce_dsp juce::juce_data_structures
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
