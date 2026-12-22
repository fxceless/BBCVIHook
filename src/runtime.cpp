#include "runtime.h"
#include "asi.h"
#include "saves.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <chrono>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace hook {
namespace {
struct Script {
    BbcviPlugin mod;
    uint64_t due = 0;
    bool active = false;
    bool warned = false;
};
Host host{};
BbcviApi api{};
std::vector<Script> scripts;
std::atomic_flag busy = ATOMIC_FLAG_INIT;
std::atomic<uint32_t> last_frame{0};
thread_local bool in_tick = false;
thread_local bool in_native = false;

int arity(uint64_t id) {
    switch (id) {
#define BBCVI_NATIVE(name, hash, slots) case hash: return slots;
#include "natives.def"
#undef BBCVI_NATIVE
    default: return -1;
    }
}

bool has_native(uint64_t id) {
    const auto *entry = lookup(id);
    return entry && host.resolve(*entry);
}

int32_t invoke(uint64_t id, const uint64_t *args, uint32_t count,
               uint32_t flags, BbcviResult *out) {
    if (!in_tick || in_native) return BBCVI_OUTSIDE_TICK;
    if (count > BBCVI_MAX_ARGS || (count && !args) || flags > BBCVI_RAW)
        return BBCVI_BAD_ARGUMENT;
    const auto *entry = lookup(id);
    if (!entry) return BBCVI_UNKNOWN_NATIVE;
    // Raw calls also pass through here. An absent restore output would
    // otherwise become a null pointer in the zero-filled native slots.
    if (id==vice::restorePendingId) {
        if (count!=2) return BBCVI_BAD_ARITY;
        if (!args[0] || !args[1]) return BBCVI_BAD_ARGUMENT;
    }
    const int expected = arity(id);
    if (expected < 0 && flags != BBCVI_RAW) return BBCVI_NEEDS_RAW;
    if (expected >= 0 && count != static_cast<uint32_t>(expected)) return BBCVI_BAD_ARITY;
    const Handler fn = host.resolve(*entry);
    if (!fn) return BBCVI_UNAVAILABLE;

    // Use private storage even for void/zero-argument calls. The game's negative
    // count path is reserved for registration and must never be reached here.
    alignas(32) uint64_t slots[BBCVI_MAX_ARGS]{};
    alignas(32) uint64_t result[64]{};
    if (count) std::memcpy(slots, args, count * sizeof(*args));
    Context ctx{slots, result, static_cast<int32_t>(count), {}};
    struct NativeGuard {
        NativeGuard() { in_native = true; }
        ~NativeGuard() { in_native = false; }
    } guard;
    fn(&ctx);
    if (out) std::memcpy(out->words, result, sizeof(out->words));
    return BBCVI_OK;
}

const void *find_service(const char *id, uint32_t abi, uint32_t min_size) {
    if (!in_tick || !id || !abi || !min_size) return nullptr;
    for (const auto &s : scripts) {
        if (s.active && s.mod.service_abi == abi && s.mod.service_size >= min_size &&
            std::strcmp(id, s.mod.id) == 0) return s.mod.service;
    }
    return nullptr;
}

bool loaded(const char *name) {
    return name && *name && !std::strpbrk(name, "\\/:") && GetModuleHandleA(name);
}

bool valid(const BbcviPlugin *p) {
    if (!p || p->abi != BBCVI_ABI || p->size < sizeof(*p) || !p->tick || !p->id ||
        !*p->id || strnlen_s(p->id, 64) == 64) return false;
    if (p->id[std::strspn(p->id, "abcdefghijklmnopqrstuvwxyz0123456789._-")]) return false;
    return p->service ? (p->service_abi && p->service_size)
                      : (!p->service_abi && !p->service_size);
}

void discover(const fs::path &path) {
    const auto name = path.filename().u8string();
    // Keep modules resident. The BBC settings callbacks live until process exit.
    HMODULE dll = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!dll) {
        const DWORD code = GetLastError();
        log(("Load failed for " + name + " (Windows error " + std::to_string(code) + ")").c_str());
        return;
    }
    const auto query = reinterpret_cast<BbcviQuery>(GetProcAddress(dll, "bbcvi_plugin_v1"));
    if (!query) {
        log(("Missing bbcvi_plugin_v1 in " + name).c_str());
        return;
    }
    const BbcviPlugin *p = query();
    if (!valid(p)) {
        log(("Incompatible plugin descriptor in " + name).c_str());
        return;
    }
    for (const auto &s : scripts) {
        if (std::strcmp(s.mod.id, p->id) == 0) {
            log(("Duplicate id " + std::string(p->id) + " in " + name).c_str());
            return;
        }
    }
    scripts.push_back({*p});
}

void tick(Script &s, uint32_t frame, uint64_t now) {
    uint32_t delay = BBCVI_STOP;
    const auto started = std::chrono::steady_clock::now();
    in_tick = true;
    try {
        delay = s.mod.tick(&api, frame, now);
    } catch (...) {
        log(("Exception in " + std::string(s.mod.id)).c_str());
    }
    in_tick = false;
    if (!s.warned && std::chrono::steady_clock::now() - started > std::chrono::milliseconds(8)) {
        s.warned = true;
        log(("Tick exceeded 8 ms in " + std::string(s.mod.id)).c_str());
    }
    if (delay == BBCVI_STOP) {
        s.active = false;
        log(("Stopped " + std::string(s.mod.id)).c_str());
    } else {
        s.due = now + delay;
    }
}
}

void log(const char *message) {
    if (!message) return;
    std::string line = "[BBCVIHook] ";
    line += message;
    if (host.write) host.write(reinterpret_cast<const uint8_t *>(line.data()), line.size());
    else OutputDebugStringA(line.c_str());
}

void connect(Host services) {
    host = services;
    api = {sizeof(BbcviApi), BBCVI_ABI, log, has_native, invoke, find_service, loaded,
           host.add_switch, host.add_choice, host.label};
}

bool asi::running() { return in_tick && !in_native; }
bool asi::plugin_native() { return in_native; }

void load(const fs::path &directory, uintptr_t image, uint32_t tls_index) {
    std::vector<fs::path> files;
    std::error_code ec;
    if (!fs::is_directory(directory, ec)) {
        log("No script directory at mods/BBCVIHook");
        return;
    }
    try { asi::load_bridge(directory, &api, image, tls_index); }
    catch (...) { log("Could not initialize optional compatibility directory"); }
    for (const auto &item : fs::directory_iterator(directory)) {
        if (!_wcsicmp(item.path().filename().c_str(), L"ViceHook.dll")) continue;
        const auto ext = item.path().extension().wstring();
        if (item.is_regular_file(ec) && !item.is_symlink(ec) &&
            (!_wcsicmp(ext.c_str(), L".dll") || !_wcsicmp(ext.c_str(), L".asi")))
            files.push_back(item.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto &path : files) {
        try {
            if (!_wcsicmp(path.extension().c_str(), L".asi")) asi::discover(path);
            else discover(path);
        }
        catch (...) { log(("Error querying " + path.filename().u8string()).c_str()); }
    }
    for (auto &s : scripts) {
        try { s.active = !s.mod.start || s.mod.start(&api) == BBCVI_OK; }
        catch (...) { s.active = false; }
        log(((s.active ? "Started " : "Declined ") + std::string(s.mod.id) +
             " v" + std::to_string(s.mod.version)).c_str());
    }
    if (files.empty()) log("No native BBC scripts in the root script folder");
}

void pump(uint32_t frame, uint64_t now) {
    if (!frame || frame == last_frame.load(std::memory_order_relaxed) ||
        busy.test_and_set(std::memory_order_acquire)) return;
    struct Release {
        ~Release() {
            in_tick = false;
            busy.clear(std::memory_order_release);
        }
    } release;
    if (frame == last_frame.load(std::memory_order_relaxed) || !host.eligible()) return;
    last_frame.store(frame, std::memory_order_relaxed);
    for (auto &s : scripts) {
        if (s.active && now >= s.due) tick(s, frame, now);
    }
    in_tick = true;
    asi::begin_frame();
    asi::dispatch(&api, now);
    asi::finish_frame();
    in_tick = false;
}
}
