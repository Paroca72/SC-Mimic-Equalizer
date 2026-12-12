#pragma once

#include <juce_core/juce_core.h>
#include "../Analysis/SpectralProfile.h"

// Libreria di preset sul disco: %APPDATA%/SC Equalizer/presets/*.scpreset (JSON).
class PresetLibrary
{
public:
    PresetLibrary();

    juce::File getDirectory() const;
    juce::StringArray presetNames() const;
    bool loadPreset (const juce::String& name, SpectralProfile& out) const;
    bool savePreset (const SpectralProfile& profile) const;
    bool deletePreset (const juce::String& name) const;

    static bool exportProfile (const SpectralProfile& profile, const juce::File& file);
    static bool importProfile (const juce::File& file, SpectralProfile& out);
};
