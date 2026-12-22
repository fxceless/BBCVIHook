#include "script_api.h"
#include "settings.h"
#include <Windows.h>
#include <array>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace scripts {
namespace {
std::mutex gate;
struct Section {void *owner;std::string title;};
struct Setting {
    std::string key,title,label;
    int id{},section{};
    void *owner{},*user{};
    Action fn{};
    bool value{},pending{};
    void disable() {id=section=0;owner=user=nullptr;fn=nullptr;pending=false;}
};
std::map<int,Section> groups;
std::array<Setting,64> switches;
int serial{};
bool safe(const char *text) {
    if (!text || !*text || strnlen(text,64)>63) return false;
    for (auto p=text;*p;++p) if (uint8_t(*p)<32 || *p==127) return false;
    return true;
}
template<size_t N> bool read() {
    std::lock_guard guard(gate);
    return switches[N].id && switches[N].value;
}
template<size_t N> void write(bool value) {
    std::lock_guard guard(gate);
    auto &s=switches[N];
    if (!s.id || s.value==value) return;
    s.value=value;
    s.pending=true;
}
template<size_t... N> void connect(size_t index,const Setting &s,std::index_sequence<N...>) {
    constexpr bool (*get[])()={read<N>...};
    constexpr void (*set[])(bool)={write<N>...};
    vice::host.api->register_switch(s.title.c_str(),s.key.c_str(),s.label.c_str(),"Script setting",get[index],set[index]);
}
}
int section_add(void *owner,const char *label) {
    if (!safe(label) || !vice::host.api || !vice::host.api->register_switch) return 0;
    std::lock_guard guard(gate);
    if (serial==INT_MAX || groups.size()>=32) return 0;
    groups.emplace(++serial,Section{owner,label});
    return serial;
}
bool section_remove(void *owner,int id) {
    std::lock_guard guard(gate);
    auto p=groups.find(id);
    if (p==groups.end() || p->second.owner!=owner) return false;
    for (auto &s:switches) if (s.section==id) s.disable();
    groups.erase(p);return true;
}
int option_add(void *owner,int section,const char *name,bool value,Action fn,void *user) {
    if (!safe(name)) return 0;
    std::unique_lock guard(gate);
    auto group=groups.find(section);
    if (group==groups.end() || group->second.owner!=owner || serial==INT_MAX) return 0;
    for (auto &s:switches) {
        if (s.id || (!s.key.empty() && (s.title!=group->second.title || s.label!=name))) continue;
        bool first=s.key.empty();
        size_t n=&s-switches.data();
        if (first) {
            s.key="bbcvi_setting_"+std::to_string(n);
            s.title=group->second.title;s.label=name;
        }
        s.value=value;s.section=section;s.owner=owner;s.user=user;s.fn=fn;s.id=++serial;
        int result=s.id;
        guard.unlock();
        if (first) connect(n,s,std::make_index_sequence<switches.size()>{});
        return result;
    }
    return 0;
}
bool option_remove(void *owner,int id) {
    std::lock_guard guard(gate);
    for (auto &s:switches) if (id && s.id==id && s.owner==owner) {s.disable();return true;}
    return false;
}
int option_read(void *owner,int id) {
    std::lock_guard guard(gate);
    for (auto &s:switches) if (id && s.id==id && s.owner==owner) return s.value;
    return -1;
}
void release_settings(void *owner) {
    std::lock_guard guard(gate);
    for (auto &s:switches) if (s.owner==owner) s.disable();
    for (auto it=groups.begin();it!=groups.end();) {
        if (it->second.owner==owner) it=groups.erase(it);else ++it;
    }
}
void poll_settings() {
    // UI callbacks only store state. Plugin callbacks run in a script frame,
    // after dropping the lock, and may remove their own section.
    for (auto &s:switches) {
        std::unique_lock guard(gate);
        if (!s.pending) continue;
        s.pending=false;
        auto id=s.id;
        auto user=s.user;
        auto fn=s.fn;
        guard.unlock();
        if (fn) fn(id,user);
    }
}
}
#define EXPORT extern "C" __declspec(dllexport)
EXPORT int settingsSectionAdd(const char *name) {return scripts::section_add(nullptr,name);}
EXPORT BOOL settingsSectionRemove(int id) {return scripts::section_remove(nullptr,id);}
EXPORT int settingsRowAdd(int section,const char *name,scripts::Action fn,void *user) {
    return scripts::option_add(nullptr,section,name,false,fn,user);
}
EXPORT BOOL settingsRowRemove(int id) {return scripts::option_remove(nullptr,id);}
