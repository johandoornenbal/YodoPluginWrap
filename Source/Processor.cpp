#include "Processor.h"
#include "ReaperImport.h"

namespace
{
constexpr std::array<const char*, WrapProcessor::slotCount> slotTags { "A", "B", "C" };

juce::AudioProcessor::BusesLayout hostedLayout(juce::AudioProcessor& plugin, bool sidechain)
{
    auto layout = plugin.getBusesLayout();
    for (auto* buses : { &layout.inputBuses, &layout.outputBuses })
        for (int i = 0; i < buses->size(); ++i)
            buses->set(i, i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
    if (sidechain && layout.inputBuses.size() > 1)
        layout.inputBuses.set(1, juce::AudioChannelSet::stereo());
    return layout;
}

}

WrapProcessor::WrapProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                     .withInput("Sidechain", juce::AudioChannelSet::stereo(), true)
                                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      manager(std::make_shared<juce::AudioPluginFormatManager>())
{
    wrapRequestParameter = new juce::AudioParameterInt(juce::ParameterID{"wrapRequest", 1},
        "YODO Wrap Request", 0, requestMax, 0, juce::AudioParameterIntAttributes{}.withAutomatable(false));
    addParameter(wrapRequestParameter);
    juce::addDefaultFormatsToManager(*manager);
    startTimerHz(20);
}

WrapProcessor::~WrapProcessor()
{
    stopTimer();
    lifetime.reset();
}

bool WrapProcessor::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layout.inputBuses.size() == 2
        && (layout.inputBuses[1].isDisabled() || layout.inputBuses[1] == juce::AudioChannelSet::stereo());
}

double WrapProcessor::getTailLengthSeconds() const
{
    const juce::ScopedLock lock(getCallbackLock());
    return hosted ? hosted->getTailLengthSeconds() : 0.0;
}

void WrapProcessor::prepareToPlay(double rate, int size)
{
    const juce::ScopedLock lock(getCallbackLock());
    sampleRate = rate;
    blockSize = juce::jmax(1, size);
    prepared = true;
    meter.prepare(rate);
    learning = -1;
    dry.setSize(2, blockSize);
    sidechainScratch.setSize(2, blockSize);
    hostedMidi.ensureSize(4096);
    if (hosted)
    {
        hosted->setRateAndBufferSizeDetails(rate, blockSize);
        hosted->prepareToPlay(rate, blockSize);
    }
    delay.setSize(0, 0);
    updateLatency();
}

void WrapProcessor::releaseResources()
{
    const juce::ScopedLock lock(getCallbackLock());
    prepared = false;
    stopLearning();
    if (hosted)
        hosted->releaseResources();
}

void WrapProcessor::updateLatency()
{
    const int next = hosted ? juce::jmax(0, hosted->getLatencySamples()) : 0;
    if (delay.getNumSamples() != next)
    {
        delay.setSize(2, next);
        delay.clear();
        writePosition = 0;
        stopLearning();
    }
    latency = next;
    if (getLatencySamples() != latency)
        setLatencySamples(latency);
}

void WrapProcessor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    process(audio, midi, false);
}

void WrapProcessor::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
{
    process(audio, midi, true);
}

void WrapProcessor::process(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, bool bypass)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    if (!hosted || !prepared)
        return;

    float gain = 1.0f;
    if (session.matching && session.active >= 0)
    {
        if (const auto& active = session.slots[static_cast<size_t>(session.active)].lufs)
        {
            double target = *active;
            for (const auto& slot : session.slots)
                if (slot.lufs)
                    target = std::min(target, *slot.lufs);
            gain = juce::Decibels::decibelsToGain(static_cast<float>(juce::jmax(-24.0, target - *active)));
        }
    }

    hosted->setPlayHead(getPlayHead());
    for (int offset = 0; offset < audio.getNumSamples(); offset += blockSize)
    {
        const int length = std::min(blockSize, audio.getNumSamples() - offset);
        for (int i = 0; i < length; ++i)
        {
            for (int channel = 0; channel < 2; ++channel)
            {
                const auto input = audio.getSample(channel, offset + i);
                dry.setSample(channel, i, latency ? delay.getSample(channel, writePosition) : input);
                if (latency)
                    delay.setSample(channel, writePosition, input);
            }
            if (latency && ++writePosition == latency)
                writePosition = 0;
        }

        if (!bypass)
        {
            float* channels[] { audio.getWritePointer(0, offset), audio.getWritePointer(1, offset),
                                sidechainScratch.getWritePointer(0), sidechainScratch.getWritePointer(1) };
            if (session.sidechain)
            {
                const auto input = getBusBuffer(audio, true, 1);
                for (int channel = 0; channel < 2; ++channel)
                    if (channel < input.getNumChannels())
                        sidechainScratch.copyFrom(channel, 0, input, channel, offset, length);
                    else
                        sidechainScratch.clear(channel, 0, length);
            }
            juce::AudioBuffer<float> wet(channels, session.sidechain ? 4 : 2, length);
            hostedMidi.clear();
            hosted->processBlock(wet, hostedMidi);
            if (learning >= 0)
                for (int i = 0; i < length && !meter.complete(); ++i)
                    meter.sample(dry.getSample(0, i), dry.getSample(1, i),
                                 wet.getSample(0, i), wet.getSample(1, i));
        }

        if (bypass || session.original)
            for (int channel = 0; channel < 2; ++channel)
                audio.copyFrom(channel, offset, dry, channel, 0, length);
        else if (gain != 1.0f)
            for (int channel = 0; channel < 2; ++channel)
                audio.applyGain(channel, offset, length, gain);
    }
}

std::shared_ptr<juce::AudioPluginInstance> WrapProcessor::instance() const
{
    const juce::ScopedLock lock(getCallbackLock());
    return hosted;
}

WrapProcessor::View WrapProcessor::view() const
{
    const juce::ScopedLock lock(getCallbackLock());
    View result { hosted != nullptr, loading, session.matching, session.original, blindChoice >= 0,
                  session.sidechain, sidechainAvailable, session.active, learning, blindChoice, blindChoice >= 0 ? blindCount : 0, meter.seconds(), {}, {}, status };
    for (size_t i = 0; i < session.slots.size(); ++i)
    {
        result.saved[i] = session.slots[i].saved;
        result.lufs[i] = session.slots[i].lufs;
    }
    return result;
}

void WrapProcessor::load(const juce::PluginDescription& description)
{
    Session next;
    next.description = description;
    loadSession(std::move(next), false);
}

void WrapProcessor::importEffect(const juce::PluginDescription& description, juce::MemoryBlock state)
{
    if (state.isEmpty())
        return;
    Session next;
    next.description = description;
    loadSession(std::move(next), false, 0, std::move(state));
}

void WrapProcessor::loadSession(Session next, bool restoring, unsigned restoreRevision, juce::MemoryBlock importedState, int requestToken)
{
    const juce::ScopedLock lock(getCallbackLock());
    if (restoring && restoreRevision != stateRevision)
        return;
    if (restoring && next.description.name.isEmpty())
    {
        restoreOnLoad.reset();
        if (hosted && prepared)
            hosted->releaseResources();
        hosted.reset();
        session = std::move(next);
        loading = false;
        status.clear();
        updateLatency();
        return;
    }
    if (!restoring)
    {
        pending.reset();
        ++stateRevision;
    }
    if (next.description.name == JucePlugin_Name || next.description.isInstrument)
    {
        status = "Choose a stereo audio effect.";
        return;
    }

    const auto request = ++loadRevision;
    loading = true;
    status = "Loading " + next.description.name + "...";
    if (restoring)
    {
        if (hosted && prepared)
            hosted->releaseResources();
        hosted.reset();
        updateLatency();
        restoreOnLoad = next;
    }
    else
    {
        restoreOnLoad.reset();
    }

    const std::weak_ptr<int> alive = lifetime;
    auto formatsInUse = manager;
    const auto description = next.description;
    manager->createPluginInstanceAsync(description, sampleRate, blockSize,
        [this, alive, formatsInUse, request, next = std::move(next), restoring, importedState = std::move(importedState), requestToken](
            std::unique_ptr<juce::AudioPluginInstance> plugin, const juce::String& error) mutable
        {
            juce::MessageManager::callAsync(
                [this, alive, request, next = std::move(next), restoring, importedState = std::move(importedState), requestToken,
                 plugin = std::shared_ptr<juce::AudioPluginInstance>(std::move(plugin)), error]() mutable
                {
                    if (alive.expired())
                        return;
                    const juce::ScopedLock callbackLock(getCallbackLock());
                    if (request != loadRevision || pending)
                        return;
                    bool imported = false;
                    const juce::ScopeGuard report { [&]
                    {
                        if (requestToken > 0)
                            reaperActions.wrapResult(requestToken, imported ? juce::String("ok") : status);
                    } };
                    loading = false;
                    if (!plugin)
                    {
                        status = error.isNotEmpty() ? error : "The effect could not be opened.";
                        return;
                    }

                    const bool supportsSidechain = plugin->getBusCount(true) > 1
                        && plugin->checkBusesLayoutSupported(hostedLayout(*plugin, true));
                    const auto layout = hostedLayout(*plugin, next.sidechain);
                    if (next.sidechain && !supportsSidechain)
                    {
                        status = "This effect cannot use a stereo sidechain in the wrapper.";
                        return;
                    }
                    if (layout.inputBuses.isEmpty() || layout.outputBuses.isEmpty()
                        || !plugin->setBusesLayout(layout))
                    {
                        status = "This effect needs a different channel layout.";
                        return;
                    }

                    plugin->setProcessingPrecision(singlePrecision);
                    if (restoring)
                        plugin->setStateInformation(next.current.getData(), static_cast<int>(next.current.getSize()));
                    plugin->setRateAndBufferSizeDetails(sampleRate, blockSize);
                    if (prepared)
                        plugin->prepareToPlay(sampleRate, blockSize);
                    if (!importedState.isEmpty() && !reaperImport::applyState(*plugin, importedState))
                    {
                        if (prepared)
                            plugin->releaseResources();
                        status = "The effect could not restore the copied settings.";
                        return;
                    }
                    if (hosted && prepared)
                        hosted->releaseResources();
                    hosted = std::move(plugin);
                    sidechainAvailable = supportsSidechain;
                    session = std::move(next);
                    blindChoice = -1;
                    stopLearning();
                    restoreOnLoad.reset();
                    updateLatency();
                    delay.clear();
                    status = session.description.name;
                    imported = true;
                    changed();
                });
        });
}

void WrapProcessor::changed()
{
    updateHostDisplay(ChangeDetails{}.withNonParameterStateChanged(true));
}

void WrapProcessor::save(int index)
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || loading || blindChoice >= 0 || !juce::isPositiveAndBelow(index, slotCount))
        return;
    stopLearning();
    auto& slot = session.slots[static_cast<size_t>(index)];
    slot.state.reset();
    hosted->getStateInformation(slot.state);
    slot.saved = true;
    slot.lufs.reset();
    session.active = index;
    changed();
}

void WrapProcessor::recall(int index)
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || loading || blindChoice >= 0 || !juce::isPositiveAndBelow(index, slotCount))
        return;
    recallSlot(index);
}

void WrapProcessor::recallSlot(int index)
{
    const auto& slot = session.slots[static_cast<size_t>(index)];
    if (!slot.saved)
        return;
    stopLearning();
    hosted->setStateInformation(slot.state.getData(), static_cast<int>(slot.state.getSize()));
    session.active = index;
    updateLatency();
    changed();
}

void WrapProcessor::learn(int index)
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || !prepared || loading || blindChoice >= 0
        || !juce::isPositiveAndBelow(index, slotCount) || !session.slots[static_cast<size_t>(index)].saved)
        return;
    recallSlot(index);
    learning = index;
    meter.start();
    session.original = false;
    status = "Play the same passage for each slot.";
}

void WrapProcessor::stopLearning()
{
    learning = -1;
    meter.cancel();
}

void WrapProcessor::finish()
{
    const juce::ScopedLock lock(getCallbackLock());
    if (learning < 0)
        return;
    const auto result = meter.finish();
    if (result == LoudnessMatch::Result::success || result == LoudnessMatch::Result::limited)
    {
        session.slots[static_cast<size_t>(learning)].lufs = meter.outputLufs;
        status = "Loudness saved.";
        changed();
    }
    else
    {
        status = "Play more audio at an audible level and learn again.";
    }
    stopLearning();
}

void WrapProcessor::toggleMatching()
{
    const juce::ScopedLock lock(getCallbackLock());
    session.matching = !session.matching;
    changed();
}

void WrapProcessor::toggleOriginal()
{
    const juce::ScopedLock lock(getCallbackLock());
    session.original = !session.original;
    changed();
}

void WrapProcessor::toggleSidechain()
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || !sidechainAvailable || loading || learning >= 0 || blindChoice >= 0)
        return;

    const bool enable = !session.sidechain;
    if (prepared)
        hosted->releaseResources();
    const bool configured = hosted->setBusesLayout(hostedLayout(*hosted, enable));
    if (prepared)
    {
        hosted->setRateAndBufferSizeDetails(sampleRate, blockSize);
        hosted->prepareToPlay(sampleRate, blockSize);
    }
    updateLatency();
    if (!configured)
    {
        status = "Could not change the sidechain layout.";
        return;
    }
    session.sidechain = enable;
    for (auto& slot : session.slots)
        slot.lufs.reset();
    status = enable ? "Sidechain enabled. Route the key to inputs 3/4." : "Sidechain disabled.";
    changed();
}

void WrapProcessor::beginBlind()
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || loading || blindChoice >= 0 || learning >= 0)
        return;

    blindCount = 0;
    for (int slot = 0; slot < slotCount; ++slot)
        if (session.slots[static_cast<size_t>(slot)].saved)
            blindSlots[static_cast<size_t>(blindCount++)] = slot;
    if (blindCount < 2)
        return;

    juce::Random random;
    for (int i = blindCount - 1; i > 0; --i)
        std::swap(blindSlots[static_cast<size_t>(i)], blindSlots[static_cast<size_t>(random.nextInt(i + 1))]);

    session.original = false;
    blindChoice = 0;
    recallSlot(blindSlots.front());
}

void WrapProcessor::chooseBlind(int choice)
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || loading || blindChoice < 0 || blindChoice == choice
        || !juce::isPositiveAndBelow(choice, blindCount))
        return;

    blindChoice = choice;
    recallSlot(blindSlots[static_cast<size_t>(choice)]);
}

void WrapProcessor::reveal()
{
    const juce::ScopedLock lock(getCallbackLock());
    blindChoice = -1;
}

juce::MemoryBlock WrapProcessor::exportVst3Preset() const
{
    const juce::ScopedLock lock(getCallbackLock());
    if (!hosted || loading || blindChoice >= 0)
        return {};
    struct PresetExport final : juce::ExtensionsVisitor
    {
        void visitVST3Client(const VST3Client& client) override { preset = client.getPreset(); }
        juce::MemoryBlock preset;
    } exporter;
    hosted->getExtensions(exporter);
    return exporter.preset;
}

juce::MemoryBlock WrapProcessor::exportAudioUnitPreset() const
{
    const juce::ScopedLock lock(getCallbackLock());
    juce::MemoryBlock preset;
    // JUCE serializes the AU ClassInfo property as a binary Apple plist.
    if (hosted && !loading && blindChoice < 0 && session.description.pluginFormatName == "AudioUnit")
        hosted->getStateInformation(preset);
    return preset;
}

void WrapProcessor::checkWrapRequest()
{
    const int token = wrapRequestParameter->get();
    if (token == 0)
        return;
    const auto path = reaperActions.wrapRequest(token);
    wrapRequestParameter->setValueNotifyingHost(0.f);
    if (!juce::File::isAbsolutePath(path))
        return;

    const juce::File request(path);
    auto stream = request.createInputStream();
    if (!stream || request.getSize() > 64 * 1024 * 1024)
    {
        reaperActions.wrapResult(token, "Could not read the source FX state.");
        return;
    }

    const auto guid = stream->readNextLine().trim();
    const auto chunkStart = stream->getPosition();
    const bool sidechain = stream->readNextLine().trim() == "stereo-sidechain";
    if (!sidechain)
        stream->setPosition(chunkStart);
    auto source = reaperImport::readEffect(stream->readEntireStreamAsString(), guid);
    if (!source || guid.isEmpty())
    {
        reaperActions.wrapResult(token, "The source FX state could not be decoded.");
        return;
    }
    const auto match = reaperImport::findInstalled(*manager, *source);
    if (!match)
    {
        reaperActions.wrapResult(token, "Could not locate a unique installed copy of the source effect.");
        return;
    }
    Session next;
    next.description = *match;
    next.sidechain = sidechain;
    loadSession(std::move(next), false, 0, std::move(source->state), token);
}

void WrapProcessor::timerCallback()
{
    checkWrapRequest();
    const juce::ScopedLock lock(getCallbackLock());
    if (pending)
    {
        auto next = std::move(*pending);
        pending.reset();
        loadSession(std::move(next), true, stateRevision);
    }
    else
    {
        updateLatency();
        if (learning >= 0 && meter.complete())
            finish();
    }
}

void WrapProcessor::getStateInformation(juce::MemoryBlock& data)
{
    const juce::ScopedLock lock(getCallbackLock());
    auto snapshot = pending ? *pending : restoreOnLoad ? *restoreOnLoad : session;
    if (hosted && !pending && !restoreOnLoad)
    {
        snapshot.current.reset();
        hosted->getStateInformation(snapshot.current);
    }
    juce::XmlElement xml("YodoPluginWrap");
    xml.setAttribute("active", snapshot.active);
    xml.setAttribute("matching", snapshot.matching);
    xml.setAttribute("sidechain", snapshot.sidechain);
    xml.setAttribute("original", snapshot.original);
    if (snapshot.description.name.isNotEmpty())
        xml.addChildElement(snapshot.description.createXml().release());
    xml.createNewChildElement("Current")->addTextElement(snapshot.current.toBase64Encoding());
    for (size_t i = 0; i < snapshot.slots.size(); ++i)
    {
        const auto& slot = snapshot.slots[i];
        if (!slot.saved)
            continue;
        auto* child = xml.createNewChildElement(slotTags[i]);
        if (slot.lufs)
            child->setAttribute("lufs", *slot.lufs);
        child->addTextElement(slot.state.toBase64Encoding());
    }
    copyXmlToBinary(xml, data);
}

void WrapProcessor::setStateInformation(const void* bytes, int size)
{
    auto xml = getXmlFromBinary(bytes, size);
    if (!xml || !xml->hasTagName("YodoPluginWrap"))
        return;

    Session next;
    if (const auto* description = xml->getChildByName("PLUGIN"))
        if (!next.description.loadFromXml(*description))
            return;
    next.active = juce::jlimit(-1, slotCount - 1, xml->getIntAttribute("active", -1));
    next.matching = xml->getBoolAttribute("matching", true);
    next.sidechain = xml->getBoolAttribute("sidechain");
    next.original = xml->getBoolAttribute("original");
    if (const auto* current = xml->getChildByName("Current"))
        if (!next.current.fromBase64Encoding(current->getAllSubText()))
            return;
    for (size_t i = 0; i < next.slots.size(); ++i)
        if (const auto* child = xml->getChildByName(slotTags[i]))
        {
            auto& slot = next.slots[i];
            slot.saved = slot.state.fromBase64Encoding(child->getAllSubText());
            const auto value = child->getDoubleAttribute("lufs", std::numeric_limits<double>::quiet_NaN());
            if (slot.saved && std::isfinite(value))
                slot.lufs = value;
        }

    const juce::ScopedLock lock(getCallbackLock());
    ++stateRevision;
    ++loadRevision;
    stopLearning();
    blindChoice = -1;
    pending = std::move(next);
    loading = true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WrapProcessor;
}
