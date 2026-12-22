#include "stations.h"
#include "story.h"
#include <filesystem>
#include <cwctype>
#include <array>
extern "C" uint32_t radioStationNow();
extern "C" BOOL radioStationTune(uint32_t);
extern "C" int audioPlay(const wchar_t*,float,BOOL);
extern "C" BOOL audioStop(int);
extern "C" int audioPlaying(int);
#define EXPORT extern "C" __declspec(dllexport)
namespace stations {
namespace {
using vice::host;
using stock::Ptr;
using story::read;
constexpr uint32_t original=0x52d5c2c4;
struct Record{
    Ptr owner{},object{};
    std::vector<std::wstring> tracks;
    size_t index{};
};
std::map<uint32_t,Record> active;
catalog::Arena pool;
Ptr manager{},previous{},installed{};
uint16_t room{};
int channel{};
uint32_t playing{};
uint64_t retry{};
using Folder=std::filesystem::path;
std::vector<std::wstring> files(const wchar_t *folder){
    std::vector<std::wstring> list;
    if(!folder || !*folder)return list;
    for(auto &entry:std::filesystem::directory_iterator(Folder(folder))){
        if(list.size()>=4096)break;
        if(!entry.is_regular_file() || entry.is_symlink())continue;
        auto suffix=entry.path().extension().wstring();
        for(auto &ch:suffix)ch=wchar_t(std::towlower(ch));
        if(suffix==L".wav" || suffix==L".mp3" || suffix==L".flac" || suffix==L".aac" ||
           suffix==L".m4a" || suffix==L".wma")list.push_back(entry.path().wstring());
    }
    std::sort(list.begin(),list.end());return list;
}
Ptr find(Ptr base,uint32_t key,int count){
    for(int i=0;i<count;i++){
        auto object=read(base,64+8*i);
        if(read<uint32_t>(read(object,864),8)==key)return object;
    }
    return 0;
}
Ptr build(Data *record){
    __try{
        auto p=reinterpret_cast<Ptr(*)(size_t)>(host.image+0x4f97130)(1632);
        if(p)reinterpret_cast<void(*)(Ptr,Data*)>(host.image+0x1984410)(p,record);
        return p;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
bool supported(){
    return vice::script_thread() && build1021::verifies(host,0x19843ac) && build1021::verifies(host,0x4f97130) &&
        build1021::verifies(host,0x1984410);
}
void silence(){
    if(channel)audioStop(channel);
    playing=0;channel=0;retry=0;
}
uint32_t keyFor(const char *name){
    uint32_t v=0;
    for(;*name;name++){
        uint8_t c=uint8_t(*name);
        v+=(c>='A' && c<='Z')?c+32:c;
        v+=v<<10;v^=v>>6;
    }
    v+=v<<3;v^=v>>11;return v+(v<<15);
}
bool attach(Ptr root,Entry *items,Ptr obj,int n,uint16_t len){
    __try{
        if(*reinterpret_cast<int*>(root+2112)!=n || *reinterpret_cast<uint16_t*>(root+16)!=len)return false;
        *reinterpret_cast<Entry**>(root+8)=items;
        *reinterpret_cast<uint16_t*>(root+18)=64;
        *reinterpret_cast<Ptr*>(root+64+8*n)=obj;
        *reinterpret_cast<int*>(root+2112)=n+1;
        *reinterpret_cast<uint16_t*>(root+16)=uint16_t(len+1);
        *reinterpret_cast<uint8_t*>(root+2424)=1;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool detach(Ptr root,Ptr object,uint32_t key,bool last){
    if(!root || root!=manager || read(root,8)!=installed)return false;
    auto n=read<uint32_t>(root,2112);
    auto count=read<uint16_t>(root,16);
    if(n>256 || !n || !count || count>64)return false;
    __try{
        auto objects=reinterpret_cast<Ptr*>(root+64);
        auto list=reinterpret_cast<Entry*>(installed);
        unsigned i=0,j=0;
        while(i<n && objects[i]!=object)++i;
        while(j<count && list[j].key!=key)++j;
        if(i==n || j==count)return false;
        std::memmove(objects+i,objects+i+1,(n-i-1)*8);
        objects[n-1]=0;
        std::memmove(list+j,list+j+1,(count-j-1)*sizeof(Entry));
        *reinterpret_cast<uint32_t*>(root+2112)=n-1;
        *reinterpret_cast<uint16_t*>(root+16)=uint16_t(count-1);
        if(last && count-1<=room){
            *reinterpret_cast<Ptr*>(root+8)=previous;
            *reinterpret_cast<uint16_t*>(root+18)=room;
            installed=0;
        }
        *reinterpret_cast<uint8_t*>(root+2424)=1;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
EXPORT uint32_t radioStationAdd(const char *id,const char *title,const wchar_t *folder){
    if(!supported() || !id || !*id || !title || !*title || strnlen_s(id,128)>=128 ||
       strnlen_s(title,256)>=256 || active.size()>=32 || !host.api->set_label)return 0;
    try{
        auto root=stock::anchor(host,0xab5cdf8);
        auto key=keyFor(id);
        auto n=read<int>(root,2112,-1);
        auto count=read<uint16_t>(root,16);
        auto list=read(root,8);
        if(!key || !root || n<1 || n>=256 || count>=64 || !count || !list || active.count(key) || find(root,key,n))return 0;
        auto source=read(find(root,original,n),864);
        Data data{};
        if(!stock::sample(source,0,data))return 0;
        auto entries=reinterpret_cast<Entry*>(installed);
        if(!entries || manager!=root || installed!=list){
            if(!active.empty())return 0;
            entries=pool.reserve<Entry>(64);
            if(!entries || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(list),entries,count*sizeof(Entry),nullptr))return 0;
            room=read<uint16_t>(root,18);previous=list;manager=root;
        }
        uint64_t icon=0;
        for(unsigned i=0;i<count;i++)if(entries[i].key==original)icon=entries[i].icon;
        auto tracks=files(folder);
        auto copy=pool.reserve<Data>(1);
        if(!copy)return 0;
        *copy=data;configure(*copy,key);
        auto object=build(copy);
        if(!object || read(object,864)!=Ptr(copy))return 0;
        entries[count]={key,key,icon,0};
        active.emplace(key,Record{root,object,std::move(tracks)});
        if(!attach(root,entries,object,n,count)){active.erase(key);return 0;}
        installed=Ptr(entries);
        host.api->set_label(key,reinterpret_cast<const uint8_t*>(title),std::strlen(title));
        return key;
    }catch(...){return 0;}
}
EXPORT BOOL radioStationIcon(uint32_t key,uint64_t icon){
    if(!supported() || !active.count(key) || manager!=stock::anchor(host,0xab5cdf8) ||
       read(manager,8)!=installed)return FALSE;
    auto list=reinterpret_cast<Entry*>(installed);
    auto count=read<uint16_t>(manager,16);
    for(unsigned i=0;i<count && i<64;i++)if(list[i].key==key){list[i].icon=icon;return TRUE;}
    return FALSE;
}
EXPORT BOOL radioStationRemove(uint32_t id){
    if(!supported())return FALSE;
    auto it=active.find(id);
    if(it==active.end())return FALSE;
    if(playing==id)silence();
    if(radioStationNow()==id)radioStationTune(0);
    if(!detach(stock::anchor(host,0xab5cdf8),it->second.object,id,active.size()==1))return FALSE;
    active.erase(it);host.api->set_label(id,nullptr,0);return TRUE;
}
void update(bool reset){
    if(active.empty())return;
    if(reset){
        silence();
        while(!active.empty())if(!radioStationRemove(active.begin()->first))break;
        return;
    }
    BbcviResult on{};
    auto id=radioStationNow();
    auto cursor=active.find(id);
    if(cursor==active.end() || cursor->second.tracks.empty() ||
        host.api->invoke(0x5b3f2fc4b516fabcull,nullptr,0,BBCVI_RAW,&on)!=BBCVI_OK || !on.words[0]){
        if(channel)silence();
        return;
    }
    if(playing!=id)silence();
    if((channel && audioPlaying(channel)>0) || GetTickCount64()<retry)return;
    auto &entry=cursor->second;
    playing=id;
    channel=audioPlay(entry.tracks[entry.index].c_str(),1.f,FALSE);
    entry.index=(entry.index+1)%entry.tracks.size();retry=GetTickCount64()+500;
}
}
