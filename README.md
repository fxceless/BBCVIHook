# BBCVIHook 0.5.9.4

BBCVIHook runs native plugins and Luau scripts through [BBC Mods](https://github.com/fxceless/bbc-mods). It targets **Windows x64, offline single-player, game build 1.0.2.1**. The compatibility libraries come with BBCVIHook. You do not need to install VISE or ViceHook separately.

**[Install Kerosene (.asi)](#install-kerosene-with-bbcvihook)** · **[Install Homestead and other standalone DLL mods](#install-homestead-and-other-standalone-dll-mods)**

## Get started

1. Close the game. In [BBC Mod Manager](https://github.com/fxceless/bbc-mods/releases/latest), install or update **BBC Mods to 0.7.76**. Use manager 0.3.76 or newer.
2. Open **Mods → BBCVIHook** to check **Enable BBCVIHook on launch**. The hook defaults to on. Saved settings take priority. Changes take effect on the next game launch.
3. Back up your saves and [install trusted mods in the folders below](#where-to-put-your-mods).
4. Launch normally and check `logs/bbc-mods.log` for `[BBCVIHook] v0.5.9.4 ready on 1.0.2.1`. To disable it, turn the switch off and restart.

## Where to put your mods

Start in the launcher folder that contains `mods.ini`. On **VODKA**, this is the folder with `vodka.exe`. On **LARP**, it’s the folder containing `bin`. Keep BBCVIHook mods outside `bin`.

Check which loader the mod requires. Several types use `.dll` files. Extract the mod and copy its files to the matching folder. Create any missing folders.

| Mod type | Folder |
| --- | --- |
| [Standalone `.dll` mods like Homestead](#install-homestead-and-other-standalone-dll-mods) | `mods\` |
| Luau scripts (`.luau`) | `mods\BBCVIHook\scripts\` |
| ViceHook scripts (`.asi`, `.dll`) | `mods\BBCVIHook\vice\` |
| VISE-style native plugins (`.dll`, `.asi`) | `mods\BBCVIHook\plugins\` |
| BBCVIHook SDK plugins (`.dll`) | `mods\BBCVIHook\` |

For example, place `MyMod.luau` directly at `mods\BBCVIHook\scripts\MyMod.luau`. Keep the mod’s libraries and media in their original subfolders. Leave the bundled `compat` and `lib` folders intact.

See the [setup guide](COMPATIBILITY.md) for ZIP inspection and troubleshooting.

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

## Compatibility

Script-based mods work. VI Emotes 1.0.23 now plays and switches dances correctly. Other animation-based mods can still conflict.

## For mod authors

The [Windows SDK and release files](https://github.com/fxceless/BBCVIHook/releases/tag/v0.5.9.4) include C, C++ and Rust interfaces, example plugins and archive inspection tools. Players using BBC Mod Manager already have the runtime. See [SDK and build instructions](SDK.md) and [third-party notices](THIRD-PARTY-NOTICES.txt).

## Report a problem

[Open an issue](https://github.com/fxceless/BBCVIHook/issues) with your game build, launcher, BBC Mods version, mod version, the action you tried and what happened. Include the relevant log lines after removing personal paths and account information. Keep game files, third-party archives and saves out of reports.
