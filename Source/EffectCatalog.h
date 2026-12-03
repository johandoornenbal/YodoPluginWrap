#pragma once

#include <JuceHeader.h>
#include <map>

#if JUCE_MAC
 #include <AudioToolbox/AudioComponent.h>
#endif

namespace effects
{
struct Entry
{
    juce::AudioPluginFormat* format;
    juce::String identifier, name, company;
    juce::StringArray categories;
};

inline bool matches(const Entry& entry, const juce::StringArray& words)
{
    const auto text = entry.name + " " + entry.company + " " + entry.categories.joinIntoString(" ");
    return std::all_of(words.begin(), words.end(), [&text](const auto& word)
    {
        return text.containsIgnoreCase(word);
    });
}

class ReaperTags
{
public:
    explicit ReaperTags(const juce::File& resourcePath)
    {
        juce::StringArray lines;
        resourcePath.getChildFile("reaper-fxtags.ini").readLines(lines);
        juce::String section;
        for (auto line : lines)
        {
            line = line.trim();
            if (line.startsWithChar('['))
            {
                section = line.upToFirstOccurrenceOf("]", false, false).substring(1).toLowerCase();
                continue;
            }
            if (!line.containsChar('=') || line.startsWithChar(';') || line.startsWithChar('#'))
                continue;
            const auto key = line.upToFirstOccurrenceOf("=", false, false).trim().toLowerCase();
            const auto value = line.fromFirstOccurrenceOf("=", false, false).trim();
            if (section == "category")
            {
                auto list = juce::StringArray::fromTokens(value, "|", "");
                list.trim();
                list.removeEmptyStrings();
                categories[key] = std::move(list);
            }
            if (section == "developer")
                companies[key] = value;
        }

        for (auto filename : { "reaper-vstplugins_arm64.ini", "reaper-vstplugins64.ini" })
        {
            lines.clear();
            resourcePath.getChildFile(filename).readLines(lines);
            for (const auto& line : lines)
            {
                const auto key = line.upToFirstOccurrenceOf("=", false, false).trim().toLowerCase();
                const auto value = line.fromFirstOccurrenceOf("=", false, false)
                                       .fromFirstOccurrenceOf(",", false, false)
                                       .fromFirstOccurrenceOf(",", false, false).trim();
                const auto base = key.upToFirstOccurrenceOf(".vst3", true, false);
                if (base.endsWith(".vst3") && value.isNotEmpty() && value != "<SHELL>")
                    cache[base].emplace(key, value);
            }
        }
    }

    void apply(Entry& entry, const juce::String& classId = {}) const
    {
        juce::StringArray keys;
        if (entry.format->getName() == "VST3")
        {
            const auto base = juce::File(entry.identifier).getFileName().toLowerCase();
            const auto normalized = base.replaceCharacters(" ,=", "___");
            for (const auto& filename : { base, normalized })
            {
                const auto group = cache.find(filename);
                if (group != cache.end())
                {
                    for (const auto& [key, name] : group->second)
                    {
                        const auto bareName = name.upToFirstOccurrenceOf(" (", false, false).trim();
                        if ((classId.isNotEmpty() && key.containsIgnoreCase("{" + classId + "}"))
                            || (classId.isEmpty() && (bareName.equalsIgnoreCase(entry.name)
                                                    || group->second.size() == 1)))
                        {
                            keys.addIfNotAlreadyThere(key);
                            if (entry.company.isEmpty() && name.contains(" (") && name.endsWithChar(')'))
                                entry.company = name.fromLastOccurrenceOf(" (", false, false).dropLastCharacters(1);
                        }
                    }
                }
                keys.addIfNotAlreadyThere(filename);
            }
        }
        else
        {
            keys.add(entry.identifier.toLowerCase());
            keys.add(entry.name.toLowerCase());
            if (entry.company.isNotEmpty())
            {
                keys.add((entry.company + ":" + entry.name).toLowerCase());
                keys.add((entry.company + ": " + entry.name).toLowerCase());
            }
        }
        juce::StringArray tags;
        for (const auto& key : keys)
        {
            if (const auto found = categories.find(key); found != categories.end())
                tags.addArray(found->second);
            if (const auto found = companies.find(key); found != companies.end() && found->second.isNotEmpty())
                entry.company = found->second;
        }
        if (!tags.isEmpty())
        {
            tags.removeDuplicates(true);
            entry.categories = std::move(tags);
        }
    }

private:
    std::map<juce::String, juce::String> companies;
    std::map<juce::String, juce::StringArray> categories;
    std::map<juce::String, std::map<juce::String, juce::String>> cache;
};

inline bool addVstManifest(std::vector<Entry>& result, const Entry& base, const ReaperTags& tags)
{
    const auto contents = juce::File(base.identifier).getChildFile("Contents");
    auto manifest = contents.getChildFile("Resources/moduleinfo.json");
    if (!manifest.existsAsFile())
        manifest = contents.getChildFile("moduleinfo.json");
    if (!manifest.existsAsFile())
        return false;
    const auto document = juce::JSON::parse(manifest);
    const auto classes = document["Classes"];
    const auto* list = classes.getArray();
    if (list == nullptr)
        return false;
    bool foundModule = false;
    for (const auto& item : *list)
    {
        if (item["Category"].toString() != "Audio Module Class")
            continue;
        foundModule = true;
        Entry entry = base;
        entry.name = item["Name"].toString();
        entry.company = item["Vendor"].toString();
        if (entry.company.isEmpty())
            entry.company = document["Factory Info"]["Vendor"].toString();
        const auto subcategories = item["Sub Categories"];
        if (const auto* values = subcategories.getArray())
            for (const auto& value : *values)
                if (value.toString() != "Fx")
                    entry.categories.add(value.toString());
        if (entry.name.isEmpty() || entry.name == JucePlugin_Name || entry.categories.contains("Instrument"))
            continue;
        tags.apply(entry, item["CID"].toString());
        result.push_back(std::move(entry));
    }
    return foundModule;
}

inline juce::String audioUnitCompany(const juce::String& identifier)
{
#if JUCE_MAC
    const auto fields = juce::StringArray::fromTokens(identifier.fromLastOccurrenceOf("/", false, false), ",", "");
    if (fields.size() == 3 && fields[0].length() == 4 && fields[1].length() == 4 && fields[2].length() == 4)
    {
        const auto fourCC = [](const juce::String& field)
        {
            decltype(AudioComponentDescription::componentType) code = 0;
            for (int i = 0; i < 4; ++i)
                code = (code << 8) | static_cast<decltype(code)>(field[i]);
            return code;
        };
        AudioComponentDescription description { fourCC(fields[0]), fourCC(fields[1]), fourCC(fields[2]), 0, 0 };
        if (auto component = AudioComponentFindNext(nullptr, &description))
        {
            CFStringRef name = nullptr;
            if (AudioComponentCopyName(component, &name) == 0 && name != nullptr)
            {
                const auto registeredName = juce::String::fromCFString(name);
                CFRelease(name);
                if (registeredName.containsChar(':'))
                    return registeredName.upToFirstOccurrenceOf(":", false, false).trim();
            }
        }
    }
#else
    juce::ignoreUnused(identifier);
#endif
    return {};
}

inline std::vector<Entry> discover(juce::AudioPluginFormatManager& manager, const juce::File& customFolder,
                                   const juce::File& reaperResourcePath)
{
    std::vector<Entry> result;
    const ReaperTags tags(reaperResourcePath);
    for (auto* format : manager.getFormats())
    {
        const bool vst = format->getName() == "VST3";
        if (customFolder != juce::File{} && !vst)
            continue;
        const auto paths = customFolder == juce::File{} ? format->getDefaultLocationsToSearch()
                                                       : juce::FileSearchPath(customFolder.getFullPathName());
        auto found = format->searchPathsForPlugins(paths, true, true);
        found.removeDuplicates(false);
        for (const auto& identifier : found)
        {
            Entry entry { format, identifier, format->getNameOfPluginFromIdentifier(identifier), {}, {} };
            if (entry.name == JucePlugin_Name || identifier.startsWith("AudioUnit:Synths/"))
                continue;
            if (vst && addVstManifest(result, entry, tags))
                continue;
            if (!vst)
                entry.company = audioUnitCompany(identifier);
            tags.apply(entry);
            result.push_back(std::move(entry));
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const auto& first, const auto& second)
    {
        return first.name.compareNatural(second.name) < 0;
    });
    return result;
}
}
