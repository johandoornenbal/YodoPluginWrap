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
        next.set = reinterpret_cast<decltype(next.set)>(host->getReaperApi("SetExtState"));
        next.erase = reinterpret_cast<decltype(next.erase)>(host->getReaperApi("DeleteExtState"));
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
