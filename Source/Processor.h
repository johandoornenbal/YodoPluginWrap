#pragma once

#include <JuceHeader.h>
#include "LoudnessMatch.h"
#include "ReaperActions.h"

class WrapProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    WrapProcessor();
    ~WrapProcessor() override;
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double, int) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    static constexpr int requestMax = 1048575;
    static constexpr int slotCount = 3;

    struct Slot
    {
        juce::MemoryBlock state;
        bool saved = false;
        std::optional<double> lufs;
    };
    struct View
    {
        bool loaded, loading, matching, original, blind, sidechain, canSidechain;
        int active, learning, blindChoice, blindCount;
        float seconds;
        std::array<bool, slotCount> saved;
        std::array<std::optional<double>, slotCount> lufs;
        juce::String status;
    };
    juce::AudioPluginFormatManager& formats() { return *manager; }
    std::shared_ptr<juce::AudioPluginInstance> instance() const;
    View view() const;
    void load(const juce::PluginDescription&);
    void importEffect(const juce::PluginDescription&, juce::MemoryBlock);
    void save(int);
    void recall(int);
    void learn(int);
    void finish();
    void toggleMatching();
    void toggleOriginal();
    void toggleSidechain();
    void beginBlind();
    void chooseBlind(int);
    void reveal();
    juce::MemoryBlock exportVst3Preset() const;
    juce::MemoryBlock exportAudioUnitPreset() const;
    ReaperActions& reaper() { return reaperActions; }
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &reaperActions; }

private:
    struct Session
    {
        juce::PluginDescription description;
        juce::MemoryBlock current;
        std::array<Slot, slotCount> slots;
        int active = -1;
        bool matching = true, original = false, sidechain = false;
    };
    void loadSession(Session, bool restoring, unsigned restoreRevision = 0,
                     juce::MemoryBlock importedState = {}, int requestToken = 0);
    void checkWrapRequest();
    void timerCallback() override;
    void updateLatency();
    void process(juce::AudioBuffer<float>&, juce::MidiBuffer&, bool bypass);
    void recallSlot(int);
    void stopLearning();
    void changed();

    ReaperActions reaperActions;
    juce::AudioParameterInt* wrapRequestParameter = nullptr;
    std::shared_ptr<juce::AudioPluginFormatManager> manager;
    std::shared_ptr<int> lifetime = std::make_shared<int>(0);
    std::shared_ptr<juce::AudioPluginInstance> hosted;
    Session session;
    std::optional<Session> pending, restoreOnLoad;
    unsigned loadRevision = 0, stateRevision = 0;
    bool loading = false, prepared = false, sidechainAvailable = false;
    juce::String status;
    LoudnessMatch meter;
    int learning = -1, blindChoice = -1, blindCount = 0;
    std::array<int, slotCount> blindSlots {};
    int latency = 0, writePosition = 0, blockSize = 512;
    double sampleRate = 44100;
    juce::AudioBuffer<float> delay, dry, sidechainScratch;
    juce::MidiBuffer hostedMidi;
};
