#pragma once

#include <JuceHeader.h>

class ReaperActions final : public juce::VST3ClientExtensions
{
public:
    void setIHostApplication(Steinberg::FUnknown*) override;
    bool available() const;
    int lookup(const juce::String& command) const;
    bool run(int command, const juce::File& preset, const juce::String& effect) const;

private:
    struct Api
    {
        int (*lookup)(const char*) = nullptr;
        void (*run)(int, int) = nullptr;
        void (*set)(const char*, const char*, const char*, bool) = nullptr;
        void (*erase)(const char*, const char*, bool) = nullptr;

        bool valid() const { return lookup && run && set && erase; }
    };
    Api getApi() const;

    mutable juce::CriticalSection lock;
    Api api;
};
