# YODO Plugin Wrap

A stereo VST3 wrapper for REAPER on Apple Silicon. Open an installed VST3 or Audio Unit effect, use its own editor, and compare three saved versions of its settings from the sidebar.

![YODO effect browser filtering VST3s by company, with categories in the results](docs/effect-browser.png)

## Install on a Mac

1. Close REAPER. Install the Xcode Command Line Tools with `xcode-select --install` and install CMake 3.22 or later, for example with `brew install cmake`.
2. From a native Apple Silicon terminal, run:

   ```bash
   git clone https://github.com/johandoornenbal/YodoPluginWrap.git
   cd YodoPluginWrap
   bash scripts/build-sign-install-mac.sh
   ```

3. The script builds, tests, ad-hoc signs and installs `YODO Plugin Wrap.vst3` in `~/Library/Audio/Plug-Ins/VST3`. Reopen REAPER and rescan VST paths if needed. Add **VST3: YODO Plugin Wrap** to a stereo track or stereo master FX chain.

To install a bundle downloaded from the repository’s GitHub Actions build, extract the archive and run `bash scripts/build-sign-install-mac.sh --install-only "/path/to/YODO Plugin Wrap.vst3"` from the checkout.

## Load an effect and save three settings

1. Click **Browse Effects** and type a plugin name, company or category to filter the results. Use the **All formats** and **All categories** menus to narrow the list and double-click an effect or press Enter to load it. Use **Browse VST3 Folder...** for a VST3 installed outside the standard directories. The hosted editor appears on the left. Resize the wrapper or scroll if the editor is larger than the available space.
2. Dial in the first settings and click **Save A**. Adjust the effect for each alternative and click **Save B** and **Save C**.
3. Click **A**, **B**, or **C** to recall that snapshot. To keep subsequent edits, click the corresponding **Save** button again. Loading another effect starts a fresh set of slots.

REAPER saves the effect identity, its current state, the saved snapshots, the measured loudness for each slot, and the comparison preferences with the project. The same effect must be installed when you re-open the project. If loading fails, the wrapper preserves the saved state. Restore the effect installation and reopen the project to recover it.

The browser reads REAPER's FX category and developer tags from its standard resource directory (on macOS, `~/Library/Application Support/REAPER`). VST3 bundle metadata and the Audio Unit registry supply names and companies when available, and VST3 bundle categories fill in where REAPER has no category. Older VST3s with no metadata or REAPER cache entry appear under their bundle name. REAPER's separate custom FX folders are outside this integration.

## Copy an effect from another REAPER track

1. Open YODO Plugin Wrap and click **Track FX**. Search by track or effect name.
2. Drag a VST3 or AU result onto **Drop FX Here**. You can also double-click the result or click **Copy Effect**.
3. The wrapper opens an independent instance with the source effect’s current settings. The source track stays as it was. Save the copy to **A**, **B**, or **C** if you want to compare it.

You can also save a single effect as a REAPER `.RfxChain` file and drag that file into the wrapper. The picker reads main track FX. The native REAPER FX-chain drag uses REAPER’s own drop targets, so start a live track drag from the wrapper’s **Track FX** list.

## Match loudness

1. Set a loop around a representative section of your track. Click **Learn A** and play the section. Learning recalls A and measures the hosted effect’s output before the wrapper applies any loudness adjustment.
2. Click **Finish Learning** after at least a few seconds of audible input or let it finish automatically after about 15 seconds of qualifying audio. Use a longer pass on dynamic material. Silence pauses the progress counter.
3. Repeat with **Learn B** and **Learn C**, using the same passage, playback level and duration. The readings appear in LUFS. The original signal serves as the activity gate during learning.
4. With **LUFS Match** on, the wrapper turns down each measured slot to the quietest measured slot’s level, by up to 24 dB. Unmeasured slots play at their original level. Re-saving a slot clears its old reading. If you edit a recalled slot in the hosted editor, save and learn it again before comparing.
5. **Listen to Original** passes the wrapper input, aligned to the hosted effect’s reported latency, for a quick check.

## Wrap an existing FX in place in REAPER

1. Install the updated VST3 and Lua scripts with `bash scripts/build-sign-install-mac.sh`. With the updated VST3 already installed, `--install-reaper-action` copies just the scripts.
2. In REAPER, open **Actions → Show action list → New action → Load ReaScript** and select `Yodo Wrap FX In Place.lua` under `Scripts/YODO/PluginWrap` in REAPER’s resource folder. You can assign a shortcut in the Action List.
3. Stop playback. Open the effect you want to wrap and run the action. If REAPER has no focused track FX, enter the track number and FX slot. Track **0** is the master and slot **1** is the first FX. Confirm the effect, track and slot shown in the dialog.
4. The action loads the effect’s settings in the wrapper before replacing the original at the same position. It carries over bypass, wet mix, stereo pin mappings and a routed stereo sidechain, then opens the wrapper. Use REAPER Undo to restore the original.

The action supports top-level stereo VST3 and Audio Unit effects in the main chain, including the master. The action supports one stereo sidechain. Active auxiliary outputs, additional routed inputs, parameter envelopes and parameter modulation require a different setup. The installed effect must be discoverable in the standard plug-in folders or by its recorded absolute path.

## Use a stereo sidechain

When **Wrap FX In Place** finds a routed stereo sidechain, it enables **Stereo Sidechain** and copies the original input pin mappings. The track send stays in place. If you add the wrapper manually, enable **Stereo Sidechain** in its sidebar and route the key signal to the wrapper’s sidechain inputs, typically track channels **3/4** in REAPER. Set the hosted effect to use its external sidechain if it has an input selector. Changing the wrapper’s sidechain setting clears the LUFS readings so you can relearn them with the current routing.

## Blind comparison

Save at least two slots, then click **Blind Compare**. The plugin editor and sidebar disappear. Each new session randomly assigns the saved slots to the numbered choices, with each slot appearing once. Any saved pair (A/B, A/C or B/C) uses **1** and **2**. With all three slots saved, **3** also appears. The mapping stays fixed while you switch between the numbers. **Reveal** restores the interface and highlights the slot you were hearing. Close any separate windows opened by the hosted effect before starting a blind trial.

## Replace the wrapper with the winning effect

1. Install the replacement action once. In REAPER, open **Actions → Show action list**, click **New action → Load ReaScript**, and select `YODO/PluginWrap/Yodo Replace Wrapper with VST3.lua` in REAPER’s Scripts folder. The filename stays the same so existing registrations keep working with the updated VST3 and AU action.
2. In the Action List, right-click that action and choose **Copy selected action command ID**. Open the wrapper in REAPER, click **Set Action**, and paste the `_RS…` command ID. The wrapper remembers it across instances.
3. Recall the winning slot and click **Replace**. The wrapper exports the current settings to a temporary preset and invokes the action. Confirm the effect and track in REAPER. If REAPER cannot identify the installed plugin, enter its exact name from the appropriate VST3 or AU list.

You can also use **Export VST3 Preset** or **Export AU Preset**, then run the action manually and select the preset file. This is useful for retaining a copy of the preset or when the host does not expose REAPER’s action API.

If REAPER rejects a native `.aupreset` file, the action can transfer its state through REAPER’s AU track state. It checks the AU component IDs, updates only the newly added effect’s state block, and reads it back before removing the wrapper. If REAPER cannot verify the settings, the action removes the newly added effect and keeps the wrapper.

If the plugin is already installed, run `bash scripts/build-sign-install-mac.sh --install-reaper-action` to update just the action. The default destination is `~/Library/Application Support/REAPER/Scripts/YODO/PluginWrap/`. Set `REAPER_RESOURCE_PATH` to use a different resource folder.

The wrapper is removed only after REAPER reports that it loaded the chosen preset. REAPER Undo restores the wrapper and its A, B and C slots. The export contains the hosted effect’s settings. The wrapper’s comparison gain and measurements are separate. Replacement supports the main track and master FX chains.

## Compatibility

The wrapper is delivered as an Apple Silicon VST3 and hosts stereo VST3 and AU audio effects. Hosted effects must accept a stereo main input and output. The wrapper can also forward one stereo auxiliary input. Instruments, MIDI routing and automation of individual hosted parameters from the DAW are outside this version’s scope. Effects run in REAPER’s process and need to support being hosted inside another plugin. Some use separate windows or may not support embedding their custom editor. Effects without an editor get a generic parameter view. Audio Unit discovery uses the macOS Audio Component registry.

The hosted effect determines how it restores internal state and whether switching presets briefly interrupts audio. The wrapper reports the effect’s latency to REAPER.

## Development

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 3
ctest --test-dir build --output-on-failure
```

The tests cover loudness against libebur128, three-slot capture and recall, matching, one-to-one blind mappings, and project state restoration. To smoke-test a specific installed VST3, run the `plugin_checks` executable with the effect’s bundle path. On Linux, run GUI tests under a display server such as Xvfb.

The build uses [JUCE 8](https://github.com/juce-framework/JUCE) under its available licensing terms. The loudness implementation uses the BS.1770 K-weighting design from libebur128. The vendored reference library and its license are in [third_party/libebur128](third_party/libebur128/LICENSE).
