#pragma once
#include "stock.h"
#include "script_api.h"
#include <algorithm>
namespace story {
using stock::Ptr;
using stock::sample;
constexpr uint64_t base=0x5649534553544f00ull;
inline bool known(uint64_t id){return id>base && id<=base+9 && id!=base+2;}
scripts::Status service(uint64_t,scripts::Packet&);
void tick();
inline bool profile(const vice::Host &h) {
    constexpr uint8_t call[]{65,87,65,86,65,84,86,87,85,83,72,131,236,48,72,139,65,8};
    constexpr uint8_t alloc[]{86,87,83,72,131,236,48,72,141,92,36,40,72,137,206,72,137,215};
    constexpr uint8_t arena[]{72,139,5,193,12,64,10,72,137,30,72,141,136,255,255,31,0,72};
    return stock::matches(h,0x3de1f10,call) && stock::matches(h,0x7cd470,alloc) && stock::matches(h,0x7cd4b0,arena);
}
template<class T=Ptr> T read(Ptr p,size_t k=0,T fallback=T{}){
    T x{};return sample(p,k,x)?x:fallback;
}
inline Ptr kind(Ptr object){return read(object)&0x00ffffffffffffffull;}
inline Ptr module(Ptr program,uint32_t name){
    if(!name || !program)return 0;
    if(read<uint32_t>(program,16)==name)return program;
    const auto n=read<uint32_t>(program,324);
    const auto table=read(program,328);
    if(n>512 || !table)return 0;
    for(uint32_t i=0;i<n;i++){
        if(read<uint32_t>(table,24*i+8)!=name)continue;
        auto p=read(table,24*i);
        return read<uint32_t>(p,16)==name?p:0;
    }
    return 0;
}
inline Ptr type(Ptr program,uint32_t n){
    auto types=read(program,48);
    auto p=types+136ull*n;
    return types && read<uint32_t>(p,28)==n && read(p,80)==program?p:0;
}
struct Dictionary {
    Ptr source{},data{};
    unsigned size{},stride{},key{},value{},live{};
    bool load(Ptr p){
        if(!p || read<uint32_t>(kind(p),52)!=0x8000004au)return false;
        source=p;data=read(p,16);
        auto unused=read<uint32_t>(p,36,UINT32_MAX);
        size=read<uint32_t>(p,24,UINT32_MAX);
        if(size>100000 || unused>size)return false;
        live=size-unused;
        if(!size)return true;
        stride=read<uint32_t>(data,16);
        key=read<uint8_t>(p,41);
        value=read<uint16_t>(p,44);
        return data && key>=8 && stride>=key+4 && stride<=256;
    }
    template<class F> bool each(F visit) const {
        unsigned valid=0;
        for(unsigned i=0;i<size;i++){
            auto row=data+40+stride*i;
            int32_t hash{};
            if(!sample(row,0,hash))return false;
            if(hash<0)continue;
            uint32_t node{};
            if(!sample(row,key,node) || !visit(node,row))return false;
            ++valid;
        }
        return valid==live && data==read(source,16) && size==read<uint32_t>(source,24,UINT32_MAX);
    }
    bool list(std::vector<uint32_t>& ids)const {
        std::vector<uint32_t> next;
        if(!each([&](uint32_t id,Ptr){next.push_back(id);return true;}))return false;
        ids.swap(next);return true;
    }
};
struct State {BOOL running,ticking,busy;int nodes;};
static_assert(sizeof(State)==16);
enum class Phase {idle,queued,running,completed,blocked,unavailable,faulted};
struct Request {
    Phase phase{};
    uint32_t node{},code{};
    uint64_t deadline{},next{},cooldown{};
    bool passing{};
    bool pending()const{return phase==Phase::queued || phase==Phase::running;}
    bool submit(uint64_t now,uint32_t id,bool pass,uint32_t result){
        if(!id || result>4 || pending() || now<cooldown || phase==Phase::faulted)return false;
        phase=Phase::queued;node=id;code=result;passing=pass;deadline=now+5000;next=0;return true;
    }
    void finish(Phase value,uint64_t now){
        if(phase==Phase::running || value==Phase::completed)cooldown=now+30000;
        phase=value;
    }
};
}
