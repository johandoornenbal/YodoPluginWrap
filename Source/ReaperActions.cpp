#include "ReaperActions.h"
#include <pluginterfaces/base/funknown.h>

namespace
{
// REAPER SDK, sdk/reaper_vst3_interfaces.h. The interface is queried on the
// outer VST3's host context, independently of the format of the nested effect.
class IReaperHostApplication : public Steinberg::FUnknown
{
public:
    virtual void* PLUGIN_API getReaperApi(Steinberg::CStringA name) = 0;
    virtual void* PLUGIN_API getReaperParent(Steinberg::uint32) = 0;
    virtual void* PLUGIN_API reaperExtended(Steinberg::uint32, void*, void*, void*) = 0;
};

constexpr Steinberg::TUID reaperHostId = INLINE_UID(0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);
constexpr auto wrapSection = "YodoPluginWrap.WrapInPlace";
constexpr auto section = "YodoPluginWrap.Replace";
}

void ReaperActions::setIHostApplication(Steinberg::FUnknown* context)
{
    Api next;
    void* pointer = nullptr;
    if (context && context->queryInterface(reaperHostId, &pointer) == Steinberg::kResultOk && pointer)
    {
        auto* host = static_cast<IReaperHostApplication*>(pointer);
        next.lookup = reinterpret_cast<decltype(next.lookup)>(host->getReaperApi("NamedCommandLookup"));
        next.run = reinterpret_cast<decltype(next.run)>(host->getReaperApi("Main_OnCommand"));
        next.get = reinterpret_cast<decltype(next.get)>(host->getReaperApi("GetExtState"));
        next.set = reinterpret_cast<decltype(next.set)>(host->getReaperApi("SetExtState"));
        next.erase = reinterpret_cast<decltype(next.erase)>(host->getReaperApi("DeleteExtState"));
        next.countTracks = reinterpret_cast<decltype(next.countTracks)>(host->getReaperApi("CountTracks"));
        next.getTrack = reinterpret_cast<decltype(next.getTrack)>(host->getReaperApi("GetTrack"));
        next.trackName = reinterpret_cast<decltype(next.trackName)>(host->getReaperApi("GetTrackName"));
        next.trackState = reinterpret_cast<decltype(next.trackState)>(host->getReaperApi("GetTrackStateChunk"));
        next.fxCount = reinterpret_cast<decltype(next.fxCount)>(host->getReaperApi("TrackFX_GetCount"));
        next.fxName = reinterpret_cast<decltype(next.fxName)>(host->getReaperApi("TrackFX_GetNamedConfigParm"));
        next.fxGuid = reinterpret_cast<decltype(next.fxGuid)>(host->getReaperApi("TrackFX_GetFXGUID"));
        next.guidString = reinterpret_cast<decltype(next.guidString)>(host->getReaperApi("guidToString"));
        host->release();
    }

    const juce::ScopedLock guard(lock);
    api = next;
}

ReaperActions::Api ReaperActions::getApi() const
{
    const juce::ScopedLock guard(lock);
    return api;
}

bool ReaperActions::available() const
{
    return getApi().valid();
}

juce::String ReaperActions::wrapRequest(int token) const
{
    const auto host = getApi();
    return host.get ? juce::String::fromUTF8(host.get(wrapSection, juce::String(token).toRawUTF8())) : juce::String{};
}

void ReaperActions::wrapResult(int token, const juce::String& result) const
{
    const auto host = getApi();
    if (host.set && token > 0)
        host.set(wrapSection, ("result" + juce::String(token)).toRawUTF8(), result.toRawUTF8(), false);
}

int ReaperActions::lookup(const juce::String& command) const
{
    const auto host = getApi();
    return host.valid() && command.startsWith("_RS") && command.length() > 3
        && command.substring(3).containsOnly("0123456789abcdefABCDEF")
        ? host.lookup(command.toRawUTF8()) : 0;
}

bool ReaperActions::run(int command, const juce::File& preset, const juce::String& effect) const
{
    const auto host = getApi();
    if (!host.valid() || command <= 0)
        return false;

    // The invoked action may remove this processor. Keep everything needed
    // after dispatch on the stack, including the copied host API.
    host.set(section, "preset", preset.getFullPathName().toRawUTF8(), false);
    host.set(section, "effect", effect.toRawUTF8(), false);
    host.run(command, 0);
    host.erase(section, "effect", false);
    host.erase(section, "preset", false);
    return true;
}


bool ReaperActions::canReadTracks() const
{
    return getApi().canRead();
}

std::vector<ReaperActions::TrackEffect> ReaperActions::trackEffects() const
{
    std::vector<TrackEffect> result;
    const auto host = getApi();
    if (!host.canRead())
        return result;
    for (int i = 0, count = host.countTracks(nullptr); i < count; ++i)
    {
        auto* track = host.getTrack(nullptr, i);
        if (!track)
            continue;
        char trackName[512]{};
        host.trackName(track, trackName, sizeof trackName);
        for (int fx = 0, effects = host.fxCount(track); fx < effects; ++fx)
        {
            char name[512]{}, type[32]{}, guid[64]{};
            auto* id = host.fxGuid(track, fx);
            if (!id || !host.fxName(track, fx, "fx_name", name, sizeof name))
                continue;
            auto label = juce::String::fromUTF8(name);
            if (label.contains(JucePlugin_Name))
                continue;
            if (!label.startsWith("VST3:") && !label.startsWith("AU:"))
            {
                if (!host.fxName(track, fx, "fx_type", type, sizeof type))
                    continue;
                const auto format = juce::String::fromUTF8(type);
                if (format != "VST3" && format != "AU")
                    continue;
                label = format + ": " + label;
            }
            host.guidString(id, guid);
            if (guid[0] != 0)
                result.push_back({juce::String::fromUTF8(trackName), label, juce::String::fromUTF8(guid)});
        }
    }
    return result;
}

juce::String ReaperActions::trackStateForEffect(const juce::String& guid) const
{
    const auto host = getApi();
    if (!host.canRead())
        return {};
    for (int i = 0, count = host.countTracks(nullptr); i < count; ++i)
    {
        auto* track = host.getTrack(nullptr, i);
        if (!track)
            continue;
        for (int fx = 0, effects = host.fxCount(track); fx < effects; ++fx)
        {
            auto* id = host.fxGuid(track, fx);
            char text[64]{};
            if (id)
                host.guidString(id, text);
            if (guid == text)
            {
                std::vector<char> chunk(4 * 1024 * 1024);
                if (host.trackState(track, chunk.data(), static_cast<int>(chunk.size()), false))
                {
                    chunk.back() = 0;
                    return juce::String::fromUTF8(chunk.data());
                }
                return {};
            }
        }
    }
    return {};
}
