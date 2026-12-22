#include "script_api.h"
#include "armory.h"
#include "driving.h"
#include "releases.h"
#include "catalog_edit.h"
#include "clothes.h"
#include "shops.h"
#include "assets.h"
#include "screen.h"
#include "compositor.h"
#include "handset.h"
#include "environment.h"
#include "panels.h"
#include "settings.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

#define EXPORT extern "C" __declspec(dllexport)
extern "C" void drawText(const char*,float,float,float,uint32_t,int);
extern "C" void drawRect(float,float,float,float,uint32_t);
namespace {
using Clock=std::chrono::steady_clock;
using vice::host;
std::atomic<int> hotkey[2]{};
std::atomic<bool> requested{},perf{};
thread_local bool in_frame{};
bool console{};
std::wstring ini;
constexpr const wchar_t *fields[]{L"console",L"reload"};
bool allowed(int vk) {
    return vk==0 || (vk>=8 && vk<255 && !(vk>=0xc3 && vk<=0xda) &&
        vk!=VK_F4 && vk!=VK_F5 && vk!=VK_F10);
}
Clock::time_point started;
using Entry=vice::Entry;
struct Managed { HMODULE dll; Entry start; std::vector<Entry> unload; };
std::vector<Managed> modules;
std::mutex gate;
void reload() {
    scripts::sidebar_release(nullptr);
    scripts::release_settings(nullptr);
    vice::reset_panels();
    vice::update_markers(true);
    scripts::reset_client_tiles();
    scripts::pose_change(5,0,0,0);
    vice::clear_clients();
    arms::reset();
    driving::tick(true);
    vice::refresh_wheel(true);
    handset::reset();
    compositor::reset();
    screen::cleanup(nullptr);
    packages::release_assets();
    shops::reset();
    clothes::reset();
    catalog::reset();
    environment::release(0);
    try {scripts::reload_luau();}
    catch (...) {host.api->log("Luau reload failed, see script diagnostics");}
    // Only restart explicit two-phase clients. Never unmap a DLL with live
    // game callbacks, worker threads, native detours or suspended code.
    std::vector<Managed> work;
    size_t pinned=0;
    {
        std::lock_guard lock(gate);
        for (auto &m:modules) {
            if (!m.start || m.unload.empty()) {++pinned;continue;}
            work.push_back({m.dll,m.start,{}});
            work.back().unload.swap(m.unload);
        }
    }
    for (auto &m:work) {
        host.schedule(m.dll,nullptr);
        vice::forget_events(m.dll);
        vice::forget_input(m.dll);
        vice::forget_registry(m.dll);
        try {
            for (auto fn:m.unload) fn();
            m.start();
        } catch (...) {host.schedule(m.dll,nullptr);host.api->log("Restart failed for a cooperative plugin");}
    }
    host.api->log(("Script reload finished, native clients requiring a full restart: "+std::to_string(pinned)).c_str());
}
}
EXPORT int getHookKey(int which) {
    return which<0 || which>=2 ? -1 : hotkey[which].load();
}
EXPORT BOOL setHookKey(int which,int vk) {
    if (!in_frame || which<0 || which>=2 || !allowed(vk) ||
        (vk && vk==hotkey[1-which]) || ini.empty()) return FALSE;
    if (!WritePrivateProfileStringW(L"keys",fields[which],std::to_wstring(vk).c_str(),ini.c_str())) return FALSE;
    hotkey[which]=vk;
    return TRUE;
}
EXPORT void setPerfLog(BOOL enabled) {perf=!!enabled;}
EXPORT BOOL getPerfLog() {return perf.load();}
EXPORT void requestPluginReload() {requested=true;}
EXPORT void unloadHandlerRegister(HMODULE m,Entry fn) {
    if (!m || !fn) return;
    std::lock_guard lock(gate);
    for (auto &p:modules) if (p.dll==m) {
        if (p.unload.size()<64 && std::find(p.unload.begin(),p.unload.end(),fn)==p.unload.end())
            p.unload.push_back(fn);
        return;
    }
    if (modules.size()<1024) modules.push_back({m,nullptr,{fn}});
}
EXPORT void bbc_vice_loaded_v1(HMODULE m,Entry start) {
    std::lock_guard lock(gate);
    for (auto &p:modules) if (p.dll==m) {p.start=start;return;}
    if (modules.size()<1024) modules.push_back({m,start,{}});
}
namespace vice {
void init_settings(const wchar_t *dir) {
    releases::start(dir);
    ini=(std::filesystem::path(dir)/L"BBCVIHook.ini").wstring();
    for (int i=0;i<2;++i) {
        const int key=GetPrivateProfileIntW(L"keys",fields[i],0,ini.c_str());
        if (allowed(key) && (!i || hotkey[0]!=key)) hotkey[i]=key;
    }
}
bool hook_input(int key,bool down) {
    if (!key) return false;
    if (hotkey[0]==key) {if (down) console=!console;return true;}
    if (hotkey[1]==key) {if (down) requestPluginReload();return true;}
    return false;
}
bool menu_open() {return console;}
bool script_thread() {return in_frame;}
void begin_lifecycle() {
    in_frame=true;
    started=Clock::now();
}
void end_lifecycle() {
    if (requested.exchange(false)) reload();
    releases::tick();
    if (console) {
        drawRect(.015f,.04f,.42f,.085f,0x0e1928eeu);
        drawText("BBCVIHook   /   runtime diagnostics",.03f,.05f,.023f,~0u,0);
        auto msg=std::to_string(host.native_count)+" natives     |     reload key "+std::to_string(hotkey[1].load());
        drawText(msg.c_str(),.03f,.083f,.019f,0xa0dbffffu,0);
    }
    if (perf) {
        static int n=0;
        static long long sum=0,peak=0;
        const long long elapsed=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
        sum+=elapsed;peak=std::max(peak,elapsed);
        if (++n>=300) {
            host.api->log(("Script frames (us) mean "+std::to_string(sum/n)+" peak "+std::to_string(peak)).c_str());
            sum=peak=0;n=0;
        }
    }
    in_frame=false;
}
}
