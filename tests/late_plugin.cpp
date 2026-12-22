#include <Windows.h>
#include <cstdint>
static HMODULE self;
static int phase;
static void run() {
    ++phase;
    auto wait = reinterpret_cast<void (*)(DWORD)>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "scriptWait"));
    if (wait) wait(0);
    ++phase;
}
extern "C" __declspec(dllexport) int progress() { return phase; }
extern "C" __declspec(dllexport) void registration(bool enable) {
    auto dll = GetModuleHandleW(L"ViceHook.dll");
    if (enable) {
        auto reg = reinterpret_cast<void (*)(HMODULE, void (*)())>(GetProcAddress(dll, "scriptRegister"));
        if (reg) { reg(self, run); reg(self, run); }
    } else {
        reinterpret_cast<void (*)(HMODULE)>(GetProcAddress(dll, "scriptUnregister"))(self);
    }
}
BOOL WINAPI DllMain(HMODULE m, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) self = m;
    return TRUE;
}
