#include "screen.h"
#include "map_filter.h"
#include "native_map.h"
#include <intrin.h>
#include "world.h"
#include "title_checks.h"
#include "resource_name.h"
#include "story.h"
#include "catalog_edit.h"
#include <atomic>
#include <mutex>
#include <set>
#include <cmath>
#include <memory>
#include <array>
#include <map>

#define EXPORT extern "C" __declspec(dllexport)
extern "C" void releaseTexture(int);
extern "C" int createTextureFromPixels(const uint32_t*,int,int);
namespace screen {
using vice::host;
using stock::Ptr;
using stock::sample;
using story::read;
Name id(const std::string& text){return resource::model_key(text);}
namespace {
Key hash(const std::string &s){
    Key h=0;
    for(unsigned char c:s){h+=(c>='A' && c<='Z')?c+32:c;h+=h<<10;h^=h>>6;}
    h+=h<<3;h^=h>>11;return h+(h<<15);
}
template<typename F> F title(unsigned offset){return reinterpret_cast<F>(host.image+offset);}
std::recursive_mutex lock;
struct Hold {alignas(16) Name object[16]{};std::set<void*> owners;bool single{};unsigned char reserved[15]{};};
struct Texture {Name set{};Key texture{};explicit operator bool()const{return set && texture;}};
struct Link {void* owner{};Texture target{};int image=-1;};
std::map<Name,Hold> sets;
std::map<Name,Link> aliases;
std::map<std::pair<void*,int>,Texture> uploads;
unsigned count{};
uint64_t uploadBytes{};
std::atomic_bool failed{};
int query(uint64_t hash,Name key,bool extra=false){
    if(!vice::script_thread() || !host.api || !key || !stock::profile(host))return -1;
    BbcviResult result{};uint64_t args[]{key,0};
    if(host.api->invoke(hash,args,extra?2:1,BBCVI_RAW,&result)!=BBCVI_OK)return -1;
    return int(result.words[0]&255);
}
int singlePicture(Name key,Hold *resource,bool create,bool release){
    if(failed || !resource || !build1021::verifies(host,0x4f66960) || !build1021::verifies(host,0x44f1730)
       || !build1021::verifies(host,0x29e8e30) || !build1021::verifies(host,0x29e8e20))return -1;
    __try{
        if(release){
            if(resource->object[0]!=host.image+0x63098d0)return -1;
            title<void(*)(void*)>(0x29e8e20)(resource->object);return 1;
        }
        if(create){
            if(!title<Ptr(*)(Name)>(0x4f66960)(key))return -1;
            alignas(16) Name request[6]{0,1,8,0,0,key};
            title<Ptr(*)(void*,const void*)>(0x29e8e30)(resource->object,request);
            if(resource->object[0]!=host.image+0x63098d0)return -1;
        }
        return title<bool(*)(Name)>(0x44f1730)(key)?1:0;
    }__except(EXCEPTION_EXECUTE_HANDLER){failed=true;return -1;}
}
using AtlasLookup=Ptr(*)(Ptr,unsigned,Name,Key,Ptr);
using UiLookup=Ptr(*)(Ptr,Ptr,Name,Ptr);
UiLookup baseLookup{};
Ptr imageLookup(Ptr object,Ptr args,Name key,Ptr bounds){
    Texture item{};
    {
        std::lock_guard guard(lock);
        auto it=aliases.find(key);
        if(it!=aliases.end())item=it->second.target;
    }
    if(item && args){
        auto provider=read(object,24);
        auto usage=read<Key>(args,16,UINT32_MAX);
        if(provider && usage!=UINT32_MAX){
            auto handle=title<AtlasLookup>(0x1a2fed0)(provider,usage,item.set,item.texture,bounds);
            if(handle)return handle;
        }
    }
    return baseLookup(object,args,key,bounds);
}
bool transfer(const Pixels &src,Texture value){
    if(!value || src.w<=0 || src.h<=0 || src.w>2048 || src.h>2048 ||
        src.rgba.size()!=size_t(src.w*src.h) || failed || read(host.image,0xab42e88)!=host.image+0x61cf7c0)return false;
    for(unsigned offset:{0x34beb0,0x1d5a370,0x5c061f0,0x1d5a3e0,0x1d5a310,0x4f97130})
        if(!build1021::verifies(host,offset))return false;
    struct Format {uint16_t w,h,mips;uint8_t layers,dxgi;unsigned properties,options;};
    Format info{uint16_t(src.w),uint16_t(src.h),1,1,28,0x100ff,0};
    Name data[5]{Ptr(src.rgba.data()),src.rgba.size()*4},extra[6]{};
    Ptr store=host.image+0xab42e88;
    using Create=Ptr(*)(Name,const Format*,unsigned,unsigned,Name*,unsigned,uint8_t,Name*,Name,Ptr);
    __try{
        if(title<bool(*)(Ptr,Name)>(0x1d5a310)(store,value.set))return false;
        auto image=title<Create>(0x34beb0)(0,&info,0,2,data,8,0,extra,0,0);
        if(!image)return false;
        auto dict=title<Ptr(*)(uint64_t)>(0x4f97130)(64);
        if(!dict)return false;
        title<Ptr(*)(Ptr)>(0x1d5a370)(dict);
        if(!title<bool(*)(Ptr,Key,Ptr)>(0x5c061f0)(dict,value.texture,image))return false;
        unsigned slot=0x3fffff;
        title<void(*)(Ptr*,unsigned*,Name,Ptr)>(0x1d5a3e0)(&store,&slot,value.set,dict);
        return slot!=0x3fffff;
    }__except(EXCEPTION_EXECUTE_HANDLER){failed=true;return false;}
}
Texture publish(const Pixels& p){
    if(!vice::script_thread() || count>=512 || uploadBytes+p.rgba.size()*4>128ull*1024*1024)return {};
    auto key=std::string("bbcvi_picture_")+std::to_string(++count);
    Texture t{id(key),hash(key)};
    if(!transfer(p,t))return {};
    uploadBytes+=p.rgba.size()*4;
    return t;
}
Texture picture(void *owner,int image){
    auto it=uploads.find({owner,image});
    if(it!=uploads.end())return it->second;
    Pixels p{};
    if(!snapshot(image,p))return {};
    auto result=publish(p);
    if(result)uploads[{owner,image}]=result;
    return result;
}
bool valid(const char* s){return s && *s && strnlen(s,256)<256;}
}
bool imagesReady(){return baseLookup!=nullptr;}
void prepareImages(){
    if(vice::script_thread())return;
    if(baseLookup || !build1021::verifies(host,0x4037a10) || !build1021::verifies(host,0x1a2fed0))return;
    using Register=int32_t(*)(Ptr,const uint8_t*,size_t,const size_t*,size_t,Ptr,Ptr*);
    auto service=reinterpret_cast<Register>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_detour"));
    if(!service)return;
    // Only the 1.0.2.1 UI store's picture resolver. No operating system
    // image or rendering API is replaced.
    constexpr uint8_t entry[]{65,86,86,87,83};
    Ptr fallback{};
    if(!service(host.image+0x4037a10,entry,sizeof entry,nullptr,0,Ptr(imageLookup),&fallback))
        baseLookup=reinterpret_cast<UiLookup>(fallback);
}
int request(void *owner,Name key,bool dictionary){
    if(!key || !vice::script_thread() || !stock::profile(host))return -1;
    std::lock_guard guard(lock);
    auto it=sets.find(key);
    if(it==sets.end()){
        if(sets.size()>=256)return -2;
        auto exists=query(0x883d2d2f45fe9c4dull,key);
        if(exists<0 || (!exists && dictionary))return -1;
        auto &hold=sets[key];
        hold.single=!exists;
        int result=hold.single?singlePicture(key,&hold,true,false):query(0x4b9ba7b224e42f80ull,key,true);
        if(result<0){sets.erase(key);return -1;}
        hold.owners.insert(owner);
        return hold.single?result:query(0xeaf6001b418da6e2ull,key);
    }
    auto &hold=it->second;
    if(dictionary && hold.single)return -1;
    hold.owners.insert(owner);
    return hold.single?singlePicture(key,&hold,false,false):query(0xeaf6001b418da6e2ull,key);
}
bool drop(void *owner,Name key){
    std::lock_guard guard(lock);
    auto found=sets.find(key);
    if(found==sets.end() || !found->second.owners.count(owner))return false;
    auto &h=found->second;
    if(h.owners.size()==1){
        if((h.single?singlePicture(key,&h,false,true):query(0x089d534d7dcd0c82ull,key))<0)return false;
        sets.erase(found);
    }else h.owners.erase(owner);
    return true;
}
Name upload(void *owner,int image){
    std::lock_guard guard(lock);
    if(!baseLookup)return 0;
    auto t=picture(owner,image);
    if(!t)return 0;
    aliases[t.set]={owner,t,image};
    return t.set;
}
bool bindPicture(void *owner,Name key,int image){
    std::lock_guard guard(lock);
    if(!key || !baseLookup || (aliases.count(key) && aliases[key].owner!=owner))return false;
    if(image<0)return aliases.erase(key)!=0;
    auto value=picture(owner,image);
    if(!value)return false;
    aliases[key]={owner,value,image};
    return true;
}
void freePicture(void *owner,int image){
    std::lock_guard guard(lock);
    for(auto it=aliases.begin();it!=aliases.end();){
        auto &v=it->second;
        if(v.owner==owner && v.image==image)it=aliases.erase(it);else ++it;
    }
    uploads.erase({owner,image});
}
EXPORT int pictureDictionaryLoad(const char *dict){
    return valid(dict)?std::max(-1,request(nullptr,id(dict),true)):-1;
}
EXPORT BOOL uiPictureSwap(Name key,const char *dict,const char *tex){
    if(!key || !valid(tex) || !baseLookup || pictureDictionaryLoad(dict)!=1)return FALSE;
    std::lock_guard guard(lock);
    if(aliases.count(key) && aliases.at(key).owner)return FALSE;
    aliases[key]={nullptr,{id(dict),hash(tex)},-1};return TRUE;
}
EXPORT void uiPictureRestore(Name key){
    std::lock_guard guard(lock);
    if(aliases.count(key) && !aliases.at(key).owner)aliases.erase(key);
}
#include "map_catalog.inc"
}
