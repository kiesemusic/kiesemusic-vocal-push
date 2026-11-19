cmake_minimum_required(VERSION 3.22)
project(KMVocalPush VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal Binary" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

# JUCE wird beim ersten CMake-Lauf automatisch von GitHub geladen
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

# Plugin nach dem Build in den System-Plugin-Ordner kopieren (im Cloud-Build aus)
option(KM_COPY_AFTER_BUILD "Copy plugin to system folder after build" ON)

if(APPLE)
    set(KM_FORMATS VST3 AU Standalone)
else()
    set(KM_FORMATS VST3 Standalone)
endif()

juce_add_plugin(KMVocalPush
    COMPANY_NAME                "KieseMusic"
    COMPANY_WEBSITE             "https://www.kiesemusic.de"
    BUNDLE_ID                   "de.kiesemusic.vocalpush"
    PRODUCT_NAME                "KieseMusic Vocal Push"
    PLUGIN_MANUFACTURER_CODE    Kmus
    PLUGIN_CODE                 Kvp1
    FORMATS                     ${KM_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    VST3_CATEGORIES             Fx Dynamics
    AU_MAIN_TYPE                kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD     ${KM_COPY_AFTER_BUILD})

juce_generate_juce_header(KMVocalPush)

target_sources(KMVocalPush PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Eingebettete Dateien: Logo (Header) und Rülps-Samples (Gadget "NICHT DRÜCKEN", siehe tools/make_burps.py)
set(KM_ASSETS "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/logo.png")
    list(APPEND KM_ASSETS Assets/logo.png)
    target_compile_definitions(KMVocalPush PRIVATE KM_HAS_LOGO=1)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/burps.bin")
    list(APPEND KM_ASSETS Assets/burps.bin)
    target_compile_definitions(KMVocalPush PRIVATE KM_HAS_BURPS=1)
endif()
if(KM_ASSETS)
    juce_add_binary_data(KMVocalPushData SOURCES ${KM_ASSETS})
    target_link_libraries(KMVocalPush PRIVATE KMVocalPushData)
endif()

target_compile_definitions(KMVocalPush PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

if(MSVC)
    target_compile_options(KMVocalPush PRIVATE /utf-8)
endif()

target_link_libraries(KMVocalPush
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
