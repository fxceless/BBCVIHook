#include "script_api.h"
#include "runtime.h"
#include "shops.h"
#include "screen.h"
#include "title_checks.h"
#include "animation_jobs.h"
#include "stock.h"
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <utility>

screen::Signal screen::fieldSignal(){
    auto &h=vice::host;
    return build1021::verifies(h,0x1517f10)?reinterpret_cast<Signal>(h.image+0x1517f10):nullptr;
}
namespace scripts {
namespace {
using Handler=hook::Handler;
struct Request {
    uint32_t size,flags;
    uint64_t rva;
    Handler callback;
    Handler *original;
    const uint8_t *expected;
    uint32_t length,reserved;
};
static_assert(sizeof(Request)==48);
constexpr hook::Entry catalog[]{
#include "index.inc"
};
using Watch=void(*)(uint64_t,const uint64_t*,int,const uint64_t*);
struct Route {
    std::array<std::atomic<Watch>,4> listeners{};
    uint64_t hash{};
    uint32_t store_site{};
    void *owner{};
    uint64_t rva{};
    Handle id{};
    Handler original{};
    std::atomic<Handler> active{};
};
std::array<Route,64> routes;
std::mutex gate;
bool starting=true;
using Install=int32_t(*)(uintptr_t,const uint8_t*,size_t,const size_t*,size_t,uintptr_t,uintptr_t*);
Install installer() {
    if (!vice::host.image || vice::host.stamp!=0x6af783d4 || vice::host.image_size!=0x0b06d000) return nullptr;
    return reinterpret_cast<Install>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_detour"));
}
template<size_t I> void forward(hook::Context *args) {
    auto &route=routes[I];
    const auto target=route.active.load(std::memory_order_acquire);
    (target?target:route.original)(args);
    if(!args || args->count<0)return;
    if(route.store_site==0x44ccee0 || route.store_site==0x44ce460 || route.store_site==0x44cc9a0)
        screen::fields(route.store_site,args->args,args->count);
    else if(route.store_site)shops::event(route.store_site,args->args,args->count,args->result);
    if(vice::host.plugin_native && vice::host.plugin_native())return;
    for(auto &entry:route.listeners){
        auto fn=entry.load();
        if(!fn)continue;
        __try{fn(route.hash,args->args,args->count,args->result);}
        __except(EXCEPTION_EXECUTE_HANDLER){entry.compare_exchange_strong(fn,nullptr);}
    }
}
template<size_t... I> constexpr auto dispatchers(std::index_sequence<I...>) {
    return std::array<Handler,sizeof...(I)>{forward<I>...};
}
constexpr auto dispatch=dispatchers(std::make_index_sequence<routes.size()>{});
bool code(const void *fn) {
    MEMORY_BASIC_INFORMATION page{};
    return VirtualQuery(fn,&page,sizeof page) && page.State==MEM_COMMIT &&
        !(page.Protect&PAGE_GUARD) && (page.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
// These three named game jobs share a completion-byte ABI. Only a verified
// title entry and the corresponding BBCVIHook worker go to the BBC host.
animation_jobs::Job connect_animation(size_t i,animation_jobs::Job worker){
    if(i>=animation_jobs::count || worker!=animation_jobs::workers[i])return nullptr;
    auto install=installer();
    const auto &stage=animation_jobs::stages[i];
    auto &host=vice::host;
    if(!install || !stock::matches(host,stage.rva,stage.entry))return nullptr;
    const uintptr_t address=host.image+stage.rva;
    if(!code(reinterpret_cast<const void*>(address)))return nullptr;
    uintptr_t prior{};
    if(install(address,stage.entry,stage.hostBytes,nullptr,0,reinterpret_cast<uintptr_t>(worker),&prior))
        return nullptr;
    return reinterpret_cast<animation_jobs::Job>(prior);
}
Status attach(void *ctx,const void *desc,Handle *out) {
    auto *d=static_cast<const Request*>(desc);
    if (!ctx || !out || !d || d->size!=sizeof(Request) || d->flags || d->reserved ||
        !d->rva || !d->callback || d->length>32 || (d->length && !d->expected) ||
        d->rva>=vice::host.image_size || !code(reinterpret_cast<const void*>(d->callback))) return bad_request;
    if(d->rva==pose_pass::titlePass){
        if(!stock::profile(vice::host))return unsupported;
        const auto service=reinterpret_cast<pose_pass::SubscribePass>(
            GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_pose_pass_v1"));
        std::lock_guard lock(gate);
        if(!starting)return unavailable;
        return pose_pass::subscribe(ctx,reinterpret_cast<pose_pass::Evaluate>(d->callback),
            d->original,d->expected,d->length,out,service);
    }
    const size_t job=animation_jobs::find(d->rva);
    if(job<animation_jobs::count){
        if(!stock::profile(vice::host))return unsupported;
        std::lock_guard lock(gate);
        if(!starting)return unavailable;
        return animation_jobs::subscribe(job,ctx,reinterpret_cast<animation_jobs::Job>(d->callback),
            d->original,d->expected,d->length,out,connect_animation);
    }
    auto bind=installer();
    if (!bind) return unsupported;
    // Only known script wrappers with the common native context signature.
    // Never route the game's synchronization routines or private engine methods.
    const hook::Entry *item=nullptr;
    for (const auto &row:catalog) if (row.rva==d->rva) {item=&row;break;}
    if (!item || item->id==0x25b9a814d864f969ULL || item->id==0xc558fb942845f764ULL) return unsupported;
    const uintptr_t target=vice::host.image+item->rva;
    auto *bytes=reinterpret_cast<const uint8_t *>(target);
    if (!code(bytes) || !vice::host.api->has_native(item->id)) return missing;
    std::lock_guard lock(gate);
    if (!starting) return unavailable;
    for (const auto &slot:routes) if (slot.rva==d->rva) return static_cast<Status>(4);
    if (d->length && std::memcmp(bytes,d->expected,d->length)) return missing;
    constexpr uint8_t prefix[]{0x56,0x57,0x48,0x83,0xec,0x28};
    if (std::memcmp(bytes,prefix,sizeof prefix)) return unsupported;
    for (size_t i=0;i<routes.size();++i) if (!routes[i].rva) {
        auto &slot=routes[i];
        uintptr_t prior{};
        if (bind(target,prefix,sizeof prefix,nullptr,0,reinterpret_cast<uintptr_t>(dispatch[i]),&prior) || !prior)
            return unavailable;
        slot.original=reinterpret_cast<Handler>(prior);
        if (d->original) *d->original=slot.original;
        slot.hash=item->id;
        slot.owner=ctx;
        slot.rva=d->rva;
        *out=slot.id={uint32_t(i+1),1};
        slot.active.store(d->callback,std::memory_order_release);
        return success;
    }
    return capacity;
}
Status detach(void *owner,Handle h) {
    if(animation_jobs::owns(h.id)){
        std::lock_guard lock(gate);
        return animation_jobs::remove(owner,h);
    }
    if(h.id==pose_pass::eventId){
        std::lock_guard lock(gate);
        return pose_pass::remove(owner,h);
    }
    if (!owner || !h.id || h.id>routes.size()) return missing;
    std::lock_guard lock(gate);
    auto &slot=routes[h.id-1];
    if (slot.owner!=owner || slot.id.generation!=h.generation) return missing;
    slot.active=nullptr;slot.owner=nullptr;
    return success;
}
}
// These built-in listeners use the existing native dispatcher for a fixed
// set of verified game services. No external client supplies a target.
bool prepare_store_site(uint32_t rva,size_t bytes){
    auto bind=installer();
    if(!bind)return false;
    std::lock_guard lock(gate);
    for(auto &s:routes)if(s.rva==rva)return s.store_site==rva;
    if(!starting || !build1021::verifies(vice::host,rva))return false;
    for(auto &entry:catalog)if(entry.rva==rva && vice::host.api->has_native(entry.id)){
        for(size_t i=0;i<routes.size();i++)if(!routes[i].rva){
            auto &slot=routes[i];
            auto addr=vice::host.image+rva;
            uintptr_t prior{};
            if(bind(addr,reinterpret_cast<const uint8_t*>(addr),bytes,nullptr,0,
                reinterpret_cast<uintptr_t>(dispatch[i]),&prior) || !prior)return false;
            slot.original=reinterpret_cast<Handler>(prior);
            slot.rva=slot.store_site=rva;
            slot.hash=entry.id;
            return true;
        }
    }
    return false;
}
// Legacy entry points share exactly the same wrapper restrictions as the SDK.
namespace {
std::array<HMODULE,64> legacy{};
std::array<std::pair<HMODULE,Handle>,1+animation_jobs::count> legacyAnimation{};
bool animation_id(uint32_t id){return id==pose_pass::eventId || animation_jobs::owns(id);}
std::mutex clients;
}
extern "C" __declspec(dllexport) int hookInstall(HMODULE mod,void *target,void *callback,void **original,const void *expected,int n){
    if(!mod || !target || !original || !callback || n<0 || n>32 || (n && !expected))return 0;
    HMODULE owner{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        static_cast<LPCWSTR>(callback),&owner) || owner!=mod)return 0;
    std::lock_guard lock(clients);
    Handler prior{};
    Request req{sizeof(Request),0,uintptr_t(target)-vice::host.image,reinterpret_cast<Handler>(callback),
        &prior,static_cast<const uint8_t*>(expected),uint32_t(n),0};
    Handle h{};
    if(attach(mod,&req,&h)!=success)return 0;
    if(animation_id(h.id))legacyAnimation[h.id-pose_pass::eventId]={mod,h};
    else legacy[h.id-1]=mod;
    *original=reinterpret_cast<void*>(prior);
    return int(h.id);
}
extern "C" __declspec(dllexport) BOOL hookRemove(int id){
    if(animation_id(uint32_t(id))){
        std::lock_guard lock(clients);
        auto &entry=legacyAnimation[uint32_t(id)-pose_pass::eventId];
        if(!entry.first || detach(entry.first,entry.second)!=success)return FALSE;
        entry={};return TRUE;
    }
    if(id<=0 || size_t(id)>legacy.size())return FALSE;
    std::lock_guard lock(clients);
    auto &owner=legacy[id-1];
    if(!owner || detach(owner,{uint32_t(id),1})!=success)return FALSE;
    owner=nullptr;
    return TRUE;
}
extern "C" __declspec(dllexport) BOOL nativeWatch(uint64_t hash,Watch fn){
    if(!hash || hash==0x6471f11ff69d8a77ull || !fn || !vice::script_thread() ||
        !code(reinterpret_cast<void*>(fn)))return FALSE;
    std::lock_guard lock(gate);
    for(auto &slot:routes)if(slot.hash==hash){
        for(auto &watch:slot.listeners)if(watch.load()==fn)return TRUE;
        for(auto &watch:slot.listeners)if(!watch.load()){watch=fn;return TRUE;}
    }
    return FALSE;
}
void reset_legacy(){
    for(int i=0;i<int(legacyAnimation.size());++i)hookRemove(int(pose_pass::eventId)+i);
    for(int i=1;i<=int(legacy.size());i++)hookRemove(i);
    std::lock_guard lock(gate);
    for(auto &slot:routes)for(auto &watch:slot.listeners)watch=nullptr;
}
bool native_routes_available() {return installer()!=nullptr;}
void bind_routes(Api &api) {api.register_hook=attach;api.unregister_hook=detach;}
void seal_routes() {
    std::lock_guard lock(gate);
    starting=false;
    pose_pass::start();
    animation_jobs::start();
}
void forget_routes(void *owner) {
    std::lock_guard lock(gate);
    pose_pass::forget(owner);
    animation_jobs::forget(owner);
    for (auto &slot:routes) if (slot.owner==owner) {slot.active=nullptr;slot.owner=nullptr;}
}
}
namespace shops {
bool retailReady{},rackReady{};
void prepare(bool clothing){
    if(!retailReady)retailReady=scripts::prepare_store_site(0x3e8c990,6) &&
        scripts::prepare_store_site(0x3e8dfd0,6) && scripts::prepare_store_site(0x3e8da70,6);
    if(clothing && !rackReady)rackReady=scripts::prepare_store_site(0x4504dd0,6) &&
        scripts::prepare_store_site(0x44fbfc0,6) && scripts::prepare_store_site(0x4507870,6) &&
        scripts::prepare_store_site(0x450a780,6);
}
}
void vice::clear_clients(){scripts::reset_legacy();}
