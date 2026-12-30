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

# ARA (Celemony): Plugin liest die Aufnahme direkt aus dem Projekt (Reaper, Cubase, Studio One, Logic …)
FetchContent_Declare(ara_sdk
    GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
    GIT_TAG        releases/2.2.0
    GIT_SHALLOW    ON
    GIT_SUBMODULES "ARA_API" "ARA_Library"
    SOURCE_SUBDIR  kein-cmake-projekt)
FetchContent_MakeAvailable(ara_sdk)
juce_set_ara_sdk_path(${ara_sdk_SOURCE_DIR})

# Plugin nach dem Build in den System-Plugin-Ordner kopieren (im Cloud-Build aus)
option(KM_COPY_AFTER_BUILD "Copy plugin to system folder after build" ON)

if(APPLE)
    set(KM_FORMATS VST3 AU Standalone)
else()
    set(KM_FORMATS VST3)            # Windows: nur VST3 (keine Standalone-.exe)
endif()

juce_add_plugin(KMVocalPush
    COMPANY_NAME                "KieseMusic"
    COMPANY_WEBSITE             "https://www.kiesemusic.de"
    BUNDLE_ID                   "de.kiesemusic.vocalpush"
    PRODUCT_NAME                "Vocal Mix Designer"
    PLUGIN_MANUFACTURER_CODE    Kmus
    PLUGIN_CODE                 Kvp1
    FORMATS                     ${KM_FORMATS}
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    VST3_CATEGORIES             Fx Dynamics
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect
    IS_ARA_EFFECT               TRUE
    COPY_PLUGIN_AFTER_BUILD     ${KM_COPY_AFTER_BUILD})

juce_generate_juce_header(KMVocalPush)

target_sources(KMVocalPush PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/KMOrt.cpp
    Source/KMAra.cpp)

# HARMONY ENGINE: ONNX Runtime (nur die Header werden zum Bauen gebraucht; die Bibliothek wird
# vom Build-Skript neben das Plugin kopiert und zur Laufzeit geladen)
set(KM_ORT_VERSION 1.20.1)
if(WIN32)
    set(KM_ORT_PKG onnxruntime-win-x64-${KM_ORT_VERSION})
    set(KM_ORT_URL https://github.com/microsoft/onnxruntime/releases/download/v${KM_ORT_VERSION}/${KM_ORT_PKG}.zip)
    set(KM_ORT_ARCHIVE ${CMAKE_BINARY_DIR}/${KM_ORT_PKG}.zip)
elseif(APPLE)
    set(KM_ORT_PKG onnxruntime-osx-universal2-${KM_ORT_VERSION})
    set(KM_ORT_URL https://github.com/microsoft/onnxruntime/releases/download/v${KM_ORT_VERSION}/${KM_ORT_PKG}.tgz)
    set(KM_ORT_ARCHIVE ${CMAKE_BINARY_DIR}/${KM_ORT_PKG}.tgz)
endif()
if(KM_ORT_URL)
    set(KM_ORT_DIR ${CMAKE_BINARY_DIR}/ort/${KM_ORT_PKG})
    file(GLOB KM_ORT_FOUND LIST_DIRECTORIES true ${CMAKE_BINARY_DIR}/ort/onnxruntime-*)
    if(KM_ORT_FOUND)
        list(GET KM_ORT_FOUND 0 KM_ORT_DIR)
    endif()
    if(NOT EXISTS ${KM_ORT_DIR}/include/onnxruntime_c_api.h)
        file(DOWNLOAD ${KM_ORT_URL} ${KM_ORT_ARCHIVE} STATUS KM_ORT_DL SHOW_PROGRESS)
        list(GET KM_ORT_DL 0 KM_ORT_DL_CODE)
        message(STATUS "ONNX Runtime Download: ${KM_ORT_DL}")
        if(KM_ORT_DL_CODE EQUAL 0)
            file(ARCHIVE_EXTRACT INPUT ${KM_ORT_ARCHIVE} DESTINATION ${CMAKE_BINARY_DIR}/ort)
        endif()
    endif()
    if(EXISTS ${KM_ORT_DIR}/include/onnxruntime_c_api.h)
        target_include_directories(KMVocalPush PRIVATE ${KM_ORT_DIR}/include)
        target_compile_definitions(KMVocalPush PRIVATE KM_HAS_ORT=1)
        message(STATUS "ONNX Runtime: ${KM_ORT_DIR}")
    else()
        message(WARNING "ONNX Runtime konnte nicht geladen werden - Harmony Engine deaktiviert")
    endif()
endif()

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
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/marke6.ttf" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/marke7.ttf")
    list(APPEND KM_ASSETS Assets/marke6.ttf Assets/marke7.ttf)
    target_compile_definitions(KMVocalPush PRIVATE KM_HAS_BRANDFONT=1)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/manrope5.ttf" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/manrope7.ttf")
    list(APPEND KM_ASSETS Assets/manrope5.ttf Assets/manrope7.ttf)      # Oberflächen-Schrift (SIL OFL)
    target_compile_definitions(KMVocalPush PRIVATE KM_HAS_UIFONT=1)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/preview.bin")
    list(APPEND KM_ASSETS Assets/preview.bin)
    target_compile_definitions(KMVocalPush PRIVATE KM_HAS_PREVIEW=1)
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


# ---------------------------------------------------------------------------
# Chord Detector: kleines ARA-Begleit-Plugin für die Akkord-Spur (BEAT-Modus über ARA)
# Songtext: whisper.cpp (MIT), fest eingebunden, nur Prozessor, ohne Zusatz-DLLs
set(KM_WHISPER "" CACHE PATH "lokale whisper.cpp-Quellen (leer = von GitHub laden)")
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
foreach(o GGML_NATIVE GGML_OPENMP GGML_BLAS GGML_LLAMAFILE GGML_CCACHE GGML_METAL WHISPER_BUILD_TESTS WHISPER_BUILD_EXAMPLES WHISPER_BUILD_SERVER WHISPER_ALL_WARNINGS)
    set(${o} OFF CACHE BOOL "" FORCE)
endforeach()
foreach(o GGML_AVX GGML_AVX2 GGML_FMA GGML_F16C GGML_BMI2 GGML_SSE42)
    set(${o} ON CACHE BOOL "" FORCE)
endforeach()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(cmake/WhisperAbbruch.cmake)
if(KM_WHISPER)
    km_patch_whisper(${KM_WHISPER})
    add_subdirectory(${KM_WHISPER} ${CMAKE_BINARY_DIR}/whisper EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(whisper GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git GIT_TAG v1.7.6 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(whisper)
    km_patch_whisper(${whisper_SOURCE_DIR})
endif()

juce_add_plugin(KMChordDetector
    COMPANY_NAME                "KieseMusic"
    COMPANY_WEBSITE             "https://www.kiesemusic.de"
    BUNDLE_ID                   "de.kiesemusic.vocalpush.chorddetector"
    PRODUCT_NAME                "Chord Detector"
    PLUGIN_MANUFACTURER_CODE    Kmus
    PLUGIN_CODE                 Kvcd
    FORMATS                     VST3
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    VST3_CATEGORIES             Fx Analyzer
    IS_ARA_EFFECT               TRUE
    COPY_PLUGIN_AFTER_BUILD     ${KM_COPY_AFTER_BUILD})
juce_generate_juce_header(KMChordDetector)
target_sources(KMChordDetector PRIVATE
    Source/ChordDetector/CDPlugin.cpp
    Source/ChordDetector/CDAra.cpp
    Source/ChordDetector/CDText.cpp)
target_compile_definitions(KMChordDetector PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
if(MSVC)
    target_compile_options(KMChordDetector PRIVATE /utf-8)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/logo.png")
    juce_add_binary_data(KMChordDetectorData SOURCES Assets/logo.png)
    target_link_libraries(KMChordDetector PRIVATE KMChordDetectorData)
    target_compile_definitions(KMChordDetector PRIVATE KM_HAS_LOGO=1)
endif()
target_link_libraries(KMChordDetector
    PRIVATE
        whisper
        juce::juce_cryptography
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Prüfung des Chord Detectors ohne DAW (nur mit -DKM_TESTS=ON)
option(KM_TESTS "Tests bauen" OFF)
if(KM_TESTS)
    juce_add_console_app(detector_ara_test)
    juce_generate_juce_header(detector_ara_test)
    get_target_property(KM_JUCE_CORE juce::juce_core INTERFACE_JUCE_MODULE_PATH)
    target_sources(detector_ara_test PRIVATE tests/detector_ara_test.cpp "${KM_JUCE_CORE}/../extras/AudioPluginHost/Source/Plugins/ARAPlugin.cpp")
    target_include_directories(detector_ara_test PRIVATE "${KM_JUCE_CORE}/../extras/AudioPluginHost/Source/Plugins")
    target_compile_definitions(detector_ara_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ALSA=0 JUCE_JACK=0 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_ARA=1 JUCE_MODAL_LOOPS_PERMITTED=1)
    if(MSVC)
        target_compile_options(detector_ara_test PRIVATE /utf-8)
    endif()
    target_link_libraries(detector_ara_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
