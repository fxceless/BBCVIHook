#include "clothes.h"
#include "catalog_edit.h"
#include "story.h"
#include "title_checks.h"
#include <fstream>
#include <sstream>

namespace clothes {
using story::read;
using stock::Ptr;
using vice::host;
using stock::sample;
Ptr inventory(vice::Entity ped){
    if(!vice::script_thread() || !host.current || !host.current() || !stock::profile(host))return 0;
    if(!(ped.low|ped.high))return stock::player_inventory(host);
    __try{
        auto prefix=ped.low>>24;
        if(!ped.high && (prefix==0xc0 || prefix==0xd0 || prefix==0xb0 || prefix==0xa3)){
            auto mgr=stock::anchor(host,0xa922bd8);
            if(!mgr || !build1021::verifies(host,0xb44d50))return 0;
            return reinterpret_cast<Ptr(*)(Ptr,uint32_t)>(host.image+0xb44d50)(mgr,uint32_t(ped.low));
        }
        auto ecs=read<uint32_t>(scripts::ped_pointer(ped),156);
        if((ecs&0x3e0000)!=0x60000 || !build1021::verifies(host,0x4dd470))return 0;
        return reinterpret_cast<Ptr(*)(uint32_t)>(host.image+0x4dd470)(ecs);
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
namespace {
using Identity=std::pair<Ptr,uint32_t>;
std::map<Identity,uint64_t> pending;
std::map<uint32_t,uint32_t> saved;
bool readPreload=false,applied=false;
uint64_t nextLoad=0;
unsigned grants=0;
auto path(){return scripts::root/L"BBCVIHook.clothing";}
bool readFile(){
    if(readPreload)return true;
    if(scripts::root.empty())return false;
    auto file=path();
    auto attr=GetFileAttributesW(file.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES){readPreload=GetLastError()==ERROR_FILE_NOT_FOUND;return readPreload;}
    if(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))return false;
    std::ifstream data(file);
    std::map<uint32_t,uint32_t> preload;
    uint32_t key{},from{};
    if(!data)return false;
    while(data>>std::hex>>key){
        if(!(data>>from) || key==from || !key || !from || preload.size()>=512)return false;
        preload[key]=from;
    }
    if(!data.eof())return false;
    saved.swap(preload);readPreload=true;
    return true;
}
int persist(uint32_t key,uint32_t from){
    if(!readFile() || !key || key==from)return -1;
    auto copy=saved;
    if(!from)copy.erase(key);else copy[key]=from;
    if(copy.size()>512)return 0;
    if(copy==saved)return 1;
    std::ostringstream data;
    for(auto &[item,like]:copy)data<<std::hex<<item<<' '<<like<<'\n';
    auto bytes=data.str();
    auto dst=path();auto tmp=dst.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    auto h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)return -1;
    DWORD n{};
    bool ok=WriteFile(h,bytes.data(),DWORD(bytes.size()),&n,nullptr) && n==bytes.size();
    ok=CloseHandle(h) && ok;
    if(!ok || !MoveFileExW(tmp.c_str(),dst.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        DeleteFileW(tmp.c_str());return -1;
    }
    saved.swap(copy);
    return 1;
}
struct Owned {
    Ptr exact{};
    uint32_t slot{};
    uint64_t pair{};
};
Owned match(const stock::Closet &bag,Ptr info,uint32_t id){
    auto category=read<uint32_t>(info,12);
    Owned result;
    for(unsigned i=0;i<bag.size;i++){
        auto instance=read(bag.children,i*8);
        auto row=read(instance,56);
        bool exact=read<uint32_t>(row,8)==id;
        if(!exact && (!category || read<uint32_t>(row,12)!=category))continue;
        auto slot=read<uint32_t>(instance,64);
        auto pair=read(instance,80);
        if(exact || !result.slot)result.slot=slot;
        if(pair && (exact || !result.pair))result.pair=pair;
        if(exact){result.exact=instance;break;}
    }
    return result;
}
int submit(Ptr inv,uint32_t id,uint32_t slot,uint64_t pair){
    alignas(16) std::array<uint64_t,2> guid{};
    auto parent=read(inv,144);
    if(!sample(parent,32,guid) || !build1021::verifies(host,0xd302c0) ||
        !build1021::verifies(host,0x2ed7000))return -2;
    uint32_t sentinel{};
    if(!sample(host.image,0xab3cd80,sentinel))return -2;
    using Make=Ptr(*)(Ptr,uint32_t,void*,uint32_t);
    using Put=void(*)(Ptr,uint32_t*,Ptr,bool,uint32_t);
    __try{
        auto p=reinterpret_cast<Make>(host.image+0xd302c0)(inv,id,guid.data(),slot);
        if(!p)return -4;
        if(pair && read<uint32_t>(read(p,56),8)==id)*reinterpret_cast<uint64_t*>(p+80)=pair;
        uint32_t tx=sentinel;
        reinterpret_cast<Put>(host.image+0x2ed7000)(inv,&tx,p,true,0);
        return tx==sentinel?-5:0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return -2;}
}
int grant(Ptr inv,uint32_t id,uint32_t slot,uint32_t variant,bool custom){
    if(!slot && custom)return -7;
    stock::Closet bag;
    if(!stock::closet(inv,bag))return -2;
    auto info=stock::items(host).info(id);
    if(!id || !info)return -3;
    auto selected=match(bag,info,id);
    if(selected.exact)return 1;
    auto key=Identity{inv,id};
    if(pending.count(key))return 1;
    if(grants>=6)return -1;
    auto pair=custom?selected.pair:0;
    if(variant)pair=uint32_t(pair)|(uint64_t(variant)<<32);
    auto rc=submit(inv,id,slot?slot:0xa1212100,pair);
    if(!rc){++grants;pending[key]=GetTickCount64()+3000;}
    return rc;
}
int loaded(uint32_t kit){
    if(!build1021::verifies(host,0x1a67880))return -1;
    __try{return reinterpret_cast<uint8_t(*)(uint8_t,uint32_t)>(host.image+0x1a67880)(0,kit)!=0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
#include "item_sets.inc"
}
void reset(){applied=false;nextLoad=0;pending.clear();clearSets();}
void tick(){
    auto now=GetTickCount64();
    grants=0;
    for(auto it=pending.begin();it!=pending.end();)if(it->second<=now)it=pending.erase(it);else ++it;
    if(applied || nextLoad>now || !vice::script_thread() || !stock::profile(host))return;
    nextLoad=now+1000;
    try{
        if(!readFile())return;
        if(!saved.empty() && !stock::items(host).size)return;
        applied=true;
        for(auto [key,from]:saved)if(!itemInfoHas(key) && !itemInfoAdd(key,from))applied=false;
    }catch(...){}
}
scripts::Status service(uint64_t id,scripts::Packet &p){
    auto n=p.arg_count;
    auto a=p.args;
    if(!known(id) || !stock::profile(host) || !vice::script_thread())return scripts::unavailable;
    if(id==wardrobe_add_item){
        if((n!=3 && n!=4) || a[n-2]>UINT32_MAX || a[n-1]>UINT32_MAX)return scripts::bad_request;
    }else{
        unsigned required=id==wardrobe_grant_v || id==item_set_add_section?4:id==wardrobe_grant?3:
            id==wardrobe_slot_of || id==store_kit_loaded?1:2;
        if(n!=required)return scripts::bad_request;
        for(unsigned i=0;i<n;i++)if(a[i]>UINT32_MAX && !(id==item_set_name && i==1))return scripts::bad_request;
    }
    int result=-1;
    try{
        auto key=uint32_t(a[0]);
        switch(id){
            case wardrobe_add_item:
                result=grant(inventory({a[0],n==4?a[1]:0}),uint32_t(a[n-2]),uint32_t(a[n-1]),0,false)>=0;break;
            case wardrobe_grant:case wardrobe_grant_v:
                result=grant(inventory({}),key,uint32_t(a[1]),n==4?uint32_t(a[3]):0,true);break;
            case wardrobe_slot_of:{
                stock::Closet bag;
                result=stock::closet(inventory({}),bag)?int(match(bag,stock::items(host).info(key),key).slot):0;break;
            }
            case item_info_preload:result=persist(key,uint32_t(a[1]));break;
            case store_kit_loaded:result=loaded(key);break;
            case item_set_name:result=renameItem(key,a[1]);break;
            default:result=editSets(id,key,uint32_t(a[1]),n>2?uint32_t(a[2]):0,n>3?uint32_t(a[3]):0);
        }
    }catch(...){return scripts::failure;}
    p.returns[0]=uint32_t(result);p.return_count=1;return scripts::success;
}
}
