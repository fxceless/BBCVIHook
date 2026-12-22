#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <initializer_list>
extern "C" bool bbc_luau_input_v1(HMODULE);
extern "C" int bbc_luau_key_v1(int);
namespace {
int reads{};
SHORT WINAPI sample(int k) {++reads;return k==0xd3?static_cast<SHORT>(0x8000):0;}
HWND WINAPI window() {return GetDesktopWindow();}
DWORD WINAPI process(HWND,LPDWORD id) {*id=GetCurrentProcessId();return 1;}
}
int main() {
    auto mod=GetModuleHandleW(L"vise-luau.asi");
    if (!mod || bbc_luau_input_v1(nullptr) || !bbc_luau_input_v1(mod)) return 1;
    if (bbc_luau_key_v1(0xd3)!=-1 || bbc_luau_key_v1(256)!=0) return 2;
    auto user=GetModuleHandleW(L"user32.dll");
    for (uintptr_t rva:{0x13ef00u,0x156f58u}) {
        auto *record=reinterpret_cast<FARPROC *>(reinterpret_cast<uintptr_t>(mod)+rva);
        if (record[0]!=GetProcAddress(user,"GetAsyncKeyState") ||
            record[1]!=GetProcAddress(user,"GetForegroundWindow") ||
            record[2]!=GetProcAddress(user,"GetWindowThreadProcessId")) return 3;
        FARPROC copy[3]{};
        std::memcpy(copy,record,sizeof copy);
        record[1]=reinterpret_cast<FARPROC>(window);
        record[2]=reinterpret_cast<FARPROC>(process);
        record[0]=reinterpret_cast<FARPROC>(sample);
        if (bbc_luau_key_v1(0xd3)!=1 || bbc_luau_key_v1(0x51)!=0) return 4;
        std::memcpy(record,copy,sizeof copy);
        if (bbc_luau_key_v1(0xd3)!=-1) return 5;
    }
    return reads==4?0:6;
}
