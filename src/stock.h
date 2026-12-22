#pragma once
#include "mission.h"
#include <vector>
#include <optional>
#include <type_traits>

// Read-only game data for the 1.0.2.1 story profile. Copy values into snapshots.
// No address supplied by a mod is used to select a record.
namespace stock {
using Ptr=uintptr_t;
inline bool profile(const vice::Host &h) {
    return h.image && h.stamp==0x6af783d4 && h.image_size==0xb06d000;
}
template<typename T> bool sample(Ptr root,size_t offset,T &out) {
    static_assert(std::is_trivially_copyable_v<T>);
    constexpr auto ceiling=UINT64_C(0x00007fffffffffff);
    if (root<65536 || root>ceiling-sizeof(T) || offset>ceiling-root-sizeof(T)) return false;
    SIZE_T got{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(root+offset),&out,sizeof out,&got)
        && got==sizeof out;
}
inline Ptr anchor(const vice::Host &h,uint32_t offset) {
    Ptr p{};
    return profile(h) && scripts::title_read(h,h.image+offset,&p,sizeof p)?p:0;
}
template<size_t N> bool matches(const vice::Host &h,uint32_t offset,const uint8_t (&code)[N]) {
    uint8_t bytes[N];
    return profile(h) && scripts::title_read(h,h.image+offset,bytes,sizeof bytes) && !std::memcmp(bytes,code,N);
}
struct ItemIndex {
    Ptr first{};
    uint16_t size{};
    uint32_t at(unsigned n) const {
        uint32_t k{};
        return n<size && sample(first,104ull*n,k)?k:0;
    }
    Ptr info(uint32_t key) const {
        if (!key) return 0;
        unsigned base=0,span=size;
        while (span) {
            const auto half=span/2;
            auto k=at(base+half);
            if (k==key) return first+104ull*(base+half)+8;
            if (!k) return 0;
            if (k<key) {base+=half+1;span-=half+1;}
            else span=half;
        }
        return 0;
    }
};
inline ItemIndex items(const vice::Host &h) {
    static constexpr uint8_t lookup[]{72,131,236,40,72,133,210,117,25,72,139,5,192,214,135,7};
    if (!matches(h,0x3339ed0,lookup)) return {};
    auto manager=anchor(h,0xabb75a0);
    ItemIndex index{};
    if (!sample(manager,88,index) || !index.first || !index.size) return {};
    return index;
}
inline bool has_closet(const vice::Host &h) {
    static constexpr uint8_t get[]{72,139,5,49,135,199,7,72,133,192,116,11,139,136,156,0,0,0,233,89,237,95,253,49,192,195};
    return matches(h,0x2ede700,get);
}
inline Ptr player_inventory(const vice::Host &h) {
    if (!has_closet(h)) return 0;
    using Query=Ptr(*)();
    __try {return reinterpret_cast<Query>(h.image+0x2ede700)();}
    __except(EXCEPTION_EXECUTE_HANDLER) {return 0;}
}
struct Closet {
    Ptr children{};
    uint16_t size{};
    uint32_t at(unsigned n,bool native) const {
        Ptr child{},row{};
        uint32_t id{};
        if (n>=size || !sample(children,n*sizeof(Ptr),child) || !sample(child,56,row) || row<65544) return 0;
        // Native clients enumerate catalog keys. The script wardrobe uses the
        // inventory record's embedded hash. A modded row can have two names.
        return sample(native?row-8:row+8,0,id)?id:0;
    }
    bool contains(uint32_t id) const {
        if (id) for (unsigned n=0;n<size;n++) if (at(n,false)==id) return true;
        return false;
    }
};
inline bool closet(Ptr inventory,Closet &state) {
    Ptr parent{};
    state={};
    if (!sample(inventory,144,parent) || !sample(parent,8,state) ||
        state.size>4096 || (state.size && !state.children)) {state={};return false;}
    return true;
}
struct Round {uint32_t key;int kind;};
struct Slot {uint32_t key,round;};
struct Weapon {
    uint32_t key{},group{};
    std::vector<Slot> slots;
    uint32_t primary() const {return slots.empty()?0:slots.front().round;}
};
struct Catalog {
    uint32_t weapons_max{},ammo_max{};
    std::vector<Weapon> weapons;
    std::vector<Round> ammo;
    const Weapon *find(uint32_t key) const {
        for (auto &gun:weapons) if (gun.key==key) return &gun;
        return nullptr;
    }
};
struct Index {
    Ptr vft;
    uint32_t type,pad,capacity,used;
    Ptr offsets;
};
static_assert(sizeof(Index)==32);
inline std::optional<Catalog> inventory(const vice::Host &h) {
    auto arena=anchor(h,0xab83ec0),arms=anchor(h,0xa922fc0),rounds=anchor(h,0xa922f80);
    if (arena<65536 || arena>0x7ffeffffffffULL) return {};
    Catalog result;
    auto read_list=[&](Ptr root,Ptr vft,uint32_t type,uint32_t limit,uint32_t &capacity,auto visit) {
        Index list{},after{};
        if (!sample(root,0,list) || list.vft!=h.image+vft || list.type!=type ||
            list.used>list.capacity || list.capacity>limit) return false;
        capacity=list.capacity;
        for (unsigned i=0;i<list.used;++i) {
            uint32_t offset{},key{};
            if (!sample(list.offsets,4ull*i,offset) || !sample(arena+offset,32,key) || !visit(arena+offset,key))
                return false;
        }
        return sample(root,0,after) && !std::memcmp(&list,&after,sizeof list);
    };
    auto bullet=[&](Ptr row,uint32_t key) {
        Ptr details{};
        uint8_t kind{};
        if (!sample(row,16,details)) return false;
        result.ammo.push_back({key,sample(details,32,kind)?int(kind):-1});
        return true;
    };
    auto arm=[&](Ptr row,uint32_t key) {
        Ptr gun{},spec{},slots{};
        uint16_t count{};
        Weapon weapon;
        weapon.key=key;
        if (!sample(row,40,gun) || !sample(gun,16,spec) || !sample(spec,44,weapon.group) ||
            !sample(gun,272,slots) || !sample(gun,280,count) || count>16) return false;
        for (unsigned i=0;i<count;i++) {
            Slot slot{};
            Ptr ref{},round{};
            if (!sample(slots,i*sizeof(Ptr),ref) || !sample(ref,32,slot.key) ||
                !sample(ref,40,round) || (round && !sample(round,32,slot.round))) return false;
            weapon.slots.push_back(slot);
        }
        result.weapons.push_back(std::move(weapon));
        return true;
    };
    if (!read_list(rounds,0x63e9010,0xa7900485,512,result.ammo_max,bullet) ||
        !read_list(arms,0x63ea430,0xe3f5f1a0,4096,result.weapons_max,arm) ||
        arena!=anchor(h,0xab83ec0) || arms!=anchor(h,0xa922fc0) || rounds!=anchor(h,0xa922f80)) return {};
    return result;
}
}
