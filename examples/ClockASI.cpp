// Link BBCVIHook.lib. This ScriptMain runs once and can yield without blocking other mods.
#include "bbcvi_asi.h"
#include <cstdio>

extern "C" BBCVI_EXPORT void ScriptMain() {
    const BbcviApi *api = bbcviGetApi();
    if (!api || api->abi != BBCVI_ABI) return;

    nativeInit(BBCVI_GET_FRAME_COUNT);
    const auto *result = nativeCall();
    if (!result) return;
    const auto first = static_cast<uint32_t>(*result);
    WAIT(0);
    WAIT(250);
    nativeInit(BBCVI_GET_FRAME_COUNT);
    result = nativeCall();
    if (!result) return;
    char line[96];
    std::snprintf(line, sizeof line, "ClockASI resumed from frame %u at %u",
                  first, static_cast<uint32_t>(*result));
    api->log(line);
}
