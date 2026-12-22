#ifndef BBCVI_H
#define BBCVI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BBCVI_ABI 1u
#define BBCVI_STOP UINT32_MAX
#define BBCVI_MAX_ARGS 64u
#define BBCVI_RAW 1u
#define BBCVI_EXPORT __declspec(dllexport)

enum {
    BBCVI_OK = 0, BBCVI_OUTSIDE_TICK = -1, BBCVI_BAD_ARGUMENT = -2,
    BBCVI_UNKNOWN_NATIVE = -3, BBCVI_NEEDS_RAW = -4, BBCVI_BAD_ARITY = -5,
    BBCVI_UNAVAILABLE = -6
};

typedef struct BbcviResult { uint64_t words[16]; } BbcviResult;
typedef void (*BbcviPush)(void *context, const uint8_t *text, size_t len);
typedef void (*BbcviValues)(void *context, BbcviPush push);
typedef void (*BbcviSwitch)(const char *group, const char *key, const char *label,
                           const char *help, bool (*get)(void), void (*set)(bool));
typedef void (*BbcviChoice)(const char *group, const char *key, const char *label,
                           const char *help, BbcviValues values,
                           size_t (*get)(void), void (*set)(size_t));
typedef void (*BbcviLabel)(uint32_t hash, const uint8_t *text, size_t len);

typedef struct BbcviApi {
    uint32_t size, abi;
    void (*log)(const char *utf8);
    bool (*has_native)(uint64_t hash);
    /* Only inside tick. Arguments are 64-bit slots. Flags = 0 for named calls. */
    int32_t (*invoke)(uint64_t hash, const uint64_t *args, uint32_t count,
                      uint32_t flags, BbcviResult *out);
    /* Only inside tick. Require an exact interface ABI and at least min_size bytes. */
    const void *(*find_service)(const char *id, uint32_t abi, uint32_t min_size);
    /* Query a loaded BBC or third-party DLL by basename, e.g. "custom_radio.dll". */
    bool (*loaded)(const char *dll_name);
    /* BBC SDK v1. Register settings once during start. */
    BbcviSwitch register_switch;
    BbcviChoice register_choice;
    BbcviLabel set_label;
} BbcviApi;

typedef struct BbcviPlugin {
    uint32_t size, abi;
    const char *id; /* unique lowercase ASCII, 1..63 characters [a-z0-9._-] */
    uint32_t version;
    int32_t (*start)(const BbcviApi *api); /* optional, return zero to accept */
    /* Return delay in ms, 0 for next eligible frame, BBCVI_STOP to retire. */
    uint32_t (*tick)(const BbcviApi *api, uint32_t frame, uint64_t now_ms);
    const void *service; /* optional static C function table */
    uint32_t service_abi, service_size;
} BbcviPlugin;

typedef const BbcviPlugin *(*BbcviQuery)(void);
/* Export bbcvi_plugin_v1 with the BbcviQuery signature and return a static descriptor. */

#define BBCVI_NATIVE(name, hash, slots) static const uint64_t BBCVI_##name = hash;
#include "natives.def"
#undef BBCVI_NATIVE

#ifdef __cplusplus
}
static_assert(sizeof(BbcviPlugin) == 56 && sizeof(BbcviApi) == 72, "Use the x64 ABI");
#endif
#endif
