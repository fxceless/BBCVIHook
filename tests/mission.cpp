#include "mission.h"
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failed %d\n",__LINE__);return 1; } } while(0)
int main() {
    vice::Host host{};
    bool on{};
    CHECK(!scripts::mission_state(host,on));
    host.image_size=0xb06d000;
    host.stamp=0x6af783d4;
    auto mem=static_cast<unsigned char*>(VirtualAlloc(nullptr,host.image_size,MEM_RESERVE,PAGE_NOACCESS));
    CHECK(mem);
    host.image=reinterpret_cast<uintptr_t>(mem);
    CHECK(!scripts::mission_state(host,on));
    auto check=mem+0x3e95de0;
    auto flag=mem+0x9e40e38;
    CHECK(VirtualAlloc(check,15,MEM_COMMIT,PAGE_READWRITE));
    unsigned char code[]{0x38,0x0d,0x52,0xb0,0xfa,5,0x74,6,0x88,0x0d,0x4a,0xb0,0xfa,5,0xc3};
    std::memcpy(check,code,sizeof code);
    CHECK(!scripts::mission_state(host,on));
    CHECK(VirtualAlloc(flag,1,MEM_COMMIT,PAGE_READWRITE));
    CHECK(scripts::mission_state(host,on) && !on);
    *flag=1;CHECK(scripts::mission_state(host,on) && on);
    *flag=2;CHECK(!scripts::mission_state(host,on));
    *flag=1;check[10]^=1;CHECK(!scripts::mission_state(host,on));
    check[10]^=1;host.stamp++;CHECK(!scripts::mission_state(host,on));
    CHECK(!scripts::title_read(host,host.image-1,code,1));
    CHECK(!scripts::title_read(host,host.image+host.image_size-4,code,5));
    CHECK(VirtualFree(mem,0,MEM_RELEASE));
}
