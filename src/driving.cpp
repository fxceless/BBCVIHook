#include "driving.h"
#include "script_api.h"
#include "fields.h"
#include <algorithm>
#include <map>
#include <vector>
#include <memory>
#define EXPORT extern "C" __declspec(dllexport)
namespace driving {
using vice::host;
namespace {
constexpr uint64_t mode=0xbcec04005ea61048ull,request=0x45f06cf45eef51daull,
    relinquish=0x94c7b901d0d198cdull,siren=0x313396396bbc68b5ull;
int requested=-1;
bool action(uint64_t id,std::initializer_list<uint64_t> args,BbcviResult* out=nullptr){
    return vice::script_thread() && host.api && host.api->invoke(id,args.begin(),uint32_t(args.size()),BBCVI_RAW,out)==BBCVI_OK;
}
using Identity=std::pair<uint64_t,uint64_t>;
Identity key(Entity v){return {v.low,v.high};}
struct Car {Ptr object{};uint32_t id{};};
Car resolve(Entity v){
    Car car{};
    if(!(v.low|v.high) || !vice::script_thread() || !supported(host))return car;
    using Query=Ptr(*)(const Entity*);
    alignas(16) Entity ref=v;
    __try{
        car.object=reinterpret_cast<Query>(host.image+0xd35050)(&ref);
        if(!sample(car.object,156,car.id) || (car.id&0x3e0000)!=0x40000)return {};
        return car;
    }__except(EXCEPTION_EXECUTE_HANDLER){return {};}
}
Ptr component(Car c,uint32_t rva){
    if(!c.object)return 0;
    __try{
        if(rva==0x5056860 && !reinterpret_cast<uint8_t(*)(uint32_t)>(host.image+0x42e6b0)(c.id))return 0;
        return reinterpret_cast<Ptr(*)(uint32_t)>(host.image+rva)(c.id);
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
using Set=std::array<Ptr,8>;
int wheels(Car car,Set& list){
    auto group=component(car,0x515d910);
    if(!group)return -1;
    int n=0;
    using WheelFn=Ptr(*)(Ptr,unsigned);
    __try{
        for(unsigned tag=30;tag<38;tag++){
            auto wheel=reinterpret_cast<WheelFn>(host.image+0x52eb880)(group,tag);
            if(wheel && std::find(list.begin(),list.begin()+n,wheel)==list.begin()+n)list[n++]=wheel;
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
    return n;
}
Ptr chassis_record(Car car){
    auto store=component(car,0x4fe37f0);
    auto descriptor=stock::anchor(host,0x6dc9bc0);
    Ptr who{},records{};
    uint32_t n{},kind{};
    if(!sample(descriptor,104,kind)||kind!=0xedf48412 || !sample(store,8,who) ||
       (who>>4)!=(car.object>>4) || !sample(store,36,n) || n>64 || !sample(store,40,records))return 0;
    for(unsigned i=0;i<n;i++){
        Ptr ptr{},vt{},get{};
        uint8_t op[8]{};
        if(!sample(records,8*i,ptr) || !sample(ptr,0,vt) || !scripts::title_read(host,vt+8,&get,8) ||
           !scripts::title_read(host,get,op,8) || op[0]!=72 || op[1]!=139 || op[2]!=5 || op[7]!=195)continue;
        int32_t rel{};std::memcpy(&rel,op+3,4);
        if(get+7+rel==host.image+0x6dc9bc0)return ptr;
    }
    return 0;
}
struct Fields {
    Set addresses{};
    int n{};
    unsigned gears{};
    bool reciprocal{};
};
Fields locate(Car car,uint32_t field){
    Fields view{};
    if(!car.object)return view;
    if(field==grip){
        auto n=wheels(car,view.addresses);
        if(n<1)return {};
        view.n=n;
        for(int i=0;i<n;i++)view.addresses[i]+=0xb08;
        return view;
    }
    Ptr loc{};
    if(auto offset=chassis(field)){
        auto body=chassis_record(car);
        if(!body)return {};
        loc=body+offset;
        if(field==steering){view.addresses[1]=loc+4;view.reciprocal=true;}
    }else{
        auto drive=component(car,0x5056860);
        if(!drive)return {};
        Ptr p{},q{};
        if(field==speed || field==shift){
            if(!sample(drive,24,p)||!p)return {};
            loc=p+(field==speed?156:92);
        }else if(field==count || field-ratio<16){
            unsigned n{};
            float first{},second{};
            if(!sample(drive,56,p)||!sample(drive,64,n)||n<2||n>16||
                !sample(p,0,first)||!sample(p,4,second)||!allowed(ratio,first)||!allowed(ratio+1,second))return {};
            if(field==count){view.gears=n;return view;}
            if(field-ratio>=n)return {};
            loc=p+4*(field-ratio);
        }else if(field==mass || field==turn || field==limit){
            if(!sample(drive,8,p)||!sample(p,56,q)||!q)return {};
            loc=q+(field==mass?0x22c:field==turn?0x248:0x244);
            if(field==mass){view.addresses[1]=loc+16;view.reciprocal=true;}
        }else return {};
    }
    view.n=view.reciprocal?2:1;view.addresses[0]=loc;
    return view;
}
struct Tuning {
    Fields view;
    std::array<float,8> original{},last{};
    float goal{};
};
bool assign(Ptr p,float expected,float value){
    long a,b;std::memcpy(&a,&expected,4);std::memcpy(&b,&value,4);
    if(p%4 || p<65536)return false;
    __try{return InterlockedCompareExchange(reinterpret_cast<volatile long*>(p),b,a)==a;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool write(Tuning& tune,bool initial,bool restore){
    auto &f=tune.view;
    std::array<float,8> before{},desired{};
    for(int i=0;i<f.n;i++){
        if(!sample(f.addresses[i],0,before[i]) || !std::isfinite(before[i]))return false;
        if(initial)tune.original[i]=before[i];
        if(restore && before[i]!=tune.last[i])return false;
        desired[i]=restore?tune.original[i]:i && f.reciprocal?1.f/tune.goal:tune.goal;
    }
    if(initial && f.reciprocal && std::abs(before[0]*before[1]-1.f)>.01f)return false;
    for(int i=0;i<f.n;i++){
        if(!assign(f.addresses[i],before[i],desired[i])){
            for(int j=0;j<i;j++)assign(f.addresses[j],desired[j],before[j]);
            return false;
        }
    }
    tune.last=desired;
    return true;
}
struct Setup {
    Ptr object{},drive{},stock{},copy{};
    std::map<unsigned,Tuning> held;
    bool traffic{};
};
std::map<Identity,Setup> edits;
using Model=std::array<unsigned char,248>;
std::vector<std::unique_ptr<Model>> keep;
bool swap_model(Ptr drive,Ptr from,Ptr to){
    if(!drive || drive%8)return false;
    auto addr=reinterpret_cast<void*volatile*>(drive+24);
    __try{return Ptr(InterlockedCompareExchangePointer(addr,reinterpret_cast<void*>(to),reinterpret_cast<void*>(from)))==from;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool make_private(Car car,Setup &state){
    auto drive=component(car,0x5056860);
    Ptr data{};
    if(!sample(drive,24,data) || !data)return false;
    if(state.copy)return drive==state.drive && data==state.copy;
    if(keep.size()>=8192)return false;
    auto storage=std::make_unique<Model>();
    if(!sample(data,0,*storage))return false;
    auto ptr=Ptr(storage.get());
    keep.push_back(std::move(storage));
    if(!swap_model(drive,data,ptr))return false;
    state.drive=drive;state.stock=data;state.copy=ptr;return true;
}
void undo(Car car,Setup &s){
    if(car.object!=s.object)return;
    for(auto &[field,tune]:s.held){
        auto now=locate(car,field);
        if(now.n && now.addresses==tune.view.addresses)write(tune,false,true);
    }
    if(s.copy && component(car,0x5056860)==s.drive)swap_model(s.drive,s.copy,s.stock);
    s.held.clear();s.copy=0;
}
}
namespace {
struct PlannedPlate {Ptr object;uint64_t word,until;};
std::map<Identity,PlannedPlate> pending;
Ptr plate_address(Car car){
    auto record=component(car,0x4e681d0);
    Ptr who{};
    return sample(record,8,who) && (who>>4)==(car.object>>4)?record+1288:0;
}
bool write_plate(Ptr address,uint64_t value){
    if(!address || address%8)return false;
    __try {return InterlockedCompareExchange64(reinterpret_cast<volatile long long*>(address),int64_t(value),0)==0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void flush_plates(){
    for(auto it=pending.begin();it!=pending.end();){
        auto c=resolve({it->first.first,it->first.second});
        auto addr=plate_address(c);
        if(it->second.until>GetTickCount64() && it->second.object==c.object){
            if(!addr){++it;continue;}
            write_plate(addr,it->second.word);
        }
        it=pending.erase(it);
    }
}
}
EXPORT BOOL vehiclePlateGet(Entity v,char *out,int cap){
    if(!out || cap<9)return FALSE;
    out[0]=0;
    uint64_t value{};
    if(!plate_capable(host) || !sample(plate_address(resolve(v)),0,value))return FALSE;
    std::memcpy(out,&value,8);
    for(int i=0;i<8;i++)if(!out[i])out[i]=' ';
    out[8]=0;
    return TRUE;
}
EXPORT BOOL vehiclePlateSet(Entity v,const char *text){
    uint64_t value{};
    if(!plate(text,value) || !plate_capable(host))return FALSE;
    auto car=resolve(v);
    if(!car.object)return FALSE;
    if(auto address=plate_address(car))return write_plate(address,value);
    if(pending.size()>=256)return FALSE;
    pending[key(v)]={car.object,value,GetTickCount64()+3000};
    return TRUE;
}
#include "fields.inc"
bool camera_supported(){
    auto has=host.api?host.api->has_native:nullptr;
    return has && has(mode) && has(request) && has(relinquish);
}
EXPORT int cameraViewMode(){
    if(!camera_supported()||!vice::script_thread())return -2;
    for(int view:{2,0}){
        BbcviResult r{};
        if(action(mode,{uint32_t(view)},&r) && uint8_t(r.words[0]))return view;
    }
    return -1;
}
EXPORT BOOL cameraViewModeSet(int value){
    if(!camera_supported() || !vice::script_thread() || (value!=0 && value!=2 && value!=-1))return FALSE;
    if(!action(request,{uint32_t(std::max(value,0))}) || (value<0 && !action(relinquish,{})))return FALSE;
    requested=value;return TRUE;
}
EXPORT int vehicleWheels(Entity e,Wheel* out,int cap){
    if(cap<0 || (cap && !out))return -1;
    Set list{};
    int n=wheels(resolve(e),list);
    for(int i=0;i<n && i<cap;i++)if(!wheel_info(list[i],out[i]))return -1;
    return n;
}
EXPORT BOOL vehiclePedal(Entity e,int pedal,float level,int ms){
    if(unsigned(pedal)>1 || !(level>=0 && level<=1) || ms<1 || ms>200)return FALSE;
    auto control=component(resolve(e),0x4ec2d10);
    if(!control)return FALSE;
    using Input=int64_t(*)(Ptr,uint64_t,const float*,int,int);
    float data[]{level,0};
    __try{
        reinterpret_cast<Input>(host.image+0x5299a50)(control,pedal?0xe83633c00000000ull:0xea0151dc00000000ull,data,1,ms);
        return TRUE;
    }__except(EXCEPTION_EXECUTE_HANDLER){return FALSE;}
}
EXPORT BOOL vehicleSirenTraffic(Entity e,BOOL on){
    auto car=resolve(e);
    if(!car.object || !action(siren,{e.low,e.high,uint64_t(!!on)}))return FALSE;
    auto &s=edits[key(e)];s.object=car.object;s.traffic=!!on;return TRUE;
}
EXPORT BOOL vehicleHandlingGet(Entity e,uint32_t field,float *out){
    if(!out)return FALSE;
    auto f=locate(resolve(e),field);
    if(f.gears){*out=float(f.gears);return TRUE;}
    return f.n && sample(f.addresses[0],0,*out) && std::isfinite(*out);
}
EXPORT BOOL vehicleHandlingSet(Entity e,uint32_t field,float value){
    if(!allowed(field,value))return FALSE;
    auto car=resolve(e);
    if(!car.object)return FALSE;
    auto &state=edits[key(e)];
    if(state.object && state.object!=car.object)state={};
    state.object=car.object;
    if((field==speed || field==shift) && !make_private(car,state))return FALSE;
    auto f=locate(car,field);
    if(!f.n)return FALSE;
    auto &tune=state.held[field];
    bool fresh=tune.view.addresses!=f.addresses;
    tune.view=f;tune.goal=value;
    if(!write(tune,fresh,false)){state.held.erase(field);return FALSE;}
    return TRUE;
}
EXPORT void vehicleHandlingReset(Entity e){
    if(!vice::script_thread())return;
    auto it=edits.find(key(e));
    if(it==edits.end())return;
    undo(resolve(e),it->second);
    if(!it->second.traffic)edits.erase(it);
}
void tick(bool reset){
    if(reset){pending.clear();restore_heat();}else flush_plates();
    if(requested>=0)cameraViewModeSet(reset?-1:requested);
    for(auto i=edits.begin();i!=edits.end();){
        auto &s=i->second;
        Entity e{i->first.first,i->first.second};
        auto car=resolve(e);
        if(!car.object || car.object!=s.object){i=edits.erase(i);continue;}
        if(reset){
            if(s.traffic)action(siren,{e.low,e.high,0});
            undo(car,s);
            i=edits.erase(i);continue;
        }
        for(auto &[field,t]:s.held){
            if(field!=grip && field!=mass && field!=limit && field!=turn)continue;
            auto f=locate(car,field);
            if(f.n && f.addresses==t.view.addresses)write(t,false,false);
        }
        if(!s.copy && !s.traffic && s.held.empty())i=edits.erase(i);
        else ++i;
    }
}
}
