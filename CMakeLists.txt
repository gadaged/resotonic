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

juce_add_plugin(Resotonic
    PRODUCT_NAME "Resotonic"
    COMPANY_NAME "gadaged"
    PLUGIN_MANUFACTURER_CODE Gdgd
    PLUGIN_CODE Rstn
    FORMATS VST3 Standalone
    VST3_CATEGORIES Fx
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_COPY_DIR "$ENV{LOCALAPPDATA}/Programs/Common/VST3"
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
    Source/Presets/Data/PixelDrums.xml
    Source/Presets/Data/BrickWall.xml
    Source/Presets/Data/SoftTape.xml
    Source/Presets/Data/BassPump.xml)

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
    JUCE_DIRECT2D=1)
    # note: the earlier "black editor" was a missing addAndMakeVisible(canvas),
    # not a Direct2D issue - verified by window capture with/without the flag

if(MSVC)
    # non-ASCII string literals (e.g. the width label) must stay UTF-8 for juce::String
    target_compile_options(Resotonic PRIVATE /utf-8)
endif()

target_link_libraries(Resotonic
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        ResotonicPresets
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
