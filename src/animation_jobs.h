#pragma once
#include "pose_pass.h"
#include <array>

namespace scripts::animation_jobs {
// On 1.0.2.1 each of these jobs receives its own frame object and returns a
// completion byte. None uses the three-argument fused skeleton evaluator.
using Job=uint8_t(*)(void *frame);
struct Stage {
    const char *name;
    uint32_t rva;
    uint8_t entry[16];
    size_t hostBytes;
};
// Check all 16 bytes on the title. The existing BBC SDK requires the shorter
// range to end on an instruction boundary. The plugin compares 12 bytes.
inline constexpr Stage stages[]{
    {"fast pose",0x048ab040,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xec,0x28},12},
    {"cloth",0x048b0590,{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0xb8,0x38,0x84,0x00},12},
    {"expressions",0x0435ec20,{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x53,0x48,0x83,0xec,0x78,0xc5,0xf8,0x29},9}
};
inline constexpr size_t count=sizeof(stages)/sizeof(Stage);
inline constexpr uint32_t firstId=pose_pass::eventId+1;
inline constexpr bool owns(uint32_t id){return id>=firstId && id-firstId<count;}
inline constexpr size_t find(uint64_t rva){
    for(size_t i=0;i<count;++i)if(stages[i].rva==rva)return i;
    return count;
}
struct Slot {
    Job original{},pending{};
    void *owner{};
    uint32_t generation{};
    std::atomic<Job> active{};
    std::atomic<bool> observed{};
};
inline std::array<Slot,count> slots{};

// The host installs each entry once during startup, before any game worker
// runs. Its original remains valid for the host lifetime, even after detach.
template<size_t I> uint8_t run(void *frame){
    auto &slot=slots[I];
    auto fn=slot.active.load(std::memory_order_acquire);
    if(!fn)return slot.original(frame);
    if(!slot.observed.load(std::memory_order_relaxed))
        slot.observed.store(true,std::memory_order_relaxed);
    return fn(frame);
}
inline constexpr std::array<Job,count> workers{run<0>,run<1>,run<2>};
using Connect=Job(*)(size_t index,Job worker);

// Caller serializes registration, startup and removal with the route mutex.
inline Status subscribe(size_t index,void *owner,Job fn,void *original,const uint8_t *expected,
                        uint32_t length,Handle *out,Connect connect){
    if(index>=count)return unsupported;
    if(!owner || !fn || !out || (length && !expected))return bad_request;
    auto &slot=slots[index];
    const auto &stage=stages[index];
    if(length>sizeof(stage.entry) || (length && std::memcmp(stage.entry,expected,length)))return missing;
    if(slot.owner)return static_cast<Status>(4);
    if(slot.generation==UINT32_MAX)return capacity;
    if(!slot.original){
        if(!connect)return unsupported;
        slot.original=connect(index,workers[index]);
        if(!slot.original)return unavailable;
    }
    if(original)std::memcpy(original,&slot.original,sizeof slot.original);
    slot.observed.store(false,std::memory_order_relaxed);
    slot.owner=owner;
    slot.pending=fn;
    *out={firstId+static_cast<uint32_t>(index),++slot.generation};
    return success;
}
inline void start(){
    for(auto &slot:slots)slot.active.store(slot.pending,std::memory_order_release);
}
inline Status remove(void *owner,Handle h){
    if(!owner || !owns(h.id))return missing;
    auto &slot=slots[h.id-firstId];
    if(slot.owner!=owner || slot.generation!=h.generation)return missing;
    slot.active.store(nullptr,std::memory_order_release);
    slot.owner=nullptr;
    slot.pending=nullptr;
    return success;
}
inline void forget(void *owner){
    if(!owner)return;
    for(uint32_t i=0;i<count;++i)if(slots[i].owner==owner)
        remove(owner,{firstId+i,slots[i].generation});
}
}
