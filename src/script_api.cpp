#include "script_api.h"
#include "animation_jobs.h"
#include "shops.h"
#include "environment.h"
#include "releases.h"
#include "currency.h"
#include "story.h"
#include "appearance.h"
#include "clothes.h"
#include "handset.h"
#include "catalog_edit.h"
#include "spawn.h"
#include "stock.h"
#include "panels.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <vector>

namespace scripts {
using vice::host;
fs::path root;
constexpr uint64_t clone_item=0x5649534549494144ull;
constexpr uint64_t route_service=0x5649534547505331ULL, item_service=0x5649534547495631ULL;
constexpr uint64_t bank_sum=0x5649534542414E4BULL,legacy_bank=0x4C5842414E4B3031ULL,
                   play_cue=0x5649534550485331ULL;
namespace {
int64_t balance(int which) {
    if (!vice::script_thread() || !host.api || unsigned(which)>4) return -1;
    BbcviResult player{},inventory{};
    if (host.api->invoke(0x6471F11FF69D8A77ULL,nullptr,0,BBCVI_RAW,&player)!=BBCVI_OK ||
        !(player.words[0]|player.words[1]) ||
        host.api->invoke(0x5C09919CEC2DCB5DULL,player.words,2,BBCVI_RAW,&inventory)!=BBCVI_OK) return -1;
    const auto bag=uint32_t(inventory.words[0]);
    if (!bag || bag==UINT32_MAX) return -1;
    auto quantity=[bag](uint32_t path)->int64_t {
        const uint64_t args[]{bag,0x7c407083u,path};
        BbcviResult r{};
        if (host.api->invoke(0xF130826A5222E183ULL,args,3,BBCVI_RAW,&r)!=BBCVI_OK ||
            r.words[0]>INT64_MAX) return -1;
        return int64_t(r.words[0]);
    };
    if (which==0) return quantity(0x96f2de61u);
    if (which==1) return quantity(0xa1768710u);
    if (which==3) return quantity(0x3cc9bcdcu);
    const auto checking=quantity(0x545aa73au);
    if (which==2 || checking<0) return checking;
    const auto savings=quantity(0x3cc9bcdcu);
    if (savings<0 || checking>INT64_MAX-savings) return -1;
    return checking+savings;
}
}
extern "C" __declspec(dllexport) int64_t moneyGet(int which) {
    return unsigned(which)<4 ? balance(which) : -1;
}
constexpr uint64_t item_size=0x5649534549544354ULL,item_key=0x5649534549544841ULL,item_record=0x564953454954464EULL;
constexpr uint64_t clothes_size=0x5649534557524443ULL,clothes_key=0x5649534557524447ULL,clothes_has=0x5649534557524448ULL;
bool player_bag(vice::Entity ped,stock::Closet &out) {
    if (!vice::script_thread() || !host.current || !host.current() || !stock::profile(host)) return false;
    if (ped.low || ped.high) {
        BbcviResult r{};
        if (host.api->invoke(0x6471F11FF69D8A77ULL,nullptr,0,BBCVI_RAW,&r)!=BBCVI_OK ||
            !(r.words[0]|r.words[1])) return false;
        if (ped.low!=r.words[0] || ped.high!=r.words[1]) {
            if (ped.high || ped.low>UINT32_MAX) return false;
            const uint64_t player[]{r.words[0],r.words[1]};
            if (host.api->invoke(0x5C09919CEC2DCB5DULL,player,2,BBCVI_RAW,&r)!=BBCVI_OK ||
                uint32_t(r.words[0])!=ped.low || ped.low==UINT32_MAX) return false;
        }
    }
    return stock::closet(stock::player_inventory(host),out);
}
extern "C" __declspec(dllexport) int wardrobeItems(vice::Entity ped,uint32_t *out,int cap) {
    if (!(ped.low|ped.high) || cap<0 || (cap && !out)) return -1;
    stock::Closet bag;
    if (!player_bag(ped,bag)) return -1;
    int valid=0;
    for (unsigned i=0;i<bag.size;i++) if (auto id=bag.at(i,true)) {
        if (valid<cap) out[valid]=id;
        ++valid;
    }
    return valid;
}
Status game_service(uint64_t id,Packet &call) {
    if (!vice::script_thread() || !host.current || !host.current()) return unavailable;
    const auto &a=call.args;
    if(id==handset::delivery){
        if(call.arg_count!=1 || a[0]>UINT32_MAX)return bad_request;
        call.return_count=1;call.returns[0]=handset::deliver(uint32_t(a[0]));return success;
    }
    if (shops::known(id))return shops::service(id,call);
    if (clothes::known(id))return clothes::service(id,call);
    if (appearance::known(id))return appearance::service(id,call);
    if (story::known(id))return story::service(id,call);
    if (currency::known(id))return currency::service(id,call);
    if (id==releases::reminder_id){
        if(call.arg_count>1)return bad_request;
        call.return_count=1;
        call.returns[0]=releases::reminder(call.arg_count?int(a[0]!=0):-1);
        return success;
    }
    if (id==clone_item){
        if(call.arg_count!=2 || a[0]>UINT32_MAX || a[1]>UINT32_MAX)return bad_request;
        call.return_count=1;
        call.returns[0]=itemInfoAdd(uint32_t(a[0]),uint32_t(a[1]));
        return success;
    }
    if (id==environment::get || id==environment::set || id==environment::clear) {
        if(call.arg_count!=(id==environment::set?2u:1u)||a[0]>UINT32_MAX)return bad_request;
        auto key=uint32_t(a[0]);
        call.return_count=1;
        float value{};
        if(id==environment::get){
            if(!environment::read(key,value))value=std::numeric_limits<float>::quiet_NaN();
            call.returns[0]=0;
            std::memcpy(call.returns,&value,4);
        }else if(id==environment::set){
            std::memcpy(&value,&a[1],4);
            call.returns[0]=environment::change(key,value);
        }else call.returns[0]=key && environment::release(key);
        return success;
    }
    if (id==bank_sum || id==legacy_bank || id==play_cue) {
        if (call.arg_count!=1 || a[0]>UINT32_MAX) return bad_request;
        call.return_count=1;
        call.returns[0]=id==play_cue ? uint64_t(phone_cue(uint32_t(a[0]),nullptr)) : uint64_t(balance(4));
        return success;
    }
    if (id==item_size || id==item_key || id==item_record) {
        if (call.arg_count!=(id==item_size?0u:1u) || (call.arg_count && a[0]>UINT32_MAX)) return bad_request;
        const auto table=stock::items(host);
        if (!table.size) return unavailable;
        call.return_count=1;
        call.returns[0]=id==item_size?table.size:id==item_key?table.at(unsigned(a[0])):table.info(uint32_t(a[0]));
        return success;
    }
    if (id==clothes_size || id==clothes_key || id==clothes_has) {
        const auto n=call.arg_count;
        const unsigned tail=id!=clothes_size;
        if (n<1+tail || n>2+tail || (tail && a[n-1]>UINT32_MAX)) return bad_request;
        stock::Closet bag;
        if (!stock::closet(clothes::inventory({a[0],n==2+tail?a[1]:0}),bag))return unavailable;
        call.return_count=1;
        const auto value=uint32_t(a[n-1]);
        call.returns[0]=id==clothes_size?bag.size:id==clothes_key?bag.at(value,false):bag.contains(value);
        return success;
    }
    if (id==item_service) {
        if (call.arg_count!=4 && call.arg_count!=5) return bad_request;
        const auto fit=call.arg_count==4?2:a[4];
        if (!(a[0]|a[1]) || !a[2] || a[2]>UINT32_MAX || !a[3] || a[3]>65535 || fit>3) return bad_request;
        call.return_count=1;
        call.returns[0]=vice::enqueue_item({a[0],a[1]},uint32_t(a[2]),int(a[3]),int(fit));
        return success;
    }
    if (id!=route_service) return missing;
    if (call.arg_count!=7 || a[0]>255 || a[1]>UINT32_MAX || a[2]>UINT32_MAX) return bad_request;
    float xyz[3];
    std::memcpy(xyz,a+3,sizeof xyz);
    for (float x:xyz) if (!std::isfinite(x)) return bad_request;
    // The game reads a typed reference with its XYZ payload on a SIMD
    // boundary. The scratch objects live through both synchronous calls.
    static constexpr uint64_t point_type[]{0,0,0x97EAD593B2EF6F44ULL};
    alignas(16) uint64_t destination[]{0,uintptr_t(point_type),a[3],uint32_t(a[4]),a[5],a[6]};
    alignas(16) uint32_t route[16]{};
    const uint64_t args[]{uintptr_t(route)};
    call.return_count=1;
    call.returns[0]=0;
    if (host.api->invoke(0x899A7A8AEDA43CE7ULL,args,1,BBCVI_RAW,nullptr)!=BBCVI_OK) return success;
    route[2]=uint32_t(a[0]);
    if (a[1]) route[7]=uint32_t(a[1]);
    if (a[2]) route[8]=uint32_t(a[2]);
    route[10]=route[11]=0;
    const auto ref=uintptr_t(destination+1);
    std::memcpy(route+12,&ref,sizeof ref);
    call.returns[0]=host.api->invoke(0x4099BB3CF947ADCEULL,args,1,BBCVI_RAW,nullptr)==BBCVI_OK;
    return success;
}
namespace {
struct Alias { const char *name; uint64_t id; };
constexpr Alias names[] = {
#include "native_names.inc"
};
struct Width { uint64_t id; unsigned words; };
constexpr Width widths[] = {
#include "native_widths.inc"
};
static_assert(std::size(names)==std::size(widths));
std::string str(View x) { return x.data && x.len<=65536 ? std::string(x.data,x.len) : std::string{}; }
View view(const std::string &s) { return {s.data(),s.size()}; }
bool valid(View x,size_t limit) {
    return x.len<=limit && (!x.len || (x.data && !std::memchr(x.data,0,x.len)));
}

struct Line { uint64_t id; Level level; std::string text; };
std::deque<Line> history;
std::mutex log_gate;
uint64_t sequence{};
void record(const std::string &line,Level level) {
    {
        std::lock_guard lock(log_gate);
        history.push_back({++sequence,level,line.substr(0,line_capacity-1)});
        if (history.size()>log_capacity) history.pop_front();
        if (!root.empty()) {
            std::ofstream out(root / "vise.log",std::ios::app|std::ios::binary);
            out << line << '\n';
        }
    }
    host.api->log(line.c_str());
}
Status read_log(void *,uint64_t after,OnLog fn,void *user,uint64_t *last) {
    if (!fn || !last) return bad_request;
    std::vector<Line> copy;
    { std::lock_guard lock(log_gate); for (auto &l:history) if (l.id>after) copy.push_back(l); }
    *last=after;
    for (const auto &l:copy) { fn(user,l.id,l.level,view(l.text)); *last=l.id; }
    return success;
}

// A distinct, stable table per module gives callbacks and event exclusions an owner.
struct Plugin { Api api{}; std::atomic<bool> rejected{}; };
std::vector<std::unique_ptr<Plugin>> plugins;
struct Listener {
    Plugin *owner{};
    Handle handle{};
    void *user{};
    std::atomic<bool> enabled{true};
    OnUpdate tick{};
    OnEvent event{};
    OnKey key{};
    OnDraw hud{};
    OnPanel panel{};
    OnScript script{};
    std::string name;
    void *fiber{}, *parent{};
    uint64_t due{};
    ~Listener() { if (fiber) DeleteFiber(fiber); }
};
using Snapshot=std::vector<std::shared_ptr<Listener>>;
struct Message { std::string name,payload; Plugin *sender{}, *skip{}; };
Snapshot listeners;
std::deque<Message> messages;
size_t queued_native{};
std::mutex gate;
uint32_t next_id{};
thread_local Listener *running{};
thread_local bool in_pump{};
thread_local unsigned depth{};
template<auto field,typename F>
Status add(void *ctx,F fn,void *user,Handle *out,std::string name={}) {
    if (!ctx || !out || !fn) return bad_request;
    auto p=std::make_shared<Listener>();
    p->owner=static_cast<Plugin *>(ctx);
    p->user=user;
    p->name=std::move(name);
    (*p).*field=fn;
    std::lock_guard lock(gate);
    if (p->owner->rejected) return unavailable;
    if (listeners.size()>=4096 || next_id==UINT32_MAX) return capacity;
    *out=p->handle={++next_id,1};
    listeners.push_back(std::move(p));
    return success;
}
template<auto field>
Status remove(void *ctx,Handle id) {
    std::lock_guard lock(gate);
    for (auto &p:listeners) {
        if (p->owner==ctx && p->handle.id==id.id && p->handle.generation==id.generation &&
            (*p).*field && p->enabled.exchange(false)) return success;
    }
    return missing;
}
void reject(Plugin *owner) {
    forget_pause(owner);
    forget_routes(owner);
    std::lock_guard lock(gate);
    owner->rejected=true;
    for (auto &l:listeners) if (l->owner==owner) l->enabled=false;
    messages.erase(std::remove_if(messages.begin(),messages.end(),
        [owner](const Message &m){return m.sender==owner;}),messages.end());
}
template<typename Fn>
void guarded(Listener &l,Fn fn) {
    if (!l.enabled) return;
    try {fn();}
    catch (...) {l.enabled=false; log("Disabled failed VISE callback");}
}
void dispatch(const Message &m) {
    Snapshot copy;
    { std::lock_guard lock(gate); copy=listeners; }
    struct Scope {Scope(){++depth;} ~Scope(){--depth;}} scope;
    native_event(m.name,m.payload);
    receive(m.name,m.payload);
    for (auto &p:copy) if (p->event && p->owner!=m.skip && (p->name==m.name || p->name=="*"))
        guarded(*p,[&]{p->event(p->user,view(m.name),view(m.payload));});
}
Status send(void *ctx,View name,View json,uint32_t flags) {
    if (!name.len || !valid(name,topic_limit) || str(name)=="*" ||
        !valid(json,payload_limit) || (flags&~3u)) return bad_request;
    auto *owner=static_cast<Plugin *>(ctx);
    Message m{str(name),json.len ? str(json) : "null",owner,
              flags&skip_sender ? owner : nullptr};
    if (owner && owner->rejected) return unavailable;
    if (in_pump && !vice::in_event() && depth<8 && !(flags&defer_event)) dispatch(m);
    else {
        std::lock_guard lock(gate);
        if (messages.size()>=4096) return capacity;
        messages.push_back(std::move(m));
    }
    return success;
}
void WINAPI fiber_main(void *arg) {
    auto &s=*static_cast<Listener *>(arg);
    guarded(s,[&]{s.script(s.user);});
    s.enabled=false;
    SwitchToFiber(s.parent);
}
Status wait_script(void *ctx,double ms) {
    if (!(ms>=0 && ms<=60000)) return bad_request;
    auto *s=running;
    if (!s || s->owner!=ctx || s->fiber!=GetCurrentFiber() || depth) return unavailable;
    s->due=GetTickCount64()+static_cast<uint64_t>(std::ceil(ms));
    SwitchToFiber(s->parent);
    return success;
}
void resume(Listener &s,uint64_t now) {
    if (!s.enabled || s.due>now) return;
    if (!s.fiber) s.fiber=CreateFiberEx(0,0,FIBER_FLAG_FLOAT_SWITCH,fiber_main,&s);
    if (!s.fiber) {s.enabled=false;log("Could not create VISE fiber");return;}
    s.parent=GetCurrentFiber();
    running=&s;
    SwitchToFiber(s.fiber);
    running=nullptr;
}
Status invoke(void *,uint64_t id,Packet *call) {
    if (!call || call->size<sizeof(*call) || call->arg_count>input_words || call->flags)
        return bad_request;
    call->return_count=0;
    std::fill_n(call->returns,output_words,0ULL);
    if (id==handset::delivery || shops::known(id) || clothes::known(id) || appearance::known(id) || story::known(id) || currency::known(id) || id==releases::reminder_id || id==clone_item || id==environment::get || id==environment::set || id==environment::clear ||
        id==bank_sum || id==legacy_bank || id==play_cue ||
        id==route_service || id==item_service || id==item_size || id==item_record || id==item_key ||
        id==clothes_size || id==clothes_has || id==clothes_key) return game_service(id,*call);
    if (id==0x5649534553554231ULL || id==0x5649534553554230ULL) {
        if (!vice::script_thread()) return unavailable;
        if (id==0x5649534553554231ULL) {
            if (call->arg_count!=2 || !call->args[0]) return bad_request;
            int ms=static_cast<int32_t>(call->args[1]);
            call->returns[0]=hudSubtitle(reinterpret_cast<const char*>(call->args[0]),ms<=0?4000:std::min(ms,30000));
        } else {
            if (call->arg_count!=1) return bad_request;
            call->returns[0]=hudSubtitleClear(uint32_t(call->args[0]));
        }
        call->return_count=1;return success;
    }
    const auto meta=std::lower_bound(std::begin(widths),std::end(widths),id,
        [](const Width &w,uint64_t value){return w.id<value;});
    if (meta==std::end(widths) || meta->id!=id) return missing;
    if (meta->words>output_words) return unsupported;
    BbcviResult r{};
    const auto status=host.api->invoke(id,call->args,call->arg_count,BBCVI_RAW,&r);
    if (status!=BBCVI_OK) return status==BBCVI_UNKNOWN_NATIVE ? missing : unavailable;
    std::copy_n(r.words,meta->words,call->returns);
    call->return_count=meta->words;
    return success;
}
Api make_api(Plugin *owner) {
    Api a{};
    a.size=sizeof(Api); a.abi_major=protocol_major; a.abi_minor=protocol_minor; a.ctx=owner;
    a.log=[](void *,Level level,View v){record(str(v),level);};
    a.query_capability=[](void *,View name,int32_t *out) {
        if (!out || !valid(name,128)) return bad_request;
        const auto key=str(name);
        *out=key=="script_tick" || key=="tick" || key=="events" || key=="natives" ||
             key=="fibers" || key=="keyboard" || key=="log_read" || key=="overlay_draw" ||
             key=="ui" || (key=="pause_menu" && host.api->register_switch) ||
             (key=="hooks" && native_routes_available()) || (key=="target_image" && host.image);
        return success;
    };
    a.register_tick=[](void *c,OnUpdate f,void *u,Handle *h){return add<&Listener::tick>(c,f,u,h);};
    a.unregister_tick=remove<&Listener::tick>;
    a.subscribe_event=[](void *c,View n,OnEvent f,void *u,Handle *h) {
        if (!n.len || !valid(n,topic_limit)) return bad_request;
        return add<&Listener::event>(c,f,u,h,str(n));
    };
    a.unsubscribe_event=remove<&Listener::event>;
    a.emit_event=send;
    a.register_script=[](void *c,OnScript f,void *u,Handle *h){return add<&Listener::script>(c,f,u,h);};
    a.unregister_script=remove<&Listener::script>;
    a.script_wait=wait_script;
    a.register_hud=[](void *c,OnDraw f,void *u,Handle *h){return add<&Listener::hud>(c,f,u,h);};
    a.unregister_hud=remove<&Listener::hud>;
    a.register_key=[](void *c,OnKey f,void *u,Handle *h){return add<&Listener::key>(c,f,u,h);};
    a.unregister_key=remove<&Listener::key>;
    a.invoke_native=invoke;
    a.resolve_native_name=[](void *,View v,uint64_t *id) {
        if (!id || !v.len || !valid(v,1024)) return bad_request;
        *id=resolve(str(v)); return *id ? success : missing;
    };
    a.is_menu_open=[](void *,int32_t *open) {
        if (!open) return bad_request;
        *open=vice::menu_open() || page_active(); return success;
    };
    a.target_image=[](void *,Target *out) {
        if (!out || out->size<sizeof(*out)) return bad_request;
        if (!host.image) return unavailable;
        *out={sizeof(*out),host.stamp,host.image,host.image_size,{"1.0.2.1",7}};
        return success;
    };
    a.read_log=read_log;
    // Keep the public ABI complete without claiming services absent from BBC.
    a.register_ui=[](void *c,View tab,OnPanel f,void *u,Handle *out) {
        if (!tab.len || !valid(tab,255)) return bad_request;
        return add<&Listener::panel>(c,f,u,out,str(tab));
    };
    a.unregister_ui=remove<&Listener::panel>;
    bind_pause(a);
    a.invoke_interface=[](void *ctx,uint32_t type,uint32_t slot,Packet *packet) {
        if (!packet || !type || packet->size<sizeof(Packet) || packet->flags || packet->arg_count>input_words)
            return bad_request;
        uint64_t hash=resolve_interface(type,slot);
        if (!hash) {packet->return_count=0;std::fill_n(packet->returns,output_words,0ULL);return missing;}
        return invoke(ctx,hash,packet);
    };
    bind_routes(a);
    return a;
}
void pump() {
    uint64_t then=GetTickCount64();
    bool keys[256]{};
    bool poseReported=false;
    bool jobReported[animation_jobs::count]{};
    for (;;) {
        if (!poseReported && pose_pass::observed.load(std::memory_order_relaxed)) {
            poseReported=true;
            log("BBC skeleton evaluation delivered to animation client");
        }
        for(size_t i=0;i<animation_jobs::count;++i){
            if(!jobReported[i] && animation_jobs::slots[i].observed.load(std::memory_order_relaxed)){
                jobReported[i]=true;
                log(std::string("BBC animation job delivered: ")+animation_jobs::stages[i].name);
            }
        }
        const auto now=GetTickCount64();
        const double dt=static_cast<double>(now-then)/1000.;
        then=now;
        Snapshot copy;
        std::deque<Message> pending;
        {
            std::lock_guard lock(gate);
            listeners.erase(std::remove_if(listeners.begin(),listeners.end(),
                [](auto &p){return !p->enabled;}),listeners.end());
            copy=listeners;
            pending.swap(messages);
            queued_native=0;
        }
        in_pump=true;
        for (const auto &m:pending) dispatch(m);
        const uint32_t mods=(key_down(VK_SHIFT)?1u:0u)|(key_down(VK_CONTROL)?2u:0u)|(key_down(VK_MENU)?4u:0u);
        for (uint32_t k=1;k<256;++k) {
            if (keys[k]==key_down(k)) continue;
            keys[k]=!keys[k];
            for (auto &l:copy) if (l->key) guarded(*l,[&]{l->key(l->user,k,keys[k],mods);});
        }
        for (auto &l:copy) if (l->tick) guarded(*l,[&]{l->tick(l->user,dt);});
        for (auto &l:copy) if (l->script) resume(*l,now);
        tick_luau(dt);
        const bool menu=vice::menu_open();
        for (auto &l:copy) if (l->panel && (page_active() ? page_active(l->owner) : menu))
            guarded(*l,[&]{l->panel(l->user);});
        in_pump=false;
        for (auto &l:copy) if (l->hud) guarded(*l,[&]{draw_hud(l->hud,l->user,l->owner);});
        host.wait(0);
    }
}
}

uint64_t resolve(std::string_view name) {
    if(name=="VISE::_ADD_TEXT_MESSAGE")return handset::delivery;
    if(name=="VISE::_WARDROBE_ADD_ITEM")return clothes::wardrobe_add_item;
    if(name=="VISE::_WARDROBE_GRANT")return clothes::wardrobe_grant;
    if(name=="VISE::_WARDROBE_GRANT_V")return clothes::wardrobe_grant_v;
    if(name=="VISE::_WARDROBE_SLOT_OF")return clothes::wardrobe_slot_of;
    if(name=="VISE::_ITEM_INFO_PRELOAD")return clothes::item_info_preload;
    if(name=="VISE::_ITEM_SET_NAME")return clothes::item_set_name;
    if(name=="VISE::_ITEM_SET_ADD_LIKE")return clothes::item_set_add_like;
    if(name=="VISE::_ITEM_SET_ADD_SECTION")return clothes::item_set_add_section;
    if(name=="VISE::_ITEM_SET_ADD_TO_NODE")return clothes::item_set_add_to_node;
    if(name=="VISE::_STORE_COUNTER_OPEN")return shops::counter;
    if(name=="VISE::_STORE_ITEM_ADD")return shops::add;
    if(name=="VISE::_STORE_ITEM_INFO")return shops::info;
    if(name=="VISE::_STORE_OPEN_SECTION")return shops::open;
    if(name=="VISE::_STORE_RACKS_WATCH")return shops::watch;
    if(name=="VISE::_STORE_KIT_LOADED")return clothes::store_kit_loaded;
    if(name=="VISE::_LOAD_OUTFIT_COLLECTION")return appearance::load;
    if(name=="VISE::_GET_OUTFIT_COLLECTION_ITEM")return appearance::item;
    if(name=="VISE::_REQUEST_MODEL_OUTFIT")return appearance::model;
    if(name=="VISE::_SET_INTERACTION_PROMPT_TEXT")return appearance::prompt;
    if(name=="VISE::_SET_ENTITY_CAN_BREAK")return appearance::breaking;
    if(name=="VISE::_FLOW_RUN")return story::base+1;
    if(name=="VISE::_FLOW_STATUS")return story::base+3;
    if(name=="VISE::_STORY_SAVE_WRITE_COUNT")return story::base+4;
    if(name=="VISE::_FLOW_IS_RUNNING")return story::base+5;
    if(name=="VISE::_FLOW_ACTIVE_COUNT")return story::base+6;
    if(name=="VISE::_FLOW_ACTIVE_NODE")return story::base+7;
    if(name=="VISE::_FLOW_REFRESH")return story::base+8;
    if(name=="VISE::_FLOW_PASS_NODE")return story::base+9;
    if (name=="VISE::_PHONE_PLAY_SOUND") return play_cue;
    if (name=="VISE::_BANK_ROOM")return currency::room;
    if (name=="VISE::_BANK_CREDIT")return currency::credit;
    if (name=="VISE::_BANK_DEBIT")return currency::debit;
    if (name=="VISE::_ADD_CASH")return currency::change;
    if (name=="VISE::_SET_UPDATE_REMINDER")return releases::reminder_id;
    if (name=="VISE::_ITEM_INFO_ADD")return clone_item;
    if (name=="VISE::_GET_TIMECYCLE_VAR")return environment::get;
    if (name=="VISE::_SET_TIMECYCLE_VAR_OVERRIDE")return environment::set;
    if (name=="VISE::_CLEAR_TIMECYCLE_VAR_OVERRIDE")return environment::clear;
    if (name=="VISE::_GET_BANK_BALANCE") return bank_sum;
    if (name=="VISE::_LX_BANK") return legacy_bank;
    if (name=="VISE::_ITEM_INFO_FIND") return item_record;
    if (name=="VISE::_ITEM_INFO_COUNT") return item_size;
    if (name=="VISE::_ITEM_INFO_HASH_AT") return item_key;
    if (name=="VISE::_WARDROBE_ITEM_COUNT") return clothes_size;
    if (name=="VISE::_WARDROBE_GET_ITEM") return clothes_key;
    if (name=="VISE::_WARDROBE_HAS_ITEM") return clothes_has;
    if (name=="VISE::_START_GPS_ROUTE") return route_service;
    if (name=="VISE::_GIVE_ITEM_TO_PED") return item_service;
    if (name=="VISE::_SHOW_SUBTITLE") return 0x5649534553554231ULL;
    if (name=="VISE::_CLEAR_SUBTITLE") return 0x5649534553554230ULL;
    // 1.0.2.1 has a few names that moved between public game catalogs.
    // Keep compatibility spellings separate from the generated one-name index.
    static constexpr Alias legacy[]{
        {"INTERIOR::DISABLE_INTERIOR",0x26FA619ECE2C18F9ULL},
        {"INVENTORY::_INVENTORY_CONSUME_ITEM_REQUEST",0xD164F9540BA81328ULL},
        {"MAP::_GET_WAYPOINT_COORDS",0x3C0878C4D64CF2F8ULL},
        {"PED::SET_PED_ALERTNESS",0x3A50383585BB93AAULL},
        {"PLAYER::SET_PLAYER_WANTED_LEVEL",0x88C97E5E37D82C5FULL},
        {"VEHICLE::IS_THIS_MODEL_A_CAR",0x53852E42645E00E9ULL},
        {"VEHICLE::IS_THIS_MODEL_A_HELI",0x6241EB3F464A92E9ULL},
        {"VEHICLE::IS_THIS_MODEL_A_JETSKI",0xB9874E62FB539C94ULL},
        {"VEHICLE::_IS_THIS_MODEL_A_JETSKI",0xB9874E62FB539C94ULL},
        {"WEAPON::_SET_PED_INFINITE_AMMO_ALL",0xB97496400434A90CULL},
        {"WEAPON::_SET_PED_INFINITE_AMMO_CLIP",0x494358BE0455E1F9ULL}
    };
    for (const auto &alias:legacy) if (name==alias.name) return alias.id;
    const auto sep=name.rfind("::");
    auto short_name=name.substr(sep==name.npos ? 0 : sep+2);
    if (short_name.size()==19 && short_name.substr(0,3)=="_0x") name=short_name.substr(1);
    if (name.size() > 2 && name.size() <= 18 && name.substr(0,2)=="0x") {
        uint64_t id{};
        const auto end=name.data()+name.size();
        auto r=std::from_chars(name.data()+2,end,id,16);
        return r.ec==std::errc{} && r.ptr==end ? id : 0;
    }
    const auto it=std::lower_bound(std::begin(names),std::end(names),name,
        [](const Alias &a,std::string_view b){return a.name<b;});
    return it != std::end(names) && name==it->name ? it->id : resolve_profile_name(name);
}
void log(const std::string &line) { record(line,info_level); }
bool queue_native(const char *name,const char *payload) {
    std::lock_guard lock(gate);
    if (queued_native>=1024 || messages.size()>=4096) return false;
    messages.push_back({name,payload,nullptr,nullptr});
    ++queued_native;
    return true;
}
void reset_pending_events() {
    // An explicit restart ends the old listeners' delivery window. Do not
    // route their final queued callbacks into newly allocated script state.
    std::lock_guard lock(gate);
    messages.clear();
    queued_native=0;
}
int emit(std::string name,std::string payload) {
    // A Lua listener may be emitting from inside a protected call. Queue its
    // event to avoid reentering the same VM while its stack is in use.
    if (send(nullptr,view(name),view(payload),defer_event)!=success) return -1;
    return subscriber_count(name);
}
int subscriber_count(const std::string &name) {
    int count=listener_count(name)+native_subscribers(name);
    std::lock_guard lock(gate);
    for (const auto &l:listeners)
        if (l->enabled && l->event && (l->name==name || l->name=="*")) ++count;
    return count;
}
void register_hosts(const fs::path &directory) {
    const bool clients=fs::is_directory(directory/"plugins") || fs::is_directory(directory/"scripts");
    if (!clients && !fs::is_directory(directory/"vice")) return;
    root=directory;
    if (clients) {bind_input(directory);load_interfaces(directory);}
    if (fs::is_directory(root/"plugins")) {
        std::vector<fs::path> paths;
        for (auto &it:fs::directory_iterator(root/"plugins")) {
            const auto ext=it.path().extension().wstring();
            if (!it.is_regular_file() || it.is_symlink() ||
                (_wcsicmp(ext.c_str(),L".asi") && _wcsicmp(ext.c_str(),L".dll"))) continue;
            paths.push_back(it.path());
        }
        std::sort(paths.begin(),paths.end());
        for (auto &p:paths) {
            const auto file=p.filename().u8string();
            if (GetModuleHandleW(p.filename().c_str())) {log("Skipped duplicate "+file);continue;}
            HMODULE mod=LoadLibraryExW(p.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            auto init=mod ? reinterpret_cast<Start>(GetProcAddress(mod,"vise_plugin_init")) : nullptr;
            if (!init) {log("Missing vise_plugin_init or dependency in "+file);continue;}
            auto &plugin=*plugins.emplace_back(std::make_unique<Plugin>());
            plugin.api=make_api(&plugin);
            Description info{sizeof(info),protocol_major,protocol_minor};
            auto status=failure;
            try {status=init(&plugin.api,&info);} catch (...) {}
            if (status!=success || info.abi_major!=protocol_major || info.abi_minor>protocol_minor) {
                reject(&plugin);
                log("Rejected "+file+" ("+std::to_string(status)+", requested ABI "+
                    std::to_string(info.abi_major)+"."+std::to_string(info.abi_minor)+")");
            } else {
                offer_pose(mod);
                log("Registered "+file+" on BBC VISE ABI 1.10");
            }
        }
    }
    // ASI clients also register during startup, before the first tick.
    initialize_luau();
    HMODULE self{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&pump),&self)) host.schedule(self,pump);
}
}
