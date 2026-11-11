#include "../Parameters.h"

#include "BinaryData.h"

namespace tr
{

namespace
{
constexpr int kNumPresets = 41;

// Resource names as produced by juce_add_binary_data ('.' and other
// non-alphanumeric characters are replaced with '_').
constexpr const char* kPresetNames[kNumPresets] =
    { "Default", "Warm Body", "Vocal Air", "Glass Shimmer", "Pentatonic Space", "Tape Squash", "Follow Maj7",
      "GameBoy Rain", "Notch Sculpt", "Octave Bloom", "Air HP", "Low Drone LP", "Pump 1/16", "Sine To Saw",
      "Formant Voice", "Bell Tree", "Chip Arp", "Bass Eroder", "Glass Sky", "Slow Press", "Sidechain Feel",
      "Notch EQ Key", "Rain Choir", "Bit Drone",
      "White Rain", "Noise Soprano", "Chromatic Wash", "Noise Bass", "Sine To Square", "Kick Tuner",
      "Noise Organ", "Pulse Wash", "Tuned Room", "Bit Storm",
      "Chip Lead", "GB Keys", "Pixel Kick", "Pixel Drums",
      "Brick Wall", "Soft Tape", "Bass Pump" };
constexpr const char* kPresetResources[kNumPresets] =
    { "Default_xml", "WarmBody_xml", "VocalAir_xml", "GlassShimmer_xml", "PentatonicSpace_xml", "TapeSquash_xml",
      "FollowMaj7_xml", "GameBoyRain_xml", "NotchSculpt_xml", "OctaveBloom_xml", "AirHP_xml", "LowDroneLP_xml",
      "Pump16_xml", "SineToSaw_xml",
      "FormantVoice_xml", "BellTree_xml", "ChipArp_xml", "BassEroder_xml", "GlassSky_xml", "SlowPress_xml",
      "SidechainFeel_xml", "NotchEQKey_xml", "RainChoir_xml", "BitDrone_xml",
      "WhiteRain_xml", "NoiseSoprano_xml", "ChromaticWash_xml", "NoiseBass_xml", "SineToSquare_xml",
      "KickTuner_xml",
      "NoiseOrgan_xml", "PulseWash_xml", "TunedRoom_xml", "BitStorm_xml",
      "ChipLead_xml", "GBKeys_xml", "PixelKick_xml", "PixelDrums_xml",
      "BrickWall_xml", "SoftTape_xml", "BassPump_xml" };
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state)
    : apvts (state)
{
}

juce::StringArray PresetManager::getPresetNames() const
{
    return juce::StringArray (kPresetNames, kNumPresets);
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
        if (tree.isValid() && tree.getType() == apvts.state.getType())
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
