# Installing and troubleshooting mods

Start with the [BBC Mod Manager setup](README.md#get-started) and [folder guide](README.md#where-to-put-your-mods). Close the game before changing files. Native plugins can run code on your PC. Only install mods you trust.

## Match your download

Open the mod’s download page and look for **Requirements** or **Installation**. Check any `README` or `INSTALL` file inside the download. “Requires ViceHook” and “works with or without ViceHook” mean different things. Homestead works either way, so it goes in `mods\`.

| What you see | What to do |
| --- | --- |
| A `.zip`, `.7z` or `.rar` file | Extract it to a temporary folder. If **Extract All** is unavailable, use an archive tool that supports the format. Open any folder named after the mod or its version. |
| Another ZIP inside | Read the included instructions. If it offers separate versions, extract just the one for your launcher. Keep any archives the mod uses as data intact. |
| A `mods\BBCVIHook\` folder already laid out | Open that folder in the download. Copy its mod files and subfolders into the existing `mods\BBCVIHook\` in your launcher. Keep the manager’s `compat` and `lib` folders intact. |
| Only a `mods` folder | Open it and [identify the mod inside](README.md#where-to-put-your-mods). Kerosene’s ZIP has a `mods` folder, but `Kerosene.asi` goes in `mods\BBCVIHook\vice\`. |
| `bin\plugins` and `bin\scripts` in a VISE download | Open the downloaded `bin`. Copy `plugins` and `scripts` into `mods\BBCVIHook\`. Leave the launcher’s `bin` folder alone. |
| A loose `.dll` or `.asi` with no instructions | Check the author’s requirements before copying. If they’re missing, ask which loader it needs or [inspect the ZIP](#inspect-zip-archives). Keep one copy of each plugin. |
| Several DLLs, or files for more than one loader | Check which files are required together and which are alternate versions. Keep helper DLLs with the plugin that uses them. Choose one version for your setup. |
| A standalone `.asi` specifically for VODKA’s **Native mods** | Follow the author’s VODKA instructions. Put it in `mods\` beside `vodka.exe` and enable it in the launcher. [ViceHook and VISE plugins](README.md#where-to-put-your-mods) have their own folders. |
| A `.ini` or `.json` file, pictures or sounds | Keep these with the mod in the same relative folders. For a preset or add-on, install the required mod first and use its import instructions. |
| An installer or source code | Look for the full Windows download under **Releases → Assets**. Skip installers that would add a second copy of VISE or ViceHook. |
| An update or hotfix | Install the full version the author lists first. For example, the VI Emotes 2.0.1 hotfix has just three files. The animations and sounds come from the full download. |
| `.lua`, a game archive such as `.rpf`, or a mod requiring **ScriptHook VI** | Check the author’s requirements. BBCVIHook looks for `.luau` scripts. Renaming a file won’t convert it. ScriptHook VI and game archives have separate installation instructions. |

## Folders

In BBC Mod Manager, select **Mods → BBCVIHook → Open launcher folder**. You should see `mods.ini` with either `vodka.exe` or a `bin` folder. The example shows where each mod goes. Only add the mods you want.

```text
Launcher folder/
├── vodka.exe                     (VODKA)
├── bin/                          (LARP)
├── mods.ini
├── logs/
└── mods/
    ├── homestead.dll
    ├── Homestead/
    ├── Motels.dll
    ├── fight_club.dll
    ├── FightClub/
    └── BBCVIHook/
        ├── FrameClock.dll
        ├── ClockASI.asi
        ├── vice/
        │   ├── Kerosene.asi
        │   ├── Kerosene/
        │   ├── Gloves.asi
        │   └── GlovesUI/
        ├── plugins/
        │   ├── drug-inv.asi
        │   ├── vi-emotes-pose.asi
        │   └── vi-emotes-pose.ini
        └── scripts/
            ├── drug_dealer.luau
            ├── drug_sounds/
            ├── vi_emotes.luau
            ├── vi_emotes/
            └── lib/
                ├── drug_map.luau
                └── vi_emotes_list.luau
```

This example shows selected files. Keep the rest of each mod’s data too. On LARP the manager also installs some of its own DLLs in `bin\mods\`. Leave those in place.

## Check what loaded

Launch the game and enter free roam. Open the log in Notepad, press **Ctrl+F** and search for the text below. Check the latest launch. For mods with a plugin and scripts, look for **both** entries.

| Mod | File in the launcher folder | Search for |
| --- | --- | --- |
| BBCVIHook | `logs\bbc-mods.log` | `[BBCVIHook] v0.5.9.4 ready on 1.0.2.1` |
| Kerosene or Glove Compartment | `logs\bbc-mods.log` | `Loaded Vice plugin Kerosene.asi` or `Loaded Vice plugin Gloves.asi` |
| VI Emotes | `logs\bbc-mods.log` | `Registered vi-emotes-pose.asi` and `Luau started vi_emotes` |
| VICEHUSTLING | `logs\bbc-mods.log` | `Registered drug-inv.asi` and `Luau started drug_dealer` |
| SDK samples | `logs\bbc-mods.log` | `Started example.frameclock` or `Registered 1 ASI script(s) from ClockASI.asi` |
| Homestead | `mods\Homestead\homestead.log` | `loaded into process` |
| Fight Club VI | `logs\fight_club.log` | `fight_club v` |
| Leonida Motels | `mods\Motels.log` | `standalone runtime starting` |

For another Luau script, search for `Luau started` followed by the filename without `.luau`. For another standalone DLL, search `logs\bbc-loader.log` for its full filename and check the mod’s own log. A startup message confirms loading. Try the mod’s controls in game to check that it works.

## Troubleshooting

- **Nothing loads.** Check the launcher folder you actually play from, game build 1.0.2.1 and native mod support. In BBC Mod Manager, check **Mods → BBCVIHook → Enable BBCVIHook on launch**, then restart the game. If `logs\bbc-mods.log` is missing, check `logs\bbc-loader.log`.
- **One mod is missing.** Look for extra folders like `mods\mods\` or `scripts\scripts\`. Move the contents of the inner folder up one level. For `vice\Kerosene\Kerosene.asi`, move just `Kerosene.asi` up into `vice` and leave the `Kerosene` data folder intact. Check the [finished paths](#folders).
- **You see “Skipped duplicate” or an older version loads.** Check the launcher’s extra mods folder too. Move spare copies of that mod outside all mod folders. Keep the manager’s files in place.
- **You see “Conflicting loader detected”.** Check whether another installer added a separate ViceHook or VISE. Follow its uninstall instructions, then use BBC Mod Manager to restore the bundled files. Keep `mods\BBCVIHook\compat\` intact.
- **A menu opens but images, audio or animations are missing.** Recheck the full download for data folders and `scripts\lib\`. A hotfix alone may omit them. Look in `mods\BBCVIHook\vise.log` for script errors.
- **The game crashes.** Save the logs before relaunching. Move the last mod you added out of the launcher folder and try again. If the problem continues, [report it with the logs](README.md#report-a-problem).

## Update or remove a mod

1. Close the game. Back up your saves, settings and the mod’s files. Keep the original download as a file list.
2. To update, follow the author’s version instructions and replace only files belonging to that mod. To remove it, move those files and its own data folder outside the launcher. Keep shared folders like `scripts`, `plugins` and `lib`.
3. Restart and test. To turn off all BBCVIHook scripts together, uncheck **Enable BBCVIHook on launch** and restart. Standalone mods like Homestead can still run.

## Inspect ZIP archives

This optional tool is for ZIP files. You can install mods manually without Python. Download the [SDK kit](https://github.com/fxceless/BBCVIHook/releases/tag/v0.5.9.4), extract it outside the game and install Python 3 and `pefile`. Run these commands from the kit folder. Replace `C:/Mods/Downloads` with your ZIP folder.

```powershell
python tools/import_mod.py C:/Mods/Downloads --dry-run
python tools/import_mod.py C:/Mods/Downloads --output C:/Mods/Review
```

The first command prints a report. The second creates a preview in `C:/Mods/Review`. Choose a folder that **doesn’t exist yet**. Check `compatibility.json` for errors, missing dependencies and excluded files. Compare the preview with the original download for missing media. With the game closed, copy the reviewed contents of `Review\mods` into your launcher’s `mods` folder. The tool cannot verify gameplay.
