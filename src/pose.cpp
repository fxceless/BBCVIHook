#include "script_api.h"
#include "stock.h"
#include <cmath>
#include <cstring>
#define EXPORT extern "C" __declspec(dllexport)
namespace scripts {
namespace {
using Update=int(*)(unsigned,uintptr_t,uint64_t,unsigned,const PoseRecord*,unsigned);
constexpr uint8_t ped_query[]{86,72,131,236,32,232,134,143,28,251,72,133,192,116,30,72,137,198,72,139};
constexpr unsigned query_rva=0x526e340;
int context;
Status result(int value){
    return value==1?success:value==0?unavailable:value==-4?capacity:value==-2?missing:bad_request;
}
Status set(void* key,uint64_t ped,uint64_t owner,const PoseRecord* value){
    if(key!=&context || !ped || !value || value->size<56 || (value->flags&8 && value->size<72) ||
       value->bone>=8192) return bad_request;
    PoseRecord r{};
    std::memcpy(&r,value,value->size>=72?72:56);
    return result(pose_change(1,ped,owner,1,&r,1));
}
Status clear(void* key,uint64_t ped){
    return key==&context && ped?result(pose_change(4,ped,0,1)):bad_request;
}
Status unload(void* key,uint64_t owner){
    return key==&context?result(pose_change(3,0,owner,1)):bad_request;
}
int active(void* key){return key==&context && pose_ready();}
const PoseApi api{sizeof(PoseApi),0,&context,set,clear,unload,active};
}
void offer_pose(void* module){
    using Bind=Status(*)(const PoseApi*);
    auto bind=reinterpret_cast<Bind>(GetProcAddress(static_cast<HMODULE>(module),"vise_luau_set_anim_pose_bridge"));
    if (bind) {
        try {if(bind(&api)!=success) log("Client declined the pose service");}
        catch (...) {log("Client failed to bind pose service");}
    }
}
uintptr_t ped_pointer(vice::Entity e){
    if (!(e.low|e.high) || !vice::script_thread() || !stock::matches(vice::host,query_rva,ped_query)) return 0;
    alignas(16) uint64_t ref[2]{e.low,e.high};
    using Query=uintptr_t(*)(const uint64_t*);
    __try {return reinterpret_cast<Query>(vice::host.image+query_rva)(ref);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
int pose_change(unsigned op,uintptr_t ped,uint64_t owner,unsigned channel,const PoseRecord* rows,unsigned n){
    if (!stock::profile(vice::host) || (op==1 && !vice::script_thread())) return 0;
    auto module=GetModuleHandleW(L"bbc_mods.dll");
    auto change=module?reinterpret_cast<Update>(GetProcAddress(module,"bbc_sdk_pose_v1")):nullptr;
    if (!change) return 0;
    __try {return change(op,ped,owner,channel,rows,n);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
bool pose_ready(){
    return stock::matches(vice::host,query_rva,ped_query) && pose_change(0,0,0,0)==1;
}
}
namespace {
bool apply(vice::Entity ped,int tag,unsigned channel,scripts::PoseRecord& r){
    auto ptr=scripts::ped_pointer(ped);
    if (!ptr || tag<=0 || tag>65535) return false;
    r.bone=unsigned(tag)|0x80000000u;
    r.size=sizeof r;
    r.weight=1;
    return scripts::pose_change(1,ptr,0,channel,&r,1)==1;
}
void release(vice::Entity ped,int tag,unsigned channel){
    auto ptr=scripts::ped_pointer(ped);
    if (!ptr || tag<0 || tag>65535) return;
    scripts::PoseRecord r{};
    r.bone=unsigned(tag)|0x80000000u;
    scripts::pose_change(2,ptr,0,channel,&r,tag?1:0);
}
}
EXPORT BOOL pedBoneRotationSet(vice::Entity ped,int tag,float x,float y,float z){
    constexpr float half=0.00872664625997f;
    auto a=std::sin(x*half), b=std::sin(y*half), c=std::sin(z*half);
    auto d=std::cos(x*half), e=std::cos(y*half), f=std::cos(z*half);
    scripts::PoseRecord r{};
    r.flags=5;
    r.rotation[0]=a*e*f+d*b*c; r.rotation[1]=d*b*f-a*e*c;
    r.rotation[2]=d*e*c+a*b*f; r.rotation[3]=d*e*f-a*b*c;
    return apply(ped,tag,2,r);
}
EXPORT void pedBoneRotationClear(vice::Entity ped,int tag){release(ped,tag,2);}
EXPORT BOOL pedBoneTransformSet(vice::Entity ped,int tag,float x,float y,float z,float sx,float sy,float sz){
    for (float t:{x,y,z}) if (!(std::abs(t)<=1)) return FALSE;
    for (float s:{sx,sy,sz}) if (!(s>=0.1f && s<=4)) return FALSE;
    scripts::PoseRecord r{0,0,14,1,{}, {x,y,z},0,{sx,sy,sz}};
    return apply(ped,tag,3,r);
}
EXPORT void pedBoneTransformClear(vice::Entity ped,int tag){release(ped,tag,3);}
