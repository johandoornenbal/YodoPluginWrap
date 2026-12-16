#include "Processor.h"
#include "EffectCatalog.h"
#include "ReaperImport.h"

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
                                                 .withInput("Key", juce::AudioChannelSet::stereo(), false)
                                                 .withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    float gain = 1.0f;

    const juce::String getName() const override { return "Gain fixture"; }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor(*this); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        auto output = getBusBuffer(audio, false, 0);
        auto key = getBusBuffer(audio, true, 1);
        output.applyGain(gain);
        for (int channel = 0; channel < key.getNumChannels(); ++channel)
            output.addFrom(channel, 0, key, channel, 0, audio.getNumSamples());
    }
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

juce::String reaperVstChain(const juce::MemoryBlock& preset)
{
    const auto* data = static_cast<const char*>(preset.getData());
    const auto cid = juce::String::fromUTF8(data + 8, 32);
    juce::MemoryInputStream list(preset, false);
    list.setPosition(40);
    const auto listOffset = list.readInt64();
    list.setPosition(listOffset + 4);
    const auto entries = list.readInt();
    std::pair<int64_t, int64_t> comp{}, ctrl{};
    for (int i = 0; i < entries; ++i)
    {
        char tag[4]{};
        list.read(tag, 4);
        const auto offset = list.readInt64();
        const auto size = list.readInt64();
        if (std::memcmp(tag, "Comp", 4) == 0) comp = {offset, size};
        if (std::memcmp(tag, "Cont", 4) == 0) ctrl = {offset, size};
    }
    juce::MemoryOutputStream state;
    state.writeInt(1);
    state.writeInt(0xfeed5eef);
    for (int table = 0; table < 2; ++table)
    {
        state.writeInt(2);
        state.writeInt64(1);
        state.writeInt64(2);
    }
    state.writeInt(static_cast<int>(comp.second + ctrl.second + 16));
    state.writeInt(1);
    state.writeInt(0xffff);
    state.writeInt(static_cast<int>(comp.second));
    state.writeInt(1);
    state.write(data + comp.first, static_cast<size_t>(comp.second));
    state.writeInt(static_cast<int>(ctrl.second));
    state.writeInt(0);
    if (ctrl.second > 0) state.write(data + ctrl.first, static_cast<size_t>(ctrl.second));
    return "BYPASS 0 0\n<VST \"VST3: Fixture (Example)\" \"Fixture Effect.vst3\" 0 \"\" 1{" + cid
         + "} \"\"\n" + juce::Base64::toBase64(state.getData(), state.getDataSize()) + "\n>\nFXID {fixture}\nWAK 0 0\n";
}

juce::String reaperAuChain()
{
    const juce::String xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>"
        "<key>data</key><data>AAAAAAAAAAAAAAACAAAAAEQ00YEAAAABNgAAAA==</data>"
        "<key>type</key><integer>1635083896</integer>"
        "<key>subtype</key><integer>1819304307</integer>"
        "<key>manufacturer</key><integer>1634758764</integer>"
        "<key>version</key><integer>0</integer><key>name</key><string>Copied</string></dict></plist>\n";
    juce::MemoryOutputStream state;
    state.writeInt(1001);
    state.writeInt(static_cast<int>(xml.getNumBytesAsUTF8()));
    state.write(xml.toRawUTF8(), xml.getNumBytesAsUTF8());
    state.writeInt(1);
    return "BYPASS 0 0\n<AU \"AU: AULowpass (Apple)\" \"Apple: AULowpass\" \"\" 1635083896 1819304307 1634758764\n"
         + juce::Base64::toBase64(state.getData(), state.getDataSize()) + "\n>\nFXID {fixture}\nWAK 0 0\n";
}

class Checks final : private juce::Timer
{
public:
    explicit Checks(const juce::String& external) : externalPath(external)
    {
        for (auto* processor : { &original, &restored, &legacy, &pairAC, &pairBC })
        {
            processor->formats().addFormat(std::make_unique<TestFormat>());
            processor->prepareToPlay(48000, 480);
        }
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

    void checkBlindPair(WrapProcessor& processor, int first, int second)
    {
        bool sawFirst = false, sawSecond = false;
        for (int trial = 0; trial < 48; ++trial)
        {
            processor.beginBlind();
            const auto view = processor.view();
            require(view.blind && view.blindCount == 2 && view.blindChoice == 0,
                    "A saved pair must start with two blind choices");
            require(view.active == first || view.active == second, "Blind mode recalled an empty slot");
            sawFirst |= view.active == first;
            sawSecond |= view.active == second;

            processor.chooseBlind(1);
            const int other = view.active == first ? second : first;
            require(processor.view().active == other, "Choice 2 did not recall the other saved slot");
            processor.chooseBlind(2);
            require(processor.view().blindChoice == 1 && processor.view().active == other,
                    "Choice 3 must be ignored for a pair");
            processor.chooseBlind(0);
            require(processor.view().active == view.active, "The blind pair changed during the trial");
            processor.reveal();
        }
        require(sawFirst && sawSecond, "Both mappings of a saved pair must be possible");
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
                const auto auChain = reaperAuChain();
                const auto importedAu = reaperImport::readEffect("<TRACK\n<FXCHAIN\n" + auChain + ">\n>\n", "{FIXTURE}");
                require(importedAu && importedAu->identifier == "AudioUnit:Effects/aufx,lpas,appl",
                        "Could not read the native AU state from a REAPER track");
                require(!reaperImport::readEffect(auChain + auChain), "Multi-effect chain must be rejected");
                require(!reaperImport::readEffect(auChain, "{other}"), "Unrelated FX identity was accepted");
                auto gain = std::dynamic_pointer_cast<Gain>(original.instance());
                require(gain != nullptr, "Could not load gain fixture");
                require(original.view().canSidechain && !original.view().sidechain,
                        "A compatible hosted sidechain should start disabled");
                original.toggleSidechain();
                juce::AudioBuffer<float> keyedSignal(4, 600);
                juce::MidiBuffer midi;
                for (int channel = 0; channel < 4; ++channel)
                    for (int sample = 0; sample < keyedSignal.getNumSamples(); ++sample)
                        keyedSignal.setSample(channel, sample, channel == 3 ? 0.3f : (channel == 2 ? 0.2f : 0.1f));
                original.processBlock(keyedSignal, midi);
                require(std::abs(keyedSignal.getSample(0, 599) - 0.3f) < 0.001f
                        && std::abs(keyedSignal.getSample(1, 599) - 0.4f) < 0.001f
                        && keyedSignal.getSample(2, 599) == 0.2f
                        && keyedSignal.getSample(3, 599) == 0.3f,
                        "The wrapper should forward the stereo key without changing its input channels");
                original.toggleSidechain();
                original.save(0);
                original.beginBlind();
                require(!original.view().blind, "Blind comparison requires at least two slots");
                gain->gain = 2.0f;
                original.save(1);
                const auto measure = [this](int slot)
                {
                    original.learn(slot);
                    render(original, 360);
                    original.finish();
                };
                measure(0);
                measure(1);
                juce::MemoryBlock twoSlotState;
                original.getStateInformation(twoSlotState);
                legacy.setStateInformation(twoSlotState.getData(), static_cast<int>(twoSlotState.getSize()));

                gain->gain = 0.5f;
                original.save(2);
                measure(2);

                const auto measured = original.view();
                require(measured.lufs[0] && measured.lufs[1] && measured.lufs[2],
                        "All three slots must learn independently");
                require(std::abs(*measured.lufs[1] - *measured.lufs[0] - 6.0206) < 0.01
                        && std::abs(*measured.lufs[2] - *measured.lufs[0] + 6.0206) < 0.01,
                        "Learning must occur before compensation");
                for (int slot = 0; slot < WrapProcessor::slotCount; ++slot)
                {
                    original.recall(slot);
                    require(std::abs(render(original) - 0.05f) < 0.001f,
                            "Slot did not match the quietest measurement");
                }
                original.toggleMatching();

                const std::array<float, 3> output { 0.1f, 0.2f, 0.05f };
                std::array<int, 3> firstMapping {};
                bool mappingChanged = false;
                for (int trial = 0; trial < 64; ++trial)
                {
                    original.beginBlind();
                    require(original.view().blind && original.view().blindChoice == 0,
                            "Blind mode did not start on choice 1");
                    std::array<int, 3> mapping {};
                    std::array<bool, 3> visited {};
                    for (int choice = 0; choice < WrapProcessor::slotCount; ++choice)
                    {
                        original.chooseBlind(choice);
                        const auto slot = original.view().active;
                        require(juce::isPositiveAndBelow(slot, WrapProcessor::slotCount) && !visited[slot],
                                "Blind choices must map to distinct saved slots");
                        visited[slot] = true;
                        mapping[choice] = slot;
                        require(std::abs(render(original) - output[slot]) < 0.001f,
                                "Blind choice did not recall its mapped settings");
                    }
                    if (trial == 0)
                        firstMapping = mapping;
                    mappingChanged |= mapping != firstMapping;
                    for (int choice : { 1, 0, 2 })
                    {
                        original.chooseBlind(choice);
                        require(original.view().active == mapping[choice], "Mapping changed during a trial");
                    }
                    original.reveal();
                    require(!original.view().blind && original.view().active == mapping[2],
                            "Reveal changed the playing slot");
                }
                require(mappingChanged, "Blind mapping did not vary across trials");
                original.recall(2);
                original.toggleMatching();
                juce::MemoryBlock state;
                original.getStateInformation(state);
                restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
                const auto loadPair = [&state](WrapProcessor& processor, const char* omitted)
                {
                    auto xml = WrapProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
                    xml->removeChildElement(xml->getChildByName(omitted), true);
                    juce::MemoryBlock pair;
                    WrapProcessor::copyXmlToBinary(*xml, pair);
                    processor.setStateInformation(pair.getData(), static_cast<int>(pair.getSize()));
                };
                loadPair(pairAC, "B");
                loadPair(pairBC, "A");
                ++stage;
            }
            if (stage == 1 && !restored.view().loading && !legacy.view().loading
                && !pairAC.view().loading && !pairBC.view().loading)
            {
                const auto oldView = legacy.view();
                require(oldView.loaded && oldView.active == 1 && oldView.saved[0] && oldView.saved[1]
                            && !oldView.saved[2] && oldView.lufs[0] && oldView.lufs[1] && !oldView.lufs[2],
                        "A two-slot project must restore with C empty");
                require(std::abs(render(legacy) - 0.1f) < 0.001f, "Two-slot loudness matching changed");

                checkBlindPair(legacy, 0, 1);
                checkBlindPair(pairAC, 0, 2);
                checkBlindPair(pairBC, 1, 2);

                const auto view = restored.view();
                require(view.loaded && !view.blind && view.active == 2 && view.matching,
                        "Session did not restore the loaded effect or active slot");
                require(view.lufs[0] && view.lufs[1] && view.lufs[2], "Slot loudness did not restore");
                restored.toggleMatching();
                require(std::abs(render(restored) - 0.05f) < 0.001f, "Restored effect state is wrong");
                restored.recall(0);
                require(std::abs(render(restored) - 0.1f) < 0.001f, "Restored Slot A is wrong");
                restored.recall(1);
                require(std::abs(render(restored) - 0.2f) < 0.001f, "Restored Slot B is wrong");
                restored.recall(2);
                require(std::abs(render(restored) - 0.05f) < 0.001f, "Restored Slot C is wrong");
                auto editor = EditorPtr(restored.createEditorIfNeeded());
                require(editor != nullptr, "Wrapper editor could not open");
                const auto findButton = [](const EditorPtr& target, const juce::String& text) -> juce::TextButton*
                {
                    for (auto* child : target->getChildren())
                        if (auto* button = dynamic_cast<juce::TextButton*>(child))
                            if (button->getButtonText() == text)
                                return button;
                    return nullptr;
                };
                auto* slotC = findButton(editor, "C");
                auto* blind = findButton(editor, "Blind Compare");
                auto* choiceThree = findButton(editor, "3");
                auto* reveal = findButton(editor, "Reveal");
                require(slotC && slotC->getToggleState() && blind && blind->isEnabled()
                            && choiceThree && reveal, "Three-slot editor controls are missing");
                blind->onClick();
                require(choiceThree->isVisible() && !choiceThree->getBounds().isEmpty() && !slotC->isVisible(),
                        "Blind mode did not show choice 3 and hide the slots");
                choiceThree->onClick();
                require(restored.view().blindChoice == 2 && choiceThree->getToggleState(),
                        "Choice 3 did not switch the blind comparison");
                reveal->onClick();
                require(!restored.view().blind && !choiceThree->isVisible() && slotC->isVisible(),
                        "Reveal did not restore the editor controls");
                auto pairEditor = EditorPtr(pairAC.createEditorIfNeeded());
                require(pairEditor != nullptr, "Two-slot editor could not open");
                auto* pairBlind = findButton(pairEditor, "Blind Compare");
                require(pairBlind && pairBlind->isEnabled(), "Blind Compare must be enabled for A/C");
                auto pairInstance = pairAC.instance();
                auto* hostedEditor = pairInstance->getActiveEditor();
                require(hostedEditor != nullptr, "The pair fixture must have a hosted editor");
                pairBlind->onClick();
                auto* pairSecond = findButton(pairEditor, "2");
                auto* pairThird = findButton(pairEditor, "3");
                require(pairSecond && pairSecond->isVisible() && pairThird && !pairThird->isVisible(),
                        "The pair editor must show choice 2 and hide choice 3");
                require(pairInstance->getActiveEditor() == hostedEditor,
                        "A blind trial must keep the hosted editor alive");
                const auto* hostedViewport = hostedEditor->findParentComponentOfClass<juce::Viewport>();
                require(hostedViewport && !hostedViewport->isVisible(),
                        "A blind trial must hide the hosted editor without destroying it");
                pairSecond->onClick();
                require(pairAC.view().blindChoice == 1 && pairInstance->getActiveEditor() == hostedEditor,
                        "Switching blind choices must preserve the hosted editor");
                auto* pairReveal = findButton(pairEditor, "Reveal");
                require(pairReveal != nullptr, "The pair editor must have a Reveal button");
                pairReveal->onClick();
                require(!pairAC.view().blind && pairInstance->getActiveEditor() == hostedEditor
                            && hostedViewport->isVisible(),
                        "Reveal must reuse the hosted editor");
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
                externalDescription = *effects[0];
                restored.load(externalDescription);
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
                const auto imported = reaperImport::readEffect(reaperVstChain(preset), "{fixture}");
                require(imported && imported->identifier == "Fixture Effect.vst3",
                        "Could not read the component and controller state from a REAPER VST3 block");
                original.importEffect(externalDescription, imported->state);
                stage = 4;
            }
            if (stage == 3 && !restored.view().loading)
            {
                const auto preset = restored.exportAudioUnitPreset();
                require(preset.getSize() > 8 && std::memcmp(preset.getData(), "bplist00", 8) == 0,
                        "Apple AULowpass did not export a native AU preset");
                const auto imported = reaperImport::readEffect(reaperAuChain());
                require(imported && restored.instance() && reaperImport::applyState(*restored.instance(), imported->state),
                        "Apple AULowpass did not accept the copied state");
                require(restored.exportAudioUnitPreset() != preset, "AU import did not change the stored AU settings");
                complete(true);
            }
            if (stage == 4 && !original.view().loading)
            {
                require(original.instance() && original.instance()->getName() != "Gain fixture",
                        "The wrapper did not apply the copied VST3 state");
                require(original.exportVst3Preset() == restored.exportVst3Preset(),
                        "The imported VST3 settings differ from the source effect");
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

    WrapProcessor original, restored, legacy, pairAC, pairBC;
    juce::String externalPath;
    juce::PluginDescription externalDescription;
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
