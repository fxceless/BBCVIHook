#include "vice.h"
#include "saves.h"
#include "story_slots.h"
#include "stock.h"
#include "runtime.h"
#include <Windows.h>
#include <atomic>
#include <algorithm>
#include <cstring>
#include <mutex>

#define EXPORT extern "C" __declspec(dllexport)
namespace {
using namespace vice;
constexpr uint64_t operation=0x25B9A814D864F969ULL,story=0xC558FB942845F764ULL;
std::atomic<int> saving{-1};
std::atomic<bool> monitor{};
std::atomic<uint64_t> writes{};
bool writingBefore=false;
RestoreCycle restoreCycle;
SaveQueue saves;
std::mutex gate;
hook::Handler chain[2]{};
bool available{};
template<unsigned I> void intercept(hook::Context *ctx) {
    if (available && ctx && ctx->result && ctx->count==(I?0:1) &&
        (I || (ctx->args && ctx->args[0]<2)) && !host.plugin_native()) {
        const auto slot=I ? 2u : static_cast<unsigned>(ctx->args[0]);
        std::lock_guard lock(gate);
        if (saves.intercept(GetTickCount64(),slot,false)) {
            ctx->result[0]=1;
            return;
        }
    }
    chain[I](ctx);
}
int storySlot(){
    // The title writes the same 22-byte active story container name for
    // manual slots and autosave. Validate the formatter and destination.
    static constexpr uint8_t anchor[]{0x48,0x8d,0x0d,0x8c,0x67,0x01,0x05,0x89,0xf2,0x89,0xc7,0xe8,0x53,0x77,0xff,0xff};
    static constexpr uint8_t marker[]{'S','A','R','C',0};
    static const bool known=stock::matches(host,0x289e0ed,anchor) && stock::matches(host,0x62fa800,marker);
    std::array<char,9> name{};
    if(!known || !scripts::title_read(host,host.image+0x78b4880,name.data(),name.size()) || name[8])return -1;
    return slots::number({name.data(),8});
}
int state(uint64_t id) {
    BbcviResult result{};
    // Even when no restore is pending the game writes both output fields.
    // Keep them alive until the synchronous invocation returns.
    uint32_t restoreState{},scriptState{};
    const uint64_t outputs[]{reinterpret_cast<uintptr_t>(&restoreState),reinterpret_cast<uintptr_t>(&scriptState)};
    const bool restore=id==restorePendingId;
    if (host.api->invoke(id,restore?outputs:nullptr,restore?2u:0u,BBCVI_RAW,&result)!=BBCVI_OK) return -1;
    return result.words[0] ? 1 : 0;
}
}
void vice::init_saves() {
    // Host startup only, before any title script can run. Require intact
    // wrappers on the exact tested profile. Leave all mutex routines alone.
    using SaveBind=int32_t(*)(uintptr_t,const uint8_t*,size_t,const size_t*,size_t,uintptr_t,uintptr_t*);
    auto bind=reinterpret_cast<SaveBind>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_detour"));
    if (!bind || !host.plugin_native || !host.image || host.stamp!=0x6af783d4 ||
        host.image_size<=0x044611d0 || !host.api->has_native(operation) || !host.api->has_native(story)) return;
    constexpr uint8_t head[]{0x56,0x57,0x48,0x83,0xec,0x28};
    const uintptr_t sites[]{host.image+0x3e8eb30,host.image+0x4461180};
    const hook::Handler actions[]{intercept<0>,intercept<1>};
    if (std::memcmp(reinterpret_cast<void *>(sites[0]+69),&operation,8) ||
        std::memcmp(reinterpret_cast<void *>(sites[1]+64),&story,8)) return;
    for (auto p:sites) if (std::memcmp(reinterpret_cast<void *>(p),head,sizeof head)) return;
    for (unsigned i=0;i<2;i++) {
        uintptr_t previous{};
        if (bind(sites[i],head,sizeof head,nullptr,0,reinterpret_cast<uintptr_t>(actions[i]),&previous) || !previous) return;
        chain[i]=reinterpret_cast<hook::Handler>(previous);
    }
    available=true;
    host.api->log("Story save queue ready, inactive until requested");
}
EXPORT uint32_t holdGameSaves(DWORD ms) {
    if (!vice::script_thread() || !available) return UINT32_MAX;
    monitor=true;
    std::lock_guard lock(gate);
    return saves.hold(GetTickCount64(),ms);
}
EXPORT void dropHeldSaves(uint32_t bits) {
    if (!vice::script_thread()) return;
    std::lock_guard lock(gate);
    saves.drop(bits&7);
}
EXPORT int autosaveRunning() {
    monitor=true;
    return saving.load();
}
uint64_t vice::story_writes(){return writes.load();}
const vice::RestoreCycle& vice::story_load(){return restoreCycle;}
void vice::update_saves() {
    if(!host.image || host.stamp!=0x6af783d4 || host.image_size!=0xb06d000 || !host.api || !host.api->invoke)return;
    // These are script save-system flags, independent of the optional hold queue.
    // A loading screen by itself is not a restore (missions have those too).
    const auto writer=state(0xF5B05E48C919637EULL);
    const auto load=state(0x91C7DC428878E14FULL),restore=state(restorePendingId);
    const auto slot=(restoreCycle.current<0 || restoreCycle.pending || load==1 || restore==1 || writer==1)?storySlot():-1;
    restoreCycle.observe(load,restore,writer==1?-1:slot);
    if(writer==1 && !writingBefore){++writes;restoreCycle.writing=slot;}
    else if(writer==1 && slot>=0)restoreCycle.writing=slot;
    if(writer>=0)writingBefore=writer==1;
    if(!monitor || !available)return;
    const int queued=state(0x0F62045B14D3B3B1ULL),pending=state(0xCAF5A18E7A234107ULL);
    // Continue tracking a queued autosave through the writer's active phase.
    const auto writing=saving.load()==1 ? writer : 0;
    saving=queued==1 || pending==1 || writing==1 ? 1 : std::min({queued,pending,writing});
    if (state(0x6F9A64F38E2B40A7ULL)==1) {
        std::lock_guard lock(gate);
        saves={};
        saving=-1;
    }
}
void vice::flush_saves() {
    if (!available || !monitor) return;
    uint32_t bits{},before{};
    {
        std::lock_guard lock(gate);
        before=saves.pending;
        bits=saves.due(GetTickCount64());
        if (before && !saves.pending) host.api->log("Held story save retry deadline expired");
    }
    // Never hold the queue lock while a game function is running.
    for (uint64_t i=0;i<3;++i) if (bits&(1u<<i)) {
        BbcviResult result{};
        auto status=host.api->invoke(i==2?story:operation,i==2?nullptr:&i,i==2?0:1,BBCVI_RAW,&result);
        if (status==BBCVI_OK && result.words[0]) {
            std::lock_guard lock(gate);saves.drop(1u<<i);
        }
    }
}
