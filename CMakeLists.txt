cmake_minimum_required(VERSION 3.22)
project(LumenLeveler VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")   # universal binary
endif()

# Windows: link the C++ runtime statically, so the plugin loads on PCs
# without the Visual C++ Redistributable installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(LUMEN_BUILD_CLAP  "Build the CLAP format (Bitwig, Reaper, FL Studio, Studio One...)" ON)
option(LUMEN_BUILD_TESTS "Build the offline DSP measurement program" ON)
set(LUMEN_AAX_SDK_PATH "" CACHE PATH "Path to the Avid AAX SDK. When set, the AAX (Pro Tools) format is built too.")

include(FetchContent)
# To use an existing JUCE checkout: -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

set(LUMEN_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND LUMEN_FORMATS AU)
endif()
if(UNIX AND NOT APPLE)
    list(APPEND LUMEN_FORMATS LV2)
endif()
if(LUMEN_AAX_SDK_PATH)
    juce_set_aax_sdk_path(${LUMEN_AAX_SDK_PATH})
    list(APPEND LUMEN_FORMATS AAX)
endif()

juce_add_plugin(LumenLeveler
    COMPANY_NAME                "Lumen Audio"
    PRODUCT_NAME                "Lumen Leveler"
    BUNDLE_ID                   "com.lumenaudio.lumenleveler"
    PLUGIN_MANUFACTURER_CODE    Lmna
    PLUGIN_CODE                 Lml2
    FORMATS                     ${LUMEN_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Dynamics
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AAX_CATEGORY                AAX_ePlugInCategory_Dynamics
    LV2URI                      "https://lumenaudio.example/plugins/lumen-leveler")

target_sources(LumenLeveler PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(LumenLeveler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(LumenLeveler
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(LUMEN_BUILD_CLAP)
    FetchContent_Declare(clap-juce-extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        main
        GIT_SHALLOW    ON
        GIT_SUBMODULES_RECURSE ON)
    FetchContent_MakeAvailable(clap-juce-extensions)
    clap_juce_extensions_plugin(TARGET LumenLeveler
        CLAP_ID "com.lumenaudio.lumenleveler"
        CLAP_FEATURES audio-effect compressor stereo mono)
endif()

if(LUMEN_BUILD_TESTS)
    add_executable(lumen_measure tests/measure.cpp)
endif()

# Host-side test: loads the built plugin files like a DAW would (VST3 / LV2 / AU).
if(LUMEN_BUILD_TESTS)
    juce_add_console_app(lumen_host_test PRODUCT_NAME "lumen_host_test")
    target_sources(lumen_host_test PRIVATE tests/host_test.cpp)
    target_compile_definitions(lumen_host_test PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=1
        JUCE_PLUGINHOST_AU=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(lumen_host_test PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
        juce::juce_recommended_config_flags)
endif()

# Direct processor test (no plugin wrapper): host behaviour outside the plugin-format contracts.
if(LUMEN_BUILD_TESTS)
    juce_add_console_app(lumen_processor_test PRODUCT_NAME "lumen_processor_test")
    target_sources(lumen_processor_test PRIVATE
        tests/processor_test.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)
    target_compile_definitions(lumen_processor_test PRIVATE
        JucePlugin_Name="Lumen Leveler"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(lumen_processor_test PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
