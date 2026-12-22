#pragma once
#include "bridge_abi.h"
#include <atomic>
#include <cstring>

namespace scripts::pose_pass {
// The private host already evaluates this title's skeletons. A request for
// this one pass subscribes to that existing event, never the script dispatcher.
using Evaluate=void(*)(uintptr_t skeleton,uintptr_t frame,uintptr_t map);
using Event=void(*)(Evaluate,uintptr_t,uintptr_t,uintptr_t);
using SubscribePass=Evaluate(*)(Event);
inline constexpr uint64_t titlePass=0x04da5740;
inline constexpr uint8_t signature[]={0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53};
inline constexpr uint32_t eventId=0x504f5345;
inline std::atomic<Evaluate> active{};
inline Evaluate pending{};
inline void *subscriber{};
inline uint32_t generation{};
inline std::atomic<bool> observed{};

// These values are local to the current worker. There are no locks or
// allocations on the animation path. The caller manages the frame lifetime.
inline void evaluate(Evaluate previous,uintptr_t skeleton,uintptr_t frame,uintptr_t map){
    auto f=active.load(std::memory_order_acquire);
    if(!f){previous(skeleton,frame,map);return;}
    if(!observed.load(std::memory_order_relaxed))observed.store(true,std::memory_order_relaxed);
    f(skeleton,frame,map);
}
// All control operations below run under the host's registration lock.
inline Status subscribe(void *owner,Evaluate fn,void *original,const uint8_t*expected,uint32_t bytes,
                        Handle *out,SubscribePass service){
    if(!owner || !fn || !out || (bytes && !expected))return bad_request;
    if(bytes>sizeof(signature) || (bytes && std::memcmp(expected,signature,bytes)))return missing;
    if(!service)return unsupported;
    if(subscriber)return static_cast<Status>(4);
    if(generation==UINT32_MAX)return capacity;
    auto previous=service(evaluate);
    if(!previous)return unavailable;
    if(original)std::memcpy(original,&previous,sizeof previous);
    *out={eventId,++generation};
    subscriber=owner;pending=fn;observed=false;
    return success;
}
inline void start(){
    active.store(pending,std::memory_order_release);
}
inline Status remove(void* owner,Handle handle){
    if(!owner || subscriber!=owner || handle.id!=eventId || handle.generation!=generation)return missing;
    active.store(nullptr,std::memory_order_release);
    pending=nullptr;subscriber=nullptr;
    return success;
}
inline void forget(void* owner){
    if(owner && subscriber==owner)remove(owner,{eventId,generation});
}
}
