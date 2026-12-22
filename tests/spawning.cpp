#include "spawn.h"
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <array>
namespace vice {
Host host{};
bool in_event() { return false; }
bool in_menu_callback() { return false; }
extern "C" int itemCount(Entity,uint32_t);
extern "C" BOOL giveItem(Entity,uint32_t,int);
extern "C" BOOL giveWeapon(Entity,uint32_t);
}
using namespace vice;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"Failed %s at %d\n",#x,__LINE__); return 1; } } while (0)
int wmain(int argc, wchar_t **argv) {
    const Position p{1,2,3,99};
    const Entity ped{0x12,0x34};
    CHECK(!inventory_request(Grant::quantity,{},5,1).id);
    CHECK(!inventory_request(Grant::quantity,ped,0,1).id);
    CHECK(!inventory_request(Grant::quantity,ped,5,0).id);
    CHECK(!inventory_request(Grant::quantity,ped,5,65536).id);
    CHECK(!inventory_request(Grant::deferred,ped,5,4,-1).id);
    CHECK(!inventory_request(Grant::deferred,ped,5,4,4).id);
    auto gift=inventory_request(Grant::quantity,ped,0xffffffff,65535);
    CHECK(gift.count==10 && gift.args[0]==0x12 && gift.args[1]==0x34 && gift.args[4]==0xffffffff &&
        gift.args[5]==0xffff00000001ULL && gift.args[6]==0xe4df46d500000000ULL && !gift.args[7] && !gift.args[9]);
    CHECK(inventory_request(Grant::weapon,ped,2,1).args[5]==0xffffffff00000002ULL);
    const uint64_t placement[]{0,0x100000001ULL,0x200000001ULL,2};
    for (int i=0;i<4;i++) {
        auto later=inventory_request(Grant::deferred,ped,77,23,i);
        CHECK(later.args[7]==placement[i] && later.args[5]==0xffffffff00000017ULL &&
            later.type==request(Kind::vehicle,1,p,0).type && later.type!=gift.type);
    }
    CHECK(itemCount(ped,42)==-1);
    static BbcviApi api{};
    api.has_native=[](uint64_t){return true;};
    api.invoke=[](uint64_t id,const uint64_t *a,uint32_t n,uint32_t,BbcviResult *r)->int32_t {
        if (id==0x5C09919CEC2DCB5DULL && n==2 && a[0]==0x12 && a[1]==0x34) r->words[0]=0xff00000009ULL;
        else if (id==0x0368842118780FA2ULL && n==3 && a[0]==9 && a[1]==42 && a[2]==1) r->words[0]=82;
        else return BBCVI_UNAVAILABLE;
        return BBCVI_OK;
    };
    host.api=&api;
    host.current=[]()->const BbcviApi*{return &api;};
    CHECK(itemCount(ped,42)==82 && itemCount(ped,13)==-1 && itemCount({},42)==-1);
    CHECK(!giveItem(ped,42,1) && !giveWeapon(ped,42) && !enqueue_item(ped,42,1,2));
    CHECK(!request(Kind::person,0,p,1).id);
    CHECK(!request(static_cast<Kind>(3),123,p,1).id);
    const auto person = request(Kind::person,123,p,1);
    const auto car = request(Kind::vehicle,123,p,1);
    const auto box = request(Kind::object,123,p,1);
    CHECK(person.count == 14 && person.args[1] == 0x400000003F800000ULL && person.args[2] == 0x40400000);
    CHECK(person.args[3] == 0x3F800000 && person.args[10] == 1 && !person.args[13]);
    CHECK(car.args[4] == person.args[1] && car.args[6] == person.args[3] && car.args[7] == 0x10100);
    auto chair=object_request(123,p,false);
    auto physics=object_request(123,p,true);
    CHECK(chair.id==box.id && chair.count==11 && chair.type==box.type && !chair.args[6]);
    CHECK(physics.args[6]==1 && physics.args[4]==1 && !physics.args[10]);
    CHECK(!object_request(123,{32768,0,0,0},false).id);
    CHECK(!object_request(123,{0,-32768,0,0},true).id);
    CHECK(!object_request(123,{0,0,-2700,0},true).id);
    CHECK(!object_request(0,p,false).id);
    CHECK(!enqueue_object(123,p,true)); // Mock host has no streaming service.
    CHECK(box.count == 11 && box.args[1] == person.args[1] && box.args[4] == 1);
    uint64_t prog[48]{}, mod[7]{}, records[34]{}, heap[720]{}, task[8]{}, slots[3]{};
    uint64_t range[]{uintptr_t(mod),0,UINT64_C(23) | (UINT64_C(25)<<32)};
    prog[40] = 1ULL<<32; prog[41] = uintptr_t(range); mod[6] = uintptr_t(records);
    records[19] = box.type;
    CHECK(!find_token(0,box.type) && !find_token(uintptr_t(prog),car.type));
    CHECK(find_token(uintptr_t(prog),box.type) == 24);
    Ticket t{uintptr_t(heap),box.type,{0x90000022}};
    heap[0x1610/8] = uintptr_t(slots); heap[0x1618/8] = 8ULL << 32;
    slots[2] = uintptr_t(task) | (1ULL<<56);
    task[0] = uintptr_t(records+17); task[2] = 3<<16;
    Entity result{};
    CHECK(!completed(t,result));
    uint64_t moved[8]{};
    std::memcpy(moved,task,sizeof task);
    moved[2] = 5<<16; moved[5] = 123; moved[6] = 456;
    slots[2] = uintptr_t(moved);
    CHECK(completed(t,result) && result.low == 123 && result.high == 456);
    moved[4] = 1;
    CHECK(completed(t,result) && !result.low && !result.high);
    t.type=car.type;
    CHECK(!completed(t,result));
    t.type=box.type;
    heap[0x1618/8]=257ULL<<32;
    CHECK(!completed(t,result));
    CHECK(!check_helpers(0,0,0));
    if (argc == 2) {
        auto file = LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        CHECK(file && check_helpers(uintptr_t(file)&~uintptr_t(3),0x6AF783D4,0x0B06D000));
        FreeLibrary(file);
    }
}
