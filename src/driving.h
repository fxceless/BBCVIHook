#pragma once
#include "stock.h"
#include <cmath>
#include <array>
namespace driving {
using stock::Ptr;
using stock::sample;
using vice::Entity;
struct Wheel {float radius,radians,load,share;uint32_t driven;};
inline bool supported(const vice::Host& h) {
    constexpr uint8_t vehicle[]{86,72,131,236,32,232,118,34,112,255};
    constexpr uint8_t tire[]{65,137,208,65,141,64,226,131,248,21};
    constexpr uint8_t pedal[]{72,131,236,56,139,68,36,96,77,139};
    constexpr uint8_t data[]{72,139,5,253,193,225,5,65,137,207,76,137,195,77,137,200};
    constexpr uint8_t wheels[]{190,6,166,5,131,193,50,15,183,4,72,72};
    constexpr uint8_t gear[]{110,119,182,5,131,193,16,15,183,4,72,72};
    constexpr uint8_t control[]{190,178,207,5,131,193,12,15,183,4,72,72};
    constexpr uint8_t store[]{222,167,189,5,131,193,23,15,183,4,72,72};
    constexpr uint8_t present[]{30,249,120,10,131,193,16,102,131,60,72,255};
    return stock::matches(h,0xd35050,vehicle) && stock::matches(h,0x52eb880,tire)
        && stock::matches(h,0x5299a50,pedal) && stock::matches(h,0xfad9bc,data) &&
        stock::matches(h,0x515d92e,wheels) && stock::matches(h,0x505687e,gear) &&
        stock::matches(h,0x4ec2d2e,control) && stock::matches(h,0x4fe380e,store) &&
        stock::matches(h,0x42e6ce,present);
}
constexpr uint32_t mass=0x4bc594cb,limit=0x03f0e258,turn=0xa53eb712,grip=0x6fad1258,
    speed=0xb52d7a76,shift=0x138d6563,count=0xf74439d3,ratio=0x1a356ef1;
constexpr uint32_t brake=0x16aa4ad2,split=0x5ae5dd39,loss=0x320358ff,steering=0x4e509b0d,
    parking=0x69876089,wheelMass=0x80efa1c7;
inline unsigned chassis(uint32_t k){
    switch(k){
        case brake:return 180;case split:return 256;case loss:return 264;
        case steering:return 8;case parking:return 204;case wheelMass:return 392;
        default:return 0;
    }
}
inline bool allowed(uint32_t k,float x){
    if(!std::isfinite(x))return false;
    if(k==mass)return x>1 && x<1e6;
    if(k==limit || k==turn || k==speed || k==shift)return x>0 && x<10000;
    if(k==split)return x>=0 && x<=1;
    if(k==steering)return x>0 && x<1.571f;
    if(k==wheelMass)return x>0 && x<1000;
    if(k==grip || chassis(k))return x>0 && x<10;
    if(k-ratio<16)return std::abs(x)<100 && (k==ratio?x<0:x>0);
    return false;
}
inline bool wheel_info(Ptr ptr,Wheel& out){
    uint8_t flags{};
    if(!sample(ptr,0xa7c,out.radius) || !sample(ptr,20,out.radians) || !sample(ptr,0xbbc,out.load) ||
       !sample(ptr,8,out.share) || !sample(ptr,0x1198,flags))return false;
    out.driven=(flags>>4)&1;
    return std::isfinite(out.radius) && std::isfinite(out.radians) && std::isfinite(out.load) && std::isfinite(out.share);
}
inline bool plate_capable(const vice::Host& h){
    constexpr uint8_t code[]{184,17,5,0,0,72,141,21,212,113,213,5,196,226,120,247};
    return supported(h) && stock::matches(h,0x4e681d0,code);
}
inline bool plate(const char* text,uint64_t& packed){
    if(!text || !*text || strnlen(text,9)>8)return false;
    char chars[8];std::memset(chars,' ',8);
    for(int i=0;i<8 && text[i];i++){
        char c=text[i];
        if(c>='a' && c<='z')c=char(c-32);
        if(c!=' ' && !(c>='A' && c<='Z') && !(c>='0' && c<='9'))return false;
        chars[i]=c;
    }
    std::memcpy(&packed,chars,8);
    return true;
}
bool camera_supported();
void tick(bool reset);
}
