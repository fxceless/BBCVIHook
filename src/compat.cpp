#include "asi.h"
#include "profiles.h"
#include "vice.h"
#define BBCVI_RUNTIME
#include "bbcvi_asi.h"
#include <Windows.h>
#include <algorithm>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace hook::asi {
namespace {
vice::Frame start_frame, end_frame;
}
void begin_frame() {
    if (start_frame) start_frame();
}
void finish_frame() {
    if (end_frame) end_frame();
}

void load_bridge(const fs::path &directory, const BbcviApi *api, uintptr_t base, uint32_t tls_index) {
    const auto bridge = directory / L"compat" / L"ViceHook.dll";
    const auto mods = directory.parent_path();
    const auto plugins = directory / L"vice";
    if (!fs::is_regular_file(bridge) || fs::is_symlink(bridge)) {
        if (fs::is_directory(plugins)) log("Install the BBC compatibility DLL to enable the vice folder");
        return;
    }
    if (GetModuleHandleW(L"ViceHook.dll") || GetModuleHandleW(L"vise_core.dll") ||
        fs::exists(mods / L"ViceHook.dll") || fs::exists(directory / L"ViceHook.dll") ||
        fs::exists(mods.parent_path() / L"ViceHook.dll") ||
        fs::exists(mods.parent_path() / L"bin" / L"ViceHook.dll") ||
        fs::exists(mods.parent_path() / L"bin" / L"mods" / L"ViceHook.dll")) {
        log("Conflicting loader detected, skipping BBC ViceHook compatibility");
        return;
    }
    const auto lib = LoadLibraryExW(bridge.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto bind = lib ? reinterpret_cast<vice::Bind>(GetProcAddress(lib, "bbc_vice_bind_v1")) : nullptr;
    const auto flush = lib ? reinterpret_cast<vice::Frame>(GetProcAddress(lib, "bbc_vice_frame_v1")) : nullptr;
    const auto start = lib ? reinterpret_cast<vice::Frame>(GetProcAddress(lib, "bbc_vice_start_v1")) : nullptr;
    const auto &profile = active_profile();
    const vice::Host host{sizeof(vice::Host), api, schedule, scriptWait, nativeInitRaw,
        nativePush64, nativeCall, bbcviGetApi, base, profile.image_size, profile.stamp,
        tls_index, static_cast<uint32_t>(profile.count),plugin_native};
    if (!bind || !start || !flush || !bind(&host, directory.c_str())) {
        log("BBC ViceHook compatibility initialization failed, check the kit version");
        if (lib) FreeLibrary(lib);
        return;
    }
    start_frame = start;
    end_frame = flush;
    log("BBC ViceHook compatibility enabled (partial Windows ABI)");
    if (!fs::is_directory(plugins)) return;
    std::vector<fs::path> candidates;
    for (const auto &item : fs::directory_iterator(plugins)) {
        const auto &path = item.path();
        const auto ext = path.extension().wstring();
        if (!item.is_regular_file() || item.is_symlink() ||
            (_wcsicmp(ext.c_str(), L".dll") && _wcsicmp(ext.c_str(), L".asi"))) continue;
        candidates.push_back(path);
    }
    std::sort(candidates.begin(), candidates.end());
    using Report=void(*)(const char*,uint32_t);
    auto report=reinterpret_cast<Report>(GetProcAddress(lib,"bbc_vice_result_v1"));
    record_time=reinterpret_cast<Cost>(GetProcAddress(lib,"bbc_vice_cost_v1"));
    using Check=BOOL(*)(const wchar_t*);
    auto check=reinterpret_cast<Check>(GetProcAddress(lib,"bbc_vice_check_v1"));
    for (const auto &path : candidates) {
        auto name = path.filename();
        if (GetModuleHandleW(name.c_str()) || fs::exists(mods / name) ||
            fs::exists(directory / name) || fs::exists(mods.parent_path() / L"bin" / L"mods" / name)) {
            log(("Skipped duplicate plugin " + name.u8string()).c_str());
            continue;
        }
        if (check && !check(path.c_str())) {
            if (report) report(name.u8string().c_str(),0x20564802u);
            continue;
        }
        HMODULE plugin = LoadLibraryExW(path.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!plugin) {
            const auto code = GetLastError();
            if (report) report(name.u8string().c_str(),code);
            log(("Vice plugin load failed for " + name.u8string() + " (Windows error " +
                 std::to_string(code) + "), check dependencies with modcheck.py").c_str());
            continue;
        }
        // Registration may arrive later from a worker, even for a DllMain-only DLL.
        const auto init = reinterpret_cast<vice::Entry>(GetProcAddress(plugin, "ViceHookOnLoad"));
        if (init) {
            try { init(); }
            catch (...) {
                schedule(plugin,nullptr);
                if (report) report(name.u8string().c_str(),ERROR_DLL_INIT_FAILED);
                log("Exception in ViceHookOnLoad");
                continue;
            }
        }
        using Loaded=void(*)(HMODULE,vice::Entry);
        auto loaded=reinterpret_cast<Loaded>(GetProcAddress(lib,"bbc_vice_loaded_v1"));
        if (loaded) loaded(plugin,init);
        if (report) report(name.u8string().c_str(),0);
        log(("Loaded Vice plugin " + name.u8string()).c_str());
    }
}
}
