#pragma once
#include "stock.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace arms {
using namespace stock;
inline bool definitions(const vice::Host &h) {
    constexpr uint8_t fn[]{65,87,65,86,65,84,86,87,83,72,131,236,40,133,201,15};
    return matches(h,0x81790,fn);
}
inline bool ammunition(const vice::Host &h) {
    constexpr uint8_t pool[]{65,87,65,86,65,84,86,87,85,83,72,131,236,64,72,131};
    constexpr uint8_t item[]{86,87,72,131,236,40,72,137,206,232,82,220,150,255,72,141};
    return matches(h,0x1016b00,pool) && matches(h,0x1018110,item);
}
struct Ammo {uint32_t weapon; int magazine,rounds,total;};
struct Load {
    Ptr weapon,record;
    Ammo data;
    bool read(Ptr item,Ptr ped,Ptr type) {
        Ptr cls{},owner{},who{},source{};
        if(!ped || !sample(item,0,cls) || cls!=type ||
            !sample(item,0x11c8,owner) || owner<0x10070 || !sample(owner-112,0,who) || who!=ped ||
            !sample(item,0x11a8,source) || source<65536 ||
            !sample(item,0xe90,data.weapon) || !data.weapon || !sample(source,4,data.magazine) ||
            !sample(source,12,data.rounds) || !sample(source,16,data.total))return false;
        weapon=item;record=source;
        return data.magazine>=0 && data.magazine<=100000 && data.total>=data.rounds &&
            data.rounds>=0 && data.total<=100000;
    }
    static bool exchange(Ptr addr,int old,int next){
        if(addr%4 || addr<65536)return false;
        __try {return InterlockedCompareExchange(reinterpret_cast<volatile long*>(addr),next,old)==old;}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool update(int rounds,int total) const{
        if(rounds<0 || total<rounds || total>100000 || rounds>std::max(data.rounds,data.magazine))return false;
        if(!exchange(record+12,data.rounds,rounds)) return false;
        if(!exchange(record+16,data.total,total)){
            exchange(record+12,rounds,data.rounds);
            return false;
        }
        uint32_t copy{};
        if(sample(weapon,0x1198,copy) && copy>>16==uint16_t(data.total))
            exchange(weapon+0x1198,int(copy),int((copy&65535)|(uint32_t(total)<<16)));
        int a{},b{};
        return sample(record,12,a) && sample(record,16,b) && a==rounds && b==total;
    }
};
inline unsigned stat(const char* key) {
    if(!key)return 0;
    if(!_stricmp(key,"accuracy_spread"))return 36;
    if(!_stricmp(key,"recoil_accuracy_max"))return 80;
    if(!_stricmp(key,"recoil_error_time"))return 84;
    if(!_stricmp(key,"recoil_recovery_rate"))return 88;
    return 0;
}
void reset();
}
