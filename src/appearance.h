#pragma once
#include "script_api.h"
#include "title_checks.h"
#include <array>
namespace appearance {
using stock::Ptr;
using vice::Entity;
constexpr uint64_t load=0x564953454f434c31ull, item=0x564953454f434931ull,
    model=0x564953454d4f5231ull,prompt=0x5649534549505431ull,breaking=0x5649534546524731ull;
inline bool known(uint64_t id){return id==load || id==item || id==model || id==prompt || id==breaking;}
scripts::Status service(uint64_t,scripts::Packet&);
void tick();
struct Piece {uint32_t id,slot;};
struct Keyed {Piece piece;uint8_t key[12];BOOL present;};
struct Slider {uint32_t key;float value;};
struct Group {const uint32_t *keys;uint32_t count,reserved;};
struct alignas(16) Key {uint32_t id,pack,flags,pad;};
static_assert(sizeof(Keyed)==24 && sizeof(Piece)==8 && sizeof(Group)==16 && sizeof(Slider)==8);
inline bool valid(uint32_t id){return id && uint16_t(id)!=65535;}
inline bool pieceAt(Ptr meta,unsigned index,Piece &piece,Ptr &source){
    Ptr block{},def{};
    if(index>=512 || !stock::sample(meta,360+8*(index/3),block) || !block)return false;
    Ptr row=block+40*(index%3);
    return stock::sample(row,0,def) && stock::sample(def,80,piece) && stock::sample(row,8,source);
}
inline bool extract(Ptr source,uint32_t id,uint8_t *out){
    std::array<uint8_t,12> bytes{};
    for(size_t i=0;id && i<=32;i+=4){
        if(!stock::sample(source,i,bytes))break;
        uint32_t hash{};std::memcpy(&hash,bytes.data(),4);
        if(hash==id && bytes[11]==255){std::memcpy(out,bytes.data(),12);return true;}
    }
    return false;
}
}
