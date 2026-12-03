#include "Processor.h"
#include "EffectCatalog.h"

#include <iostream>

namespace
{
juce::PluginDescription description()
{
    juce::PluginDescription result;
    result.name = "Gain fixture";
    result.pluginFormatName = "Test";
    result.fileOrIdentifier = "gain";
    result.numInputChannels = result.numOutputChannels = 2;
    return result;
}

class Gain final : public juce::AudioPluginInstance
{
public:
    Gain() : AudioPluginInstance(BusesProperties().withInput("In", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    float gain = 1.0f;

    const juce::String getName() const override { return "Gain fixture"; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override { audio.applyGain(gain); }
    void getStateInformation(juce::MemoryBlock& bytes) override { bytes.replaceAll(&gain, sizeof gain); }
    void setStateInformation(const void* bytes, int size) override
    {
        if (size == sizeof gain)
            std::memcpy(&gain, bytes, sizeof gain);
    }
    void fillInPluginDescription(juce::PluginDescription& result) const override { result = description(); }
};

class TestFormat final : public juce::AudioPluginFormat
{
public:
    juce::String getName() const override { return "Test"; }
    void findAllTypesForFile(juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType(const juce::String& id) override { return id == "gain"; }
    juce::String getNameOfPluginFromIdentifier(const juce::String&) override { return "Gain fixture"; }
    bool pluginNeedsRescanning(const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist(const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins(const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation(const juce::PluginDescription&) const override { return false; }

private:
    void createPluginInstance(const juce::PluginDescription&, double, int, PluginCreationCallback done) override
    {
        done(std::make_unique<Gain>(), {});
    }
};

float render(WrapProcessor& processor, int blocks = 1)
{
    juce::AudioBuffer<float> signal(2, 480);
    juce::MidiBuffer midi;
    for (int block = 0; block < blocks; ++block)
    {
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < 480; ++i)
                signal.setSample(channel, i, 0.1f * std::sin(i * juce::MathConstants<float>::twoPi / 48));
        processor.processBlock(signal, midi);
    }
    return signal.getMagnitude(0, 480);
}

struct CloseEditor
{
    void operator()(juce::AudioProcessorEditor* editor) const
    {
        editor->getAudioProcessor()->editorBeingDeleted(editor);
        delete editor;
    }
};
using EditorPtr = std::unique_ptr<juce::AudioProcessorEditor, CloseEditor>;

class Checks final : private juce::Timer
{
public:
    explicit Checks(const juce::String& external) : externalPath(external)
    {
        original.formats().addFormat(std::make_unique<TestFormat>());
        restored.formats().addFormat(std::make_unique<TestFormat>());
        original.prepareToPlay(48000, 480);
        restored.prepareToPlay(48000, 480);
        original.load(description());
        startTimer(20);
    }

    bool success = false;

private:
    void require(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void checkBrowserMetadata()
    {
        const auto folder = juce::File::createTempFile(".browser-test");
        const juce::ScopeGuard cleanup { [&folder] { folder.deleteRecursively(); } };
        const auto bundle = folder.getChildFile("Example EQ.vst3");
        const auto resources = bundle.getChildFile("Contents/Resources");
        require(resources.createDirectory().wasOk(), "Could not create browser test fixture");
        require(resources.getChildFile("moduleinfo.json").replaceWithText(R"json({
            "Factory Info": {"Vendor": "Example Audio"},
            "Classes": [
                {"Category": "Audio Module Class", "Name": "Example EQ", "CID": "ABC",
                 "Sub Categories": ["Fx", "EQ",],},
                {"Category": "Audio Module Class", "Name": "Example Synth",
                 "Sub Categories": ["Instrument", "Synth",],},
            ],
        })json"), "Could not write VST3 manifest fixture");
        require(folder.getChildFile("reaper-vstplugins_arm64.ini").replaceWithText(
                    "[vstcache]\nExample_EQ.vst3<123{ABC}=0,123{ABC},Example EQ (Example Audio)\n"),
                "Could not write REAPER cache fixture");
        require(folder.getChildFile("reaper-fxtags.ini").replaceWithText(
                    "[category]\nExample_EQ.vst3<123{ABC}=Equalizers | Favorites\n"
                    "[developer]\nExample_EQ.vst3<123{ABC}=Example Company\n"),
                "Could not write REAPER tags fixture");

        juce::AudioPluginFormat* format = nullptr;
        for (auto* candidate : original.formats().getFormats())
            if (candidate->getName() == "VST3")
                format = candidate;
        require(format != nullptr, "VST3 format required for browser checks");
        const effects::Entry base { format, bundle.getFullPathName(), "Example EQ", {}, {} };
        const effects::ReaperTags tags(folder);
        std::vector<effects::Entry> found;
        require(effects::addVstManifest(found, base, tags) && found.size() == 1,
                "Browser should read effect classes and skip instruments");
        require(effects::matches(found.front(), { "eQ", "COMPANY" }), "Name and company should match together");
        require(effects::matches(found.front(), { "favorites" })
                && found.front().categories.contains("Equalizers"), "REAPER categories should replace manifest tags");
        require(!effects::matches(found.front(), { "synth" }), "Unrelated browser search should not match");
        found.clear();
        const effects::ReaperTags noTags(folder.getChildFile("missing"));
        require(effects::addVstManifest(found, base, noTags) && found.size() == 1
                && found.front().company == "Example Audio" && found.front().categories.contains("EQ"),
                "Manifest metadata should work without REAPER tag files");
    }

    void timerCallback() override
    {
        try
        {
            require(++ticks < 500, "Timed out waiting for effect loading");
            if (stage == 0 && !original.view().loading)
            {
                checkBrowserMetadata();
                auto gain = std::dynamic_pointer_cast<Gain>(original.instance());
                require(gain != nullptr, "Could not load gain fixture");
                original.save(0);
                gain->gain = 2.0f;
                original.save(1);
                require(std::abs(render(original) - 0.2f) < 0.001f, "Slot B was not audible");
                for (int slot = 0; slot < 2; ++slot)
                {
                    original.learn(slot);
                    render(original, 360);
                    original.finish();
                }

                const auto measured = original.view();
                require(measured.lufs[0] && measured.lufs[1], "Both slots must learn independently");
                require(std::abs(*measured.lufs[1] - *measured.lufs[0] - 6.0206) < 0.01,
                        "Learning must occur before compensation");
                require(std::abs(render(original) - 0.1f) < 0.001f, "Louder slot was not level matched");
                original.toggleMatching();

                // Both mappings must be reachable and each assignment must remain fixed until reveal.
                std::array<bool, 2> seen{};
                for (int trial = 0; trial < 64; ++trial)
                {
                    original.beginBlind();
                    const auto first = original.view().active;
                    require(original.view().blind && original.view().blindChoice == 0
                            && first >= 0 && first <= 1, "Blind mode did not select a slot");
                    seen[static_cast<size_t>(first)] = true;
                    original.chooseBlind(1);
                    require(original.view().active == 1 - first, "Choice 2 did not select the other slot");
                    original.chooseBlind(0);
                    require(original.view().active == first, "Choice 1 mapping changed during a trial");
                    original.reveal();
                    require(!original.view().blind && original.view().active == first, "Reveal changed the playing slot");
                }
                require(seen[0] && seen[1], "Both mappings must be possible");
                original.recall(1);
                original.toggleMatching();
                juce::MemoryBlock state;
                original.getStateInformation(state);
                restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
                ++stage;
            }
            if (stage == 1 && !restored.view().loading)
            {
                const auto view = restored.view();
                require(view.loaded && !view.blind && view.active == 1 && view.matching,
                        "Session did not restore the loaded effect or active slot");
                require(view.lufs[0] && view.lufs[1], "Slot loudness did not restore");
                restored.toggleMatching();
                require(std::abs(render(restored) - 0.2f) < 0.001f, "Restored effect state is wrong");
                restored.recall(0);
                require(std::abs(render(restored) - 0.1f) < 0.001f, "Restored Slot A is wrong");
                restored.recall(1);
                require(std::abs(render(restored) - 0.2f) < 0.001f, "Restored Slot B is wrong");
                auto editor = EditorPtr(restored.createEditorIfNeeded());
                require(editor != nullptr, "Wrapper editor could not open");
                auto* browse = dynamic_cast<juce::TextButton*>(editor->findChildWithID("browse-effects"));
                require(browse != nullptr, "Effect browser button is missing");
                browse->onClick();
                auto* browser = editor->findChildWithID("effect-browser");
                require(browser && browser->isVisible(), "Effect browser did not open");
                auto* search = browser->findChildWithID("effect-search");
                auto* format = dynamic_cast<juce::ComboBox*>(browser->findChildWithID("effect-format"));
                require(search && format && search->isVisible() && !search->getBounds().isEmpty(),
                        "Effect browser opened without a visible search field");
                for (int id : { 2, 3 })
                {
                    format->setSelectedId(id, juce::sendNotificationSync);
                    require(search->isVisible(), "Search field disappeared when switching FX formats");
                }
                if (externalPath.isEmpty())
                {
#if JUCE_MAC
                    juce::PluginDescription au;
                    au.name = "AULowpass";
                    au.pluginFormatName = "AudioUnit";
                    au.fileOrIdentifier = "AudioUnit:Effects/aufx,lpas,appl";
                    restored.load(au);
                    stage = 3;
#else
                    complete(true);
#endif
                    return;
                }
                juce::OwnedArray<juce::PluginDescription> effects;
                for (auto* format : restored.formats().getFormats())
                    if (format->getName() == "VST3")
                        format->findAllTypesForFile(effects, externalPath);
                require(!effects.isEmpty(), "VST3 effect was not discovered");
                restored.load(*effects[0]);
                ++stage;
            }
            if (stage == 2 && !restored.view().loading)
            {
                const auto effect = restored.instance();
                require(effect != nullptr && effect->getName() != "Gain fixture",
                        "External VST3 failed to load");
                require(std::isfinite(render(restored, 20)), "Nested VST3 returned invalid audio");
                const auto preset = restored.exportVst3Preset();
                require(preset.getSize() >= 48 && std::memcmp(preset.getData(), "VST3", 4) == 0,
                        "Wrapped VST3 did not export a native preset");
                auto editor = EditorPtr(restored.createEditorIfNeeded());
                require(editor != nullptr && effect->getActiveEditor() != nullptr,
                        "Nested VST3 editor was not embedded");
                complete(true);
            }
            if (stage == 3 && !restored.view().loading)
            {
                const auto preset = restored.exportAudioUnitPreset();
                require(preset.getSize() > 8 && std::memcmp(preset.getData(), "bplist00", 8) == 0,
                        "Apple AULowpass did not export a native AU preset");
                complete(true);
            }
        }
        catch (const std::exception& error)
        {
            std::cerr << error.what() << '\n';
            complete(false);
        }
    }

    void complete(bool passed)
    {
        success = passed;
        stopTimer();
        juce::MessageManager::getInstance()->stopDispatchLoop();
    }

    WrapProcessor original, restored;
    juce::String externalPath;
    int ticks = 0, stage = 0;
};
class TestApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "YODO Plugin Wrap Checks"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }

    void initialise(const juce::String&) override
    {
        checks = std::make_unique<Checks>(getCommandLineParameterArray()[0]);
    }

    void shutdown() override
    {
        setApplicationReturnValue(checks && checks->success ? 0 : 1);
        checks.reset();
    }

private:
    std::unique_ptr<Checks> checks;
};
}

START_JUCE_APPLICATION(TestApp)
