cmake_minimum_required (VERSION 3.22)

# Universal binary (Apple Silicon + Intel) unless told otherwise. Must be set before project().
if (NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set (CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
endif()
set (CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Oldest supported macOS")

project (ONDES VERSION 1.0.0 LANGUAGES C CXX)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set (CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)
set (CMAKE_POSITION_INDEPENDENT_CODE ON)
set_property (GLOBAL PROPERTY USE_FOLDERS ON)

if (CMAKE_GENERATOR STREQUAL "Xcode")
    set (CMAKE_XCODE_GENERATE_SCHEME ON)
    # Debug builds only for this Mac's processor; Release stays universal.
    set (CMAKE_XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH[variant=Debug] "YES")
endif()

option (ONDES_BUILD_PLUGIN "Build the JUCE plug-in and standalone application" ON)
option (ONDES_BUILD_TESTS  "Build the automated tests" ON)
option (ONDES_INSTALL_PLUGIN "Copy the plug-in to the user's plug-in folder after building" OFF)
set (ONDES_JUCE_PATH "" CACHE PATH "Existing JUCE 8 checkout (empty = download the pinned version)")
set (ONDES_JUCE_TAG "8.0.15")
set (ONDES_COMPANY "Ondes Audio" CACHE STRING "Manufacturer name shown in hosts")
set (ONDES_MANUFACTURER_CODE "Onda" CACHE STRING "Four characters, at least one upper case; register your own before release")

# ---- DSP core: pure C++20, knows nothing about JUCE or the operating system ----------------------
add_library (ondes_core STATIC
    Source/Core/Dsp.cpp Source/Core/Engine.cpp Source/Core/FactoryPresets.cpp
    Source/Core/Params.cpp Source/Core/Synth.cpp Source/Core/Voice.cpp
    # headers and tables, listed so that they appear in Xcode and Visual Studio
    Source/Core/Dsp.h Source/Core/Effects.h Source/Core/Engine.h Source/Core/Expression.h
    Source/Core/FactoryPresets.h Source/Core/FactoryPresets.inc Source/Core/FactoryTrims.h
    Source/Core/Oscillators.h Source/Core/Params.def Source/Core/Params.h Source/Core/Resonator.h
    Source/Core/Sequencers.h Source/Core/Synth.h Source/Core/Voice.h)
target_include_directories (ondes_core PUBLIC Source/Core)
target_compile_features (ondes_core PUBLIC cxx_std_20)
if (MSVC)
    target_compile_options (ondes_core PUBLIC /utf-8 PRIVATE /W3 $<$<CONFIG:Release>:/O2>)
else()
    target_compile_options (ondes_core PRIVATE -Wall -Wextra $<$<CONFIG:Release>:-O3>)
endif()

if (ONDES_BUILD_TESTS)
    enable_testing()
    add_executable (ondes_core_tests Tests/CoreTests.cpp)
    target_link_libraries (ondes_core_tests PRIVATE ondes_core)
    add_test (NAME core COMMAND ondes_core_tests)
    add_executable (ondes_calibrate_presets Tests/CalibratePresets.cpp)
    target_link_libraries (ondes_calibrate_presets PRIVATE ondes_core)
endif()

if (NOT ONDES_BUILD_PLUGIN)
    return()
endif()

# ---- JUCE -----------------------------------------------------------------------------------------
if (ONDES_JUCE_PATH)
    add_subdirectory ("${ONDES_JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include (FetchContent)
    FetchContent_Declare (JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG ${ONDES_JUCE_TAG} GIT_SHALLOW ON)
    FetchContent_MakeAvailable (JUCE)
endif()

set (ondes_formats VST3 Standalone)
if (APPLE)
    list (APPEND ondes_formats AU)
endif()

juce_add_plugin (ONDES
    PRODUCT_NAME "ONDES"
    COMPANY_NAME "${ONDES_COMPANY}"
    BUNDLE_ID "com.ondesaudio.ondes"
    PLUGIN_MANUFACTURER_CODE ${ONDES_MANUFACTURER_CODE}
    PLUGIN_CODE Ondx
    DESCRIPTION "Hybrid expressive electronic instrument"
    FORMATS ${ondes_formats}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED FALSE
    COPY_PLUGIN_AFTER_BUILD ${ONDES_INSTALL_PLUGIN})

juce_add_binary_data (ondes_assets NAMESPACE Assets SOURCES
    Assets/CrimsonText-SemiBold.ttf Assets/FiraSans-Regular.ttf Assets/FiraSans-Medium.ttf)

set (ondes_plugin_sources
    Source/Plugin/PluginProcessor.cpp Source/Plugin/PresetManager.cpp Source/Plugin/PluginEditor.cpp
    Source/Plugin/LookAndFeel.cpp Source/Plugin/Widgets.cpp Source/Plugin/Panels.cpp
    Source/Plugin/PluginProcessor.h Source/Plugin/PresetManager.h Source/Plugin/PluginEditor.h
    Source/Plugin/LookAndFeel.h Source/Plugin/Widgets.h Source/Plugin/Panels.h)
source_group (TREE "${CMAKE_CURRENT_SOURCE_DIR}/Source" PREFIX Source FILES ${ondes_plugin_sources})
target_sources (ONDES PRIVATE ${ondes_plugin_sources})
target_compile_definitions (ONDES PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries (ONDES
    PRIVATE ondes_core ondes_assets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

if (ONDES_BUILD_TESTS)
    # Compiles the plug-in sources directly, so the JUCE modules exist exactly once in this program.
    juce_add_console_app (ondes_plugin_tests PRODUCT_NAME "ondes_plugin_tests")
    target_sources (ondes_plugin_tests PRIVATE Tests/PluginTests.cpp ${ondes_plugin_sources})
    target_include_directories (ondes_plugin_tests PRIVATE Source/Plugin)
    target_compile_definitions (ondes_plugin_tests PRIVATE
        ONDES_NO_PLUGIN_ENTRY=1 JucePlugin_Name="ONDES" JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        ONDES_VST3_PATH="$<TARGET_FILE:ONDES_VST3>")
    target_link_libraries (ondes_plugin_tests
        PRIVATE ondes_core ondes_assets juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags)
    add_dependencies (ondes_plugin_tests ONDES_VST3)
    add_test (NAME plugin COMMAND ondes_plugin_tests)
endif()
