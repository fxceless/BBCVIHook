# Installing script mods

Start with the [manager steps and compatibility table](README.md). Use one script loader per test installation. Keep the manager's bundled compatibility files together and leave third-party binaries and scripts unchanged.

**Native plugins execute code on your PC.** Only use trusted downloads. The loader does not sandbox native plugins.

## Folders

The paths below start in the launcher folder containing `mods.ini`. The manager places its own DLLs next to the matching BBC loader in the flat VODKA layout or under `bin/mods` for a nested LARP installation. Your script folders stay under the launcher root.

| Content | Destination |
| --- | --- |
| BBCVIHook SDK scripts and sample plugins | `mods/BBCVIHook/` |
| Compatible ASI scripts using the ViceHook interface | `mods/BBCVIHook/vice/` |
| Luau scripts and their own libraries and media | `mods/BBCVIHook/scripts/` |
| Native VISE-style script extensions | `mods/BBCVIHook/plugins/` |
| Independent VODKA or BBC plugins | Follow the mod's own instructions. These can run even when BBCVIHook is off. |

Keep related data folders together. Do not overwrite the manager's `compat` or `lib` directories with another runtime. Do not put a second loader in the game folder.

## Inspect ZIP archives

Download the [SDK kit](https://github.com/fxceless/BBCVIHook/releases/tag/v0.5.9.3-wip.1) and extract it outside the game. The optional Python tools require Python 3 and `pefile`. Run these from the kit folder.

```powershell
python tools/import_mod.py C:/Mods/Downloads --dry-run
python tools/import_mod.py C:/Mods/Downloads --output C:/Mods/Review
```

Use an empty output location. Review `compatibility.json` for missing dependencies, conflicts and unsupported files. Copy the reviewed `mods` tree into the launcher root with the game closed. The report cannot verify gameplay.

## Troubleshooting

- If no scripts start, confirm the switch, the game build and native mod support. Check `logs/bbc-loader.log` and `logs/bbc-mods.log`.
- If one mod crashes, close the game and move that mod and its companion files outside the script directories. Keep a copy of its data.
- If the VI Emotes wheel opens and music plays without the correct animation, this is a known issue. No third-party file edits are required.
- To turn off BBCVIHook and its scripts, disable the switch and restart. Your script files and saved data remain in place.
