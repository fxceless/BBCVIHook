#include "bbcvi.h"

static const BbcviApi *host;
static int calls;
static int32_t start(const BbcviApi *api) {
    host = api;
    if (api->abi != 1 || api->size < sizeof(*api)) return -1;
    return api->invoke(BBCVI_GET_GAME_TIMER, NULL, 0, 0, NULL) == BBCVI_OUTSIDE_TICK ? 0 : -1;
}

BBCVI_EXPORT int32_t outside(void) {
    return host->invoke(BBCVI_GET_FRAME_COUNT, NULL, 0, 0, NULL);
}

#define REQUIRE(expr) if (!(expr)) { api->log("Probe failed " #expr); return BBCVI_STOP; }
static uint32_t tick(const BbcviApi *api, uint32_t frame, uint64_t now) {
    const uint64_t raw = 0x73E518F7444ED924ULL;
    const uint64_t args[] = {123, 456};
    BbcviResult result;
    (void)now;
    REQUIRE(frame != 0);
    REQUIRE(api->has_native(BBCVI_GET_GAME_TIMER));
    REQUIRE(!api->has_native(0));
    REQUIRE(api->invoke(0, NULL, 0, 0, NULL) == BBCVI_UNKNOWN_NATIVE);
    const uint64_t restore = 0x32F9620FEFF5CD24ULL;
    uint32_t first=0, second=0;
    uint64_t outputs[]={(uintptr_t)&first,(uintptr_t)&second};
    REQUIRE(api->invoke(restore,NULL,0,BBCVI_RAW,NULL)==BBCVI_BAD_ARITY);
    REQUIRE(api->invoke(restore,outputs,1,BBCVI_RAW,NULL)==BBCVI_BAD_ARITY);
    REQUIRE(api->invoke(restore,outputs,2,BBCVI_RAW,&result)==BBCVI_OK);
    REQUIRE(first==17 && second==23 && result.words[0]==1);
    outputs[0]=0;
    REQUIRE(api->invoke(restore,outputs,2,BBCVI_RAW,NULL)==BBCVI_BAD_ARGUMENT);
    outputs[0]=(uintptr_t)&first;outputs[1]=0;
    REQUIRE(api->invoke(restore,outputs,2,BBCVI_RAW,NULL)==BBCVI_BAD_ARGUMENT);
    REQUIRE(api->invoke(BBCVI_GET_GAME_TIMER, args, 65, 0, NULL) == BBCVI_BAD_ARGUMENT);
    REQUIRE(api->invoke(BBCVI_GET_GAME_TIMER, NULL, 1, 0, NULL) == BBCVI_BAD_ARGUMENT);
    REQUIRE(api->invoke(BBCVI_GET_GAME_TIMER, args, 1, BBCVI_RAW, NULL) == BBCVI_BAD_ARITY);
    REQUIRE(api->invoke(BBCVI_GET_GAME_TIMER, NULL, 0, 2, NULL) == BBCVI_BAD_ARGUMENT);
    REQUIRE(api->invoke(BBCVI_GET_UNSCALED_GAME_TIMER, NULL, 0, 0, NULL) == BBCVI_UNAVAILABLE);
    REQUIRE(api->invoke(BBCVI_GET_PED_GROUP_INDEX, args, 2, 0, &result) == BBCVI_OK);
    REQUIRE(result.words[0] == 456 && result.words[1] == 123 && !result.words[2]);
    REQUIRE(api->invoke(raw, args, 1, 0, NULL) == BBCVI_NEEDS_RAW);
    REQUIRE(api->invoke(raw, args, 1, BBCVI_RAW, &result) == BBCVI_OK && result.words[0] == 123);
    REQUIRE(api->find_service("example.frameclock", 1, sizeof(void *)));
    REQUIRE(!api->find_service("example.frameclock", 2, sizeof(void *)));
    REQUIRE(!api->find_service("example.frameclock", 1, 100));
    REQUIRE(!api->find_service("absent", 1, 1));
    REQUIRE(api->loaded("Probe.dll") && !api->loaded("../Probe.dll"));
    api->log("Probe passed");
    return ++calls == 2 ? BBCVI_STOP : 100;
}

BBCVI_EXPORT const BbcviPlugin *bbcvi_plugin_v1(void) {
    static const BbcviPlugin plugin = {
        sizeof(BbcviPlugin), BBCVI_ABI, "test.probe", 1, start, tick, NULL, 0, 0
    };
    return &plugin;
}
