#include "appearance.h"
#include "story.h"
#include <cmath>
#include <map>
#include <set>
#define EXPORT extern "C" __declspec(dllexport)
extern "C" BOOL spawnPed(uint64_t,vice::Position,float,vice::Entity*);
extern "C" int worldGetAll(int,vice::Entity*,int);
namespace appearance {
namespace {
using story::read;
using vice::host;
using Handle=std::pair<uint64_t,uint64_t>;
std::map<Handle,uint64_t> own;
std::vector<Entity> changed;
bool watching=false;
bool check(std::initializer_list<uint32_t> rvas){
    if(!vice::script_thread() || !host.current || !host.current())return false;
    for(auto r:rvas)if(!build1021::verifies(host,r))return false;
    return true;
}
bool native(uint64_t id,std::initializer_list<uint64_t> args,BbcviResult &r){
    return host.api && vice::script_thread() && stock::profile(host) &&
        host.api->invoke(id,args.begin(),uint32_t(args.size()),BBCVI_RAW,&r)==BBCVI_OK;
}
bool apply(Entity e,uint64_t lo,uint64_t hi,bool piece){
    BbcviResult r{};
    if(!native(0x33e80177b03da5b6ull,{e.low,e.high,lo,uint32_t(hi),uint64_t(piece)},r))return false;
    if(watching)own[{e.low,e.high}]=GetTickCount64()+3000;
    return uint8_t(r.words[0])!=0;
}
bool canWait(){
    return host.wait && !vice::in_menu_callback() && !vice::in_event() && vice::script_thread() &&
        host.current && host.current();
}
bool ask(uint32_t id){
    if(!valid(id) || !check({0x27993d0}))return false;
    alignas(32) uint64_t empty[4]{};
    __try{return reinterpret_cast<bool(*)(uint32_t,uint8_t,void*,void*)>(host.image+0x27993d0)(id,6,empty,empty);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool fetch(Key key,unsigned owner,Key &out){
    alignas(32) uint64_t delegates[8]{};
    alignas(16) float xyz[4]{};
    using Fn=void(*)(Key*,const Key*,unsigned,const float*,void*,void*);
    __try{
        reinterpret_cast<Fn>(host.image+0x7a0e80)(&out,&key,owner,xyz,delegates,delegates+4);
        out.pad=0;
        return std::memcmp(&out,&key,12)==0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool loaded(Key key){
    __try{return reinterpret_cast<bool(*)(const Key*)>(host.image+0x19e4dd0)(&key);}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool request(uint64_t hash,uint32_t outfit,Key &out){
    if(!hash || !outfit || !check({0xfb4c70,0x27946f0,0x7a0e80}))return false;
    __try{
        auto list=reinterpret_cast<Ptr(*)(uint64_t)>(host.image+0xfb4c70)(hash);
        auto entries=read(list,8);auto count=read<uint32_t>(list,4);
        if(!entries || count>4096)return false;
        for(unsigned i=0;i<count;i++)if(read<uint32_t>(entries,32*i)==outfit){
            Key key{};
            reinterpret_cast<void(*)(Key*,uint64_t,uint32_t)>(host.image+0x27946f0)(&key,hash,outfit);
            return key.id==outfit && fetch(key,6,out);
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){}
    return false;
}
bool locked(bool label,uint32_t id,uint32_t index,const char *text,uint64_t &value){
    if(!check({0x4b40,0x4d9dab0,label?0x20f48d0u:0x2772490u}))return false;
    auto lock=host.image+(label?0xaad44e0:0x7895ab8);
    __try{
        reinterpret_cast<void(*)(Ptr)>(host.image+0x4b40)(lock);
        __try{
            if(label)reinterpret_cast<void(*)(int32_t,const char*)>(host.image+0x20f48d0)(int32_t(id),text);
            else if(valid(id)){
                auto entry=reinterpret_cast<Ptr(*)(uint32_t)>(host.image+0x2772490)(id);
                auto n=read<uint32_t>(entry,76);
                if(n<=1024 && index<n){
                    auto v=read(read(entry,80),8*index);
                    if(uint32_t(v))value=v;
                }
            }
        }__finally{reinterpret_cast<void(*)(Ptr)>(host.image+0x4d9dab0)(lock);}
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
struct Avatar {
    Ptr ped{},meta{};
    uint32_t id{},size{};
    bool open(Entity e){
        ped=scripts::ped_pointer(e);id=read<uint32_t>(ped,156);
        if((id&0x3e0000)!=0x60000)return false;
        __try{
            meta=reinterpret_cast<Ptr(*)(uint32_t)>(host.image+0xfe83b0)(id);
            return meta && stock::sample(meta,352,size) && size<=512;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool build(uint32_t hash,Ptr record,uint8_t *out){
        if(extract(record,hash,out))return true;
        uint32_t gender{};
        if(!hash || !stock::sample(read(ped,32),612,gender))return false;
        Key k{};
        __try{
            reinterpret_cast<void(*)(Key*,uint32_t,uint32_t,uint32_t)>(host.image+0x1a67930)
                (&k,hash,gender && gender!=0xf6a70676,read<uint32_t>(record,4));
            if(k.id!=hash || (k.flags>>24)!=255)return false;
            k.flags=(k.flags&0xff00ffff)|0x000f0000;
            std::memcpy(out,&k,12);return true;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    int find(uint32_t hash,const Group* group){
        for(unsigned i=0;i<size;i++){
            Piece row{};Ptr record{};
            if(!pieceAt(meta,i,row,record))return -1;
            if(!group && row.id==hash)return 1;
            if(group)for(unsigned j=0;j<group->count;j++)if(group->keys[j]==row.slot)return 1;
        }
        return 0;
    }
};
bool remove(Entity e,uint32_t hash,Group* group){
    Avatar now;
    if(!check({0xfe83b0,group?0x27ab720u:0x19e50c0u}) || !now.open(e))return false;
    auto status=now.find(hash,group);
    if(status!=1)return status==0;
    __try{
        if(group)reinterpret_cast<void(*)(Ptr,const Group*,void*,uint8_t)>(host.image+0x27ab720)(now.ped,group,nullptr,29);
        else reinterpret_cast<void(*)(uint32_t,uint32_t,uint32_t)>(host.image+0x19e50c0)(now.id,hash,0);
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    for(unsigned i=0;i<60;i++){
        if(!now.open(e))return false;
        if(now.find(hash,group)==0)return true;
        if(!canWait())break;
        host.wait(0);
    }
    return false;
}
Ptr controls(Entity e){
    auto id=read<uint32_t>(scripts::ped_pointer(e),156);
    if((id&0x3e0000)!=0x60000 || !check({0x4d9fa40,0x4db7870,0xb49682}))return 0;
    __try{
        auto obj=reinterpret_cast<Ptr(*)(uint32_t)>(host.image+0x4d9fa40)(id);
        auto type=read<uint8_t>(host.image,0xabc3b18,255);
        auto sub=read<uint8_t>(host.image,0xa95df30,255);
        if(type==255 || sub==255 || !obj)return 0;
        for(unsigned i=0;i<6;i++){
            auto slot=read<uint8_t>(obj,24+6*type+i,255);
            if(slot>=30)continue;
            auto inner=read(read(obj,160+8*slot),8);
            if(!inner)return 0;
            auto table=reinterpret_cast<Ptr(*)(Ptr)>(host.image+0x4db7870)(inner);
            auto pos=read<uint8_t>(table,192+sub,255);
            return pos==255?0:read(table,16+8*pos);
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){}
    return 0;
}
int sliders(Ptr data,Slider *out,int cap,uint32_t target=0){
    struct Field{uint32_t id,group;uint16_t pad,index;};
    auto n=read<uint32_t>(data,80,UINT32_MAX);
    auto list=read(data,32),values=read(data,104);
    if(n>50000 || (n && (!list || !values)))return -1;
    int found=0;
    for(unsigned i=0;i<n;i++){
        Field f{};
        if(!stock::sample(list,12*i,f))return -1;
        if(f.group!=0x2deefadd || (target && target!=f.id))continue;
        float value{};
        if(!stock::sample(values,4*f.index,value) || !std::isfinite(value))return -1;
        if(found<cap)out[found]={f.id,value};
        ++found;
        if(target)break;
    }
    return found;
}
#include "fragments.inc"
}
#include "appearance_api.inc"
}
