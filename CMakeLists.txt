cmake_minimum_required(VERSION 3.26)

project(ArcBlueEQ32 VERSION 0.2.0
 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# ---------------------------------------------------------------------------
# JUCE 8 (pinned). 8.0.17-security = JUCE 8.0.17, the latest JUCE 8 security patch.
# Licensed under the free JUCE 8 Starter tier for January development/beta.
# Set ARCBLUE_JUCE_DIR to a local JUCE checkout to skip the download.
# ---------------------------------------------------------------------------
set(ARCBLUE_JUCE_TAG "8.0.17-security")
set(ARCBLUE_JUCE_DIR "" CACHE PATH "Optional path to a local JUCE 8 checkout (skips the download)")

if(ARCBLUE_JUCE_DIR)
    add_subdirectory("${ARCBLUE_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${ARCBLUE_JUCE_TAG}
        GIT_SHALLOW    TRUE
        GIT_PROGRESS   TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# Plugin target: VST3 + Standalone
# ---------------------------------------------------------------------------
juce_add_plugin(ArcBlueEQ32
    PRODUCT_NAME "Arc Blue EQ32"
    COMPANY_NAME "Tejas Blue Labs"
    BUNDLE_ID com.tejasbluelabs.arcblueeq32
    PLUGIN_MANUFACTURER_CODE TjBl   # Tejas Blue Labs (shared across all our products)
    PLUGIN_CODE AB32                # unique per product (Blue Escapade uses BE32)
    FORMATS VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE   # copying into Common Files\VST3 needs admin; do it by hand
    VST3_CATEGORIES Fx EQ)

juce_generate_juce_header(ArcBlueEQ32)

# Embed Resources/presets.json -> BinaryData::presets_json / presets_jsonSize
# and Resources/logo.png (header logo, RGBA) -> BinaryData::logo_png / logo_pngSize
juce_add_binary_data(ArcBlueEQ32Data
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES Resources/presets.json Resources/logo.png)

target_sources(ArcBlueEQ32 PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ParametricEq.cpp
    Source/ParametricPanel.cpp
    Source/ParametricCurveOverlay.cpp)

# Standalone-only audio-device guard + picker bridge (not compiled into the VST3)
target_sources(ArcBlueEQ32_Standalone PRIVATE Source/StandaloneBridge.cpp)

# Standalone-only app class: themed window / Options menu / audio settings, on-screen placement.
# It replaces JUCE's default StandaloneFilterApp (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1).
target_sources(ArcBlueEQ32_Standalone PRIVATE Source/StandaloneApp.cpp)
target_compile_definitions(ArcBlueEQ32_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

# Standalone-only media deck (top bay). libVLC is loaded at run time, nothing is linked.
# To bundle it, point ARCBLUE_LIBVLC_DIR at a VLC 3.x win64 folder (libvlc.dll, libvlccore.dll,
# plugins/); the DLLs + plugins are copied next to the standalone exe after each build.
target_sources(ArcBlueEQ32_Standalone PRIVATE Source/MediaDeck.cpp Source/MediaEngine.cpp Source/RemovableDrives.cpp)
set(ARCBLUE_LIBVLC_DIR "" CACHE PATH "Folder with libvlc.dll, libvlccore.dll and plugins/ (VLC 3.x, same bitness)")
if(WIN32 AND ARCBLUE_LIBVLC_DIR AND EXISTS "${ARCBLUE_LIBVLC_DIR}/libvlc.dll")
    add_custom_command(TARGET ArcBlueEQ32_Standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ARCBLUE_LIBVLC_DIR}/libvlc.dll" "${ARCBLUE_LIBVLC_DIR}/libvlccore.dll" "$<TARGET_FILE_DIR:ArcBlueEQ32_Standalone>"
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${ARCBLUE_LIBVLC_DIR}/plugins" "$<TARGET_FILE_DIR:ArcBlueEQ32_Standalone>/plugins"
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${ARCBLUE_LIBVLC_DIR}/lua" "$<TARGET_FILE_DIR:ArcBlueEQ32_Standalone>/lua"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ARCBLUE_LIBVLC_DIR}/COPYING.txt" "$<TARGET_FILE_DIR:ArcBlueEQ32_Standalone>/libvlc-COPYING.txt"
        COMMENT "Copying libVLC runtime next to the standalone")
endif()

target_compile_definitions(ArcBlueEQ32 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(ArcBlueEQ32
    PRIVATE
        ArcBlueEQ32Data
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
