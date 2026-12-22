#include "vice.h"
#include "saves.h"
#include <cstdio>
#include <cstdlib>

namespace vice {
Host host{};
bool script_thread(){return true;}
}
namespace {
#define VERIFY(x) do{if(!(x)){std::fprintf(stderr,"Failed %s at %d\n",#x,__LINE__);std::exit(1);}}while(0)
int polls{};
bool loading{},writing{},pending{},unavailable{};
int32_t invoke(uint64_t id,const uint64_t *args,uint32_t n,uint32_t flags,BbcviResult *result){
    VERIFY(flags==BBCVI_RAW && result);
    if(id==0x32f9620feff5cd24ull){
        VERIFY(args && n==2 && args[0] && args[1] && args[0]!=args[1]);
        auto a=reinterpret_cast<uint32_t*>(args[0]);
        auto b=reinterpret_cast<uint32_t*>(args[1]);
        VERIFY(*a==0 && *b==0);
        ++polls;
        if(unavailable)return BBCVI_UNAVAILABLE;
        // The title writes to both addresses even on the first idle frame.
        *a=pending?1u:0u;
        *b=0x11223344u;
        result->words[0]=pending;
        return BBCVI_OK;
    }
    VERIFY(!args && n==0);
    if(id==0xf5b05e48c919637eull)result->words[0]=writing;
    else if(id==0x91c7dc428878e14full)result->words[0]=loading;
    else VERIFY(false);
    return BBCVI_OK;
}
}
int main(){
    BbcviApi api{};api.invoke=invoke;
    auto &h=vice::host;
    h.api=&api;h.image=UINTPTR_MAX-1;h.image_size=0xb06d000;
    vice::update_saves();VERIFY(!polls);
    h.stamp=0x6af783d4;
    const auto &state=vice::story_load();
    vice::update_saves();
    VERIFY(polls==1 && !state.pending && !state.serial);
    loading=true;vice::update_saves();VERIFY(state.pending);
    loading=false;pending=true;vice::update_saves();VERIFY(state.pending);
    unavailable=true;vice::update_saves();VERIFY(state.pending && !state.serial);
    pending=false;unavailable=false;vice::update_saves();
    VERIFY(!state.pending && state.serial==1);
    writing=true;vice::update_saves();vice::update_saves();
    VERIFY(vice::story_writes()==1 && state.serial==1);
    writing=false;vice::update_saves();
    VERIFY(polls==8 && !state.pending);
    std::puts("First-frame restore outputs and load transitions passed");
}
