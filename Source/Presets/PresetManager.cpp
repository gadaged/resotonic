#include "../Parameters.h"

#include "BinaryData.h"

#include <cmath>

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
      "Chip Lead", "GB Keys", "GameBoy Rain", "Chip Arp", "Pixel Kick", "Bass Eroder", "Bit Drone", "Bit Storm",
      "Tremolo Bass", "Tremolo Lead", "Tremolo Drums" };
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
      "BitDrone_xml", "BitStorm_xml", "TremoloBass_xml", "TremoloLead_xml", "TremoloDrums_xml" };
}

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state, juce::File directory)
    : apvts (state),
      userDirectory (directory == juce::File() ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                    .getChildFile (state.processor.getName()).getChildFile ("Presets")
                                              : std::move (directory))
{
    for (auto* parameter : apvts.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            if (auto* live = apvts.getRawParameterValue (ranged->paramID))
                values.push_back ({ ranged, live, live->load() });
}

juce::StringArray PresetManager::getPresetNames() const
{
    juce::StringArray names (kPresetNames, kNumPresets);
    for (const auto& file : userFiles)
        names.add (file.getFileNameWithoutExtension());
    return names;
}

juce::String PresetManager::getCurrentPresetName() const
{
    const int index = getCurrentPreset();
    if (juce::isPositiveAndBelow (index, kNumPresets))
        return kPresetNames[index];
    if (juce::isPositiveAndBelow (index - kNumPresets, userFiles.size()))
        return userFiles.getReference (index - kNumPresets).getFileNameWithoutExtension();
    return {};
}

bool PresetManager::isDirty() const
{
    return getCurrentPreset() >= 0 && std::any_of (values.begin(), values.end(), [] (const auto& value)
    {
        const float live = value.live->load (std::memory_order_relaxed);
        return ! std::isfinite (live)
            || std::abs (live - value.saved) > 1.0e-6f * (1.0f + std::abs (value.saved));
    });
}

void PresetManager::remember (int index, const juce::ValueTree& state)
{
    for (auto& value : values)
    {
        const auto element = state.getChildWithProperty ("id", value.parameter->paramID);
        value.saved = element.isValid() ? (float) element.getProperty ("value") : value.live->load();
    }
    current.store (index);
}

bool PresetManager::rescanUserPresets()
{
    auto files = userDirectory.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false, "*.xml");
    std::sort (files.begin(), files.end(), [] (const auto& left, const auto& right)
    {
        return left.getFileName().compareNatural (right.getFileName()) < 0;
    });
    if (files == userFiles)
        return false;

    int selected = getCurrentPreset();
    if (juce::isPositiveAndBelow (selected - kNumPresets, userFiles.size()))
    {
        // Keep the selected file when inserted or removed files move its row.
        const auto selectedFile = userFiles.getReference (selected - kNumPresets);
        const int moved = files.indexOf (selectedFile);
        current.compare_exchange_strong (selected, moved < 0 ? -1 : kNumPresets + moved);
    }
    userFiles.swapWith (files);
    return true;
}

juce::ValueTree PresetManager::readUserPreset (const juce::File& file) const
{
    if (file.getSize() <= 0 || file.getSize() > 256 * 1024)
        return {};

    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("PARAMS"))
        return {};

    auto state = juce::ValueTree::fromXml (*xml);
    addMissingParameterDefaults (state);
    juce::ValueTree validated ("PARAMS");

    for (const auto& value : values)
    {
        auto& parameter = *value.parameter;
        const auto element = state.getChildWithProperty ("id", parameter.paramID);
        if (! element.hasType ("PARAM"))
            return {};

        const auto number = element.getProperty ("value").toString().trim();
        auto cursor = number.getCharPointer();
        const float parsed = (float) juce::CharacterFunctions::readDoubleValue (cursor);
        const auto& range = parameter.getNormalisableRange();
        if (number.isEmpty() || ! cursor.isEmpty() || ! std::isfinite (parsed)
            || parsed < range.start || parsed > range.end)
            return {};

        auto copy = element.createCopy();
        copy.setProperty ("value", range.snapToLegalValue (parsed), nullptr);
        validated.appendChild (copy, nullptr);
    }
    return validated;
}

bool PresetManager::applyPreset (int index)
{
    juce::ValueTree state;
    if (juce::isPositiveAndBelow (index, kNumPresets))
    {
        int dataSize = 0;
        if (const auto* data = BinaryData::getNamedResource (kPresetResources[index], dataSize))
            state = juce::ValueTree::fromXml (juce::String::createStringFromData (data, dataSize));
    }
    else if (juce::isPositiveAndBelow (index - kNumPresets, userFiles.size()))
    {
        state = readUserPreset (userFiles.getReference (index - kNumPresets));
    }

    if (! state.hasType ("PARAMS"))
        return false;

    apvts.replaceState (state);
    remember (index, state);
    return true;
}

juce::Result PresetManager::saveUserPreset (const juce::String& input)
{
    const auto name = input.trim();
    const auto filename = name + ".xml";
    if (name.isEmpty() || name.endsWithChar ('.') || juce::File::createLegalFileName (filename) != filename)
        return juce::Result::fail ("Enter a valid preset name.");

    juce::InterProcessLock presetWriteLock (apvts.processor.getName() + ".UserPresets");
    const juce::InterProcessLock::ScopedLockType writeGuard (presetWriteLock);
    if (! writeGuard.isLocked() || userDirectory.createDirectory().failed())
        return juce::Result::fail ("Could not open the preset folder.");

    const auto file = userDirectory.getChildFile (filename);
    if (file.exists())
        return juce::Result::fail ("A preset with that name already exists.");

    const auto state = apvts.copyState();
    const auto xml = state.createXml();
    juce::TemporaryFile temp (file);
    if (xml == nullptr || ! xml->writeTo (temp.getFile()) || ! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not save the preset.");

    rescanUserPresets();
    const int index = userFiles.indexOf (file);
    if (index >= 0)
        remember (kNumPresets + index, state);

    return juce::Result::ok();
}

} // namespace tr
