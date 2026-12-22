#include "script_api.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

// The shared script pump owns the queue. Only subscription data is protected
// here. Never cross a plugin boundary with this mutex held.
namespace {
using Callback = void (*)(const char *,const char *,void *);
struct Listener {
    int id;
    HMODULE module;
    std::string topic;
    Callback call;
    void *user;
    std::atomic<bool> enabled{true};
};
std::mutex gate;
std::vector<std::shared_ptr<Listener>> subscriptions;
int counter;
thread_local unsigned delivering{};
bool valid(const char *s) {
    return s && *s && strnlen_s(s,129)<=128 &&
        s[std::strspn(s,"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_:.-")]=='\0';
}
bool matches(const Listener &l,const std::string &name) {
    return l.enabled && (l.topic=="*" || l.topic==name);
}
}
#define EXPORT extern "C" __declspec(dllexport)
EXPORT int eventSubscribe(HMODULE mod,const char *name,Callback fn,void *context) {
    if (!vice::host.schedule || !mod || !fn || !name || (std::strcmp(name,"*") && !valid(name))) return 0;
    std::lock_guard lock(gate);
    if (counter==INT_MAX || subscriptions.size()>=4096) return 0;
    const int id=++counter;
    subscriptions.emplace_back(std::shared_ptr<Listener>(new Listener{id,mod,name,fn,context}));
    return id;
}
EXPORT BOOL eventUnsubscribe(int id) {
    std::lock_guard lock(gate);
    const auto it=std::find_if(subscriptions.begin(),subscriptions.end(),[id](const auto &s){return s->id==id;});
    if (it==subscriptions.end()) return FALSE;
    (*it)->enabled=false;
    subscriptions.erase(it);
    return TRUE;
}
void vice::forget_events(void *module) {
    std::lock_guard lock(gate);
    subscriptions.erase(std::remove_if(subscriptions.begin(),subscriptions.end(),
        [module](const auto &l){
            if (l->module!=module) return false;
            l->enabled=false;
            return true;
        }),subscriptions.end());
}
EXPORT BOOL eventEmit(const char *topic,const char *text) {
    if (!vice::host.schedule || !valid(topic)) return FALSE;
    const auto size=text?strnlen_s(text,32769):0;
    if (size>32768 || (size && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,int(size),nullptr,0)))
        return FALSE;
    return scripts::queue_native(topic,text?text:"null");
}
bool vice::in_event() {return delivering!=0;}
int scripts::native_subscribers(const std::string &topic) {
    std::lock_guard lock(gate);
    return int(std::count_if(subscriptions.begin(),subscriptions.end(),[&](const auto &s){return matches(*s,topic);}));
}
void scripts::native_event(const std::string &topic,const std::string &data) {
    if (!valid(topic.c_str())) return;
    std::vector<std::shared_ptr<Listener>> selected;
    {
        std::lock_guard lock(gate);
        for (auto &s:subscriptions) if (matches(*s,topic)) selected.push_back(s);
    }
    struct Scope {Scope(){++delivering;} ~Scope(){--delivering;}} scope;
    for (auto &s:selected) if (s->enabled) {
        LARGE_INTEGER start{};
        QueryPerformanceCounter(&start);
        try {s->call(topic.c_str(),data.c_str(),s->user);}
        catch (...) {
            eventUnsubscribe(s->id);
            vice::host.api->log("Disabled failed ASI event callback");
        }
        vice::charge_callback(reinterpret_cast<const void*>(s->call),start.QuadPart);
    }
}
