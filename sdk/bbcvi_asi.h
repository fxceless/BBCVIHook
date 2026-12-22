#pragma once
#include "bbcvi.h"

#ifdef BBCVI_RUNTIME
#define BBCVI_IMPORT __declspec(dllexport)
#else
#define BBCVI_IMPORT __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#endif
typedef void (*BbcviMain)(void);

/* Export ScriptMain(void), or register callbacks during DLL_PROCESS_ATTACH.
   The module argument is the HMODULE received by DllMain. */
BBCVI_IMPORT bool scriptRegister(void *module, BbcviMain main_fn);
BBCVI_IMPORT void scriptUnregister(void *module);
BBCVI_IMPORT void scriptWait(uint32_t ms);
BBCVI_IMPORT const BbcviApi *bbcviGetApi(void);
BBCVI_IMPORT void nativeInit(uint64_t hash);
BBCVI_IMPORT void nativeInitRaw(uint64_t hash);
BBCVI_IMPORT void nativePush64(uint64_t slot);
BBCVI_IMPORT const uint64_t *nativeCall(void);
BBCVI_IMPORT int32_t nativeLastError(void);
#ifdef __cplusplus
}
#endif

#ifndef WAIT
#define WAIT(ms) scriptWait(ms)
#endif
