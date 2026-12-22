#include "spawn.h"
#include <Windows.h>
#include <map>
#include <array>
#include <algorithm>
#define EXPORT extern "C" __declspec(dllexport)
extern "C" BOOL giveWeapon(vice::Entity,uint32_t);
namespace vice {
namespace {
constexpr uint64_t player=0x6471F11FF69D8A77ull,inventory=0x5C09919CEC2DCB5Dull,
 slots=0x60C53ABAFCC11B47ull,child=0x4DA0A53541FEDA8Eull,remove_id=0x6E7EEB7AAE3C48EAull,
 quantity=0xFDC7DDEE3681F2DCull,carries=0x770BD74372134FD0ull,
 hand=0x465FE2ABC5781BB4ull,select_item=0xAB6883F352096D4Dull;
struct State {
    uint64_t guid;
    bool added,removing;
    ULONGLONG absent{},check{};
    uint32_t previous{};
};
std::map<uint32_t,State> tracked;
bool invoke(uint64_t id,std::initializer_list<uint64_t> args,BbcviResult &r){
    return host.api->invoke(id,args.begin(),uint32_t(args.size()),BBCVI_RAW,&r)==BBCVI_OK;
}
struct Wheel {
    Entity ped{};
    uint32_t bag{};
    bool open(){
        if(!script_thread() || !host.api || !host.current || !host.current())return false;
        BbcviResult r{};
        if(!invoke(player,{},r))return false;
        ped={r.words[0],r.words[1]};
        if(!(ped.low|ped.high) || !invoke(inventory,{ped.low,ped.high},r))return false;
        bag=uint32_t(r.words[0]);
        return bag && bag!=UINT32_MAX;
    }
    bool find(uint32_t item,uint64_t &guid) const {
        guid=0;
        alignas(16) uint64_t root[8]{0x80000000ull,0xbf370db056c8d3cbull};
        for(uint32_t key:{0x1d2757a5u,0x2ae8f328u,0xb0d77466u,0x7a78c04du}){
            BbcviResult r{};
            if(!invoke(slots,{bag,uintptr_t(root),key},r))return false;
            const auto len=uint32_t(r.words[0]);
            if(len>64)return false;
            for(uint32_t i=0;i<len;i++){
                alignas(16) uint64_t fields[16]{};
                if(!invoke(child,{bag,uintptr_t(root),key,i,uintptr_t(fields)},r))return false;
                if(fields[1] && uint32_t(fields[2])==item){guid=fields[1];return true;}
            }
        }
        return true;
    }
    bool owned(uint32_t key,const State& record) const {
        BbcviResult r{};
        if(invoke(carries,{ped.low,ped.high,key,0,0},r) && uint8_t(r.words[0]))return true;
        alignas(16) uint64_t ref[8]{0x80000000ull,record.guid};
        return record.guid && invoke(quantity,{bag,uintptr_t(ref),1},r) && int32_t(r.words[0])>0;
    }
    uint32_t equipped() const {
        alignas(16) uint64_t item[2]{};
        BbcviResult r{};
        return invoke(hand,{ped.low,ped.high,uintptr_t(item),0,0},r)?uint32_t(item[0]):0;
    }
    bool take(uint64_t guid) const {
        alignas(16) uint64_t ref[8]{0x80000000ull,guid};
        BbcviResult r{};
        return guid && invoke(remove_id,{ped.low,ped.high,uintptr_t(ref),0xe4df46d5},r);
    }
};
}
bool wheel_feature(){
    auto api=host.api;
    if(!api||!api->has_native||!inventory_feature(true))return false;
    for(auto id:{player,inventory,slots,child,remove_id,quantity,carries,hand,select_item})
        if(!api->has_native(id))return false;
    return true;
}
EXPORT BOOL wheelItemHas(uint32_t key){
    Wheel w;uint64_t guid{};
    if(!key || !w.open() || !w.find(key,guid))return FALSE;
    auto it=tracked.find(key);
    return guid || (it!=tracked.end() && w.owned(key,it->second));
}
EXPORT BOOL wheelItemAdd(uint32_t key){
    Wheel w;uint64_t guid{};
    if(!key || !wheel_feature() || !w.open() || !w.find(key,guid))return FALSE;
    auto it=tracked.find(key);
    if(guid){
        bool mine=it!=tracked.end() && it->second.added && it->second.guid==guid;
        tracked[key]={guid,mine,false};
        return TRUE;
    }
    if(in_event() || in_menu_callback())return FALSE;
    const bool had=w.owned(key,State{});
    giveWeapon(w.ped,key);
    Wheel now;
    if(!now.open() || now.bag!=w.bag || !now.find(key,guid) || !guid)return FALSE;
    tracked[key]={guid,!had,false};
    return TRUE;
}
EXPORT BOOL wheelItemRemove(uint32_t key){
    if(!script_thread())return FALSE;
    auto it=tracked.find(key);
    if(it==tracked.end())return FALSE;
    if(!it->second.added){tracked.erase(it);return TRUE;}
    it->second.removing=true;
    Wheel w;uint64_t guid{};
    if(!w.open() || !w.find(key,guid))return FALSE;
    if(!guid || guid!=it->second.guid){tracked.erase(it);return TRUE;}
    if(!w.take(guid) || !host.wait || in_event() || in_menu_callback())return FALSE;
    for(int i=0;i<10;i++){
        host.wait(0);
        if(!w.find(key,guid))return FALSE;
        auto check=tracked.find(key);
        if(check==tracked.end())return TRUE;
        if(!check->second.removing)return FALSE;
        if(!guid || check->second.guid!=guid){tracked.erase(check);return TRUE;}
    }
    return FALSE;
}
void refresh_wheel(bool reset){
    if(tracked.empty())return;
    const auto now=GetTickCount64();
    Wheel w;
    if(!w.open()){
        if(reset)for(auto& [_,r]:tracked)r.removing=true;
        return;
    }
    for(auto it=tracked.begin();it!=tracked.end();){
        auto here=it++;
        auto &[key,r]=*here;
        if(reset)r.removing=true;
        if(!reset && now<r.check)continue;
        r.check=now+300;
        uint64_t id{};
        if(!w.find(key,id))continue;
        if(r.removing){
            if(!r.added || id!=r.guid || !id)tracked.erase(here);
            else w.take(id);
            continue;
        }
        if(id){
            if(r.previous && w.equipped()==key && r.previous!=key){
                BbcviResult ignored{};
                invoke(select_item,{w.ped.low,w.ped.high,r.previous,1,0,0,0,0},ignored);
            }
            r.guid=id;r.previous=0;r.absent=0;
            continue;
        }
        if(w.owned(key,r)){r.absent=0;continue;}
        if(!r.absent)r.absent=now;
        if(now-r.absent>=3000){
            auto prior=w.equipped();
            if(enqueue_item(w.ped,key,2,0)){
                r.previous=prior;r.added=true;r.absent=now;
            }
        }
    }
}
}
