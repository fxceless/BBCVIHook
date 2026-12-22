#include "script_api.h"
#include <Windows.h>
#include "controller.h"
#include <intrin.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

#define EXPORT extern "C" __declspec(dllexport)
namespace {
using Handler = void (*)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);
SRWLOCK handlers_lock = SRWLOCK_INIT;
std::array<Handler, 256> handlers{};
std::array<bool, 256> keys{};
std::array<bool, 256> pressed{};
std::atomic_uint block{};
std::atomic_uint64_t blocked[4]{};
thread_local XINPUT_GAMEPAD pad{};
thread_local bool connected{};
thread_local int last_pad{};
bool focused() {
    DWORD pid{};
    HWND window = GetForegroundWindow();
    return window && GetWindowThreadProcessId(window, &pid) && pid == GetCurrentProcessId();
}
constexpr uint32_t action(const char *s) {
    uint32_t h = 0;
    while (*s) { h += *s++; h += h << 10; h ^= h >> 6; }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}
static_assert(action("input_attack") == 0x07ce1e61u);
struct Mapping { unsigned key; uint32_t id; };
constexpr Mapping navigation[] = {
    {VK_UP, action("input_frontend_up")}, {VK_DOWN, action("input_frontend_down")},
    {VK_LEFT, action("input_frontend_left")}, {VK_RIGHT, action("input_frontend_right")},
    {VK_RETURN, action("input_frontend_accept")}, {VK_ESCAPE, action("input_frontend_cancel")},
    {VK_BACK, action("input_frontend_cancel")}, {VK_RETURN, action("input_context_a")},
    {VK_ESCAPE, action("input_context_b")}, {VK_UP, action("input_phone")},
    {VK_SPACE, action("input_jump")}, {VK_LBUTTON, action("input_attack")},
    {VK_RBUTTON, action("input_aim")}
};
}
namespace scripts {
bool key_down(unsigned key) { return key < keys.size() && keys[key]; }
bool key_pressed(unsigned key) { return key < pressed.size() && pressed[key]; }
namespace {int (*provider)(int){};}
void bind_input(const fs::path &directory) {
    const auto file=directory/"compat"/"vise-luau.asi";
    if (!fs::is_regular_file(file) || fs::is_symlink(file)) return;
    if (GetModuleHandleW(L"vise-luau.asi")) {log("Conflicting Luau input module");return;}
    auto mod=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto bind=mod ? reinterpret_cast<bool(*)(HMODULE)>(GetProcAddress(mod,"bbc_luau_input_v1")) : nullptr;
    if (bind && bind(mod)) provider=reinterpret_cast<int(*)(int)>(GetProcAddress(mod,"bbc_luau_key_v1"));
    log(provider?"BBC Luau input provider slots ready":"BBC Luau input extension unavailable");
}
bool script_key(unsigned key) {
    if (!key || key>255) return false;
    if (provider) {
        const int answer=provider(static_cast<int>(key));
        if (answer>=0) return answer!=0;
    }
    // Luau's digital input contract ends at thumb clicks. Stick direction
    // pseudo-keys overlap extension signals and must not invent a reply.
    return (key<0xd3 || key>0xda) && key_down(key);
}
}
EXPORT BOOL gameInView() { return focused(); }
EXPORT void keyboardHandlerRegister(Handler fn) {
    if (!fn) return;
    AcquireSRWLockExclusive(&handlers_lock);
    if (std::find(handlers.begin(), handlers.end(), fn) == handlers.end()) {
        auto it = std::find(handlers.begin(), handlers.end(), nullptr);
        if (it != handlers.end()) *it = fn;
    }
    ReleaseSRWLockExclusive(&handlers_lock);
}
EXPORT void keyboardHandlerUnregister(Handler fn) {
    AcquireSRWLockExclusive(&handlers_lock);
    for (auto &h : handlers) if (h == fn) h = nullptr;
    ReleaseSRWLockExclusive(&handlers_lock);
}
EXPORT BOOL getPadState(XINPUT_GAMEPAD *out) {
    if (!out) return FALSE;
    *out = vice::suppressed(_ReturnAddress()) ? XINPUT_GAMEPAD{} : pad;
    return connected;
}
EXPORT int getPadKind() {return last_pad;}
EXPORT void blockGameInput(uint32_t mask) { block.fetch_or(mask); }
EXPORT void blockGameKey(int key) {
    if (key >= 0 && key < 256) blocked[key / 64].fetch_or(1ULL << (key % 64));
}

void vice::forget_input(void *module) {
    AcquireSRWLockExclusive(&handlers_lock);
    for (auto &fn:handlers) if (fn) {
        MEMORY_BASIC_INFORMATION region{};
        if (VirtualQuery(reinterpret_cast<const void *>(fn),&region,sizeof(region)) &&
            region.AllocationBase==module) fn=nullptr;
    }
    ReleaseSRWLockExclusive(&handlers_lock);
}
void vice::poll_input() {
    AcquireSRWLockShared(&handlers_lock);
    auto snapshot = handlers;
    ReleaseSRWLockShared(&handlers_lock);
    const bool active = focused();
    pad = {};
    connected = false;
    std::array<bool, 256> state{};
    if (active) {
        for (DWORD key = 1; key < 256; ++key) state[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            XINPUT_STATE input{};
            if (XInputGetState(i, &input) != ERROR_SUCCESS) continue;
            const auto &p = input.Gamepad;
            if (!connected || p.wButtons || p.bLeftTrigger || p.bRightTrigger) pad = p;
            connected = true;
            last_pad=1;
        }
        map_pad(state,pad);
    }
    for (DWORD k = 1; k < 256; ++k) {
        pressed[k]=state[k] && !keys[k];
        if (state[k] == keys[k] || hook_input(k,state[k])) continue;
        const auto scan = MapVirtualKeyW(k, MAPVK_VK_TO_VSC_EX);
        for (auto fn : snapshot) if (fn && (!state[k] || !suppressed(reinterpret_cast<void*>(fn)))) {
            LARGE_INTEGER start{};
            QueryPerformanceCounter(&start);
            try { fn(k, 1, static_cast<BYTE>(scan), scan >= 256, state[VK_MENU], keys[k], !state[k]); }
            catch (...) { keyboardHandlerUnregister(fn); host.api->log("Removed failed keyboard callback"); }
            charge_callback(reinterpret_cast<const void*>(fn),start.QuadPart);
        }
    }
    keys = state;
}

void vice::block_controls() {
    const auto mask = block.exchange(0) | owned_input();
    uint64_t one[4]{};
    for (int i = 0; i < 4; ++i) one[i] = blocked[i].exchange(0);
    // Restrict only in-game actions, never Windows input or the user's other apps.
    for (const auto &m : navigation) {
        const uint32_t device = m.key <= VK_RBUTTON ? 12u : (m.key == VK_SPACE ? 1u : 3u);
        if (!(mask & device) && !(one[m.key / 64] & (1ULL << (m.key % 64)))) continue;
        const uint64_t args[] = {0, m.id, 1};
        host.api->invoke(BBCVI_DISABLE_CONTROL_ACTION, args, 3, 0, nullptr);
    }
    pad = {};
    connected = false;
}
struct Mouse {
    uint32_t size;
    float x, y;
    BOOL inside;
    uint32_t buttons;
    int32_t wheel;
};
static_assert(sizeof(Mouse)==24);
EXPORT BOOL getMouseState(Mouse *out) {
    if (!out || out->size<sizeof(Mouse)) return FALSE;
    *out = {sizeof(Mouse)};
    if (!focused() || vice::suppressed(_ReturnAddress())) return FALSE;
    HWND wnd=GetForegroundWindow();
    POINT pt{};
    RECT rect{};
    if (!GetCursorPos(&pt) || !ScreenToClient(wnd,&pt) || !GetClientRect(wnd,&rect) ||
        !rect.right || !rect.bottom) return FALSE;
    out->inside=PtInRect(&rect,pt);
    out->x=float(pt.x)/float(rect.right);
    out->y=float(pt.y)/float(rect.bottom);
    if (GetAsyncKeyState(VK_LBUTTON)&0x8000) out->buttons |= 1;
    if (GetAsyncKeyState(VK_RBUTTON)&0x8000) out->buttons |= 2;
    if (GetAsyncKeyState(VK_MBUTTON)&0x8000) out->buttons |= 4;
    return TRUE;
}
EXPORT int keyToText(DWORD key,char *out,int cap) {
    if (out && cap>0) *out=0;
    if (key>255 || !focused() || (key>=0xC3 && key<=0xDA)) return 0;
    BYTE state[256]{};
    for (int k: {VK_SHIFT,VK_CONTROL,VK_MENU,VK_RMENU})
        if (GetAsyncKeyState(k)&0x8000) state[k]=0x80;
    wchar_t chars[16]{};
    auto n=ToUnicode(key,MapVirtualKeyW(key,MAPVK_VK_TO_VSC),state,chars,16,4);
    if (n<1 || chars[0]<32) return 0;
    char text[80]{};
    const int bytes=WideCharToMultiByte(CP_UTF8,0,chars,n,text,80,nullptr,nullptr);
    if (out && cap>0) {
        int copy=std::min(bytes,cap-1);
        while (copy && (text[copy]&0xC0)==0x80) --copy;
        std::memcpy(out,text,copy);
        out[copy]=0;
    }
    return bytes;
}
