#pragma once
#include "stock.h"
#include <algorithm>
#include <vector>
namespace world {
using namespace vice;
struct Pool {
    uintptr_t base;
    uint32_t step,limit,used,pad;
    uintptr_t pages,free_list,generations;
    uint32_t mask,reserved;
    bool valid() const {
        return base>=65536 && generations>=65536 && base<0x7fff00000000ull && generations<0x7fff00000000ull
            && step>=64 && step<=16384 && limit && limit<=65536 && used<=limit && mask;
    }
};
static_assert(sizeof(Pool)==56);
inline bool readable(const Host &h,int kind,Pool &p) {
    static constexpr uint32_t keys[]{0xabb6918,0xabbe8c8,0xabbe2e8};
    return kind>=0 && kind<3 && stock::sample(stock::anchor(h,keys[kind]),0,p) && p.valid();
}
inline bool ref_supported(const Host &h) {
    static constexpr uint8_t convert[]{65,86,86,87,83,72,131,236,56,197,248,87,192,72,137,214};
    return stock::matches(h,0x2a6520,convert);
}
inline bool pickup_supported(const Host &h) {
    static constexpr uint8_t owner[]{86,72,131,236,48,72,141,116,36,44,72,137,241,232,222,208};
    static constexpr uint8_t key[]{86,87,72,131,236,40,72,137,214,72,137,207,232,63,79,71};
    return stock::matches(h,0xa54d90,owner) && stock::matches(h,0xcb5fd0,key);
}
inline bool valid(Entity id) {
    for (auto x:{id.low,id.high}) if (!x || uint32_t(x)==UINT32_MAX || (x>>32)==UINT32_MAX) return false;
    return true;
}
template<class Convert,class Visit>
bool each(const Pool &p,int kind,Convert convert,Visit visit) {
    if(!p.valid() || kind<0 || kind>2) return false;
    std::vector<uint32_t> flags(p.limit);
    SIZE_T got{};
    auto bytes=p.limit*sizeof(uint32_t);
    if (!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(p.generations),flags.data(),bytes,&got) || got!=bytes) return false;
    for(size_t i=0;i<p.limit;i++) {
        if ((flags[i]&p.mask)!=p.mask) continue;
        uintptr_t item=p.base+i*p.step;
        uint8_t type{};
        if (kind!=1 && (!stock::sample(item,48,type) || type!=(kind==0?3:4))) continue;
        auto id=convert(item);
        if (valid(id)) visit(item,id);
    }
    return true;
}
struct Ownership {
    uint32_t thread,script;
    int vehicles,peds,objects;
    int &counter(int k){return k==0?peds:k==1?vehicles:objects;}
};
static_assert(sizeof(Ownership)==20);
struct MarkerInfo {uint32_t style,sprite,category;float scale;};
inline bool marker_supported(const Host& h) {
    constexpr uint8_t read[]{76,139,53,178,198,91,7,73,139,86,40,137,217,73,139,62};
    return stock::matches(h,0x60a16f,read);
}
inline bool marker(uintptr_t base,int id,MarkerInfo &out){
    struct Table {uintptr_t data;uint32_t step,count;} p{};
    auto slot=uint32_t(id)>>8;
    if(!id || !stock::sample(base,0,p) || !p.data || p.step!=336 || slot>=p.count || p.count>0x1000000)return false;
    unsigned char row[336];
    if(!stock::sample(p.data,size_t(slot)*336,row) || row[330])return false;
    int actual{};uintptr_t sprite{};
    std::memcpy(&actual,row+320,4);
    if(actual!=id)return false;
    MarkerInfo m{};
    std::memcpy(&m.style,row+136,4);
    std::memcpy(&m.scale,row+232,4);
    std::memcpy(&m.category,row+272,4);
    std::memcpy(&sprite,row+296,8);
    if(sprite && !stock::sample(sprite,8,m.sprite))return false;
    out=m;
    return true;
}
bool supported(const char*);
uintptr_t find_vehicle(Entity ref);
}
