#include "shops.h"
#include "catalog_edit.h"
#include "story.h"
#include "title_checks.h"
#include <mutex>
#include <cmath>
#include <deque>
namespace shops {
extern bool retailReady,rackReady;
namespace {
using vice::host;
using story::read;
using stock::Ptr;
using stock::sample;
std::mutex gate;
struct Sale {void *owner;Record item;};
std::map<uint32_t,Sale> sales;
std::map<uint32_t,Rack> racks;
std::map<uint32_t,int> hits;
std::deque<Sample> history;
uint64_t serial{},until{};
std::set<uint32_t> sections;
struct Listing {uint32_t key,tag;uint64_t unused[2];};
catalog::Arena arena;
std::map<Ptr,catalog::Edition<Listing>> redirected;
Ptr instance{};
float asFloat(uint64_t n){
    float x;std::memcpy(&x,&n,4);return x;
}
bool updateCount(Ptr cell,Ptr data,unsigned pos,uint32_t item){
    __try{
        if(*reinterpret_cast<volatile Ptr*>(cell)!=data ||
            *reinterpret_cast<volatile uint16_t*>(cell+8)!=pos ||
            *reinterpret_cast<volatile uint16_t*>(cell+10)<=pos)return false;
        reinterpret_cast<uint32_t*>(data)[pos]=item;
        return InterlockedCompareExchange16(reinterpret_cast<volatile short*>(cell+8),short(pos+1),short(pos))==short(pos);
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void collection(const uint64_t *args,int n,uint32_t id){
    if(id>=5 || n<6)return;
    auto p=host.image+0x98f7460+168ull*id;
    if(read<uint8_t>(p,124)!=1 || read<uint32_t>(p,120,5)!=id)return;
    auto room=read<uint16_t>(p,10);
    catalog::List list{};
    std::vector<uint32_t> values;
    if(!catalog::snapshot(p,list,values) || !list.count || room<list.count)return;
    Sample sample{};
    sample.slot=id;sample.sequence=++serial;sample.count=list.count;
    std::memcpy(sample.bytes.data(),args,48);
    for(unsigned i=0;i<9;i++)if(n>=8 && ((args[6+i/8]>>((i%8)*8))&255))sample.mask|=1u<<i;
    std::copy_n(values.begin(),std::min<size_t>(values.size(),16),sample.items.begin());
    history.push_back(sample);
    if(history.size()>16)history.pop_front();
    unsigned pos=list.count;
    for(auto &[key,sale]:sales){
        if(pos>=room)break;
        if(!accepts(sale.item,sample.mask) || std::find(values.begin(),values.end(),key)!=values.end())continue;
        // Keep the game's allocation and ownership. Never grow a full slot.
        if(!updateCount(p,list.data,pos,key))break;
        ++pos;
        auto h=hits.find(key);
        if(h!=hits.end() && h->second<INT_MAX)++h->second;
    }
}
void close(){
    if(instance && instance==stock::anchor(host,0xabb8e50))for(auto &[_,row]:redirected)row.restore();
    instance=0;sections.clear();until=0;redirected.clear();
}
int section(uint32_t key,uint32_t seconds){
    close();
    if(!key || !seconds)return 0;
    auto manager=stock::anchor(host,0xabb8e50);
    catalog::List sets{};
    if(!sample(manager,16,sets) || sets.count>4096)return -1;
    instance=manager;
    until=GetTickCount64()+1000ull*std::min(seconds,900u);
    int lists=0;
    std::vector<Ptr> pending;
    std::set<Ptr> seen;
    auto children=[&](Ptr at){
        catalog::List list{};
        std::vector<Ptr> nodes;
        if(!catalog::snapshot(at,list,nodes) || nodes.size()>1024)nodes.clear();
        return nodes;
    };
    for(unsigned i=0;i<sets.count;i++)for(auto node:children(sets.data+i*40+8))pending.push_back(node);
    while(!pending.empty() && seen.size()<16384 && pending.size()<65536){
        auto root=pending.back();pending.pop_back();
        if(!root || !seen.insert(root).second)continue;
        auto nodes=children(root+24);
        if(read<uint32_t>(root)!=0x44c6b5a1){
            pending.insert(pending.end(),nodes.begin(),nodes.end());continue;
        }
        std::vector<Listing> chosen;
        for(auto v:nodes)if(read<uint32_t>(v)==key){
            catalog::List span{};
            if(!catalog::snapshot(v+40,span,chosen))continue;
            chosen.erase(std::remove_if(chosen.begin(),chosen.end(),[](auto &e){return !hits.count(e.key);}),chosen.end());
            break;
        }
        if(chosen.empty() || chosen.size()>256)continue;
        for(auto node:nodes){
            auto label=read<uint32_t>(node);
            if(!label || redirected.size()>=512)continue;
            auto &edit=redirected[node+40];
            if(!edit.connect(node+40) || edit.rows.empty())continue;
            if(std::any_of(edit.rows.begin(),edit.rows.end(),[](auto e){return e.tag!=0xd3b360c4;}))continue;
            auto next=chosen;
            if(label!=key && !edit.publish(arena,std::move(next)))continue;
            ++lists;sections.insert(label);
            for(auto &e:chosen)if(hits[e.key]<INT_MAX)++hits[e.key];
        }
    }
    if(!lists){close();return -3;}
    return lists;
}
int browse(const uint64_t *args,unsigned n){
    Rack best{};
    float x=asFloat(args[0]),y=asFloat(args[1]),z=asFloat(args[2]),reach=asFloat(args[3]);
    if(!std::isfinite(x+y+z+reach) || reach<=0 || !rackReady)return -1;
    float limit=std::min(100.f,reach);
    bool nearby=false;
    {
        std::lock_guard lock(gate);
        for(auto &[_,r]:racks){
            auto distance=std::hypot(r.x-x,r.y-y,r.z-z);
            if(!(distance<=limit) || !r.option)continue;
            nearby=true;
            if(!sections.count(r.label) || until<=GetTickCount64() || (n==5 && args[4] && args[4]!=r.label))continue;
            limit=distance;best=r;
        }
    }
    if(!best.option)return nearby?-4:0;
    if(!build1021::verifies(host,0x4465310))return -1;
    alignas(16) uint64_t cells[6]{},type[24]{},object[8]{},scope[4]{1};
    std::memcpy(cells+2,&best.x,12);
    cells[4]=0x86466347;
    type[3]=0x1f998b4d;type[14]=48;object[2]=Ptr(type);
    uint64_t eventArgs[]{Ptr(cells),Ptr(object),Ptr(scope)};
    BbcviResult result{};
    return host.api->invoke(0xe220c2324e227f3cull,eventArgs,3,BBCVI_RAW,&result)==BBCVI_OK?1:-2;
}
bool setCost(Ptr out,uint32_t amount){
    if(out<65536 || out>0x7fffffffffc0ull)return false;
    __try{*reinterpret_cast<uint32_t*>(out+44)=amount;return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
bool available(){return retailReady && build1021::verifies(vice::host,0x3e9f360);}
void event(uint32_t site,const uint64_t *a,int n,uint64_t *ret)noexcept{
    if(!a || n<1)return;
    try{
        std::lock_guard lock(gate);
        auto key=uint32_t(a[0]);
        if(site==0x3e8c990){if(ret)collection(a,n,uint32_t(*ret));return;}
        if(site==0x3e8dfd0 || site==0x3e8da70){
            auto it=sales.find(key);
            if(!ret || it==sales.end())return;
            auto &option=it->second.item;
            if(site==0x3e8dfd0 && option.unlock)*ret=0;
            if(site==0x3e8da70 && n>=3 && *ret && option.price>=0)setCost(a[2],uint32_t(option.price));
        }else if(site==0x4504dd0 && n>=3 && ret && key==0xaf7c55a7 && int(*ret)>=0 && racks.size()<64){
            racks[uint32_t(*ret)]={0,0,asFloat(a[1]),asFloat(a[1]>>32),asFloat(a[2])};
        }else if(site==0x44fbfc0 && ret && n>=2 && uint32_t(a[1])==0x86466347 && racks.count(key))
            racks[key].option=uint32_t(*ret);
        else if(site==0x4507870 && n>=2){
            for(auto &[_,r]:racks)if(r.option==key)r.label=uint32_t(a[1]);
        }else if(site==0x450a780)racks.erase(key);
    }catch(...){}
}
bool put(void *owner,Record r){
    if(!owner || !r.item || r.mask>511 || r.price< -1 || !available())return false;
    std::lock_guard lock(gate);
    auto it=sales.find(r.item);
    if(it==sales.end()?sales.size()>=1024:it->second.owner!=owner)return false;
    sales[r.item]={owner,r};return true;
}
bool erase(void *owner,uint32_t id){
    std::lock_guard lock(gate);
    bool removed=false;
    for(auto it=sales.begin();it!=sales.end();){
        if(it->second.owner==owner && (!id || id==it->first)){it=sales.erase(it);removed=true;}
        else ++it;
    }
    return removed || !id;
}
std::vector<Sample> samples(){std::lock_guard lock(gate);return {history.begin(),history.end()};}
void reset(){std::lock_guard lock(gate);close();sales.clear();history.clear();hits.clear();}
void tick(){std::lock_guard lock(gate);if(until && GetTickCount64()>=until)close();}
scripts::Status service(uint64_t id,scripts::Packet &p){
    auto n=p.arg_count;
    auto a=p.args;
    int result=-1;
    auto key=uint32_t(a[0]);
    try{
        if(id==counter && (n==4 || n==5))result=browse(a,n);
        else if(id==add && n==3){
            if(a[1]<=10000000 && key && itemInfoHas(key)){
                result=catalog::market_price(key,uint32_t(a[2]),uint32_t(a[1]));
                if(result>0){
                    std::lock_guard lock(gate);
                    hits.try_emplace(key,0);
                    sales[key]={nullptr,{key,0,0,int(a[1]),true}};
                }
            }
        }else{
            std::lock_guard lock(gate);
            if(id==open && n==2)result=section(key,uint32_t(a[1]));
            else if(id==info && n==1)result=hits.count(key)?hits.at(key):-1;
            else if(id==watch && !n)result=rackReady?int(racks.size()):-1;
            else return scripts::bad_request;
        }
    }catch(...){result=-2;}
    p.return_count=1;p.returns[0]=uint32_t(result);
    return scripts::success;
}
}
