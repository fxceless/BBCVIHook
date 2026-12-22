# BBCVIHook SDK and mod setup

## Import a collection

Run the tools with Python 3 and pefile installed. These commands inspect ZIPs and prepare a new staging directory. They do not launch a mod or modify the active installation.

```powershell
python tools/import_mod.py C:/Mods/Downloads --dry-run
python tools/import_mod.py C:/Mods/Downloads --output C:/Mods/Review
```

Review `compatibility.json` and the original mod instructions before merging the staged `mods` folder. The report groups missing imports and possible gaps across all packages. Each package’s `runtime_checks` list flags features that may need extra data or a host service. It cannot detect every dynamically constructed name, engine conflict or optional API. Duplicate plugin names, conflicting destinations and unsafe paths block the batch. Use `--skip-blocked` to stage only packages without detected errors. Keep original downloads and their licenses. The kit contains no third-party gameplay mods.

## Script compatibility preview

BBCVIHook exposes all 306 x64 exports and 261 Luau functions checked in the pinned inventories, along with script plugin tables through ABI 1.10. Some operations have limited runtime support. It supports per-plugin callbacks, deferred events, cooperative scripts, input, native calls, a HUD and script storage. Each script can supply its own modules under `scripts/lib`. Bundled prompt and list helpers are fallbacks. Read `mods/BBCVIHook/vise.log` for script messages and `logs/bbc-mods.log` for overlay and loader diagnostics.

ASI plugins, C ABI clients and Luau scripts share an event queue. ASI and Luau sends are deferred. Lua supports `events.on`, `events.off`, and `events.emit`. Storage supports get, set, remove, keys and clear. A replacement script must initialize and commit its writes before its previous VM unloads. A reload clears pending messages. The phone service can watch 16 distinct Select controls and routes each press to a single owner.

With the matching host, `vise.gameui.notice` posts text notifications to the game feed. Tips, toasts, banners, large notices and cards use the same stock text layout. Pictures are omitted. Choice dialogs support one to three answers. `hud_poll` returns the selected one-based index once, and `cancel` dismisses a script's own notice. Feed interaction is available during script frames.

Use windowed or borderless mode for the Windows overlay. Registered apps can appear on the native phone with a shared fallback icon. A numbered shortcut remains available if the native tile cannot be inserted. Press a number with the phone out, or O or controller Y for the first app. The matching host supports up to 16 script contacts with default portraits and up to eight direct pause entries. Calls use a BBC-drawn card. Additional pause entries can use the Script apps group in Mod Settings. Wallpaper changes require the game phone model. The native map can show up to seven custom rows when space permits. The BBC legend handles additional categories and nested groups. Use Ctrl + Page Up or Ctrl + Page Down to filter custom markers and Ctrl + Home to restore all. Use a separate single-player save for testing.

The optional `mods/BBCVIHook/BBCVIHook.ini` keys `console` and `reload` under `[keys]` accept decimal Windows virtual-key numbers. Both default to zero. Check existing BBC bindings before assigning F4, F5 or F10. The console key shows diagnostics. A reload restarts Luau and cooperative native clients. Restart the game after replacing native files.

A build-specific `mods/BBCVIHook/interfaces.json` can supply typed interface aliases. The file has a `build` string of `1.0.2.1` and an `entries` array. Each entry contains `interface_type_id` and `method_slot` as unsigned integers or hexadecimal strings, and `hash` as a hexadecimal native ID or canonical native name. Duplicate pairs, missing natives and a mismatched build reject the table. The adapter also reads `mods/BBCVIHook/profiles/natives.1.0.2.1.json` with schema `vise.native_map.v1`. Names and typed slots can alias known game natives. Unsupported entries without a known target report a missing binding. Conflicts or a mismatched build reject the imported map. No speculative game slot mappings are bundled.

## Write a script

Use the C ABI in `sdk/bbcvi.h`, C++ helpers in `sdk/bbcvi.hpp`, or Rust bindings in `sdk/bbcvi.rs`. Start with `examples/FrameClock.cpp` or `examples/RustClock.rs`. Run `examples\build.cmd` in a Visual Studio 2022 x64 Native Tools prompt. The Rust sample also needs a Rust 2024 compiler for x86_64-pc-windows-msvc. Descriptor DLLs receive a function table directly and need no import library. Link ASIs with the supplied `sdk/BBCVIHook.lib`.

This minimal C++ script waits for a player, reads the VI player reference, logs once, then retires.

```cpp
#include "bbcvi.hpp"

static uint32_t tick(const BbcviApi *api, uint32_t, uint64_t) {
    bbcvi::Ref16 ped{};
    if (bbcvi::Natives{api}.player_ped(ped) != BBCVI_OK || !ped) return 250;
    api->log("Player available");
    return BBCVI_STOP;
}

extern "C" BBCVI_EXPORT const BbcviPlugin *bbcvi_plugin_v1() {
    static const BbcviPlugin script{
        sizeof(BbcviPlugin), BBCVI_ABI, "myteam.playercheck", 1,
        nullptr, tick, nullptr, 0, 0
    };
    return &script;
}
```

### ASI scripts

Build an x64 DLL with the `.asi` extension. Include `bbcvi_asi.h`, link `BBCVIHook.lib` and export a C function named `ScriptMain`. The example in `examples/ClockASI.cpp` is a complete project in one source file.

```cpp
#include "bbcvi_asi.h"

extern "C" BBCVI_EXPORT void ScriptMain() {
    for (;;) {
        nativeInit(BBCVI_GET_GAME_TIMER);
        const uint64_t *result = nativeCall();
        if (!result) return;
        const uint32_t ms = static_cast<uint32_t>(*result);
        if (ms > 0) {
            bbcviGetApi()->log("Game timer is running");
            return;
        }
        WAIT(250);
    }
}
```

- For several scripts in one ASI, call `scriptRegister(module, fn)` during `DLL_PROCESS_ATTACH` for each distinct entry, up to 16 per file. Registration wins over an exported ScriptMain. Keep game work outside DllMain. Calling `scriptUnregister(module)` from a running script retires that module's tasks at the next yield or return. Prefer returning normally so local destructors run.
- `WAIT(0)` yields until the next eligible frame. `WAIT(ms)` and `scriptWait(ms)` retain local variables and release control to the other scripts. Always yield inside a loop. Avoid holding locks, pointers into game memory, thread-local references, or active native handles across a yield. A later frame can run on another script thread.
- Use `nativeInit(id)`, then `nativePush64(slot)` for each slot and `nativeCall()` to dispatch. Each script has its own builder. Results are valid until the next call in that script. Check for null and read `nativeLastError()`. `nativeInitRaw(id)` opts into the same raw rules as a DLL. The VM uses VI slot layouts. The C++ helpers also work with `bbcvi::Natives{bbcviGetApi()}` inside an ASI script.
- The scheduler runs descriptor ticks first, then ASIs in filename and registration order. An uncaught C++ exception retires the affected script. A first tick or resume exceeding 8 ms logs a warning after control returns. The scheduler is cooperative. A script that never yields can freeze the game, and access violations or process aborts can still terminate it.

### DLL lifecycle and compatibility

- Export `bbcvi_plugin_v1` with C linkage and return an immutable, process-lifetime descriptor. Use a unique ID of 1–63 lowercase letters, digits, dots, underscores or hyphens. Every script needs a tick function. Keep DLL initialization minimal.
- Files load in ascending filename order. The first valid descriptor reserves its ID. Duplicates and incompatible descriptors are skipped and logged. All descriptors are collected before the optional `start(api)` callbacks run. Return zero to start or a nonzero value to decline.
- Register switches and choices in `start` using unique keys such as `myteam.playercheck.enabled`. BBC handles the pause menu and `mods.ini`. A saved value can call the setter immediately. Keep getters and setters thread-safe and pass changes to your tick. They remain registered even when the script stops. Labels use UTF-8 and a byte length. Pass a null label to clear it.
- `tick(api, frame, now_ms)` runs at most once per eligible game frame, while the native lock is held and a player pointer and script handler are present. The active game script can change between ticks. Avoid resources tied to a specific script owner unless you manage that lifetime. Skip blocking I/O, sleeping, long loops and waiting on other threads.
- Return `0` for the next eligible frame, a delay in real milliseconds to yield, or `BBCVI_STOP` to stop permanently until restart. Keep your own state between ticks. The frame argument comes from the engine. The timer natives can reflect other mods' pause adjustments.
- During a tick, `api->loaded("custom_radio.dll")` checks the presence of a loaded module. It cannot tell whether a feature is enabled. For two scripts that cooperate, publish a static C function table through `service`, `service_abi` and `service_size`. The consumer requests the provider ID, exact ABI and minimum byte size via `find_service` each tick. A missing, stopped or incompatible provider returns null. Handle that case and avoid retaining the pointer. The clock examples demonstrate both paths.
- Legacy `bbc_mod_init` DLLs stay directly under `mods/`. Use only one loading path per plugin. This kit defines a VI ABI. The shared tick reduces duplicate hooks. Two scripts can still conflict if both write the same game state.

### Native calls

`api->invoke(id, slots, count, flags, out)` is synchronous and allowed only during a DLL tick or a running ASI script. No queued native calls from menu callbacks or background threads. Pass null for zero arguments or an unwanted result. Read output only on success.

The 86 named calls in `sdk/natives.csv` have checked slot counts, C constants, C++ methods and Rust bindings. They cover input, timers, coordinates, cameras, interiors, models, animation streaming, audio, particles, groups, vehicles, tasks and waypoints. See `sdk/methods.inc` and `sdk/natives.rs` for exact parameters. Use flags `0`. A slot is 64 bits. Floats use their low 32 IEEE bits. Ped, vehicle and group references use **two consecutive slots**. Treat both words as opaque. Reacquire references after loading a save or switching players. A successful dispatch does not guarantee a gameplay effect. Use `Vec4{x,y,z,0}` for a packed position. The four floats occupy two slots. Use zero for reserved fields. The named wrappers reflect static slot analysis and existing mod call sites. Some option and flag meanings remain unknown. Be especially careful with `FREEZE_ENTITY_POSITION` because the game can associate freezes with the script owner and an unfreeze from a different owner can fail.

Search `sdk/catalog.csv` to look up IDs. An observed read like `2/128` means a 128-bit read starting at slot 2. This is partial evidence from direct reads in the wrapper. Blank fields and the result-pointer column cannot establish a signature or the absence of parameters. Do not infer pointer types or invoke unknown calls from these observations alone.

The index lists 6,829 distinct VI handler IDs for this exact title. Each row of `index.inc` contains the ID, handler RVA and offset of the embedded ID. The kit places it in `sdk/` and the source tree keeps it in `src/`. The runtime checks the ID in the mapped wrapper and calls its entry so existing BBC detours can participate. `has_native` reports availability only. For the remaining IDs, pass `BBCVI_RAW` only when you have independently verified the signature, required script state, output size and pointer lifetimes. Raw mode accepts at most 64 argument slots and returns up to 16 words. It still checks named arities. A hash alone supplies no type information.

| Status | Meaning |
| --- | --- |
| 0 | Dispatched |
| -1 | Outside tick or reentrant native invocation |
| -2 | Invalid flags, missing argument array or more than 64 slots |
| -3 | Unknown ID |
| -4 | Unnamed ID requires explicit raw mode |
| -5 | Incorrect slot count for a named native |
| -6 | Target unavailable or embedded ID mismatch |

## Build the runtime from the source project

Run `build.cmd` with CMake 3.21+ and Visual Studio 2022 x64 C++ tools. It builds, runs offline tests and stages the kit under `dist/`. Rust is optional. To include the local title profile and index tests, pass `"-DTITLE_EXE:FILEPATH=C:/path/to/game_scarlett_master.exe"`. Those tests use Python 3 and a read-only image mapping. They never start the game. Use `python tools/index.py <exe>` to compare the catalog against the original build. Only `--write` regenerates the index.

The tests cover native slots, the production DLL exports, duplicate and rejected initialization, two synthetic build layouts, existing SDK plugins, and 100,000 simulated frames with ASI registration, delayed resumes, an exception and a thread change. With Capstone and pefile installed in the selected Python, the local-title test also checks argument reads and return-buffer access for the named wrappers. Gameplay effects still need live verification.

To maintain the SDK, edit `tools/signatures.txt`, run `python tools/bindings.py --write`, then `python tools/check_layouts.py <exe> --write`. The generated headers, Rust bindings and CSV files belong together. `python tools/check_hosts.py <dll> ...` checks the SDK v1 export surface of local BBC hosts without loading them. It does not check gameplay compatibility.

For another game version, review the PE identity, lock and frame fields, script entry, context ABI and each native signature. Add its own sorted catalog and a row to `src/profiles.cpp`, then verify that the BBC loader can initialize that title. The profile is selected once before plugin startup. Existing plugins refer to stable IDs, so an address-only update can ship in the runtime. The binary kit contains no launcher, BBC host DLL or game files.
