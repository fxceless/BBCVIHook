#pragma once
#include "catalog_edit.h"
#include "title_checks.h"
namespace equipment {
using stock::Ptr;
struct Registration {
    uint32_t key{},spec{},source{},weaponModel{},specModel{},label{},changes{};
    uint64_t icon{},original{};
    std::string name,art;
};
struct Catalog {
    Ptr base{},address{};
    stock::Index header{};
    std::map<uint32_t,uint32_t> rows;
    bool open(Ptr arena,Ptr list){
        if(arena<65536 || !stock::sample(list,0,header) || !header.used || header.used>header.capacity ||
           header.capacity>4096 || !header.offsets || list%8)return false;
        rows.clear();
        for(unsigned i=0;i<header.used;i++){
            uint32_t delta{},key{};
            if(!stock::sample(header.offsets,4*i,delta) || !delta || !stock::sample(arena+delta,32,key) ||
               !key || !rows.emplace(key,delta).second)return false;
        }
        base=arena;address=list;
        return true;
    }
    Ptr entry(uint32_t key)const{
        auto it=rows.find(key);uint8_t ready{};
        if(it==rows.end() || !stock::sample(base+it->second,25,ready) || !ready)return 0;
        return base+it->second;
    }
    uint32_t reverse(Ptr row)const{
        uint32_t id{};
        return stock::sample(row,32,id) && entry(id)==row?id:0;
    }
    bool prepare(uint32_t key,Ptr row,uint32_t *index){
        if(!index || !key || row<=base || row-base>UINT32_MAX || header.used>=4096 || rows.count(key))return false;
        auto sorted=rows;sorted.emplace(key,uint32_t(row-base));
        for(auto &[_,offset]:sorted)*index++=offset;
        return true;
    }
    bool publish(uint32_t* data,bool undo=false){
        auto live=reinterpret_cast<stock::Index*>(address);
        auto value=header.used+1;
        auto old=reinterpret_cast<void*>(header.offsets);
        auto slot=reinterpret_cast<void*volatile*>(&live->offsets);
        __try{
            if(undo){
                if(live->used!=value || live->offsets!=Ptr(data))return false;
                InterlockedExchange(reinterpret_cast<volatile LONG*>(&live->used),LONG(header.used));
                if(InterlockedCompareExchangePointer(slot,old,data)!=data)return false;
                live->capacity=header.capacity;return true;
            }
            if(std::memcmp(live,&header,sizeof header) || !data || value>4096)return false;
            if(InterlockedCompareExchangePointer(slot,data,old)!=old)return false;
            live->capacity=value;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&live->used),LONG(value));
            return true;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
};
inline bool pair(Catalog &arms,Catalog &specs,Registration &request){
    if(!request.key || !request.spec || !request.source || arms.rows.count(request.key) ||
        specs.rows.count(request.spec))return false;
    auto row=specs.entry(request.source);
    if(row){
        Ptr link{};
        request.specModel=request.source;
        if(!stock::sample(row,40,link))return false;
        request.weaponModel=arms.reverse(link);
        return request.weaponModel!=0;
    }
    auto weapon=arms.entry(request.source);
    if(!weapon)return false;
    for(auto &[id,_]:specs.rows){
        Ptr link{};
        if(stock::sample(specs.entry(id),40,link) && link==weapon){
            request.weaponModel=request.source;request.specModel=id;return true;
        }
    }
    return false;
}
bool ready();
bool add(Registration&);
const std::map<uint32_t,Registration>& entries();
}
