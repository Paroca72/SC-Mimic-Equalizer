cmake_minimum_required(VERSION 3.22)

project(SC_EQUALIZER VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

FetchContent_Declare(JUCE
  URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.8.zip
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SC_EQUALIZER
  COMPANY_NAME "SC"
  PLUGIN_MANUFACTURER_CODE ScEq
  PLUGIN_CODE Sce1
  FORMATS VST3
  PRODUCT_NAME "SC Equalizer"
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
)

target_sources(SC_EQUALIZER PRIVATE
  Source/PluginProcessor.cpp
  Source/UI/PluginEditor.cpp
  Source/Analysis/SpectralProfile.cpp
  Source/Analysis/SpectrumAnalyzer.cpp
  Source/DSP/BandEq.cpp
  Source/Preset/PresetLibrary.cpp
)

target_include_directories(SC_EQUALIZER PRIVATE Source)

target_compile_definitions(SC_EQUALIZER PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_USE_MP3AUDIOFORMAT=1
)

target_link_libraries(SC_EQUALIZER
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# --- Test DSP (console) ---

juce_add_console_app(SC_DSP_TESTS
  COMPANY_NAME "SC"
  PRODUCT_NAME "sc_dsp_tests")

target_sources(SC_DSP_TESTS PRIVATE
  tests/DspTests.cpp
  Source/PluginProcessor.cpp
  Source/UI/PluginEditor.cpp
  Source/Analysis/SpectralProfile.cpp
  Source/Analysis/SpectrumAnalyzer.cpp
  Source/DSP/BandEq.cpp
  Source/Preset/PresetLibrary.cpp
)

target_include_directories(SC_DSP_TESTS PRIVATE Source)

target_link_options(SC_DSP_TESTS PRIVATE "/STACK:16777216")

target_compile_definitions(SC_DSP_TESTS PRIVATE JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(SC_DSP_TESTS
  PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
  PUBLIC
    juce::juce_recommended_config_flags
)
