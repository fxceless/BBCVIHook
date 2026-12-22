#include <Windows.h>
#include "bbcvi_asi.h"

static HMODULE owner;
static bool passed = false;

static void worker() {
    nativeInit(BBCVI_GET_FRAME_COUNT);
    WAIT(0);
    const auto *out = nativeCall();
    if (!out || *out != 2) return;
    nativeInit(BBCVI_GET_FRAME_COUNT);
    for (int i = 0; i <= 64; ++i) nativePush64(i);
    if (nativeCall() || nativeLastError() != BBCVI_BAD_ARGUMENT) return;
    nativeInit(0);
    if (nativeCall() || nativeLastError() != BBCVI_UNKNOWN_NATIVE) return;
    nativeInit(BBCVI_GET_FRAME_COUNT);
    nativePush64(1);
    if (nativeCall() || nativeLastError() != BBCVI_BAD_ARITY) return;
    passed = true;
}

static void survivor() {
    for (uint32_t i = 1; i <= 100000; ++i) {
        nativeInit(BBCVI_GET_FRAME_COUNT);
        const auto *ret = nativeCall();
        if (!ret || *ret != i) return;
        WAIT(0);
    }
    if (passed) bbcviGetApi()->log("long run completed");
    scriptUnregister(owner);
    WAIT(0);
    bbcviGetApi()->log("long run completed twice");
}

static void faulty() { throw 42; }

BOOL WINAPI DllMain(HMODULE dll, DWORD reason, void *) {
    if (reason == DLL_PROCESS_ATTACH) {
        owner = dll;
        return scriptRegister(dll, worker) && !scriptRegister(dll, worker) &&
               scriptRegister(dll, faulty) && scriptRegister(dll, survivor);
    }
    return TRUE;
}
