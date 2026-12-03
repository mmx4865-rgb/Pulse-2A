cmake_minimum_required(VERSION 3.22)
project(Pulse2A VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")   # universal binary
endif()

# Windows: link the C++ runtime statically, so the plugin loads on PCs
# without the Visual C++ Redistributable installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(PULSE_BUILD_CLAP  "Build the CLAP format (Bitwig, Reaper, FL Studio, Studio One...)" ON)
option(PULSE_BUILD_TESTS "Build the offline DSP measurement program" ON)
set(PULSE_AAX_SDK_PATH "" CACHE PATH "Path to the Avid AAX SDK. When set, the AAX (Pro Tools) format is built too.")

include(FetchContent)
# To use an existing JUCE checkout: -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

set(PULSE_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND PULSE_FORMATS AU)
endif()
if(UNIX AND NOT APPLE)
    list(APPEND PULSE_FORMATS LV2)
endif()
if(PULSE_AAX_SDK_PATH)
    juce_set_aax_sdk_path(${PULSE_AAX_SDK_PATH})
    list(APPEND PULSE_FORMATS AAX)
endif()

juce_add_plugin(Pulse2A
    COMPANY_NAME                "Pulse Audio"
    PRODUCT_NAME                "Pulse-2A"
    BUNDLE_ID                   "com.pulseaudio-plugins.pulse2a"
    PLUGIN_MANUFACTURER_CODE    Plsa
    PLUGIN_CODE                 Pl2a
    FORMATS                     ${PULSE_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Dynamics
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AAX_CATEGORY                AAX_ePlugInCategory_Dynamics
    LV2URI                      "https://pulse-audio.example/plugins/pulse-2a")

target_sources(Pulse2A PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(Pulse2A PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Pulse2A
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(PULSE_BUILD_CLAP)
    FetchContent_Declare(clap-juce-extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        main
        GIT_SHALLOW    ON
        GIT_SUBMODULES_RECURSE ON)
    FetchContent_MakeAvailable(clap-juce-extensions)
    clap_juce_extensions_plugin(TARGET Pulse2A
        CLAP_ID "com.pulseaudio-plugins.pulse2a"
        CLAP_FEATURES audio-effect compressor stereo mono)
endif()

if(PULSE_BUILD_TESTS)
    add_executable(pulse_measure tests/measure.cpp)
endif()

# Host-side test: loads the built plugin files like a DAW would (VST3 / LV2 / AU).
if(PULSE_BUILD_TESTS)
    juce_add_console_app(pulse_host_test PRODUCT_NAME "pulse_host_test")
    target_sources(pulse_host_test PRIVATE tests/host_test.cpp)
    target_compile_definitions(pulse_host_test PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=1
        JUCE_PLUGINHOST_AU=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(pulse_host_test PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
        juce::juce_recommended_config_flags)
    if(APPLE)
        # AU hosting shows a plugin's generic view, which lives in CoreAudioKit
        target_link_libraries(pulse_host_test PRIVATE "-framework CoreAudioKit")
    endif()
endif()

# Direct processor test (no plugin wrapper): host behaviour outside the plugin-format contracts.
if(PULSE_BUILD_TESTS)
    juce_add_console_app(pulse_processor_test PRODUCT_NAME "pulse_processor_test")
    target_sources(pulse_processor_test PRIVATE
        tests/processor_test.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)
    target_compile_definitions(pulse_processor_test PRIVATE
        JucePlugin_Name="Pulse-2A"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(pulse_processor_test PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
