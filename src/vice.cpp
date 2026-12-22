#include "vice.h"
#include "environment.h"
#include "driving.h"
#include "script_api.h"
#include "shops.h"
#include "screen.h"
#include "assets.h"
#include "saves.h"
#include "story.h"
#include "appearance.h"
#include "clothes.h"
#include "panels.h"
#include "settings.h"
#include <Windows.h>
#include <atomic>
#include <cstring>

namespace vice { Host host{}; }
extern "C" void layerEnd();
using namespace vice;
#define EXPORT extern "C" __declspec(dllexport)

EXPORT bool bbc_vice_bind_v1(const Host *source, const wchar_t *directory) {
    if (host.api || !source || source->size != sizeof(Host) || !source->api ||
        source->api->abi != BBCVI_ABI || !source->schedule || !source->wait ||
        !source->begin || !source->push || !source->call || !source->current) return false;
    if(host.image && source->image && host.image!=source->image)return false;
    auto supplied=host;
    host = *source;
    if(supplied.image && !host.image){host.image=supplied.image;host.image_size=supplied.image_size;host.stamp=supplied.stamp;}
    if (directory) {
        init_saves();
        packages::connect_reader();
        try { init_settings(directory); scripts::load_parts(directory); scripts::register_hosts(directory); }
        catch (...) { host.api->log("Failed to initialize companion plugins or scripts"); }
    }
    return true;
}
EXPORT void bbc_vice_start_v1() {
    static const bool sealed=(scripts::seal_routes(),true);
    (void)sealed;
    begin_lifecycle();
    update_saves();
    story::tick();
    appearance::tick();
    clothes::tick();
    shops::tick();
    screen::frame();
    driving::tick(false);
    collect_spawns();
    refresh_wheel(false);
    collect_tags();
    update_markers(false);
    update_audio();
    if (host.image) poll_input();
    render_panels();
    scripts::poll_pause();
    scripts::sidebar_poll();
    scripts::poll_settings();
}
EXPORT void bbc_vice_frame_v1() {
    plugin_frame_costs();
    layerEnd();
    flush_saves();
    screen::legend();
    environment::frame();
    end_lifecycle();
    block_controls();
    if (host.image) paint_frame();
}

EXPORT void scriptRegister(HMODULE mod, Entry fn) {
    if (host.schedule && fn) host.schedule(mod, fn);
}
EXPORT void scriptRegisterAdditionalThread(HMODULE mod, Entry fn) { scriptRegister(mod, fn); }
EXPORT void scriptUnregister(HMODULE mod) {
    if (host.schedule) host.schedule(mod, nullptr);
}
EXPORT void scriptWait(DWORD ms) {
    if (host.wait && !in_event() && !in_menu_callback()) { layerEnd(); host.wait(ms); }
}
EXPORT void nativeInit(uint64_t id) { if (host.begin) host.begin(id); }
EXPORT void nativePush64(uint64_t arg) { if (host.push) host.push(arg); }
EXPORT uint64_t *nativeCall() {
    // Some clients dereference even on failure. Always supply 16 clean cells.
    if (host.call) {
        if (const auto *words = host.call()) return const_cast<uint64_t *>(words);
    }
    thread_local uint64_t empty[16];
    std::memset(empty, 0, sizeof empty);
    return empty;
}
EXPORT BOOL nativeExists(uint64_t id) { return host.api && host.api->has_native(id); }
EXPORT void logLine(const char *line) { if (host.api && line) host.api->log(line); }
EXPORT void *getGameBase() { return reinterpret_cast<void *>(host.image); }
EXPORT uint32_t getGameVersion() { return host.stamp; }
EXPORT int getNativeCount() { return static_cast<int>(host.native_count); }
EXPORT uint32_t getHookVersion() { return 0x000509; } // BBCVIHook compatibility build.
