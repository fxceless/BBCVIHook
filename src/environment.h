#pragma once
#include "stock.h"
#include <array>
#include <cmath>
#include <mutex>
#include <map>
namespace environment {
constexpr uint64_t get=0x5649534554435647ull, set=0x5649534554435631ull, clear=0x5649534554435630ull;
inline bool supported(const vice::Host& h) {
    constexpr uint8_t frame[]{86,133,201,15,142,185,0,0,0,197,250,16,5,87,210,209};
    constexpr uint8_t submit[]{86,87,72,131,236,56,197,248,41,116,36,32,197,248,87,192};
    return stock::matches(h,0x52a9c70,frame) && stock::matches(h,0x52a9890,submit);
}
struct Row {int slot;float low,high;};
struct alignas(16) Modifier {
    int version=1,count=0;
    Row* values=nullptr;
    char reserved[56]{};
    unsigned flags=4,pad=0;
    int priority=13100,duration=-1;
    float weight=1;
};
static_assert(sizeof(Modifier)==96 && offsetof(Modifier,flags)==72);
struct State {
    std::map<uint32_t,int> positions;
    std::map<uint32_t,float> values;
    uintptr_t table{};
    bool index(uintptr_t base) {
        if(!base)return false;
        if(base==table && !positions.empty())return true;
        positions.clear();
        for(int i=0;i<4096;i++){
            struct Key {int slot;uint32_t hash;} key{};
            if(!stock::sample(base,i*24,key) || key.slot!=i)break;
            if(key.hash)positions.try_emplace(key.hash,i);
        }
        table=base;
        return !positions.empty();
    }
    bool assign(uint32_t key,float value) {
        if(!std::isfinite(value)||!positions.count(key)||(values.size()>=256 && !values.count(key)))return false;
        values[key]=value;
        return true;
    }
    bool drop(uint32_t key){
        if(key)return values.erase(key)>0;
        bool any=!values.empty();values.clear();return any;
    }
    int snapshot(Row *rows) const {
        int n=0;
        for(auto [key,x]:values){
            auto pos=positions.find(key);
            if(pos!=positions.end())rows[n++]={pos->second,x,x};
        }
        return n;
    }
};
void frame();
bool read(uint32_t,float&);
bool change(uint32_t,float);
bool release(uint32_t);
}
