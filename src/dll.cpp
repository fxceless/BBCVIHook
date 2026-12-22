#include "title.h"
#include <Windows.h>
#include <atomic>
#include <string>

namespace {
using namespace hook;
using Detour = int32_t (*)(uintptr_t, const uint8_t *, size_t, const size_t *,
                           size_t, uintptr_t, uintptr_t *);
using Unlock = void (*)(uintptr_t);
uintptr_t base;
Unlock previous;
std::atomic_flag initialized = ATOMIC_FLAG_INIT;

std::atomic<bool> can_finalize{};
using SubscribeFrame = int32_t (*)(void (*)());
void script_frame() {
    can_finalize=false;
    const auto frame = *reinterpret_cast<volatile uint32_t *>(base + active_profile().frame);
    static std::atomic<bool> first{true};
    if (frame && first.exchange(false)) log("Received first BBC script frame");
    try { pump(frame, GetTickCount64()); }
    catch (...) { log("Failed to dispatch frame"); }
}

void unlock(uintptr_t lock) {
    // Ignore all other locks and nested native releases. The previous hook owns
    // the actual release and must run exactly once, including during recursion.
    if (lock == base + active_profile().lock && *reinterpret_cast<volatile uint32_t *>(lock + 0x10) == 1) {
        script_frame();
    }
    previous(lock);
}

std::filesystem::path script_directory() {
    wchar_t path[32768];
    const DWORD n = GetModuleFileNameW(nullptr, path, 32768);
    if (!n || n >= 32768) return {};
    auto root = std::filesystem::path(path).parent_path();
    if (_wcsicmp(root.filename().c_str(), L"bin") == 0) root = root.parent_path();
    return root / L"mods" / L"BBCVIHook";
}

void initialize(uintptr_t image, uint32_t tls_index) {
    HMODULE bbc = GetModuleHandleW(L"bbc_mods.dll");
    if (!bbc) {
        log("Missing bbc_mods.dll, SDK v1 required");
        return;
    }
    const auto version = reinterpret_cast<uint32_t (*)()>(GetProcAddress(bbc, "bbc_sdk_version"));
    if (!version || version() != 1) {
        log("Unsupported BBC SDK, expected v1");
        return;
    }
    const auto detour = reinterpret_cast<Detour>(GetProcAddress(bbc, "bbc_sdk_detour"));
    const auto subscribe = reinterpret_cast<SubscribeFrame>(GetProcAddress(bbc,"bbc_sdk_script_frame_v1"));
    Host services{
        reinterpret_cast<decltype(Host::write)>(GetProcAddress(bbc, "bbc_sdk_log")),
        reinterpret_cast<BbcviSwitch>(GetProcAddress(bbc, "bbc_sdk_register_switch")),
        reinterpret_cast<BbcviChoice>(GetProcAddress(bbc, "bbc_sdk_register_choice")),
        reinterpret_cast<BbcviLabel>(GetProcAddress(bbc, "bbc_sdk_set_dynamic_label")),
        title::resolve, title::eligible
    };
    connect(services);
    if (!services.write || !services.add_switch || !services.add_choice || !services.label || (!subscribe && !detour)) {
        log("Incomplete BBC SDK v1, skipping scripts");
        return;
    }
    if (!title::bind(image)) {
        log("Unsupported or ambiguous title build, skipping scripts");
        return;
    }
    const auto directory = script_directory();
    if (directory.empty() || !std::filesystem::is_directory(directory)) {
        log("Idle, put script DLLs in mods/BBCVIHook");
        return;
    }
    base = image;
    const auto &profile = active_profile();
    if (subscribe) {
        if (subscribe(script_frame)) {
            log("Host frame service unavailable, skipping scripts");
            return;
        }
        log("Using BBC script frame service, awaiting legacy registration");
        can_finalize=profile.stamp==0x6af783d4 && profile.image_size==0x0b06d000;
    } else {
        // Legacy SDK v1 hosts have no script callback service.
        uintptr_t next = 0;
        const int status = detour(base + profile.unlock, profile.unlock_entry.data(), profile.unlock_entry.size(),
                                  nullptr, 0, reinterpret_cast<uintptr_t>(&unlock), &next);
        if (status || !next) {
            log("BBC SDK rejected the shared script hook, skipping scripts");
            return;
        }
        previous = reinterpret_cast<Unlock>(next);
    }
    // Report any named native a title patch or another plugin has displaced.
#define BBCVI_NATIVE(name, hash, slots) \
    if (!lookup(hash) || !title::resolve(*lookup(hash))) log("Unavailable native " #name);
#include "natives.def"
#undef BBCVI_NATIVE
    log((std::string("v0.5.9.3 ready on ") + profile.name + ", ABI 1, " +
         std::to_string(profile.count) + " native IDs").c_str());
    load(directory, image, tls_index);
}
}

extern "C" __declspec(dllexport) bool bbc_frame_close_v1(uintptr_t image) {
    return base==image && can_finalize.exchange(false);
}
extern "C" __declspec(dllexport) void bbc_mod_init(uintptr_t image, uint32_t tls_index) {
    if (initialized.test_and_set()) return;
    try { initialize(image, tls_index); }
    catch (...) { hook::log("Initialization failed, check the script directory"); }
}
