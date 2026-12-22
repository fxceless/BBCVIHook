// Read-only sample. Also publishes a small optional API for RustClock.dll.
#include "bbcvi.hpp"
#include <atomic>
#include <cstdio>

namespace {
std::atomic<bool> enabled{true};
std::atomic<bool> report{true};
uint32_t latest_ms;
bool valid;

bool get_enabled() { return enabled.load(); }
void set_enabled(bool value) {
    enabled.store(value);
    report.store(true);
}

bool read_clock(uint32_t *out) {
    if (!out || !enabled.load() || !valid) return false;
    *out = latest_ms;
    return true;
}
struct ClockV1 { bool (*read_ms)(uint32_t *); };
const ClockV1 clock_v1{read_clock};

int32_t start(const BbcviApi *api) {
    if (api->abi != BBCVI_ABI || api->size < sizeof(BbcviApi) ||
        !api->has_native(BBCVI_GET_GAME_TIMER)) return -1;
    api->register_switch("BBCVIHook", "example.frameclock.enabled", "Frame Clock",
                         "Log game time on activation and share it with other scripts.",
                         get_enabled, set_enabled);
    return BBCVI_OK;
}

uint32_t tick(const BbcviApi *api, uint32_t frame, uint64_t) {
    valid = false;
    if (!enabled.load()) return 250;
    const bbcvi::Natives vi{api};
    if (vi.game_timer(latest_ms) != BBCVI_OK) return 1000;
    valid = true;
    if (report.exchange(false)) {
        char line[160];
        std::snprintf(line, sizeof line, "FrameClock active at frame %u, game time %u ms, custom_radio.dll %s",
                      frame, latest_ms, api->loaded("custom_radio.dll") ? "loaded" : "absent");
        api->log(line);
    }
    return 0;
}
}

extern "C" BBCVI_EXPORT const BbcviPlugin *bbcvi_plugin_v1() {
    static const BbcviPlugin plugin{
        sizeof(BbcviPlugin), BBCVI_ABI, "example.frameclock", 1, start, tick,
        &clock_v1, 1, sizeof(clock_v1)
    };
    return &plugin;
}
