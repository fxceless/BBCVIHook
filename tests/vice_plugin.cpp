#include <Windows.h>
#include <cstdint>
#include "bbcvi.h"

using Main = void (*)();
extern "C" {
__declspec(dllimport) void scriptRegister(HMODULE, Main);
__declspec(dllimport) void scriptWait(DWORD);
__declspec(dllimport) void nativeInit(uint64_t);
__declspec(dllimport) void nativePush64(uint64_t);
__declspec(dllimport) uint64_t *nativeCall();
__declspec(dllimport) BOOL nativeExists(uint64_t);
__declspec(dllimport) uint32_t getGameVersion();
__declspec(dllimport) void unloadHandlerRegister(HMODULE,Main);
__declspec(dllimport) BOOL setHookKey(int,int);
__declspec(dllimport) int getHookKey(int);
}
namespace {
int phase,starts,stops;
HMODULE owner;
void stop() {++stops;}
void check() {
    if (!nativeExists(BBCVI_GET_FRAME_COUNT) || nativeExists(0) || getGameVersion() != 0x6AF783D4) return;
    nativeInit(BBCVI_GET_FRAME_COUNT);
    if (nativeCall()[0] != 1) return;
    if (!setHookKey(1,VK_F9) || setHookKey(0,VK_F9) || setHookKey(0,VK_F5) || getHookKey(1)!=VK_F9) return;
    phase = 1;
    scriptWait(10);
    nativeInit(0);
    nativePush64(123);
    if (nativeCall()[0]) return;
    nativeInit(BBCVI_GET_FRAME_COUNT);
    if (nativeCall()[0] == 3) ++phase;
}
}
extern "C" __declspec(dllexport) int progress() { return phase; }
extern "C" __declspec(dllexport) void ViceHookOnLoad() {++starts;unloadHandlerRegister(owner,stop);}
extern "C" __declspec(dllexport) int cycles() {return 1000*starts+stops;}
BOOL WINAPI DllMain(HMODULE m, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {owner=m;scriptRegister(m, check);}
    return TRUE;
}
