#include "ReaperImport.h"
#include <string_view>

#if JUCE_MAC
 #include <AudioToolbox/AudioUnit.h>
#endif

namespace reaperImport
{
namespace
{
juce::MemoryBlock decode(const juce::String& text)
{
    juce::MemoryOutputStream bytes;
    const auto compact = text.removeCharacters(" \t\r\n");
    int start = 0;
    while (start < compact.length())
    {
        const auto padding = compact.indexOfChar(start, '=');
        const auto end = padding < 0 ? compact.length() : padding + (compact[padding + 1] == '=' ? 2 : 1);
        if (!juce::Base64::convertFromBase64(bytes, compact.substring(start, end)))
            return {};
        start = end;
    }
    return bytes.getMemoryBlock();
}

std::optional<Effect> unpack(const juce::String& header, const juce::String& encoded)
{
    auto fields = juce::StringArray::fromTokens(header, " \t", "\"");
    fields.removeEmptyStrings();
    const auto bytes = decode(encoded);
    if (fields.size() < 6 || bytes.isEmpty())
        return {};
    for (auto& field : fields)
        field = field.unquoted();

    Effect effect;
    effect.name = fields[1].fromFirstOccurrenceOf(":", false, false).trim();
    const std::string_view data(static_cast<const char*>(bytes.getData()), bytes.getSize());
    const auto readInt = [&data](size_t offset) -> std::optional<uint32_t>
    {
        if (offset > data.size() || data.size() - offset < 4)
            return {};
        return juce::ByteOrder::littleEndianInt(data.data() + offset);
    };

    if (fields[0] == "<AU")
    {
        const auto xml = data.find("<?xml");
        const auto length = xml >= 4 && xml != std::string_view::npos ? readInt(xml - 4) : std::nullopt;
        if (!length || *length > data.size() - xml || !fields[1].startsWith("AU:"))
            return {};
        const auto plist = juce::String::fromUTF8(data.data() + xml, static_cast<int>(*length));
        const auto document = juce::parseXML(plist);
        if (!document || !document->hasTagName("plist"))
            return {};
        int id = 0;
        juce::String codes[3];
        for (auto* key : { "type", "subtype", "manufacturer" })
        {
            const auto value = static_cast<uint32_t>(fields[fields.size() - 3 + id].getLargeIntValue());
            const char code[] { static_cast<char>(value >> 24), static_cast<char>(value >> 16),
                                static_cast<char>(value >> 8), static_cast<char>(value) };
            const auto* dict = document->getChildByName("dict");
            const auto* entry = dict ? dict->getChildByName("key") : nullptr;
            while (entry && entry->getAllSubText() != key)
                entry = entry->getNextElementWithTagName("key");
            const auto* number = entry ? entry->getNextElement() : nullptr;
            if (!number || !number->hasTagName("integer")
                || static_cast<uint32_t>(number->getAllSubText().getLargeIntValue()) != value)
                return {};
            codes[id++] = juce::String::fromUTF8(code, 4);
        }
        effect.format = "AudioUnit";
        effect.identifier = "AudioUnit:Effects/" + codes[0] + "," + codes[1] + "," + codes[2];
        effect.state.replaceAll(data.data() + xml, *length);
        return effect;
    }

    if (fields[0] != "<VST" || !fields[1].startsWith("VST3:"))
        return {};
    const auto token = fields[5];
    const auto classId = (token.containsChar('{')
        ? token.fromFirstOccurrenceOf("{", false, false).upToFirstOccurrenceOf("}", false, false)
        : token.fromFirstOccurrenceOf("<", false, false).upToFirstOccurrenceOf(">", false, false)).toUpperCase();
    if (classId.length() != 32 || !classId.containsOnly("0123456789ABCDEF"))
        return {};
    // The host envelope stores two pin tables followed by the plug-in state.
    const auto magic = readInt(4);
    if (magic != 0xfeed5eee && magic != 0xfeed5eef)
        return {};
    size_t cursor = 8;
    for (int i = 0; i < 2; ++i)
    {
        const auto pins = readInt(cursor);
        if (!pins || *pins > 128)
            return {};
        cursor += 4 + 8 * *pins;
    }
    const auto size = readInt(cursor);
    cursor += 12;
    if (!size || cursor > data.size() || *size > data.size() - cursor)
        return {};
    const auto end = cursor + *size;
    const auto component = readInt(cursor);
    cursor += 8;
    if (!component || *component == 0 || cursor > end || *component > end - cursor)
        return {};
    juce::MemoryOutputStream preset;
    preset.write("VST3", 4);
    preset.writeInt(1);
    preset.write(classId.toRawUTF8(), 32);
    preset.writeInt64(0);
    preset.write(data.data() + cursor, *component);
    cursor += *component;
    const auto controller = readInt(cursor);
    if (!controller || end - cursor < 8 || *controller != end - cursor - 8)
        return {};
    if (*controller > 0)
        preset.write(data.data() + cursor + 8, *controller);
    const auto listOffset = preset.getPosition();
    preset.write("List", 4);
    preset.writeInt(*controller > 0 ? 2 : 1);
    preset.write("Comp", 4);
    preset.writeInt64(48);
    preset.writeInt64(*component);
    if (*controller > 0)
    {
        preset.write("Cont", 4);
        preset.writeInt64(48 + *component);
        preset.writeInt64(*controller);
    }
    preset.setPosition(40);
    preset.writeInt64(listOffset);

    effect.format = "VST3";
    effect.identifier = fields[2];
    effect.state = preset.getMemoryBlock();
    return effect;
}
}

std::optional<Effect> readEffect(const juce::String& chunk, const juce::String& guid)
{
    const auto lines = juce::StringArray::fromLines(chunk);
    juce::String header;
    juce::StringArray data;
    std::optional<Effect> result;
    bool closed = false;
    int count = 0;
    for (const auto& raw : lines)
    {
        const auto line = raw.trim();
        if (line.startsWith("<VST ") || line.startsWith("<AU "))
        {
            ++count;
            header = line;
            data.clear();
            closed = false;
        }
        else if (line.startsWith("FXID ") && closed && guid.isNotEmpty())
        {
            if (line.substring(5).trim().equalsIgnoreCase(guid))
                return unpack(header, data.joinIntoString({}));
            header.clear();
        }
        else if (line == ">" && header.isNotEmpty() && !closed)
        {
            closed = true;
            if (guid.isEmpty())
                result = unpack(header, data.joinIntoString({}));
        }
        else if (header.isNotEmpty() && !closed)
        {
            if (!line.containsOnly("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/="))
                header.clear();
            else
                data.add(line);
        }
        else if (closed && (line.startsWith("BYPASS ") || line.startsWithChar('<') || line == ">"))
        {
            header.clear();
            closed = false;
        }
        if (guid.isEmpty() && (count > 1 || line.startsWith("<JS ") || line.startsWith("<CLAP ")
                               || line.startsWith("<CONTAINER") || line.startsWith("<DX ")))
            return {};
    }
    return guid.isEmpty() && count == 1 ? result : std::nullopt;
}

std::optional<juce::PluginDescription> findInstalled(juce::AudioPluginFormatManager& manager, const Effect& source,
                                                     const juce::File& extraFolder)
{
    for (auto* format : manager.getFormats())
    {
        if (format->getName() != source.format)
            continue;
        if (source.format == "AudioUnit")
        {
            if (!format->fileMightContainThisPluginType(source.identifier))
                return {};
            juce::PluginDescription description;
            description.name = format->getNameOfPluginFromIdentifier(source.identifier);
            description.pluginFormatName = source.format;
            description.fileOrIdentifier = source.identifier;
            return description;
        }

        auto paths = format->getDefaultLocationsToSearch();
        if (extraFolder.isDirectory())
            paths.add(extraFolder.getFullPathName());
        auto found = format->searchPathsForPlugins(paths, true, true);
        if (juce::File::isAbsolutePath(source.identifier) && juce::File(source.identifier).exists())
            found.addIfNotAlreadyThere(source.identifier);
        const auto filename = source.identifier.fromLastOccurrenceOf("/", false, false);
        juce::OwnedArray<juce::PluginDescription> choices;
        for (const auto& identifier : found)
            if (juce::File(identifier).getFileName().equalsIgnoreCase(filename))
                format->findAllTypesForFile(choices, identifier);

        std::optional<juce::PluginDescription> match;
        for (const auto* choice : choices)
            if (!choice->isInstrument && choice->name != JucePlugin_Name
                && (choices.size() == 1 || choice->name == source.name
                    || choice->name + " (" + choice->manufacturerName + ")" == source.name))
            {
                if (match)
                    return {};
                match = *choice;
            }
        return match;
    }
    return {};
}

bool applyState(juce::AudioPluginInstance& plugin, const juce::MemoryBlock& bytes)
{
    struct Import final : juce::ExtensionsVisitor
    {
        explicit Import(const juce::MemoryBlock& state) : preset(state) {}

        void visitVST3Client(const VST3Client& client) override
        {
            loaded = client.setPreset(preset);
        }

#if JUCE_MAC
        void visitAudioUnitClient(const AudioUnitClient& client) override
        {
            auto* au = client.getAudioUnitHandle();
            if (!au)
                return;
            const auto data = CFDataCreateWithBytesNoCopy(kCFAllocatorDefault,
                static_cast<const UInt8*>(preset.getData()), static_cast<CFIndex>(preset.getSize()), kCFAllocatorNull);
            if (!data)
                return;
            auto plist = CFPropertyListCreateWithData(kCFAllocatorDefault, data, kCFPropertyListImmutable,
                                                       nullptr, nullptr);
            if (plist)
            {
                loaded = AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global,
                                              0, &plist, sizeof plist) == 0;
                CFRelease(plist);
            }
            CFRelease(data);
        }
#endif
        const juce::MemoryBlock& preset;
        bool loaded = false;
    } import(bytes);
    plugin.getExtensions(import);
    return import.loaded;
}
}
