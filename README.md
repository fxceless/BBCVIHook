# BBCVIHook 0.5.9.3 · WIP

BBCVIHook runs native plugins and Luau scripts through [BBC Mods](https://github.com/fxceless/bbc-mods). It targets **Windows x64, offline single-player, game build 1.0.2.1**. The compatibility libraries come with BBCVIHook. You do not need to install VISE or ViceHook separately.

## Get started

1. Close the game. In [BBC Mod Manager](https://github.com/fxceless/bbc-mods/releases/latest), install or update **BBC Mods to 0.7.75**. Use manager 0.3.75 or newer.
2. Open **Mods → BBCVIHook** to check **Enable BBCVIHook on launch**. The hook defaults to on. Saved settings take priority. Changes take effect on the next game launch.
3. Add trusted third-party mods separately. The [setup guide](COMPATIBILITY.md) covers folder placement and importing archives. Back up saves before testing.
4. Launch normally and check `logs/bbc-mods.log` for `[BBCVIHook] v0.5.9.3 ready on 1.0.2.1`. To disable it, turn the switch off and restart.

## Compatibility

These are reports from single-player testing on VODKA with the original mod files. The tests used a development host. The integrated 0.7.75 package still needs a live gameplay pass. Results cover the listed actions only.

| Mod and version | Status | What was checked |
| --- | --- | --- |
| Kerosene 0.14.2 alpha | Working in testing | Menu opened and controls worked. Individual options still need broader testing. |
| Homestead 0.2.0 RC 25 | Working in testing | Property purchase succeeded. |
| Glove Compartment 1.2.5 | Working in testing | Wardrobe selection and glove changes worked. |
| VICEHUSTLING 1.7.1 | Working with a visual issue | Tutorials and TRAP worked. The phone sometimes looked dim. |
| VI Emotes 1.2.1 | **Custom animations broken** | Wheel and music worked. Office Chariot did not animate correctly on screen even though the pose plugin reported activity. |
| Fight Club VI 0.3.13 beta | Script and map markers working | Fight locations appeared. The test covered startup and markers. |
| Leonida Motels 0.7.2 | Separate native mod | Startup and map markers worked alongside BBCVIHook. This mod loads through VODKA directly. |

Other mods using the same interfaces may also work. [API coverage](API-COVERAGE.csv) tracks interface availability. A matching name alone cannot confirm gameplay.

## For mod authors

The [Windows SDK and release files](https://github.com/fxceless/BBCVIHook/releases/tag/v0.5.9.3-wip.1) include C, C++ and Rust interfaces, example plugins and archive inspection tools. Players using BBC Mod Manager already have the runtime. See [SDK and build instructions](SDK.md) and [third-party notices](THIRD-PARTY-NOTICES.txt).

## Report a problem

[Open an issue](https://github.com/fxceless/BBCVIHook/issues) with your game build, launcher, BBC Mods version, mod version, the action you tried and what happened. Include the relevant log lines after removing personal paths and account information. Keep game files, third-party archives and saves out of reports.
