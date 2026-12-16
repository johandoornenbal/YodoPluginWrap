#pragma once

#include <JuceHeader.h>

namespace reaperImport
{
struct Effect
{
    juce::String format, name, identifier;
    juce::MemoryBlock state;
};

std::optional<juce::PluginDescription> findInstalled(juce::AudioPluginFormatManager&, const Effect&,
                                                      const juce::File& extraFolder = {});
bool applyState(juce::AudioPluginInstance&, const juce::MemoryBlock&);
std::optional<Effect> readEffect(const juce::String& chunk, const juce::String& guid = {});
}
