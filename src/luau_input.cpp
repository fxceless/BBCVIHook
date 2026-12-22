// BBCVIHook's Luau input ABI. Some binary clients register their input
// provider through fixed data slots instead of a C export. Keep those fields
// inside our own aligned zero-fill storage. No client image is edited here.
#include <Windows.h>
#include <cstdint>
#include <cstring>

namespace {
using Read=SHORT(WINAPI*)(int);
using Focus=HWND(WINAPI*)();
using Process=DWORD(WINAPI*)(HWND,LPDWORD);
struct Provider {Read read; Focus focus; Process pid;};
static_assert(sizeof(Provider)==24);
alignas(64) unsigned char storage[0x157000];
Provider *tables[2]{};
constexpr uintptr_t fields[]{0x13ef00,0x156f58};
Provider defaults{};
}
#define EXPORT extern "C" __declspec(dllexport)
EXPORT bool bbc_luau_input_v1(HMODULE self) {
    if (tables[0]) return true;
    HMODULE actual{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT|GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
        reinterpret_cast<LPCWSTR>(storage),&actual) || self!=actual) return false;
    const auto start=reinterpret_cast<uintptr_t>(storage);
    const auto base=reinterpret_cast<uintptr_t>(self);
    auto win=GetModuleHandleW(L"user32.dll");
    if (!win) return false;
    defaults={reinterpret_cast<Read>(GetProcAddress(win,"GetAsyncKeyState")),
        reinterpret_cast<Focus>(GetProcAddress(win,"GetForegroundWindow")),
        reinterpret_cast<Process>(GetProcAddress(win,"GetWindowThreadProcessId"))};
    if (!defaults.read || !defaults.focus || !defaults.pid || base+fields[0]<start ||
        base+fields[1]+sizeof(Provider)>start+sizeof(storage)) return false;
    for (unsigned i=0;i<2;++i) {
        auto *field=storage+(base+fields[i]-start);
        std::memcpy(field,&defaults,sizeof defaults);
        tables[i]=reinterpret_cast<Provider *>(field);
    }
    return true;
}
// -1 delegates to the host's foreground keyboard and XInput snapshot. Read
// one requested key at a time because provider queries can consume an event.
EXPORT int bbc_luau_key_v1(int key) {
    if (key<1 || key>255) return 0;
    for (auto *field:tables) if (field) {
        const volatile Provider &table=*field;
        const auto read=table.read;
        if (!read || read==defaults.read) continue;
        const auto focus=table.focus;
        const auto pid=table.pid;
        DWORD owner{};
        if (!focus || !pid || !pid(focus(),&owner) || owner!=GetCurrentProcessId()) return 0;
        return (read(key)&0x8000)!=0;
    }
    return -1;
}
