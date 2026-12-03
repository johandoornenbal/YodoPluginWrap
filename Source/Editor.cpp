#include "Processor.h"

namespace
{
const juce::Colour background{0xff191c1b};
const juce::Colour panel{0xff242928};
const juce::Colour gold{0xffe6b461};
const juce::Colour cream{0xfff3ead6};

class WrapEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit WrapEditor(WrapProcessor& processor)
        : AudioProcessorEditor(processor), wrap(processor)
    {
        addAndMakeVisible(viewport);
        viewport.setScrollBarsShown(true, true);
        configure(browse, "Browse Effects", [this] { browseEffects({}); });
        configure(folder, "Browse VST3 Folder...", [this] { chooseFolder(); });
        configure(saveA, "Save A", [this] { wrap.save(0); });
        configure(saveB, "Save B", [this] { wrap.save(1); });
        configure(slotA, "A", [this] { wrap.recall(0); });
        configure(slotB, "B", [this] { wrap.recall(1); });
        configure(learnA, "Learn A", [this] { wrap.learn(0); });
        configure(learnB, "Learn B", [this] { wrap.learn(1); });
        configure(finish, "Finish Learning", [this] { wrap.finish(); });
        configure(match, "LUFS Match", [this] { wrap.toggleMatching(); });
        configure(original, "Listen to Original", [this] { wrap.toggleOriginal(); });
        configure(blind, "Blind Compare", [this]
        {
            wrap.beginBlind();
            refresh();
        });
        configure(one, "1", [this] { wrap.chooseBlind(0); refresh(); });
        configure(two, "2", [this] { wrap.chooseBlind(1); refresh(); });
        configure(reveal, "Reveal", [this] { wrap.reveal(); refresh(); });
        for (auto* label : { &title, &levels, &status, &empty })
        {
            addAndMakeVisible(*label);
            label->setColour(juce::Label::textColourId, cream);
        }
        title.setText("YODO Plugin Wrap", juce::dontSendNotification);
        title.setFont(juce::FontOptions(21.0f));
        status.setMinimumHorizontalScale(1.0f);
        empty.setText("Choose an effect to open its editor", juce::dontSendNotification);
        empty.setJustificationType(juce::Justification::centred);

        setResizable(true, true);
        setResizeLimits(600, 500, 3000, 2000);
        setSize(1060, 620);
        refresh();
        startTimerHz(15);
    }

    ~WrapEditor() override
    {
        stopTimer();
        closeNativeEditor();
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(background);
        if (!blindVisible)
        {
            graphics.setColour(panel);
            graphics.fillRect(getLocalBounds().removeFromRight(sidebarWidth));
        }
    }

    void resized() override
    {
        auto body = getLocalBounds();
        auto sidebar = body.removeFromRight(sidebarWidth).reduced(16);
        viewport.setBounds(body);
        empty.setBounds(body);

        title.setBounds(sidebar.removeFromTop(34));
        layoutRow(sidebar, browse);
        layoutRow(sidebar, folder);
        sidebar.removeFromTop(12);
        layoutRow(sidebar, saveA, &saveB);
        layoutRow(sidebar, slotA, &slotB);
        sidebar.removeFromTop(12);
        layoutRow(sidebar, learnA, &learnB);
        layoutRow(sidebar, finish);
        levels.setBounds(sidebar.removeFromTop(31));
        layoutRow(sidebar, match);
        layoutRow(sidebar, original);
        sidebar.removeFromTop(12);
        layoutRow(sidebar, blind);
        status.setBounds(sidebar);

        auto choices = getLocalBounds().withSizeKeepingCentre(280, 46);
        one.setBounds(choices.removeFromLeft(76));
        choices.removeFromLeft(8);
        two.setBounds(choices.removeFromLeft(76));
        choices.removeFromLeft(8);
        reveal.setBounds(choices);
    }

private:
    void configure(juce::TextButton& button, const juce::String& text, std::function<void()> action)
    {
        button.setButtonText(text);
        button.onClick = std::move(action);
        button.setColour(juce::TextButton::buttonColourId, panel);
        button.setColour(juce::TextButton::buttonOnColourId, gold);
        button.setColour(juce::TextButton::textColourOffId, cream);
        button.setColour(juce::TextButton::textColourOnId, background);
        addAndMakeVisible(button);
    }

    static void layoutRow(juce::Rectangle<int>& sidebar, juce::TextButton& left,
                          juce::TextButton* right = nullptr)
    {
        auto row = sidebar.removeFromTop(34).withTrimmedBottom(5);
        if (right)
        {
            left.setBounds(row.removeFromLeft((row.getWidth() - 6) / 2));
            right->setBounds(row.withTrimmedLeft(6));
        }
        else
        {
            left.setBounds(row);
        }
    }

    void closeNativeEditor()
    {
        viewport.setViewedComponent(nullptr, false);
        if (native)
            nativeInstance->editorBeingDeleted(native.get());
        native.reset();
        nativeInstance.reset();
    }

    void timerCallback() override { refresh(); }

    void refresh()
    {
        const auto view = wrap.view();
        if (blindVisible != view.blind)
        {
            blindVisible = view.blind;
            repaint();
        }
        auto instance = view.blind ? nullptr : wrap.instance();
        if (instance != nativeInstance)
        {
            closeNativeEditor();
            nativeInstance = std::move(instance);
            if (nativeInstance)
            {
                if (nativeInstance->hasEditor())
                    native.reset(nativeInstance->createEditorIfNeeded());
                if (!native)
                    native = std::make_unique<juce::GenericAudioProcessorEditor>(*nativeInstance);
                viewport.setViewedComponent(native.get(), false);
            }
        }

        for (juce::Component* component : std::initializer_list<juce::Component*>{
                 &viewport, &title, &browse, &folder, &saveA, &saveB, &slotA, &slotB,
                 &learnA, &learnB, &finish, &levels, &match, &original, &blind, &status })
            component->setVisible(!view.blind);
        empty.setVisible(!view.blind && !view.loaded);
        for (auto* button : { &one, &two, &reveal })
            button->setVisible(view.blind);

        browse.setEnabled(!view.loading);
        folder.setEnabled(!view.loading);
        for (auto* button : { &saveA, &saveB, &original })
            button->setEnabled(view.loaded && !view.loading);
        slotA.setEnabled(view.loaded && !view.loading && view.saved[0]);
        slotB.setEnabled(view.loaded && !view.loading && view.saved[1]);
        learnA.setEnabled(slotA.isEnabled() && view.learning < 0);
        learnB.setEnabled(slotB.isEnabled() && view.learning < 0);
        finish.setEnabled(view.learning >= 0);
        match.setEnabled(slotA.isEnabled() && slotB.isEnabled());
        blind.setEnabled(slotA.isEnabled() && slotB.isEnabled() && view.learning < 0);
        slotA.setToggleState(view.active == 0, juce::dontSendNotification);
        slotB.setToggleState(view.active == 1, juce::dontSendNotification);
        match.setToggleState(view.matching, juce::dontSendNotification);
        original.setToggleState(view.original, juce::dontSendNotification);
        original.setButtonText(view.original ? "Listening to Original" : "Listen to Original");
        one.setToggleState(view.blindChoice == 0, juce::dontSendNotification);
        two.setToggleState(view.blindChoice == 1, juce::dontSendNotification);
        const auto formatLevel = [](const std::optional<double>& reading)
        {
            return reading ? juce::String(*reading, 1) + " LUFS" : juce::String("-");
        };
        levels.setText("A  " + formatLevel(view.lufs[0]) + "     B  " + formatLevel(view.lufs[1]),
                       juce::dontSendNotification);
        status.setText(view.status + (view.learning >= 0 ? "\n" + juce::String(view.seconds, 1) + " s measured" : ""),
                       juce::dontSendNotification);
    }

    void chooseFolder()
    {
        chooser = std::make_unique<juce::FileChooser>("Choose a folder containing VST3 effects");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe = juce::Component::SafePointer<WrapEditor>(this)](const juce::FileChooser& result)
            {
                if (safe && result.getResult().isDirectory())
                    safe->browseEffects(result.getResult());
            });
    }

    struct Entry
    {
        juce::AudioPluginFormat* format;
        juce::String identifier, name;
    };

    void browseEffects(const juce::File& customFolder)
    {
        juce::PopupMenu menu;
        std::vector<Entry> entries;
        for (auto* format : wrap.formats().getFormats())
        {
            if (customFolder != juce::File{} && format->getName() != "VST3")
                continue;
            const auto paths = customFolder == juce::File{} ? format->getDefaultLocationsToSearch()
                                                           : juce::FileSearchPath(customFolder.getFullPathName());
            auto found = format->searchPathsForPlugins(paths, true, true);
            found.removeDuplicates(false);
            std::vector<Entry> group;
            for (const auto& identifier : found)
            {
                auto name = format->getNameOfPluginFromIdentifier(identifier);
                if (name != JucePlugin_Name)
                    group.push_back({ format, identifier, name });
            }
            std::sort(group.begin(), group.end(), [](const Entry& first, const Entry& second)
            {
                return first.name.compareNatural(second.name) < 0;
            });
            juce::PopupMenu options;
            for (auto& entry : group)
            {
                entries.push_back(std::move(entry));
                options.addItem(static_cast<int>(entries.size()), entries.back().name);
            }
            menu.addSubMenu(format->getName(), options, !group.empty());
        }
        if (entries.empty())
            menu.addItem(-1, "No installed effects found", false);

        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&browse),
            [safe = juce::Component::SafePointer<WrapEditor>(this), entries = std::move(entries)](int id)
            {
                if (safe && id > 0)
                    safe->pickEffect(entries[static_cast<size_t>(id - 1)]);
            });
    }

    void pickEffect(const Entry& entry)
    {
        juce::OwnedArray<juce::PluginDescription> discovered;
        entry.format->findAllTypesForFile(discovered, entry.identifier);
        std::vector<juce::PluginDescription> effects;
        for (const auto* description : discovered)
            if (!description->isInstrument && description->name != JucePlugin_Name)
                effects.push_back(*description);
        if (effects.empty())
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Open effect",
                "This file did not expose a compatible audio effect.");
            return;
        }
        if (effects.size() == 1)
        {
            wrap.load(effects.front());
            return;
        }
        juce::PopupMenu menu;
        for (size_t i = 0; i < effects.size(); ++i)
            menu.addItem(static_cast<int>(i + 1), effects[i].name);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&browse),
            [safe = juce::Component::SafePointer<WrapEditor>(this), effects = std::move(effects)](int id)
            {
                if (safe && id > 0)
                    safe->wrap.load(effects[static_cast<size_t>(id - 1)]);
            });
    }

    static constexpr int sidebarWidth = 250;
    WrapProcessor& wrap;
    bool blindVisible = false;
    std::shared_ptr<juce::AudioPluginInstance> nativeInstance;
    std::unique_ptr<juce::AudioProcessorEditor> native;
    juce::Viewport viewport;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Label title, levels, status, empty;
    juce::TextButton browse, folder, saveA, saveB, slotA, slotB, learnA, learnB, finish,
                     match, original, blind, one, two, reveal;
};
}

juce::AudioProcessorEditor* WrapProcessor::createEditor()
{
    return new WrapEditor(*this);
}
