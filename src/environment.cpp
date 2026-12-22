#include "environment.h"
namespace environment {
namespace {
State state;
std::mutex gate;
alignas(16) Row memory[256];
Modifier modifier;
bool refresh(){
    return supported(vice::host) && state.index(stock::anchor(vice::host,0xab7ed20));
}
void apply(){
    using Push=void(*)(Modifier*,float,int);
    __try {reinterpret_cast<Push>(vice::host.image+0x52a9890)(&modifier,1.f,-1);}
    __except(EXCEPTION_EXECUTE_HANDLER) {}
}
}
bool read(uint32_t key,float &value){
    std::lock_guard guard(gate);
    if(!refresh())return false;
    auto it=state.positions.find(key);
    if(it==state.positions.end())return false;
    auto &h=vice::host;
    return scripts::title_read(h,h.image+0xab48d40+4*it->second,&value,sizeof(value)) && std::isfinite(value);
}
bool change(uint32_t key,float value){
    std::lock_guard guard(gate);
    return refresh() && state.assign(key,value);
}
bool release(uint32_t key){
    std::lock_guard guard(gate);
    return state.drop(key);
}
void frame(){
    std::lock_guard guard(gate);
    if(state.values.empty()||!refresh())return;
    modifier=Modifier{};
    modifier.values=memory;
    modifier.count=state.snapshot(memory);
    if(modifier.count)apply();
}
}
extern "C" __declspec(dllexport) BOOL timecycleVarGet(uint32_t key,float *out){
    return out && environment::read(key,*out);
}
extern "C" __declspec(dllexport) BOOL timecycleVarSet(uint32_t key,float value){
    return environment::change(key,value);
}
extern "C" __declspec(dllexport) void timecycleVarClear(uint32_t key){
    environment::release(key);
}
