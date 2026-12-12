cmake_minimum_required(VERSION 3.22)

# Single source of truth for the plugin version: bump the VERSION file per
# release; JucePlugin_VersionString (hosts, saved-state "version" attribute)
# follows automatically.
file(READ "${CMAKE_CURRENT_LIST_DIR}/VERSION" RESOTONIC_VERSION)
string(STRIP "${RESOTONIC_VERSION}" RESOTONIC_VERSION)

project(Resotonic VERSION ${RESOTONIC_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Pin a specific JUCE release for reproducible builds
set(JUCE_TAG "8.0.17-security" CACHE STRING "JUCE version tag")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ${JUCE_TAG}
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

set(RESOTONIC_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND RESOTONIC_FORMATS AU)
endif()

option(RESOTONIC_COPY_PLUGIN "Copy built plugins to the per-user plugin directory" ${WIN32})
set(RESOTONIC_COPY_ARGS COPY_PLUGIN_AFTER_BUILD ${RESOTONIC_COPY_PLUGIN})
if(WIN32)
    list(APPEND RESOTONIC_COPY_ARGS VST3_COPY_DIR "$ENV{LOCALAPPDATA}/Programs/Common/VST3")
endif()

option(RESOTONIC_TEXTURE_PREVIEW "Build the Bitcrush texture preview with a separate plugin name and ID" OFF)
set(RESOTONIC_PRODUCT_NAME "Resotonic")
set(RESOTONIC_PLUGIN_CODE Rstn)
if(RESOTONIC_TEXTURE_PREVIEW)
    set(RESOTONIC_PRODUCT_NAME "Resotonic Texture Preview")
    set(RESOTONIC_PLUGIN_CODE Rtxr)
endif()

juce_add_plugin(Resotonic
    PRODUCT_NAME "${RESOTONIC_PRODUCT_NAME}"
    COMPANY_NAME "gadaged"
    PLUGIN_MANUFACTURER_CODE Gdgd
    PLUGIN_CODE ${RESOTONIC_PLUGIN_CODE}
    FORMATS ${RESOTONIC_FORMATS}
    VST3_CATEGORIES Fx
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    ${RESOTONIC_COPY_ARGS}
)

juce_add_binary_data(ResotonicPresets SOURCES
    Source/Presets/Data/Default.xml
    Source/Presets/Data/WarmBody.xml
    Source/Presets/Data/VocalAir.xml
    Source/Presets/Data/GlassShimmer.xml
    Source/Presets/Data/PentatonicSpace.xml
    Source/Presets/Data/TapeSquash.xml
    Source/Presets/Data/FollowMaj7.xml
    Source/Presets/Data/GameBoyRain.xml
    Source/Presets/Data/NotchSculpt.xml
    Source/Presets/Data/OctaveBloom.xml
    Source/Presets/Data/AirHP.xml
    Source/Presets/Data/LowDroneLP.xml
    Source/Presets/Data/Pump16.xml
    Source/Presets/Data/SineToSaw.xml
    Source/Presets/Data/FormantVoice.xml
    Source/Presets/Data/BellTree.xml
    Source/Presets/Data/ChipArp.xml
    Source/Presets/Data/BassEroder.xml
    Source/Presets/Data/GlassSky.xml
    Source/Presets/Data/SlowPress.xml
    Source/Presets/Data/SidechainFeel.xml
    Source/Presets/Data/NotchEQKey.xml
    Source/Presets/Data/RainChoir.xml
    Source/Presets/Data/BitDrone.xml
    Source/Presets/Data/WhiteRain.xml
    Source/Presets/Data/NoiseSoprano.xml
    Source/Presets/Data/ChromaticWash.xml
    Source/Presets/Data/NoiseBass.xml
    Source/Presets/Data/SineToSquare.xml
    Source/Presets/Data/KickTuner.xml
    Source/Presets/Data/NoiseOrgan.xml
    Source/Presets/Data/PulseWash.xml
    Source/Presets/Data/TunedRoom.xml
    Source/Presets/Data/BitStorm.xml
    Source/Presets/Data/ChipLead.xml
    Source/Presets/Data/GBKeys.xml
    Source/Presets/Data/PixelKick.xml
    Source/Presets/Data/BrickWall.xml
    Source/Presets/Data/SoftTape.xml
    Source/Presets/Data/BassPump.xml
    Source/Presets/Data/TremoloBass.xml
    Source/Presets/Data/TremoloLead.xml
    Source/Presets/Data/TremoloDrums.xml)

juce_add_binary_data(ResotonicMenuFont
    HEADER_NAME ResotonicMenuFont.h
    NAMESPACE ResotonicMenuFont
    SOURCES Source/GUI/Fonts/BarlowSemiCondensed-Regular.ttf)

target_sources(Resotonic PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/DSP/ResonatorEngine.cpp
    Source/DSP/Squash.cpp
    Source/DSP/BitCrush.cpp
    Source/DSP/ToneFilter.cpp
    Source/DSP/PitchFollow.cpp
    Source/Presets/PresetManager.cpp
    Source/GUI/LookAndFeel.cpp
    Source/GUI/Knob.cpp
    Source/GUI/SpectrumView.cpp
    Source/GUI/LevelMeter.cpp)

target_compile_definitions(Resotonic PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    $<$<PLATFORM_ID:Windows>:JUCE_DIRECT2D=1>)

if(MSVC)
    # non-ASCII string literals (e.g. the width label) must stay UTF-8 for juce::String
    target_compile_options(Resotonic PRIVATE /utf-8)
endif()

target_link_libraries(Resotonic
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        ResotonicPresets
        ResotonicMenuFont
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)


include(CTest)
if(BUILD_TESTING)
    foreach(suite IN ITEMS sine_test baseline_note regression_test)
        add_executable(resotonic_${suite} tests/${suite}.cpp)
        target_include_directories(resotonic_${suite} PRIVATE "${juce_SOURCE_DIR}/modules")
        target_compile_definitions(resotonic_${suite} PRIVATE
            JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 RESOTONIC_TEST_REAL_PRESETS=1)
        target_link_libraries(resotonic_${suite} PRIVATE Resotonic ResotonicPresets)
        if(MSVC)
            target_compile_options(resotonic_${suite} PRIVATE /utf-8)
            target_link_options(resotonic_${suite} PRIVATE /STACK:16777216)
        endif()
        add_test(NAME ${suite} COMMAND resotonic_${suite})
    endforeach()
endif()
