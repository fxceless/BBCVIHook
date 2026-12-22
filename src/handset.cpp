#include "handset.h"
#include "title_checks.h"
#include <set>
#include <array>
#include <cstring>
#define EXPORT extern "C" __declspec(dllexport)
namespace handset {
namespace {
using vice::host;
using stock::sample;
using story::kind;
constexpr uint32_t main=0x08d17348,phone=0x48391b87,collections=0xb6cb0ceb,simList=0xe435bf6c;
enum {threads,states,order,contacts,sims,leads,lists,number};
struct Schema {uint32_t program,type,stride;};
constexpr Schema schema[number]={{main,16262,24},{phone,3715,8},{phone,1625,4},{phone,3384,44},
    {phone,141,28},{collections,9685,16},{collections,602,24}};
bool typed(Ptr type,uint32_t program,uint32_t index){
    return read<uint32_t>(type,28)==index && read<uint32_t>(read(type,80),16)==program;
}
struct Sequence {
    Ptr address{},tag{},entry{};
    uint32_t count{},stride{};
    bool open(Ptr p,unsigned i){
        auto &s=schema[i];
        tag=read(p);
        count=read<uint32_t>(p,8);
        stride=read<uint32_t>(p,16);
        entry=read(p,32);
        if(!tag || !count || count>(i==states?1048576u:32768u) || stride!=s.stride || !typed(entry,s.program,s.type))return false;
        address=p;
        return true;
    }
    Ptr row(unsigned i)const{return address+40+stride*i;}
    template<class T> bool snapshot(std::vector<T>& rows)const{
        if(!address || stride!=sizeof(T))return false;
        rows.resize(count);
        return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(address+40),rows.data(),sizeof(T)*count,nullptr) &&
            read(address)==tag && read(address,32)==entry && read<uint32_t>(address,8)==count;
    }
};
template<class T> bool values(Ptr data,uint32_t n,std::vector<T>& out){
    if(!n)return true;
    if(n>32768 || read<uint32_t>(data,16)!=sizeof(T) || read<uint32_t>(data,8)<n)return false;
    out.resize(n);
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(data+40),out.data(),sizeof(T)*n,nullptr)!=0;
}
struct ThreadCell{int hash;uint32_t next;uint64_t id;Ptr list;};
struct StateCell{uint32_t hash,state;};
struct Line{Ptr list,array;uint32_t count;};
struct Book {
    Sequence arrays[number]{};
    Log log;
    std::map<uint32_t,Line> locations;
    std::map<uint32_t,std::vector<uint32_t>> bySim;
    std::vector<Sim> cards;
    std::vector<Contact> people;
    bool unpack(){
        log={};locations.clear();bySim.clear();people.clear();cards.clear();
        std::vector<ThreadCell> topics;
        if(!arrays[threads].snapshot(topics))return false;
        for(auto &t:topics){
            if(t.hash<0 || !t.id || !typed(kind(t.list),main,6358))continue;
            auto id=uint32_t(t.id);
            Line l{t.list,read(t.list,8),read<uint32_t>(t.list,16,UINT32_MAX)};
            if(l.count>4096 || !values(l.array,l.count,log.history[id]))return false;
            locations[id]=l;
        }
        if(locations.empty())return false;
        std::vector<StateCell> saved;
        bool readable=arrays[states].snapshot(saved);
        if(readable)for(unsigned i=0;i<saved.size();i++)if(auto key=saved[i].hash){
            auto value=saved[i].state&0x7fffffffu;
            log.state[key]=value;log.slots.push_back({i,key,0,value});
        }
        std::vector<uint32_t> sorted;
        arrays[order].snapshot(sorted);
        log.finish(sorted,readable);
        std::vector<std::array<uint32_t,11>> persons;
        if(arrays[contacts].snapshot(persons))for(auto &p:persons)
            if(p[0] && p[9]<=8)people.push_back({p[0],p[9],{p[1],p[2],p[3],p[4]}});
        std::vector<std::array<uint32_t,4>> characters;
        std::vector<std::array<uint32_t,7>> lines;
        arrays[leads].snapshot(characters);
        if(arrays[sims].snapshot(lines))for(auto &s:lines)if(s[0]){
            uint32_t lead=0;
            for(auto &p:characters)if(int32_t(p[0])>=0 && p[3]==s[0])lead=p[2];
            cards.push_back({s[0],lead,s[6]});
        }
        std::vector<ThreadCell> groups;
        if(arrays[lists].snapshot(groups))for(auto &g:groups){
            if(g.hash<0 || !uint32_t(g.id) || !typed(kind(g.list),simList,533))continue;
            auto arr=read(g.list,8);
            std::vector<uint32_t> data;
            if(typed(read(arr,32),phone,3972) && values(arr,read<uint32_t>(g.list,16),data))bySim[uint32_t(g.id)]=std::move(data);
        }
        return true;
    }
};
Book book;
std::vector<Tile> home;
uint64_t nextScan{},nextRead{},nextHome{};
bool check(){return vice::script_thread() && story::profile(host);}
bool discover(){
    // Array headers are validated against the title VM's type and program.
    // Discard all unrecognised arrays, and never search unrelated allocations.
    auto now=GetTickCount64();
    if(now<nextScan)return false;
    nextScan=now+5000;
    std::array<std::vector<Sequence>,number> candidates;
    std::set<Ptr> seen;
    std::vector<Ptr> block(32768+5);
    size_t left=1ull<<30;
    for(auto rva:{0xabce1e8u,0xabce178u}){
        auto anchor=stock::anchor(host,rva);
        MEMORY_BASIC_INFORMATION info{};
        if(!anchor || !VirtualQuery(reinterpret_cast<void*>(anchor),&info,sizeof info))continue;
        auto base=Ptr(info.AllocationBase);
        if(!seen.insert(base).second)continue;
        for(auto p=base;VirtualQuery(reinterpret_cast<void*>(p),&info,sizeof info) && Ptr(info.AllocationBase)==base;){
            auto end=p+info.RegionSize;
            if(end<=p)return false;
            if(info.State==MEM_COMMIT && info.Protect==PAGE_READWRITE){
                if(info.RegionSize>left)return false;
                left-=info.RegionSize;
                while(p+40<=end){
                    auto n=std::min<size_t>(block.size(),(end-p)/8);
                    if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(p),block.data(),n*8,nullptr))break;
                    for(size_t k=0;k+4<n;k++){
                        auto width=uint32_t(block[k+2]);
                        if((width!=4 && width!=8 && width!=16 && width!=24 && width!=28 && width!=44) ||
                           !block[k] || !uint32_t(block[k+1]) || block[k+4]<65536 || block[k+4]>>47 || block[k+4]%8)continue;
                        auto type=read<uint32_t>(block[k+4],28);
                        for(unsigned i=0;i<number;i++)if(schema[i].type==type && candidates[i].size()<64){
                            Sequence s;
                            if(s.open(p+8*k,i))candidates[i].push_back(s);
                        }
                    }
                    p+=(n-4)*8;
                }
            }
            p=end;
        }
    }
    size_t best=0;
    for(auto &anchor:candidates[threads]){
        Book trial;
        trial.arrays[threads]=anchor;
        if(!trial.unpack())continue;
        size_t score=trial.locations.size();
        for(unsigned i=1;i<number;i++){
            size_t highest=0;
            for(auto &a:candidates[i]){
                if(a.tag!=anchor.tag)continue;
                size_t rank=a.count;
                if(i==order){
                    std::vector<uint32_t> keys;
                    rank=0;
                    if(a.snapshot(keys))for(auto key:keys)if(trial.locations.count(key))++rank;
                }else if(i==lists){
                    rank=0;
                    for(unsigned j=0;j<a.count;j++)
                        if(typed(kind(read(a.row(j),16)),simList,533)){rank=1;break;}
                }
                if(rank>highest){trial.arrays[i]=a;highest=rank;}
            }
        }
        if(!trial.unpack())continue;
        for(auto &m:trial.log.slots)if(m.topic)++score;
        if(score>best){best=score;book=std::move(trial);}
    }
    return best!=0;
}
bool refresh(bool force=false){
    if(!check())return false;
    auto now=GetTickCount64();
    if(!force && now<nextRead)return true;
    bool valid=book.arrays[threads].address!=0;
    for(unsigned i=0;i<number;i++){
        auto &a=book.arrays[i];
        if(a.address && !a.open(a.address,i))valid=false;
    }
    if(!(valid && book.unpack()) && !discover())return false;
    nextRead=now+150;
    return true;
}
void tiles(){
    auto now=GetTickCount64();
    if(nextHome>now)return;
    nextHome=now+300;
    auto p=stock::anchor(host,0xabce178);
    size_t n=0x200000/8;
    std::vector<Ptr> cells(n);
    if(!p || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(p),cells.data(),n*8,nullptr))return;
    auto inside=[&](Ptr a){return a>=p && a-p<0x200000-40 && !(a&7);};
    std::vector<Tile> best;
    for(size_t i=0;i+3<n;i++){
        auto count=uint32_t(cells[i+2]);
        if(!count || count>64 || !inside(cells[i+1]) || !cells[i])continue;
        auto data=(cells[i+1]-p)/8;
        if(data+5+count>n || uint32_t(cells[data+1])<count || uint32_t(cells[data+1])>64 ||
           uint32_t(cells[data+2])!=8)continue;
        std::vector<Tile> rows;
        Ptr boxType{},itemType{};
        bool settings=false;
        for(unsigned j=0;j<count;j++){
            auto box=cells[data+5+j],tile=read(box,8);
            if(!kind(box) || !kind(tile) || (j && (kind(box)!=boxType || kind(tile)!=itemType)))break;
            boxType=kind(box);itemType=kind(tile);
            Tile row{read<uint32_t>(tile,8),read<uint32_t>(tile,24)};
            if(!row.id)break;
            settings|=row.id==0xa4feb6f7;
            rows.push_back(row);
        }
        if(settings && rows.size()==count && rows.size()>best.size())best.swap(rows);
    }
    if(!best.empty())home.swap(best);
}
template<class T> int output(T *out,int cap,const std::vector<T>& rows){
    if(cap<0 || (cap && !out))return -1;
    if(out)std::copy_n(rows.begin(),std::min<size_t>(cap,rows.size()),out);
    return int(rows.size());
}
}
#include "handset_api.inc"
}
