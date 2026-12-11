#include "Processor.h"
#include "EffectCatalog.h"
#include "ReaperImport.h"

namespace
{
const juce::Colour background{0xff191c1b};
const juce::Colour panel{0xff242928};
const juce::Colour gold{0xffe6b461};
const juce::Colour cream{0xfff3ead6};

juce::PropertiesFile::Options actionSettings()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "YodoPluginWrap";
    options.filenameSuffix = "settings";
    options.osxLibrarySubFolder = "Application Support";
    return options;
}

class ImportTarget final : public juce::TextButton, public juce::DragAndDropTarget
{
public:
    std::function<void(const juce::String&)> onEffectDropped;

    bool isInterestedInDragSource(const SourceDetails& source) override
    {
        return isEnabled() && source.description.toString().startsWith("yodo-track-fx:");
    }

    void itemDropped(const SourceDetails& source) override
    {
        if (isInterestedInDragSource(source) && onEffectDropped)
            onEffectDropped(source.description.toString().substring(14));
    }
};

class WrapEditor final : public juce::AudioProcessorEditor, private juce::Timer, private juce::ListBoxModel,
                         public juce::DragAndDropContainer, public juce::FileDragAndDropTarget
{
public:
    explicit WrapEditor(WrapProcessor& processor)
        : AudioProcessorEditor(processor), wrap(processor), settings(actionSettings())
    {
        addAndMakeVisible(viewport);
        viewport.setScrollBarsShown(true, true);
        configure(browse, "Browse Effects", [this]
        {
            if (browser.isVisible())
                showBrowser(false);
            else
                browseEffects({});
        });
        browser.setComponentID("effect-browser");
        search.setComponentID("effect-search");
        formatFilter.setComponentID("effect-format");
        browse.setComponentID("browse-effects");
        browser.addAndMakeVisible(search);
        browser.addAndMakeVisible(category);
        browser.addAndMakeVisible(formatFilter);
        browser.addAndMakeVisible(results);
        browser.addAndMakeVisible(browserStatus);
        browser.addAndMakeVisible(loadEffect);
        browser.setVisible(false);
        addChildComponent(browser);
        search.setTextToShowWhenEmpty("Search by name, company or category", cream.withAlpha(0.65f));
        search.setColour(juce::TextEditor::backgroundColourId, panel);
        search.setColour(juce::TextEditor::textColourId, cream);
        search.onTextChange = [this] { filterEffects(); };
        search.onReturnKey = [this] { loadSelectedEffect(); };
        search.onEscapeKey = [this] { showBrowser(false); };
        category.onChange = [this] { filterEffects(); };
        formatFilter.addItem("All formats", 1);
        formatFilter.addItem("VST3", 2);
        formatFilter.addItem("AudioUnit", 3);
        formatFilter.onChange = [this] { refreshCategories(); };
        results.setModel(this);
        results.setRowHeight(44);
        results.setColour(juce::ListBox::backgroundColourId, background);
        browserStatus.setColour(juce::Label::textColourId, cream);
        loadEffect.onClick = [this] { loadSelectedEffect(); };
        configure(folder, "Browse VST3 Folder...", [this] { chooseFolder(); });
        configure(trackFx, "Track FX...", [this] { browseTrackEffects(); });
        configure(importTarget, "Drop FX Here", [this] { browseTrackEffects(); });
        importTarget.onEffectDropped = [this](const juce::String& guid) { copyTrackEffect(guid); };
        for (int i = 0; i < WrapProcessor::slotCount; ++i)
        {
            const auto letter = juce::String::charToString(static_cast<juce::juce_wchar>('A' + i));
            configure(saveButtons[i], "Save " + letter, [this, i] { wrap.save(i); });
            configure(slotButtons[i], letter, [this, i] { wrap.recall(i); });
            configure(learnButtons[i], "Learn " + letter, [this, i] { wrap.learn(i); });
            configure(blindButtons[i], juce::String(i + 1), [this, i] { wrap.chooseBlind(i); refresh(); });
        }
        configure(finish, "Finish Learning", [this] { wrap.finish(); });
        configure(match, "LUFS Match", [this] { wrap.toggleMatching(); });
        configure(original, "Listen to Original", [this] { wrap.toggleOriginal(); });
        configure(blind, "Blind Compare", [this]
        {
            showBrowser(false);
            wrap.beginBlind();
            refresh();
        });
        configure(exportPreset, "Export Preset...", [this] { savePreset(); });
        configure(setAction, "Set Action...", [this] { configureReplacement(); });
        configure(replace, "Replace", [this] { replaceWrappedEffect(); });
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
        setResizeLimits(600, 560, 3000, 2000);
        setSize(1060, 620);
        refresh();
        startTimerHz(15);
    }

    ~WrapEditor() override
    {
        stopTimer();
        results.setModel(nullptr);
        closeNativeEditor();
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(background);
        if (blindCount == 0)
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
        browser.setBounds(body);
        auto catalog = browser.getLocalBounds().reduced(16);
        auto filters = catalog.removeFromTop(34);
        if (!trackBrowser)
        {
            category.setBounds(filters.removeFromRight(juce::jmin(160, filters.getWidth() / 3)));
            filters.removeFromRight(8);
            formatFilter.setBounds(filters.removeFromRight(juce::jmin(112, filters.getWidth() / 3)));
            filters.removeFromRight(8);
        }
        search.setBounds(filters);
        catalog.removeFromTop(8);
        auto footer = catalog.removeFromBottom(34);
        loadEffect.setBounds(footer.removeFromRight(110).reduced(0, 3));
        browserStatus.setBounds(footer);
        results.setBounds(catalog);

        title.setBounds(sidebar.removeFromTop(34));
        layoutRow(sidebar, browse);
        layoutRow(sidebar, folder);
        layoutRow(sidebar, trackFx, &importTarget);
        sidebar.removeFromTop(12);
        layoutSlotRow(sidebar, saveButtons);
        layoutSlotRow(sidebar, slotButtons);
        sidebar.removeFromTop(12);
        layoutSlotRow(sidebar, learnButtons);
        layoutRow(sidebar, finish);
        levels.setBounds(sidebar.removeFromTop(31));
        layoutRow(sidebar, match);
        layoutRow(sidebar, original);
        sidebar.removeFromTop(12);
        layoutRow(sidebar, blind);
        layoutRow(sidebar, exportPreset);
        layoutRow(sidebar, replace, &setAction);
        status.setBounds(sidebar);

        auto choices = getLocalBounds().withSizeKeepingCentre(blindCount * 84 + 112, 46);
        for (int i = 0; i < blindCount; ++i)
        {
            blindButtons[i].setBounds(choices.removeFromLeft(76));
            choices.removeFromLeft(8);
        }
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

    static void layoutSlotRow(juce::Rectangle<int>& sidebar,
                              std::array<juce::TextButton, WrapProcessor::slotCount>& buttons)
    {
        auto row = sidebar.removeFromTop(34).withTrimmedBottom(5);
        constexpr int gap = 6;
        const int width = (row.getWidth() - gap * (WrapProcessor::slotCount - 1)) / WrapProcessor::slotCount;
        for (auto& button : buttons)
        {
            button.setBounds(row.removeFromLeft(width));
            row.removeFromLeft(gap);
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
        if (blindCount != view.blindCount)
        {
            blindCount = view.blindCount;
            resized();
            repaint();
        }
        auto instance = wrap.instance();
        // Preserve the hosted view while hidden. Some VST3s use view state
        // during preset recall.
        if (instance != nativeInstance && (nativeInstance || !view.blind))
        {
            closeNativeEditor();
            nativeFormat.clear();
            if (instance && !view.blind)
            {
                nativeInstance = std::move(instance);
                juce::PluginDescription description;
                nativeInstance->fillInPluginDescription(description);
                nativeFormat = description.pluginFormatName;
                nativeName = description.name;
                if (nativeInstance->hasEditor())
                    native.reset(nativeInstance->createEditorIfNeeded());
                if (!native)
                    native = std::make_unique<juce::GenericAudioProcessorEditor>(*nativeInstance);
                viewport.setViewedComponent(native.get(), false);
            }
        }

        for (juce::Component* component : std::initializer_list<juce::Component*>{
                 &title, &browse, &folder, &trackFx, &importTarget, &finish, &levels,
                 &match, &original, &blind, &exportPreset, &replace, &setAction, &status })
            component->setVisible(!view.blind);
        if (view.blind && browser.isVisible())
            showBrowser(false);
        viewport.setVisible(!view.blind && !browser.isVisible());
        empty.setVisible(!view.blind && !browser.isVisible() && !view.loaded);
        reveal.setVisible(view.blind);

        browse.setEnabled(!view.loading);
        folder.setEnabled(!view.loading);
        trackFx.setEnabled(!view.loading && wrap.reaper().canReadTracks());
        importTarget.setEnabled(!view.loading && !view.blind);
        const bool ready = view.loaded && !view.loading;
        original.setEnabled(ready);
        int savedCount = 0;
        juce::StringArray readings;
        for (int i = 0; i < WrapProcessor::slotCount; ++i)
        {
            if (view.saved[i])
                ++savedCount;
            saveButtons[i].setVisible(!view.blind);
            slotButtons[i].setVisible(!view.blind);
            learnButtons[i].setVisible(!view.blind);
            blindButtons[i].setVisible(i < blindCount);
            saveButtons[i].setEnabled(ready);
            slotButtons[i].setEnabled(ready && view.saved[i]);
            learnButtons[i].setEnabled(ready && view.saved[i] && view.learning < 0);
            slotButtons[i].setToggleState(view.active == i, juce::dontSendNotification);
            blindButtons[i].setToggleState(view.blindChoice == i, juce::dontSendNotification);

            const auto letter = slotButtons[i].getButtonText();
            const auto& lufs = view.lufs[i];
            readings.add(letter + " " + (lufs ? juce::String(*lufs, 1) : juce::String("-")));
        }
        finish.setEnabled(view.learning >= 0);
        match.setEnabled(ready && savedCount >= 2);
        blind.setEnabled(ready && savedCount >= 2 && view.learning < 0);
        const bool canExport = view.loaded && !view.loading && !view.blind
                            && (nativeFormat == "VST3" || nativeFormat == "AudioUnit");
        exportPreset.setEnabled(canExport);
        exportPreset.setButtonText(nativeFormat == "AudioUnit" ? "Export AU Preset..." : "Export VST3 Preset...");
        setAction.setEnabled(!view.blind && wrap.reaper().available());
        replace.setEnabled(canExport && view.learning < 0 && !replacementPending
                           && wrap.reaper().lookup(settings.getValue("replacementCommand")) > 0);
        match.setToggleState(view.matching, juce::dontSendNotification);
        original.setToggleState(view.original, juce::dontSendNotification);
        original.setButtonText(view.original ? "Listening to Original" : "Listen to Original");
        levels.setText(readings.joinIntoString("    ") + " LUFS", juce::dontSendNotification);
        status.setText(view.status + (view.learning >= 0 ? "\n" + juce::String(view.seconds, 1) + " s measured" : ""),
                       juce::dontSendNotification);
    }

    juce::MemoryBlock makePreset() const
    {
        return nativeFormat == "AudioUnit" ? wrap.exportAudioUnitPreset() : wrap.exportVst3Preset();
    }

    juce::String presetExtension() const
    {
        return nativeFormat == "AudioUnit" ? ".aupreset" : ".vstpreset";
    }

    void configureReplacement()
    {
        auto* dialog = new juce::AlertWindow("REAPER Replacement Action",
            "In REAPER's Action List, right-click the replacement action and copy its command ID.",
            juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("command", settings.getValue("replacementCommand"), "Command ID");
        dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        dialog->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<WrapEditor>(this), dialog](int result)
            {
                if (!safe || result != 1)
                    return;
                const auto command = dialog->getTextEditorContents("command").trim();
                if (command.isNotEmpty() && safe->wrap.reaper().lookup(command) == 0)
                {
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "REAPER Replacement Action", "That command ID does not resolve to a registered ReaScript.");
                    return;
                }
                safe->settings.setValue("replacementCommand", command);
                safe->settings.saveIfNeeded();
                safe->refresh();
            }), true);
    }

    void replaceWrappedEffect()
    {
        const auto command = wrap.reaper().lookup(settings.getValue("replacementCommand"));
        if (!replace.isEnabled() || command <= 0)
            return;
        const auto preset = makePreset();
        auto transfer = std::make_shared<juce::TemporaryFile>(presetExtension(), juce::TemporaryFile::useHiddenFile);
        if (preset.isEmpty() || !transfer->getFile().replaceWithData(preset.getData(), preset.getSize()))
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Replace Wrapped Effect", "The current effect settings could not be saved.");
            return;
        }

        replacementPending = true;
        refresh();
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<WrapEditor>(this),
                                         command, transfer, effect = nativeName]
        {
            if (!safe)
                return;
            safe->wrap.reaper().run(command, transfer->getFile(), effect);
            if (safe)
            {
                safe->replacementPending = false;
                safe->refresh();
            }
        });
    }

    void savePreset()
    {
        auto preset = makePreset();
        if (preset.isEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Export Preset", "The hosted effect could not export its current settings.");
            return;
        }
        const auto extension = presetExtension();
        const auto initial = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                                 .getChildFile(juce::File::createLegalFileName(nativeName) + extension);
        chooser = std::make_unique<juce::FileChooser>("Export current effect settings", initial, "*" + extension);
        chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer<WrapEditor>(this), preset = std::move(preset), extension](
                const juce::FileChooser& result)
            {
                if (!safe || result.getResult() == juce::File{})
                    return;
                const auto file = result.getResult().withFileExtension(extension);
                if (!file.replaceWithData(preset.getData(), preset.getSize()))
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Export Preset", "Could not write " + file.getFullPathName());
            });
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

    void showBrowser(bool visible)
    {
        browser.setVisible(visible);
        browse.setButtonText(visible ? "Close Browser" : "Browse Effects");
        refresh();
    }

    void setTrackBrowser(bool tracks)
    {
        trackBrowser = tracks;
        category.setVisible(!tracks);
        formatFilter.setVisible(!tracks);
        search.setTextToShowWhenEmpty(tracks ? "Search tracks or effects" : "Search by name, company or category",
                                     cream.withAlpha(0.65f));
        loadEffect.setButtonText(tracks ? "Copy Effect" : "Load Effect");
        resized();
    }

    void browseTrackEffects()
    {
        if (!wrap.reaper().canReadTracks())
            return importMessage("Drop a single-effect REAPER FX chain (.RfxChain) onto this window.");
        trackEntries = wrap.reaper().trackEffects();
        setTrackBrowser(true);
        search.clear();
        filterEffects();
        showBrowser(true);
        if (search.isShowing())
            search.grabKeyboardFocus();
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        const auto view = wrap.view();
        return !view.blind && !view.loading && files.size() == 1
            && juce::File(files[0]).hasFileExtension("RfxChain");
    }

    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (!isInterestedInFileDrag(files))
            return;
        const juce::File file(files[0]);
        if (!file.existsAsFile() || file.getSize() > 16 * 1024 * 1024)
            return importMessage("The FX chain file could not be read.");
        import(reaperImport::readEffect(file.loadFileAsString()));
    }

    void importMessage(const juce::String& message)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Copy Effect", message);
    }

    void copyTrackEffect(const juce::String& guid)
    {
        const auto view = wrap.view();
        if (view.blind || view.loading || guid.isEmpty())
            return;
        const auto chunk = wrap.reaper().trackStateForEffect(guid);
        if (chunk.isEmpty())
            return importMessage("REAPER could not read that track's FX state. Refresh the Track FX list and try again.");
        import(reaperImport::readEffect(chunk, guid));
    }

    void import(std::optional<reaperImport::Effect> source)
    {
        if (!source)
            return importMessage("The source needs one supported AU or VST3 effect with readable settings.");
        const auto formatName = source->format;
        for (auto* format : wrap.formats().getFormats())
        {
            if (format->getName() != formatName)
                continue;
            if (formatName == "AudioUnit")
            {
                juce::PluginDescription description;
                description.name = format->getNameOfPluginFromIdentifier(source->identifier);
                description.pluginFormatName = formatName;
                description.fileOrIdentifier = source->identifier;
                if (!format->fileMightContainThisPluginType(source->identifier))
                    break;
                showBrowser(false);
                wrap.importEffect(description, std::move(source->state));
                return;
            }

            auto paths = format->getDefaultLocationsToSearch();
            if (lastVstFolder.isDirectory())
                paths.add(lastVstFolder.getFullPathName());
            auto found = format->searchPathsForPlugins(paths, true, true);
            if (juce::File::isAbsolutePath(source->identifier) && juce::File(source->identifier).exists())
                found.addIfNotAlreadyThere(source->identifier);
            const auto filename = source->identifier.fromLastOccurrenceOf("/", false, false);
            juce::OwnedArray<juce::PluginDescription> choices;
            for (const auto& identifier : found)
                if (juce::File(identifier).getFileName().equalsIgnoreCase(filename))
                    format->findAllTypesForFile(choices, identifier);

            const juce::PluginDescription* match = nullptr;
            for (const auto* choice : choices)
            {
                if (choice->isInstrument || choice->name == JucePlugin_Name)
                    continue;
                if (choices.size() == 1 || choice->name == source->name
                    || choice->name + " (" + choice->manufacturerName + ")" == source->name)
                {
                    if (match)
                        return importMessage("More than one installed VST3 matches this effect.");
                    match = choice;
                }
            }
            if (match)
            {
                showBrowser(false);
                wrap.importEffect(*match, std::move(source->state));
                return;
            }
        }
        importMessage("The source effect is unavailable or cannot be identified uniquely.");
    }

    void browseEffects(const juce::File& customFolder)
    {
        setTrackBrowser(false);
        if (customFolder.isDirectory())
            lastVstFolder = customFolder;
        const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
#if JUCE_MAC
        const auto resourcePath = home.getChildFile("Library/Application Support/REAPER");
#else
        const auto resourcePath = home.getChildFile(".config/REAPER");
#endif
        entries = effects::discover(wrap.formats(), customFolder, resourcePath);
        formatFilter.setSelectedId(customFolder == juce::File{} ? 1 : 2, juce::dontSendNotification);
        formatFilter.setEnabled(customFolder == juce::File{});
        search.clear();
        refreshCategories();
        showBrowser(true);
        if (search.isShowing())
            search.grabKeyboardFocus();
    }

    bool matchesFormat(const effects::Entry& entry) const
    {
        return formatFilter.getSelectedId() <= 1 || entry.format->getName() == formatFilter.getText();
    }

    void refreshCategories()
    {
        juce::StringArray categories;
        for (const auto& entry : entries)
            if (matchesFormat(entry))
                categories.addArray(entry.categories);
        categories.removeDuplicates(true);
        categories.sort(true);
        category.clear(juce::dontSendNotification);
        category.addItem("All categories", 1);
        category.addItemList(categories, 2);
        category.setSelectedId(1, juce::dontSendNotification);
        filterEffects();
    }

    void filterEffects()
    {
        auto words = juce::StringArray::fromTokens(search.getText().trim(), false);
        words.removeEmptyStrings();
        rows.clear();
        if (trackBrowser)
            for (size_t i = 0; i < trackEntries.size(); ++i)
            {
                const auto text = trackEntries[i].track + " " + trackEntries[i].name;
                if (std::all_of(words.begin(), words.end(), [&text](const auto& word)
                    { return text.containsIgnoreCase(word); }))
                    rows.push_back(i);
            }
        else for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& entry = entries[i];
            if (matchesFormat(entry)
                && (category.getSelectedId() <= 1 || entry.categories.contains(category.getText(), true))
                && effects::matches(entry, words))
                rows.push_back(i);
        }
        results.deselectAllRows();
        results.updateContent();
        if (!rows.empty())
            results.selectRow(0, true);
        loadEffect.setEnabled(!rows.empty());
        const bool emptyList = trackBrowser ? trackEntries.empty() : entries.empty();
        browserStatus.setText(rows.empty() ? (emptyList ? "No effects found" : "No matching effects")
                                           : trackBrowser ? "Drag to Drop FX Here or double-click to copy"
                                                          : juce::String(static_cast<int>(rows.size())) + " effects",
                              juce::dontSendNotification);
        results.repaint();
    }

    int getNumRows() override { return static_cast<int>(rows.size()); }

    void paintListBoxItem(int row, juce::Graphics& graphics, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows()))
            return;
        const auto index = rows[static_cast<size_t>(row)];
        graphics.fillAll(selected ? panel.brighter(0.15f) : panel);
        auto area = juce::Rectangle<int>(0, 0, width, height).reduced(9, 3);
        graphics.setColour(selected ? gold : cream);
        graphics.setFont(juce::FontOptions(15.0f));
        juce::String name, detail;
        if (trackBrowser)
        {
            name = trackEntries[index].name;
            detail = trackEntries[index].track;
        }
        else
        {
            const auto& entry = entries[index];
            name = entry.name;
            juce::StringArray details { entry.format->getName(), entry.company, entry.categories.joinIntoString(", ") };
            details.removeEmptyStrings();
            detail = details.joinIntoString("  |  ");
        }
        graphics.drawFittedText(name, area.removeFromTop(20), juce::Justification::centredLeft, 1);
        graphics.setColour(cream.withAlpha(0.75f));
        graphics.setFont(juce::FontOptions(12.0f));
        graphics.drawFittedText(detail, area, juce::Justification::centredLeft, 1);
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override { loadEffectAt(row); }
    void returnKeyPressed(int row) override { loadEffectAt(row); }
    void deleteKeyPressed(int) override {}

    juce::var getDragSourceDescription(const juce::SparseSet<int>& selection) override
    {
        if (!trackBrowser || selection.size() != 1 || !juce::isPositiveAndBelow(selection[0], getNumRows()))
            return {};
        return "yodo-track-fx:" + trackEntries[rows[static_cast<size_t>(selection[0])]].guid;
    }

    void loadSelectedEffect() { loadEffectAt(results.getSelectedRow()); }

    void loadEffectAt(int row)
    {
        const auto view = wrap.view();
        if (!juce::isPositiveAndBelow(row, getNumRows()) || view.loading || view.blind)
            return;
        const auto index = rows[static_cast<size_t>(row)];
        if (trackBrowser)
            copyTrackEffect(trackEntries[index].guid);
        else
            pickEffect(entries[index]);
    }

    void pickEffect(const effects::Entry& entry)
    {
        if (entry.format->getName() == "AudioUnit")
        {
            juce::PluginDescription description;
            description.name = entry.name;
            description.manufacturerName = entry.company;
            description.pluginFormatName = entry.format->getName();
            description.fileOrIdentifier = entry.identifier;
            showBrowser(false);
            wrap.load(description);
            return;
        }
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
        const auto match = std::find_if(effects.begin(), effects.end(), [&entry](const auto& effect)
        {
            return effect.name == entry.name;
        });
        if (effects.size() == 1 || match != effects.end())
        {
            showBrowser(false);
            wrap.load(match == effects.end() ? effects.front() : *match);
            return;
        }
        juce::PopupMenu menu;
        for (size_t i = 0; i < effects.size(); ++i)
            menu.addItem(static_cast<int>(i + 1), effects[i].name);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&browse),
            [safe = juce::Component::SafePointer<WrapEditor>(this), effects = std::move(effects)](int id)
            {
                if (safe && id > 0 && !safe->wrap.view().blind)
                {
                    safe->showBrowser(false);
                    safe->wrap.load(effects[static_cast<size_t>(id - 1)]);
                }
            });
    }

    static constexpr int sidebarWidth = 250;
    WrapProcessor& wrap;
    juce::PropertiesFile settings;
    bool replacementPending = false, trackBrowser = false;
    juce::File lastVstFolder;
    int blindCount = 0;
    std::shared_ptr<juce::AudioPluginInstance> nativeInstance;
    std::unique_ptr<juce::AudioProcessorEditor> native;
    juce::Viewport viewport;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component browser;
    juce::TextEditor search;
    juce::ComboBox category, formatFilter;
    juce::ListBox results;
    juce::Label browserStatus;
    juce::TextButton loadEffect { "Load Effect" };
    std::vector<effects::Entry> entries;
    std::vector<ReaperActions::TrackEffect> trackEntries;
    ImportTarget importTarget;
    std::vector<size_t> rows;
    juce::String nativeFormat, nativeName;
    juce::Label title, levels, status, empty;
    juce::TextButton browse, folder, trackFx, finish, match, original, blind, exportPreset, replace, setAction, reveal;
    std::array<juce::TextButton, WrapProcessor::slotCount> saveButtons, slotButtons, learnButtons, blindButtons;
};
}

juce::AudioProcessorEditor* WrapProcessor::createEditor()
{
    return new WrapEditor(*this);
}
