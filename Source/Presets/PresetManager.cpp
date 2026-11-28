#include "../Parameters.h"

#include "BinaryData.h"

namespace tr
{

namespace
{
// the preset count is PresetManager::kNumPresets (Parameters.h)

// Resource names as produced by juce_add_binary_data ('.' and other
// non-alphanumeric characters are replaced with '_').
constexpr const char* kPresetNames[PresetManager::kNumPresets] =
    { "Default", "Warm Body", "Vocal Air", "Glass Shimmer", "Pentatonic Space", "Soft Tape", "Follow Maj7",
      "Low Drone LP", "Octave Bloom", "Formant Voice", "Bell Tree", "Glass Sky", "Air HP",
      "Pump 1/16", "Pulse Wash", "Sidechain Feel", "Slow Press", "Sine To Saw", "Sine To Square",
      "Tape Squash", "Bass Pump", "Brick Wall",
      "Notch Sculpt", "Notch EQ Key", "Kick Tuner",
      "White Rain", "Rain Choir", "Noise Soprano", "Noise Organ", "Chromatic Wash", "Noise Bass", "Tuned Room",
      "Chip Lead", "GB Keys", "GameBoy Rain", "Chip Arp", "Pixel Kick", "Bass Eroder", "Bit Drone", "Bit Storm" };
constexpr const char* kPresetResources[PresetManager::kNumPresets] =
    { "Default_xml", "WarmBody_xml", "VocalAir_xml", "GlassShimmer_xml", "PentatonicSpace_xml", "SoftTape_xml",
      "FollowMaj7_xml", "LowDroneLP_xml", "OctaveBloom_xml", "FormantVoice_xml", "BellTree_xml", "GlassSky_xml",
      "AirHP_xml",
      "Pump16_xml", "PulseWash_xml", "SidechainFeel_xml", "SlowPress_xml", "SineToSaw_xml", "SineToSquare_xml",
      "TapeSquash_xml", "BassPump_xml", "BrickWall_xml",
      "NotchSculpt_xml", "NotchEQKey_xml", "KickTuner_xml",
      "WhiteRain_xml", "RainChoir_xml", "NoiseSoprano_xml", "NoiseOrgan_xml", "ChromaticWash_xml", "NoiseBass_xml",
      "TunedRoom_xml",
      "ChipLead_xml", "GBKeys_xml", "GameBoyRain_xml", "ChipArp_xml", "PixelKick_xml", "BassEroder_xml",
      "BitDrone_xml", "BitStorm_xml" };
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state)
    : apvts (state)
{
}

juce::StringArray PresetManager::getPresetNames() const
{
    return juce::StringArray (kPresetNames, PresetManager::kNumPresets);
}

int PresetManager::getCurrentPreset() const
{
    return current;
}

void PresetManager::applyPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, kNumPresets))
        return;

    int dataSize = 0;
    if (const auto* data = BinaryData::getNamedResource (kPresetResources[index], dataSize))
    {
        auto tree = juce::ValueTree::fromXml (juce::String::createStringFromData (data, dataSize));
        if (tree.isValid() && tree.hasType ("PARAMS"))
        {
            apvts.replaceState (tree);   // message thread only (GUI preset selector)
            current = index;             // only after the state actually applied
        }
    }
    else
    {
        // resource names in kPresetResources must stay in sync with
        // CMakeLists.txt SOURCES; a missing entry would otherwise make the
        // combo item a silent no-op
        jassertfalse;
    }
}

} // namespace tr
