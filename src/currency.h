#pragma once
#include "stock.h"
#include "script_api.h"
#include <algorithm>
namespace currency {
constexpr uint64_t change=0x5649534543415331ull, credit=0x56495345424b4352ull,
    debit=0x56495345424b4442ull,room=0x56495345424b524dull;
constexpr int64_t ceiling=999999999;
constexpr uint32_t wallet=0x96f2de61u,checking=0x545aa73au,stash=0xa1768710u;
inline bool known(uint64_t id){return id==change || id==credit || id==debit || id==room;}
inline int64_t adjust(int64_t before,int64_t delta){
    if(delta>=ceiling-before)return ceiling;
    if(delta<=-before)return 0;
    return before+delta;
}
struct Slot {
    uint64_t key[2],instance[2];
    int64_t amount;
    uint64_t reserved;
    uint32_t id,tail;
};
static_assert(sizeof(Slot)==56);
struct alignas(16) Offers {
    uint32_t cap=4,count=0;
    Slot *data=nullptr;
    Slot local[4]{};
    int64_t sum(bool pay) const {
        if(!data || count>cap || count>64)return -1;
        int64_t result=0;
        for(unsigned i=0;i<count;i++){
            auto &slot=data[i];
            if(slot.amount<0 || slot.amount>ceiling)return -1;
            if(pay && !(slot.key[0] && slot.key[1] && slot.id))continue;
            result=adjust(result,slot.amount);
        }
        return result;
    }
};
inline bool supported(const vice::Host& h){
    struct Test {uint32_t at;uint8_t sig[7];};
    constexpr Test routines[]{
        {0x3338d40,{86,72,139,5,88,232,135}},{0x129270,{72,137,208,72,133,210,116}},
        {0x11fc930,{77,133,201,15,143,167,126}},{0x2ec2410,{72,131,236,40,137,208,72}},
        {0x8f8c70,{65,87,65,86,65,84,86}},{0x2eba520,{65,87,65,86,86,87,85}},
        {0x15a4f20,{65,86,86,87,83,72,129}},{0xbfe920,{65,87,65,86,86,87,83}},
        {0xdaaba0,{86,87,83,72,131,236,32}},{0x4d9c130,{233,27,0,0,0,204,204}},
        {0x2ec22c0,{65,87,65,86,65,84,86}},{0x5b66d00,{233,139,188,33,252,204,204}}};
    if(!stock::has_closet(h))return false;
    for(auto& r:routines)if(!stock::matches(h,r.at,r.sig))return false;
    return true;
}
scripts::Status service(uint64_t,scripts::Packet&);
}
