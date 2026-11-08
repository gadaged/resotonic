#pragma once

// Offline test stub for the JUCE-generated BinaryData (the plugin's factory
// presets). The sine test links PresetManager.cpp without the
// TonalResonatorPresets binary target; PresetManager::applyPreset handles a
// null resource gracefully, and the offline tests never call it.
namespace BinaryData
{
    inline const char* getNamedResource (const char* /*resourceNameUTF8*/, int& dataSizeInBytes)
    {
        dataSizeInBytes = 0;
        return nullptr;
    }

    inline const char* getNamedResourceOriginalFilename (const char* /*resourceNameUTF8*/)
    {
        return nullptr;
    }
} // namespace BinaryData
