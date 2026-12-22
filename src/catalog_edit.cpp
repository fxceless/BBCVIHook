#include "catalog_edit.h"
#include <mutex>
#define EXPORT extern "C" __declspec(dllexport)
namespace catalog {
namespace {
using vice::host;
struct Pair {uint32_t key,category;};
struct Tables:WheelTables {
    Arena arena;
    std::map<uint32_t,WheelEntry> wheel;
    Sorted<112> awards;
    std::set<uint32_t> kept;
    std::map<uint32_t,Edition<Pair>> stores;
    std::mutex gate;
};
Tables& tables(){static auto *obj=new Tables;return *obj;}
template<class Run> int guarded(const char *group,int failed,Run fn) {
    if(!vice::script_thread() || !supported(host,group))return failed;
    try{
        auto &data=tables();
        std::lock_guard lock(data.gate);
        return fn(data);
    }catch(...){return failed;}
}
int clone(Tables& t,int op,uint32_t key,uint32_t like,bool price){
    if(!key || (op==2 && t.wheel.count(key)))return 0;
    auto mgr=stock::anchor(host,price?0xabb9aa8:0xabb75a0);
    if(!mgr)return 0;
    auto apply=[&](auto& list,auto* alt,size_t at)->bool{
        if(!list.open(mgr+at))return false;
        auto locate=[&](uint32_t hash){
            auto r=list.find(hash);
            if(!r && alt && alt->open(mgr+72))r=alt->find(hash);
            return r;
        };
        if(op==0)return locate(key)!=nullptr;
        if(op==2)return list.erase(t.arena,key);
        if(!like || locate(key))return false;
        auto original=locate(like);
        if(!original)return false;
        auto rec=*original;
        rec.key=key;rec.put(16,key);
        return list.insert(t.arena,rec);
    };
    Sorted<40> secondary;
    if(price)return apply(t.prices,&secondary,48);
    return apply(t.items,static_cast<Sorted<104>*>(nullptr),88);
}
int update_award(Tables &t,int op,uint32_t key,uint32_t item,uint32_t model){
    auto mgr=stock::anchor(host,0xabb81f8);
    if(!mgr || !key || !t.awards.open(mgr+24))return 0;
    if(!op)return t.awards.find(key)!=nullptr;
    if(op==2)return t.awards.erase(t.arena,key);
    if(!item || !model || t.awards.find(key))return 0;
    for(auto row:t.awards.rows){
        auto children=row.at<List>(32);
        if(!children.data || children.count>1024)continue;
        for(unsigned i=0;i<children.count;i++){
            Pair pair{};
            if(!sample(children.data,48ull*i,pair) || pair.key!=model)continue;
            auto single=t.arena.reserve<Record<48>>(1);
            if(!single)return 0;
            single->key=item;single->put(4,pair.category);single->put(8,1u);
            row.key=key;row.put(8,key);row.put(32,Ptr(single));row.put(40,0x10001u);
            auto flags=row.at<List>(48);
            row.put(48,Ptr(0));row.put(56,0u);
            if(flags.data && flags.count && flags.count<=1024){
                Record<24> meta{};
                for(unsigned j=0;j<flags.count;j++){
                    if(!sample(flags.data,j*24ull,meta))return 0;
                    if(meta.key==model)break;
                }
                auto link=t.arena.reserve<Record<24>>(1);
                auto copy=t.arena.reserve<Record<36>>(1);
                if(!link || !copy || !sample(meta.at<Ptr>(8),0,*copy))return 0;
                *link=meta;link->key=item;link->put(8,Ptr(copy));
                row.put(48,Ptr(link));row.put(56,0x10001u);
            }
            return t.awards.insert(t.arena,row);
        }
    }
    return 0;
}
Ptr store_slot(uint32_t shop) {
    auto mgr=stock::anchor(host,0xabb8e50);
    List stores{};
    if(!shop || !sample(mgr,32,stores))return 0;
    for(size_t i=0;i<stores.count;i++){
        uint32_t key{};
        if(!sample(stores.data,24*i,key))return 0;
        if(key==shop)return stores.data+24*i+8;
    }
    return 0;
}
int store(Tables& t,int op,uint32_t shop,uint32_t key,uint32_t category,uint32_t* out,int cap){
    auto p=store_slot(shop);
    if(!p)return op?0:-1;
    auto &s=t.stores[shop];
    if(!s.connect(p))return op?0:-1;
    if(!op){
        if(out && cap>0)std::memcpy(out,s.rows.data(),sizeof(Pair)*std::min<size_t>(s.rows.size(),size_t(cap)));
        return int(s.rows.size());
    }
    if(!key || (!category && op==1))return 0;
    auto next=s.rows;
    auto match=[&](Pair pair){return pair.key==key && (!category || pair.category==category);};
    if(op==1){
        if(std::any_of(next.begin(),next.end(),match))return 1;
        next.push_back({key,category});
    }else{
        next.erase(std::remove_if(next.begin(),next.end(),match),next.end());
        if(next.size()==s.rows.size())return 0;
    }
    return s.publish(t.arena,std::move(next));
}
}
// Build all four rows and their private nested payloads before making
// any of them visible. Restore the prior list headers on a failed commit.
bool WheelTables::add(Arena &arena,const WheelEntry &entry){
    const auto from=entry.base,to=entry.id;
    if(!to || !from || index.find(to) || prices.find(to) || items.find(to) || models.find(to) ||
        !index.find(from) || !prices.find(from) || !items.find(from) || !models.find(from))return false;
    auto item=*index.find(from);
    auto price=*prices.find(from);
    auto info=*items.find(from);
    auto look=*models.find(from);
    item.key=price.key=info.key=look.key=to;
    if(item.at<uint32_t>(16)==from)item.put(16,to);
    if(info.at<uint32_t>(8)==from)info.put(8,to);
    if(info.at<uint32_t>(16)==from)info.put(16,to);
    if(look.at<uint32_t>(12)==from)look.put(12,to);
    const auto count=price.at<uint16_t>(32);
    if(count>128)return false;
    if(count){
        auto dst=arena.reserve<Record<48>>(count);
        if(!dst)return false;
        for(unsigned i=0;i<count;i++){
            if(!sample(price.at<Ptr>(24),48*i,dst[i]))return false;
            if(dst[i].key==from)dst[i].key=to;
        }
        price.put(24,Ptr(dst));
    }
    auto copy=[&](auto &rec,unsigned offset,uint32_t size,auto patch){
        auto src=rec.template at<Ptr>(offset);
        if(!src || !size)return true;
        if(size>16384)return false;
        auto data=arena.reserve<unsigned char>(size);
        SIZE_T n{};
        if(!data || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(src),data,size,&n) || n!=size)return false;
        rec.put(offset,Ptr(data));
        patch([&](unsigned pos,auto value){if(pos+sizeof value<=size)std::memcpy(data+pos,&value,sizeof value);});
        return true;
    };
    char *text=nullptr;
    if(!entry.name.empty()){
        text=arena.reserve<char>(entry.name.size()+1);
        if(!text)return false;
        std::memcpy(text,entry.name.c_str(),entry.name.size()+1);
        info.put(64,entry.label);
    }
    if(entry.icon)info.put(68,entry.icon);
    if(entry.model)look.put(32,entry.model);
    if(!copy(info,40,info.at<uint32_t>(48),[&](auto put){
        if(text){put(0,entry.label);put(8,Ptr(text));}
        if(entry.icon)put(4,entry.icon);
    }) || !copy(look,16,look.at<uint32_t>(24),[&](auto put){
        if(entry.model)put(0,entry.model);
    }))return false;
    WheelTables next=*this;
    auto cancel=[&](auto &old,auto &fresh){
        if(!same(fresh.live,old.live) && !swap_list(old.addr,fresh.live,old.live))old=std::move(fresh);
    };
    try{
        if(next.prices.insert(arena,price) && next.items.insert(arena,info) &&
           next.models.insert(arena,look) && next.index.insert(arena,item)){
            *this=std::move(next);
            return true;
        }
    }catch(...){}
    cancel(index,next.index);cancel(models,next.models);cancel(items,next.items);cancel(prices,next.prices);
    return false;
}
bool ready(){
    if(!supported(host,"itemInfo") || !supported(host,"itemPrice"))return false;
    auto &t=tables();std::lock_guard lock(t.gate);
    return t.connect(stock::anchor(host,0xabb9aa8),stock::anchor(host,0xabb75a0));
}
bool register_wheel(const WheelEntry& entry){
    if(!entry.id || !ready())return false;
    auto &t=tables();std::lock_guard lock(t.gate);
    if(t.wheel.count(entry.id))return true;
    if(t.wheel.size()>=64)return false;
    auto all=t.wheel;all.emplace(entry.id,entry);
    if(!t.add(t.arena,entry))return false;
    t.wheel.swap(all);
    if(!entry.name.empty() && host.api && host.api->set_label)
        host.api->set_label(entry.label,reinterpret_cast<const uint8_t*>(entry.name.c_str()),entry.name.size());
    return true;
}
std::vector<WheelEntry> registrations(){
    auto &t=tables();std::lock_guard lock(t.gate);
    std::vector<WheelEntry> all;
    for(auto &[_,entry]:t.wheel)all.push_back(entry);
    return all;
}
bool rename(uint32_t key,uint32_t label,const std::string& title){
    uint32_t swaps=0;
    return decorate(key,label,title,0,0,swaps);
}
bool decorate(uint32_t key,uint32_t label,const std::string& title,uint64_t from,uint64_t to,uint32_t& swaps){
    if(title.empty() && (!from || !to))return true;
    return guarded("itemInfo",0,[&](Tables &t){
        auto &ed=t.items;
        if(!ed.ours.count(key) || !ed.open(stock::anchor(host,0xabb75a0)+88))return false;
        auto next=ed.rows;
        for(auto &row:next)if(row.key==key){
            if(label)row.put(64,label);
            auto source=row.at<Ptr>(40);
            auto bytes=row.at<uint32_t>(48);
            if(source && bytes>=16 && bytes<=65536){
                auto privateCopy=t.arena.reserve<uint8_t>(bytes);
                auto name=t.arena.reserve<char>(title.size()+1);
                if(!privateCopy || !name || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(source),
                   privateCopy,bytes,nullptr))return false;
                std::memcpy(name,title.c_str(),title.size()+1);
                if(from && to && from!=to)for(size_t at=0;at+8<=bytes;at++){
                    if(!std::memcmp(privateCopy+at,&from,8)){
                        std::memcpy(privateCopy+at,&to,8);at+=7;++swaps;
                    }
                }
                if(label){
                    std::memcpy(privateCopy,&label,4);std::memcpy(privateCopy+8,&name,8);
                }
                row.put(40,Ptr(privateCopy));
            }
            return ed.publish(t.arena,std::move(next));
        }
        return false;
    })!=0;
}
int market_price(uint32_t id,uint32_t source,uint32_t amount){
    return guarded("itemPrice",-1,[&](Tables &t){
        auto base=stock::anchor(host,0xabb9aa8);
        if(!base || !t.items.ours.count(id) || amount>10000000 || !t.prices.open(base+48))return -1;
        auto &prices=t.prices;
        auto current=prices.find(id);
        if(current && !prices.ours.count(id))return 2;
        auto row=source?prices.find(source):current;
        Record<48> variant{};
        auto choose=[&](const Record<40>& value){
            auto count=value.at<uint16_t>(32);
            for(unsigned i=0;i<count && i<32;i++){
                if(!sample(value.at<Ptr>(24),48*i,variant))return false;
                if(!variant.key || variant.key==0x82f1e033 || variant.key==0x3b79583b ||
                   variant.key==0x04867d25 || variant.key==0x0c4302ce)continue;
                Pair money{};
                if(variant.at<uint16_t>(24)==1 && sample(variant.at<Ptr>(16),0,money) && money.key==0x7c407083)return true;
            }
            return false;
        };
        if(!row || !choose(*row)){
            row=nullptr;
            for(auto &v:prices.rows)if(choose(v)){row=&v;break;}
        }
        if(!row)return -4;
        auto new_cost=t.arena.reserve<Pair>(1);
        auto option=t.arena.reserve<Record<48>>(1);
        if(!option || !new_cost)return -5;
        *new_cost={0x7c407083,amount};*option=variant;
        option->put(16,Ptr(new_cost));option->put(24,0x10001u);
        option->put(32,Ptr{});option->put(40,Ptr{});
        Record<40> value{};value.key=id;value.put(24,Ptr(option));value.put(32,0x10001u);
        if(!current)return prices.insert(t.arena,value)?1:-5;
        auto copy=prices.rows;
        copy[size_t(current-prices.rows.data())]=value;
        return prices.publish(t.arena,std::move(copy))?1:-5;
    });
}
void keep_item(uint32_t key){auto &t=tables();std::lock_guard lock(t.gate);t.kept.insert(key);}
void reset(){
    auto &t=tables();
    std::lock_guard lock(t.gate);
    for(auto &[key,shop]:t.stores)if(shop.addr && store_slot(key)==shop.addr)shop.restore();
    t.stores.clear();
    // Luau wheel items have process lifetime. Only unwind native edits.
    if(t.items.addr==stock::anchor(host,0xabb75a0)+88)
        for(auto id:std::set<uint32_t>(t.items.ours))if(!t.wheel.count(id) && !t.kept.count(id))t.items.erase(t.arena,id);
    if(t.prices.addr==stock::anchor(host,0xabb9aa8)+48)
        for(auto id:std::set<uint32_t>(t.prices.ours))if(!t.wheel.count(id))t.prices.erase(t.arena,id);
    if(t.awards.addr==stock::anchor(host,0xabb81f8)+24)t.awards.reset();
}
EXPORT BOOL itemInfoAdd(uint32_t id,uint32_t like){return guarded("itemInfo",0,[&](auto &t){return clone(t,1,id,like,false);});}
EXPORT BOOL itemInfoHas(uint32_t id){return guarded("itemInfo",0,[&](auto &t){return clone(t,0,id,0,false);});}
EXPORT BOOL itemInfoRemove(uint32_t id){return guarded("itemInfo",0,[&](auto &t){return clone(t,2,id,0,false);});}
EXPORT BOOL itemPriceAdd(uint32_t id,uint32_t like){return guarded("itemPrice",0,[&](auto &t){return clone(t,1,id,like,true);});}
EXPORT BOOL itemPriceHas(uint32_t id){return guarded("itemPrice",0,[&](auto &t){return clone(t,0,id,0,true);});}
EXPORT BOOL itemPriceRemove(uint32_t id){return guarded("itemPrice",0,[&](auto &t){return clone(t,2,id,0,true);});}
EXPORT BOOL awardAdd(uint32_t id,uint32_t item,uint32_t like){return guarded("award",0,[&](auto &t){return update_award(t,1,id,item,like);});}
EXPORT BOOL awardHas(uint32_t id){return guarded("award",0,[&](auto &t){return update_award(t,0,id,0,0);});}
EXPORT BOOL awardRemove(uint32_t id){return guarded("award",0,[&](auto &t){return update_award(t,2,id,0,0);});}
EXPORT BOOL shopItemAdd(uint32_t shop,uint32_t key,uint32_t category){return guarded("shopItem",0,[&](auto& t){return store(t,1,shop,key,category,nullptr,0);});}
EXPORT BOOL shopItemRemove(uint32_t shop,uint32_t key,uint32_t category){return guarded("shopItem",0,[&](auto& t){return store(t,2,shop,key,category,nullptr,0);});}
EXPORT int shopItems(uint32_t shop,uint32_t* out,int cap){return guarded("shopItem",-1,[&](auto& t){return store(t,0,shop,0,0,out,cap);});}
}
