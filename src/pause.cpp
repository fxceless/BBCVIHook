#include "script_api.h"
#include "settings.h"
#include "panels.h"
#include <map>
#include <Windows.h>
#include <algorithm>
#include <array>
#include <mutex>
#include <utility>

namespace scripts {
namespace {
struct Command {uint32_t size,kind;uint64_t rva;void *router,*event;};
using Select=int32_t(*)(void *,Handle);
using Route=int32_t(*)(void *,Handle,const Command *);
struct Descriptor {
    uint32_t size,flags;
    View label;
    Select select;
    Route command;
    void *user;
    uint32_t icon,index;
    uint64_t key;
};
static_assert(sizeof(Descriptor)==64 && offsetof(Descriptor,icon)==48 && sizeof(Command)==32);
struct Item {
    std::string label,key;
    void *owner{},*user{};
    Select select{};
    Route command{};
    Handle handle{};
    bool native{},connected{};
};
using PauseRequest=int32_t(*)(uint32_t,uint32_t,uint32_t);
PauseRequest pause_api() {
    static const auto service=reinterpret_cast<PauseRequest>(
        GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_pause_v1"));
    return service;
}
void pause_label(uint32_t id,const std::string &s) {
    if (auto set=vice::host.api->set_label)
        set(id,s.empty()?nullptr:reinterpret_cast<const uint8_t*>(s.data()),s.size());
}
std::array<Item,32> entries;
std::mutex lock;
uint32_t active{};
bool matches(const Item &s,void *owner,Handle h) {
    return owner && s.owner==owner && h.id==s.handle.id && h.generation==s.handle.generation;
}
Status page(void *owner,Handle h,int32_t open) {
    if (open!=0 && open!=1) return bad_request;
    std::lock_guard guard(lock);
    for (auto &s:entries) if (matches(s,owner,h)) {
        if (open && active && active!=h.id) return unavailable;
        if (open || active==h.id) active=open?h.id:0;
        return success;
    }
    return missing;
}
void clear(Item &s) {
    if (active==s.handle.id) active=0;
    if (s.native) {
        pause_api()(2,s.handle.id,s.handle.generation);
        pause_label(0xbbc71600u+s.handle.id-1,{});
        s.native=false;
    }
    s.owner=s.user=nullptr;s.select=nullptr;s.command=nullptr;
}
Status remove_entry(void *owner,Handle h) {
    std::lock_guard guard(lock);
    for (auto &s:entries) if (matches(s,owner,h)) {clear(s);return success;}
    return missing;
}
template<size_t I> bool current() {
    std::lock_guard guard(lock);
    return entries[I].owner && active==entries[I].handle.id;
}
void dispatch(size_t index,bool on,Handle expected) {
    Handle id{};
    void *owner{},*user{};
    Select select{};
    Route route{};
    {
        std::lock_guard guard(lock);
        auto &s=entries[index];
        if (expected.id && (!s.native || s.handle.generation!=expected.generation)) return;
        if (!s.owner || (active && active!=s.handle.id)) return;
        id=s.handle;owner=s.owner;user=s.user;
        if (active) route=s.command;
        else if (on) select=s.select;
    }
    // A handler may dismiss its own page or unregister while handling Accept.
    try {
        const Command accept{sizeof(Command),1,0,nullptr,nullptr};
        if (route && route(user,id,&accept)) return;
        if (select) select(user,id);
        else if (!on) page(owner,id,0);
    } catch (...) {remove_entry(owner,id);}
}
template<size_t I> void choose(bool on) {dispatch(I,on,{});}
template<size_t... I> void connect(size_t i,const Item &s,std::index_sequence<I...>) {
    constexpr bool (*get[])()={current<I>...};
    constexpr void (*set[])(bool)={choose<I>...};
    vice::host.api->register_switch("Script apps",s.key.c_str(),s.label.c_str(),
        "Select to open this script's page",get[i],set[i]);
}
Status add(void *owner,const void *raw,Handle *out) {
    const auto *d=static_cast<const Descriptor *>(raw);
    if (!owner || !out || !d || d->size<48 || d->flags || !d->select || !d->label.data ||
        !d->label.len || d->label.len>255) return bad_request;
    if (!vice::host.api->register_switch && !pause_api()) return unavailable;
    if (d->size>=64 && d->icon && d->icon!=2) return unsupported;
    if (d->size>=64 && d->icon==2 && d->index>6) return bad_request;
    std::string label(d->label.data,d->label.len);
    for (unsigned char c:label) if (c<32 || c==127) return bad_request;
    std::unique_lock guard(lock);
    for (size_t i=0;i<entries.size();++i) {
        auto &s=entries[i];
        if (s.owner || (!s.label.empty() && s.label!=label) || s.handle.generation==UINT32_MAX) continue;
        bool fresh=s.label.empty();
        if (fresh) {s.key="bbcvi_app_"+std::to_string(i);s.label=label;}
        s.owner=owner;s.select=d->select;s.user=d->user;s.command=d->command;
        *out=s.handle={static_cast<uint32_t>(i+1),s.handle.generation+1};
        if (auto f=pause_api(); f && vice::host.api->set_label && !s.connected && i<8) {
            auto key=static_cast<uint32_t>(f(1,out->id,out->generation));
            if (key==0xbbc71600u+i) {
                pause_label(key,s.label);
                s.native=true;
                return success;
            }
        }
        if (!vice::host.api->register_switch) {clear(s);*out={};return unavailable;}
        const bool need=!s.connected;
        s.connected=true;
        guard.unlock();
        if (need) connect(i,s,std::make_index_sequence<entries.size()>{});
        return success;
    }
    return capacity;
}
}
// Poll on the script thread. A UI thread never calls into a client DLL.
void poll_pause() {
    static bool held{},closing{};
    const bool accept=key_down(VK_RETURN) || key_down(0xc3);
    const bool back=key_down(VK_ESCAPE) || key_down(VK_BACK) || key_down(0xc4);
    const bool pressed=accept && !held;
    const bool dismiss=back && !closing;
    held=accept;closing=back;
    const auto service=pause_api();
    if (!service) return;
    Handle choice{};
    {
        std::lock_guard guard(lock);
        for (auto &s:entries) if (s.native && s.owner) {
            const auto h=s.handle;
            bool clicked=service(3,h.id,h.generation)==1;
            if (active==h.id && dismiss) {active=0;return;}
            if ((clicked || (active==h.id && pressed)) && (!active || active==h.id)) {
                choice=h;
                break;
            }
        }
    }
    if (choice.id) dispatch(choice.id-1,true,choice);
}
void bind_pause(Api &a) {
    a.register_pause_entry=add;
    a.unregister_pause_entry=remove_entry;
    a.set_pause_page_active=page;
    a.return_to_pause_entry=[](void *c,Handle id){return page(c,id,0);};
}
void forget_pause(void *owner) {
    std::lock_guard guard(lock);
    for (auto &s:entries) if (s.owner==owner) clear(s);
}
namespace {
struct Row {
    void *owner{};
    Handle h{};
    std::string label,body;
    Action action{};
    void *ctx{};
    int opened{},panel{};
    bool pending{},pass{};
};
std::map<int,Row> rows;
std::recursive_mutex row_gate;
int next_row{};
int32_t enqueue_row(void *key,Handle h) {
    std::lock_guard guard(row_gate);
    auto it=rows.find(int(reinterpret_cast<uintptr_t>(key)));
    if (it==rows.end() || it->second.h.generation!=h.generation) return 0;
    it->second.pending=true;
    return 1;
}
}
int sidebar_add(void *owner,const char *label,const char *text,Action fn,void *ctx) {
    if (!label || !*label || strnlen(label,128)>127 || (text && strnlen(text,512)>511)) return 0;
    std::lock_guard guard(row_gate);
    if (next_row==INT_MAX || rows.size()>=32) return 0;
    int id=++next_row;
    auto &r=rows[id];
    r.owner=owner;r.label=label;r.body=text?text:"";r.action=fn;r.ctx=ctx;
    Descriptor d{sizeof(d),0,{label,r.label.size()},enqueue_row,nullptr,reinterpret_cast<void*>(uintptr_t(id))};
    if (add(&r,&d,&r.h)!=success) {rows.erase(id);return 0;}
    return id;
}
bool sidebar_remove(void *owner,int id) {
    std::lock_guard guard(row_gate);
    auto p=rows.find(id);
    if (p==rows.end() || p->second.owner!=owner) return false;
    auto &r=p->second;
    remove_entry(&r,r.h);
    if (r.panel) alertClose(r.panel);
    rows.erase(p);return true;
}
void sidebar_release(void *owner) {
    std::lock_guard guard(row_gate);
    for (auto it=rows.begin();it!=rows.end();) {
        auto p=it++;
        if (p->second.owner==owner) sidebar_remove(owner,p->first);
    }
}
void sidebar_poll() {
    std::unique_lock guard(row_gate);
    for (auto &[id,r]:rows) {
        if (!r.pending) continue;
        r.pending=false;++r.opened;
        auto action=r.action;
        auto ctx=r.ctx;
        auto key=id;
        guard.unlock();
        if (action) action(key,ctx);
        guard.lock();
        auto item=rows.find(key);
        if(item==rows.end())return;
        auto &current=item->second;
        if(!current.pass && !current.body.empty()){
            if(current.panel)alertClose(current.panel);
            current.panel=alertOpen(current.label.c_str(),current.body.c_str(),nullptr);
        }
        return;
    }
}
extern "C" __declspec(dllexport) BOOL pauseRowPass(int id,BOOL pass){
    std::lock_guard guard(row_gate);
    auto p=rows.find(id);
    if(p==rows.end() || p->second.owner)return FALSE;
    auto &row=p->second;
    if(auto f=pause_api();f && f(pass?4:5,row.h.id,row.h.generation)!=1)return FALSE;
    row.pass=pass!=0;
    if(row.pass && row.panel){alertClose(row.panel);row.panel=0;}
    return TRUE;
}
struct RowInfo {int ready,present,focused,opened,active;};
extern "C" __declspec(dllexport) int pauseRowAdd(const char *name,const char *text,Action fn,void *ctx) {
    return sidebar_add(nullptr,name,text,fn,ctx);
}
extern "C" __declspec(dllexport) BOOL pauseRowRemove(int id) {return sidebar_remove(nullptr,id);}
extern "C" __declspec(dllexport) BOOL pauseRowInfo(int id,RowInfo *out) {
    std::lock_guard guard(row_gate);
    auto p=rows.find(id);
    if (!out || p==rows.end() || p->second.owner) return FALSE;
    auto &r=p->second;
    *out={1,entries[r.h.id-1].native,0,r.opened,r.panel && alertState(r.panel)==1};
    return TRUE;
}
bool page_active(void *owner) {
    std::lock_guard guard(lock);
    return active && (!owner || entries[active-1].owner==owner);
}
}
