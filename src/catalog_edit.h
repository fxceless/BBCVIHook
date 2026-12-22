#pragma once
#include "stock.h"
#include <algorithm>
#include <memory>
#include <map>
#include <string>
#include <set>
#include <cstring>
// The game keeps pointers to published records in existing inventory items.
// Keep a bounded set of immutable snapshots until process shutdown.
namespace catalog {
using stock::Ptr;
using stock::sample;
struct List {Ptr data{}; uint16_t count{};};
inline bool same(List a,List b){return a.data==b.data && a.count==b.count;}
inline bool swap_list(Ptr addr,List was,List next) {
    if(addr<65536 || addr%8 || (!next.data && next.count))return false;
    auto data=reinterpret_cast<void*volatile*>(addr);
    auto size=reinterpret_cast<volatile short*>(addr+8);
    auto a=reinterpret_cast<void*>(was.data),b=reinterpret_cast<void*>(next.data);
    __try {
        if(*data!=a || uint16_t(*size)!=was.count)return false;
        if(next.count>=was.count){
            if(InterlockedCompareExchangePointer(data,b,a)!=a)return false;
            if(uint16_t(InterlockedCompareExchange16(size,short(next.count),short(was.count)))==was.count)return true;
            InterlockedCompareExchangePointer(data,a,b);
        }else{
            if(uint16_t(InterlockedCompareExchange16(size,short(next.count),short(was.count)))!=was.count)return false;
            if(InterlockedCompareExchangePointer(data,b,a)==a)return true;
            InterlockedCompareExchange16(size,short(was.count),short(next.count));
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){}
    return false;
}
struct Arena {
    size_t bytes{};
    std::vector<std::unique_ptr<unsigned char[]>> buffers;
    template<class T> T* reserve(size_t count) {
        if(!count || count>65536 || bytes+count*sizeof(T)>160*1024*1024 || buffers.size()>=4096)return nullptr;
        auto data=std::make_unique<unsigned char[]>(count*sizeof(T));
        T *ptr=reinterpret_cast<T*>(data.get());
        buffers.push_back(std::move(data));
        bytes+=sizeof(T)*count;
        return ptr;
    }
};
template<size_t Width> struct Record {
    uint32_t key;
    unsigned char rest[Width-4];
    template<class T> T at(size_t pos) const {
        T value{};
        if(pos<=Width-sizeof(T))std::memcpy(&value,reinterpret_cast<const char*>(this)+pos,sizeof(T));
        return value;
    }
    template<class T> void put(size_t pos,T value) {
        if(pos<=Width-sizeof(T))std::memcpy(reinterpret_cast<char*>(this)+pos,&value,sizeof(T));
    }
};
template<class T> bool snapshot(Ptr addr,List& l,std::vector<T>& rows){
    if(!sample(addr,0,l) || (l.count && l.data<65536))return false;
    rows.resize(l.count);
    SIZE_T n=0,bytes=rows.size()*sizeof(T);
    if(bytes && (!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(l.data),rows.data(),bytes,&n) || n!=bytes))return false;
    List after{};
    return sample(addr,0,after) && same(after,l);
}
template<class T> struct Edition {
    Ptr addr{};
    List original{},live{};
    std::vector<T> rows;
    bool connect(Ptr p) {
        if(!p)return false;
        if(addr){
            List found{};
            return p==addr && sample(addr,0,found) && same(found,live);
        }
        if(!snapshot(p,original,rows))return false;
        live=original;addr=p;return true;
    }
    bool publish(Arena &memory,std::vector<T> next) {
        if(!addr || next.size()>65535)return false;
        auto data=memory.reserve<T>(std::max<size_t>({live.count,next.size(),1}));
        if(!data)return false;
        std::copy(next.begin(),next.end(),data);
        List replacement{Ptr(data),uint16_t(next.size())};
        if(!swap_list(addr,live,replacement))return false;
        live=replacement;
        rows.swap(next);
        return true;
    }
    bool restore() {
        if(!addr)return true;
        if(!same(live,original) && !swap_list(addr,live,original))return false;
        addr=0;rows.clear();
        return true;
    }
};
template<size_t Width> struct Sorted:Edition<Record<Width>> {
    using Row=Record<Width>;
    std::set<uint32_t> ours;
    static bool compare(const Row& a,const Row& b){return a.key<b.key;}
    bool open(Ptr p){
        return this->connect(p) && !this->rows.empty() && std::is_sorted(this->rows.begin(),this->rows.end(),compare);
    }
    const Row* find(uint32_t key) const {
        const auto &v=this->rows;
        auto it=std::lower_bound(v.begin(),v.end(),Row{key},compare);
        return it==v.end() || it->key!=key?nullptr:&*it;
    }
    bool insert(Arena &memory,Row value){
        if(!value.key || find(value.key))return false;
        auto next=this->rows;
        next.insert(std::lower_bound(next.begin(),next.end(),value,compare),value);
        auto copy=ours;copy.insert(value.key);
        if(!this->publish(memory,std::move(next)))return false;
        ours.swap(copy);
        return true;
    }
    bool erase(Arena &memory,uint32_t key){
        if(!ours.count(key)||!find(key))return false;
        if(ours.size()==1)return reset();
        auto next=this->rows;
        next.erase(std::lower_bound(next.begin(),next.end(),Row{key},compare));
        if(!this->publish(memory,std::move(next)))return false;
        ours.erase(key);return true;
    }
    bool reset(){if(!this->restore())return false;ours.clear();return true;}
};
inline bool supported(const vice::Host &h,const char *name) {
    constexpr uint8_t item[]{72,131,236,40,72,133,210,117,25,72,139,5,192,214,135,7};
    constexpr uint8_t shop[]{65,86,86,87,85,83,72,131,236,32,76,139,53,31,220,209,6,77,133,246,15};
    constexpr uint8_t award[]{65,86,86,87,83,72,131,236,40,72,137,214,137,202,72,139,13,243,200,236,8};
    constexpr uint8_t cost[]{86,87,83,133,210,15,136,206,0,0,0,72,139,5,118,39,43,9,68,15,183};
    if(!std::strncmp(name,"itemInfo",8))return stock::matches(h,0x3339ed0,item);
    if(!std::strncmp(name,"shopItem",8))return stock::matches(h,0x3e9b220,shop);
    if(!std::strncmp(name,"award",5))return stock::matches(h,0x1ceb8f0,award);
    if(!std::strncmp(name,"itemPrice",9))return stock::matches(h,0x1907320,cost);
    return false;
}
struct WheelEntry {uint32_t id,base,icon,model,label;std::string name;};
struct WheelTables {
    Sorted<64> index;
    Sorted<48> models;
    Sorted<104> items;
    Sorted<40> prices;
    bool connect(Ptr money,Ptr info){
        return money && info && index.open(money+24) && prices.open(money+48) &&
            items.open(info+88) && models.open(info+272);
    }
    bool add(Arena &,const WheelEntry&);
};
bool ready();
bool register_wheel(const WheelEntry&);
void keep_item(uint32_t);
bool decorate(uint32_t,uint32_t,const std::string&,uint64_t,uint64_t,uint32_t&);
bool rename(uint32_t,uint32_t,const std::string&);
std::vector<WheelEntry> registrations();
void reset();
}
extern "C" BOOL itemInfoAdd(uint32_t,uint32_t);
extern "C" BOOL itemInfoHas(uint32_t);
extern "C" BOOL itemInfoRemove(uint32_t);
