# BBCVIHook 0.5.9.4

[BBC Mods](https://github.com/fxceless/bbc-mods) includes BBCVIHook for **Windows x64, offline single-player, game build 1.0.2.1**. It runs Luau scripts and compatible plugins. You don’t need to install VISE or ViceHook separately.

**[Kerosene](#install-kerosene-with-bbcvihook) · [Homestead](#install-homestead-and-other-standalone-dll-mods) · [VI Emotes](#install-vi-emotes-and-other-vise-mods) · [Other mods](#where-to-put-your-mods) · [Troubleshooting](COMPATIBILITY.md#troubleshooting)**

## Get started

Close the game and back up your saves. Install one trusted mod at a time.

1. **Install BBC Mods.** Download and open [BBC-Mod-Manager.exe](https://github.com/fxceless/bbc-mods/releases/latest). On the **Install** tab, select your VODKA or LARP folder and click **Install**. Already installed? Use **Settings → Updates** to get BBC Mods 0.7.76 or newer.
2. **Open your launcher folder.** Go to **Mods → BBCVIHook**, check **Enable BBCVIHook on launch** and click **Open launcher folder**. Leave that window open.
3. **Unpack the mod.** In Downloads, right-click the ZIP and choose **Extract All**. Open the extracted folder in a second window. To see endings like `.dll` in Windows 11, select **View → Show → File name extensions**.
4. **Copy the files.** Use the table below to open the destination in the first window. Select the mod files in the second window, press **Ctrl+C**, then return to the destination and press **Ctrl+V**. Launch the game and test in free roam.

## Where to put your mods

Start in the **launcher folder** with `mods.ini`. On **VODKA**, `mods` sits beside `vodka.exe`. On **LARP**, `mods` sits beside `bin`.

For `mods\BBCVIHook\vice\`, open `mods`, then `BBCVIHook`, then `vice`. Create missing folders with **New → Folder**.

**Check the download page or the mod’s README.** The same `.dll` or `.asi` extension can mean different things.

| What the mod asks for or includes | Where to paste it |
| --- | --- |
| “Drop the DLL in mods” or “Native mods” ([Homestead](#install-homestead-and-other-standalone-dll-mods), Fight Club VI, Leonida Motels) | `mods\` |
| Requires **ViceHook** (`.asi` or `.dll`) or says “beside ViceHook.dll” ([Kerosene](#install-kerosene-with-bbcvihook), Glove Compartment) | `mods\BBCVIHook\vice\` |
| A [Luau script](#install-luau-scripts) (`.luau`) | `mods\BBCVIHook\scripts\` |
| A **VISE** plugin (`.asi` or `.dll`) | `mods\BBCVIHook\plugins\` |
| A VISE mod with `plugins` and `scripts` folders ([VI Emotes](#install-vi-emotes-and-other-vise-mods), VICEHUSTLING) | Copy both folders into `mods\BBCVIHook\` |
| Built with the [BBCVIHook SDK](#install-bbcvihook-sdk-plugins) (`.dll` or `.asi`) | `mods\BBCVIHook\` |

Keep the mod’s settings and data folders with it. If the download also contains a loader such as `ViceHook.dll`, `ViseLoader.dll` or `xinput1_4.dll`, leave that loader out. BBC Mod Manager supplies the files you need.

**[Unsure which files to copy?](COMPATIBILITY.md#match-your-download)** Match your download to an example or [see all the folders together](COMPATIBILITY.md#folders). Keep one copy of each plugin.

### Install Kerosene with BBCVIHook

1. Close the game. In **BBC Mod Manager → Mods → BBCVIHook**, check **Enable BBCVIHook on launch**.
2. Extract the Kerosene ZIP to a temporary folder. Skip its installer. Leave the ZIP’s `xinput1_4.dll` and `ViceHook.dll` in the temporary folder so you keep the BBC Mods loader and BBCVIHook’s compatibility files.
3. From the ZIP’s `mods` folder, copy **only `Kerosene.asi` and the entire `Kerosene` folder** into `mods\BBCVIHook\vice\`. Keep them side by side and preserve all subfolders.

Your launcher folder should look like this on both VODKA and LARP. On LARP, `mods` goes beside `bin`.

```text
Launcher folder/
├── mods.ini
└── mods/
    └── BBCVIHook/
        └── vice/
            ├── Kerosene.asi
            └── Kerosene/
                ├── locales/
                ├── pricedown/
                ├── themes/
                └── …
```

Launch the game and enter free roam. Press **F4** (the default key) to open Kerosene. If the menu stays closed, check `logs\bbc-mods.log` for `[BBCVIHook] Loaded Vice plugin Kerosene.asi`.

**Glove Compartment** uses the same `vice` folder. Copy `Gloves.asi` and the entire `GlovesUI` folder there. At a wardrobe, open **Accessories**, highlight **Watches** and move down to **Gloves**.

### Install Homestead and other standalone DLL mods

Standalone DLL mods go directly in your launcher’s **`mods\`** folder. Homestead works with BBCVIHook on or off.

1. Close the game. On **VODKA**, select **Mods → Folders → Open folder** to open `mods` beside `vodka.exe`. On **LARP**, open `mods` beside `bin`.
2. Extract the Homestead Windows ZIP to a temporary folder. Copy **`homestead.dll` and the entire `Homestead` folder** into `mods\`. Keep them side by side, outside `BBCVIHook\`.
3. Enable **Native mods** in your launcher. On VODKA, make sure `homestead.dll` is enabled too. Keep only one copy of the DLL across all mod folders.

```text
Launcher folder/
├── mods.ini
└── mods/
    ├── BBCVIHook/
    ├── homestead.dll
    └── Homestead/
        ├── natives.tsv
        ├── properties/
        └── …
```

Launch the game and pause in free roam. Select **Homestead** or press **H** if the menu entry is missing. If it won’t open, check `mods\Homestead\homestead.log` for a new `loaded into process` entry. If there’s no new entry, recheck the folder and launcher settings.

- **Fight Club VI** goes in `mods\` too. Copy `fight_club.dll` and the entire `FightClub` folder. Look for fist markers after 10 PM in game.
- **Leonida Motels** needs just `mods\Motels.dll`. It creates `Motels.ini` on first launch. Look for motel icons on the map.

### Install Luau scripts

1. Open `mods\BBCVIHook\scripts\`. Paste the loose `.luau` file here. If the download has a `scripts` folder, open it and copy **everything inside** into this folder.
2. Keep `lib`, images, sounds and other data in their original folders. A helper named `lib\helper.luau` belongs in `mods\BBCVIHook\scripts\lib\`.
3. For a file named `MyMod.luau`, the finished path is `mods\BBCVIHook\scripts\MyMod.luau`. Launch and look for `Luau started MyMod` in `logs\bbc-mods.log`.

### Install VI Emotes and other VISE mods

1. Extract the **full mod** first. Find `plugins` and `scripts` in the download. For VICEHUSTLING, look inside the download’s `bin` folder.
2. Copy **both folders** into `mods\BBCVIHook\`. If the mod includes only one, copy that one. Merge matching folders so other mods stay in place. Skip the standalone VISE installer.
3. If the author provides a hotfix, install the base version it requires first. Copy the hotfix to the same locations, replacing only that mod’s files.

Here’s a full VI Emotes example. Keep all the files inside `lib` and `vi_emotes`, including any extra files for your version.

```text
mods/BBCVIHook/
├── plugins/
│   ├── vi-emotes-pose.asi
│   └── vi-emotes-pose.ini
└── scripts/
    ├── vi_emotes.luau
    ├── lib/
    │   └── vi_emotes_list.luau
    └── vi_emotes/
        ├── poses/
        ├── rdr/
        └── ui/
```

In free roam, hold **B** to open the emote wheel. For **VICEHUSTLING**, open the phone and look for **TRAP**. If only part of a mod works, [check both the plugin and the scripts](COMPATIBILITY.md#check-what-loaded).

### Install BBCVIHook SDK plugins

If the author specifies the **BBCVIHook SDK**, put the plugin directly in `mods\BBCVIHook\`. For example, the SDK samples go at `mods\BBCVIHook\FrameClock.dll` and `mods\BBCVIHook\ClockASI.asi`. The samples are optional.

## If a mod doesn’t work

Open `logs\bbc-mods.log` in the launcher folder after starting the game. Press **Ctrl+F** and search for `[BBCVIHook] v0.5.9.4 ready on 1.0.2.1`. This confirms the hook started. [Check your specific mod](COMPATIBILITY.md#check-what-loaded), [fix common mistakes](COMPATIBILITY.md#troubleshooting) or [remove a mod](COMPATIBILITY.md#update-or-remove-a-mod).

## Compatibility

Script-based mods work. VI Emotes 1.0.23 now plays and switches dances correctly. Other animation-based mods can still conflict.

## For mod authors

The [Windows SDK and release files](https://github.com/fxceless/BBCVIHook/releases/tag/v0.5.9.4) include C, C++ and Rust interfaces, example plugins and archive inspection tools. Players using BBC Mod Manager already have the runtime. See [SDK and build instructions](SDK.md) and [third-party notices](THIRD-PARTY-NOTICES.txt).

## Report a problem

[Open an issue](https://github.com/fxceless/BBCVIHook/issues) with your game build, launcher, BBC Mods version, mod version, the action you tried and what happened. Include the relevant log lines after removing personal paths and account information. Keep game files, third-party archives and saves out of reports.
