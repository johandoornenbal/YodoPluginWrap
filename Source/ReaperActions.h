#pragma once

#include <JuceHeader.h>

class MediaTrack;
class ReaProject;
struct _GUID;

class ReaperActions final : public juce::VST3ClientExtensions
{
public:
    void setIHostApplication(Steinberg::FUnknown*) override;
    struct TrackEffect
    {
        juce::String track, name, guid;
    };
    bool available() const;
    bool canReadTracks() const;
    std::vector<TrackEffect> trackEffects() const;
    juce::String trackStateForEffect(const juce::String& guid) const;
    juce::String wrapRequest(int token) const;
    void wrapResult(int token, const juce::String& result) const;
    int lookup(const juce::String& command) const;
    bool run(int command, const juce::File& preset, const juce::String& effect) const;

private:
    struct Api
    {
        int (*lookup)(const char*) = nullptr;
        void (*run)(int, int) = nullptr;
        const char* (*get)(const char*, const char*) = nullptr;
        void (*set)(const char*, const char*, const char*, bool) = nullptr;
        void (*erase)(const char*, const char*, bool) = nullptr;

        int (*countTracks)(ReaProject*) = nullptr;
        MediaTrack* (*getTrack)(ReaProject*, int) = nullptr;
        bool (*trackName)(MediaTrack*, char*, int) = nullptr;
        bool (*trackState)(MediaTrack*, char*, int, bool) = nullptr;
        int (*fxCount)(MediaTrack*) = nullptr;
        bool (*fxName)(MediaTrack*, int, const char*, char*, int) = nullptr;
        _GUID* (*fxGuid)(MediaTrack*, int) = nullptr;
        void (*guidString)(const _GUID*, char*) = nullptr;

        bool canRead() const
        {
            return countTracks && getTrack && trackName && trackState && fxCount && fxName && fxGuid && guidString;
        }
        bool valid() const { return lookup && run && set && erase; }
    };
    Api getApi() const;

    mutable juce::CriticalSection lock;
    Api api;
};
