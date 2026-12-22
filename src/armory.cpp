#include "script_api.h"
#include "armory.h"
#include <map>
#include <mutex>
#define EXPORT extern "C" __declspec(dllexport)
namespace arms {
using vice::host;
namespace {
struct Change {Ptr field;float original,applied;};
std::mutex gate;
std::map<std::pair<uint32_t,unsigned>,Change> changes;
Ptr definition(uint32_t key){
    if(!key || !vice::script_thread() || !definitions(host))return 0;
    using Find=Ptr(*)(uint32_t);
    __try{return reinterpret_cast<Find>(host.image+0x81790)(key);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
Ptr lookup(uint32_t key,unsigned offset,float &value){
    Ptr base{},block{};
    if(!offset || !sample(definition(key),40,base) || !sample(base,104,block) ||
        !sample(block,offset,value) || !std::isfinite(value))return 0;
    return block+offset;
}
bool replace(Ptr addr,float old,float next){
    int a,b;
    std::memcpy(&a,&old,4);
    std::memcpy(&b,&next,4);
    return Load::exchange(addr,a,b);
}
template<class Action> int walk(vice::Entity ped,Action act) {
    auto who=scripts::ped_pointer(ped);
    if(!who || !ammunition(host))return -1;
    struct Pool {Ptr data;uint32_t step,cap;} p{};
    if(!sample(anchor(host,0xabbe940),0,p) || p.data<65536 || p.data>=0x7fff00000000ull ||
       p.step!=0x11d0 || !p.cap || p.cap>4096)return -1;
    int n=0;
    for(size_t i=0;i<p.cap;i++){
        Load w{};
        if(w.read(p.data+i*p.step+0x350,who,host.image+0x65fb960)){
            if(!act(n++,w)) break;
        }
    }
    return n;
}
}
EXPORT BOOL weaponStatGet(uint32_t id,const char* name,float* value){
    float current{};
    if(!value || !lookup(id,stat(name),current))return FALSE;
    *value=current;
    return TRUE;
}
EXPORT BOOL weaponStatSet(uint32_t id,const char* name,float value){
    if(!(value>=0 && value<=100))return FALSE;
    auto offset=stat(name);
    std::lock_guard guard(gate);
    float current{};
    auto field=lookup(id,offset,current);
    if(!field)return FALSE;
    auto [it,inserted]=changes.try_emplace({id,offset},Change{field,current,value});
    if(it->second.field!=field || !replace(field,current,value)){
        if(inserted)changes.erase(it);
        return FALSE;
    }
    it->second.applied=value;
    return sample(field,0,current) && current==value;
}
EXPORT BOOL weaponStatClear(uint32_t id,const char* name){
    auto offset=stat(name);
    if((name && !offset) || !vice::script_thread())return FALSE;
    std::lock_guard guard(gate);
    bool restored=false;
    for(auto it=changes.begin();it!=changes.end();){
        auto [hash,field]=it->first;
        if((id && hash!=id)||(offset && field!=offset)){++it;continue;}
        auto &s=it->second;
        float current{};
        if(lookup(hash,field,current)==s.field && current==s.applied && replace(s.field,current,s.original))
            restored=true;
        it=changes.erase(it);
    }
    return restored;
}
void reset(){weaponStatClear(0,nullptr);}
EXPORT int pedAmmo(vice::Entity ped,Ammo* out,int cap) {
    if(cap<0 || (cap && !out))return -1;
    return walk(ped,[&](int i,const Load &w){if(i<cap)out[i]=w.data;return true;});
}
EXPORT BOOL pedAmmoSet(vice::Entity ped,uint32_t hash,int rounds,int total){
    if(!hash || rounds<0 || total<rounds || total>100000)return FALSE;
    bool changed=false;
    walk(ped,[&](int,const Load &w){
        if(w.data.weapon!=hash)return true;
        changed=w.update(rounds,total);
        return false;
    });
    return changed;
}
}
