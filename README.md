# BBCVIHook 0.5.9.4

BBCVIHook runs native plugins and Luau scripts through [BBC Mods](https://github.com/fxceless/bbc-mods). It targets **Windows x64, offline single-player, game build 1.0.2.1**. The compatibility libraries come with BBCVIHook. You do not need to install VISE or ViceHook separately.

## Get started

1. Close the game. In [BBC Mod Manager](https://github.com/fxceless/bbc-mods/releases/latest), install or update **BBC Mods to 0.7.76**. Use manager 0.3.76 or newer.
2. Open **Mods → BBCVIHook** to check **Enable BBCVIHook on launch**. The hook defaults to on. Saved settings take priority. Changes take effect on the next game launch.
3. Add trusted third-party mods separately. The [setup guide](COMPATIBILITY.md) covers folder placement and importing archives. Back up saves before testing.
4. Launch normally and check `logs/bbc-mods.log` for `[BBCVIHook] v0.5.9.4 ready on 1.0.2.1`. To disable it, turn the switch off and restart.

## Compatibility

Script-based mods work. VI Emotes 1.0.23 now plays and switches dances correctly. Other animation-based mods can still conflict.

## For mod authors

The [Windows SDK and release files](https://github.com/fxceless/BBCVIHook/releases/tag/v0.5.9.4) include C, C++ and Rust interfaces, example plugins and archive inspection tools. Players using BBC Mod Manager already have the runtime. See [SDK and build instructions](SDK.md) and [third-party notices](THIRD-PARTY-NOTICES.txt).

## Report a problem

[Open an issue](https://github.com/fxceless/BBCVIHook/issues) with your game build, launcher, BBC Mods version, mod version, the action you tried and what happened. Include the relevant log lines after removing personal paths and account information. Keep game files, third-party archives and saves out of reports.
