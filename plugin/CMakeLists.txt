# mlxd by byte — polyphonic synthesizer plugin (VST3 + standalone) that plays minilogue xd programs and runs
# logue SDK user units. Build: see BUILD-WINDOWS.md. JUCE is downloaded by CMake on the first configure.
cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "" FORCE)

project(mlxd VERSION 0.1.0 LANGUAGES C CXX)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS to run on")

option(MLXD_BUILD_TESTS "Also build the command-line tests (render, unit and CPU tests)" OFF)

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.17-security
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
  set(MLXD_FORMATS AU VST3 Standalone)
else()
  set(MLXD_FORMATS VST3 Standalone)
endif()

juce_add_plugin(mlxd
  COMPANY_NAME "byte"
  COMPANY_WEBSITE "https://github.com/tcodenys-byte/minilogue"
  BUNDLE_ID "com.byte.mlxd"
  PLUGIN_MANUFACTURER_CODE Byte
  PLUGIN_CODE Mlxd
  PRODUCT_NAME "mlxd"
  DESCRIPTION "Polyphonic synthesizer: plays minilogue xd programs and logue SDK units"
  FORMATS ${MLXD_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  VST3_CATEGORIES Instrument Synth)

target_sources(mlxd PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_features(mlxd PRIVATE cxx_std_17)
target_include_directories(mlxd PRIVATE ../core)
target_compile_definitions(mlxd PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  _USE_MATH_DEFINES)
if(MSVC)
  target_compile_definitions(mlxd PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  target_compile_options(mlxd PRIVATE /bigobj)
endif()
target_link_libraries(mlxd
  PRIVATE juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

if(MLXD_BUILD_TESTS)
  add_executable(mlxd_render ../tests/render.cpp)
  target_include_directories(mlxd_render PRIVATE ../core)
  target_compile_features(mlxd_render PRIVATE cxx_std_17)
  target_compile_definitions(mlxd_render PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS NOMINMAX)
  add_executable(mlxd_seqtest ../tests/seqtest.cpp)
  target_include_directories(mlxd_seqtest PRIVATE ../core)
  target_compile_features(mlxd_seqtest PRIVATE cxx_std_17)
  target_compile_definitions(mlxd_seqtest PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()
