#include "PresetLibrary.h"

PresetLibrary::PresetLibrary()
{
    auto dir = getDirectory();
    if (! dir.exists())
        dir.createDirectory();
}

juce::File PresetLibrary::getDirectory() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("SC Equalizer").getChildFile ("presets");
}

juce::StringArray PresetLibrary::presetNames() const
{
    juce::StringArray names;
    auto dir = getDirectory();
    if (dir.exists())
    {
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.scpreset"))
            names.add (f.getFileNameWithoutExtension());
        names.sort (true);
    }
    return names;
}

bool PresetLibrary::loadPreset (const juce::String& name, SpectralProfile& out) const
{
    return importProfile (getDirectory().getChildFile (name + ".scpreset"), out);
}

bool PresetLibrary::savePreset (const SpectralProfile& profile) const
{
    if (profile.name.isEmpty())
        return false;
    return exportProfile (profile, getDirectory().getChildFile (profile.name + ".scpreset"));
}

bool PresetLibrary::deletePreset (const juce::String& name) const
{
    return getDirectory().getChildFile (name + ".scpreset").deleteFile();
}

bool PresetLibrary::exportProfile (const SpectralProfile& profile, const juce::File& file)
{
    return file.replaceWithText (juce::JSON::toString (profile.toJson()));
}

bool PresetLibrary::importProfile (const juce::File& file, SpectralProfile& out)
{
    if (! file.existsAsFile())
        return false;
    auto parsed = juce::JSON::parse (file);
    return SpectralProfile::fromJson (parsed, out);
}
