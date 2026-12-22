#include "stock.h"
#include "world.h"
#include "catalog_edit.h"
#include "armory.h"
#include "releases.h"
#include "currency.h"
#include "driving.h"
#include "fields.h"
#include "story.h"
#include "title_checks.h"
#include "appearance.h"
#include "handset.h"
#include "equipment.h"
#include "stations.h"
#include "environment.h"
#include <cstdio>
#include <array>
using namespace stock;
namespace vice {Host host{};bool script_thread(){return false;}}
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"failed %s line %d\n",#x,__LINE__);return 1;} } while(0)
template<size_t N> struct Record {
    unsigned char content[N]{};
    Ptr ptr() const {return uintptr_t(content);}
    template<typename T> void store(size_t off,T v) {
        if (off>N || sizeof v>N-off) std::terminate();
        std::memcpy(content+off,&v,sizeof v);
    }
};
int wmain(int argc,wchar_t **argv) {
    CHECK(releases::repository("org/example-mod") && !releases::repository("org/../host") &&
        !releases::repository("org/repo?tag=x") && !releases::repository("test:443/repo"));
    CHECK(releases::newer("v1.10.0","1.9.0") && !releases::newer("v1.2","1.2.0") &&
        !releases::newer("invalid","0.1"));
    vice::Host h{};
    h.image_size=0xb06d000;
    h.stamp=0x6af783d4;
    CHECK(!inventory(h) && !has_closet(h) && !items(h).size);
    if (argc==2) {
        auto f=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        h.image=uintptr_t(f)&~uintptr_t(3);
        CHECK(f && has_closet(h) && !items(h).size);
        CHECK(currency::supported(h) && driving::plate_capable(h) && driving::field_profile(h));
        CHECK(story::profile(h));
        for(auto &site:build1021::sites)CHECK(build1021::verifies(h,site.rva));
        for(auto &fn:build1021::names)CHECK(build1021::available(h,fn.rva));
        CHECK(environment::supported(h) && world::marker_supported(h));
        for(auto group:{"itemInfo","itemPrice","award","shopItem"}) CHECK(catalog::supported(h,group));
        CHECK(arms::definitions(h) && arms::ammunition(h));
        CHECK(world::ref_supported(h) && world::pickup_supported(h));
        FreeLibrary(f);
    }
    Record<320> dict,slots,def;
    dict.store(0,def.ptr()|(0x41ull<<56));def.store(52,0x8000004au);
    dict.store(16,slots.ptr());dict.store(24,3u);dict.store(36,1u);dict.store(41,uint8_t(8));
    slots.store(16,16u);slots.store(48,23u);slots.store(56,-1);slots.store(80,42u);
    story::Dictionary nodes;
    std::vector<uint32_t> active;
    CHECK(nodes.load(dict.ptr()) && nodes.list(active) && active.size()==2 && active[0]==23 && active[1]==42);
    slots.store(16,9u);CHECK(!nodes.load(dict.ptr()));
    slots.store(16,16u);dict.store(36,0u);CHECK(nodes.load(dict.ptr()) && !nodes.list(active));
    story::Request request;
    CHECK(!request.submit(100,23,true,5) && request.submit(100,23,true,2) && !request.submit(101,42,false,0));
    request.finish(story::Phase::completed,150);CHECK(!request.submit(200,23,true,2) && request.submit(30150,23,false,0));
    Record<512> appearanceData;
    Record<120> blockData;
    Record<88> pieceData;
    Record<48> itemData;
    appearanceData.store(368,blockData.ptr());
    blockData.store(40,pieceData.ptr());blockData.store(48,itemData.ptr());
    pieceData.store(80,appearance::Piece{91,13});
    itemData.store(12,91u);itemData.store(23,uint8_t(255));
    appearance::Piece part{};
    Ptr sourceRecord{};uint8_t foundKey[12]{};
    CHECK(appearance::pieceAt(appearanceData.ptr(),4,part,sourceRecord) && part.id==91 && part.slot==13);
    CHECK(!appearance::pieceAt(appearanceData.ptr(),512,part,sourceRecord));
    CHECK(appearance::extract(sourceRecord,91,foundKey) && foundKey[11]==255);
    CHECK(!appearance::extract(sourceRecord,13,foundKey) && !appearance::valid(0x30ffff));
    handset::Log journal;
    journal.history[6]={31,32};journal.history[7]={14};
    journal.state[31]=0x1010;journal.state[32]=0x2010;
    journal.slots.push_back({123,31,0,0x1010});
    journal.finish({7,6,7},true);
    CHECK(journal.threads.size()==2 && journal.threads[0].id==7 && journal.threads[1].latest==32);
    CHECK(journal.threads[1].unread==1 && journal.slots.front().topic==6);
    {
        Record<1024> memory;
        uint32_t armOffsets[]{32},specOffsets[]{224};
        stock::Index armIndex{0,0,0,1,1,Ptr(armOffsets)},specIndex{0,0,0,1,1,Ptr(specOffsets)};
        memory.store(64,15u);memory.store(57,uint8_t(1));
        memory.store(256,99u);memory.store(249,uint8_t(1));memory.store(264,memory.ptr()+32);
        equipment::Catalog primary,secondary;
        CHECK(primary.open(memory.ptr(),Ptr(&armIndex)) && secondary.open(memory.ptr(),Ptr(&specIndex)));
        equipment::Registration requestArm{};
        requestArm.key=8;requestArm.spec=22;requestArm.source=15;
        CHECK(equipment::pair(primary,secondary,requestArm) && requestArm.specModel==99);
        requestArm.source=99;
        CHECK(equipment::pair(primary,secondary,requestArm) && requestArm.weaponModel==15);
        uint32_t offsets[2]{};
        CHECK(primary.prepare(8,memory.ptr()+480,offsets) && offsets[0]==480 && offsets[1]==32);
        CHECK(primary.publish(offsets) && armIndex.used==2 && armIndex.offsets==Ptr(offsets));
        CHECK(!primary.publish(offsets) && primary.publish(offsets,true) && armIndex.offsets==Ptr(armOffsets));
    }
    stations::Data recordRadio{};
    recordRadio.put(20,44u);recordRadio.put(60,18u);recordRadio.put(232,92u);
    stations::configure(recordRadio,17);
    CHECK(recordRadio.at<uint32_t>(8)==17 && recordRadio.at<uint32_t>(20)==UINT32_MAX);
    CHECK(!recordRadio.at<uint32_t>(60) && recordRadio.at<uint32_t>(232)==92);
    Record<336> blip;
    Record<16> table,graphic;
    table.store(0,blip.ptr());table.store(8,336u);table.store(12,1u);
    graphic.store(8,42u);
    blip.store(320,7);blip.store(136,22u);blip.store(232,2.f);blip.store(272,11u);blip.store(296,graphic.ptr());
    world::MarkerInfo marker{};
    CHECK(world::marker(table.ptr(),7,marker) && marker.sprite==42 && marker.category==11 && marker.style==22 && marker.scale==2);
    CHECK(!world::marker(table.ptr(),8,marker));
    blip.content[330]=1;
    CHECK(!world::marker(table.ptr(),7,marker));
    CHECK(currency::adjust(50,INT64_MIN)==0 && currency::adjust(10,INT64_MAX)==999999999);
    currency::Offers offers;
    offers.data=offers.local;offers.count=2;
    offers.local[0]={{1,2},{3,4},12,0,7};
    offers.local[1]={{4,1},{3,5},24,0,0};
    CHECK(offers.sum(true)==12 && offers.sum(false)==36);
    offers.count=5;CHECK(offers.sum(false)<0);
    catalog::Record<104> initial[2]{{5},{15}};
    catalog::List inventoryView{Ptr(initial),2};
    catalog::Arena arena;
    catalog::Sorted<104> editor;
    CHECK(editor.open(Ptr(&inventoryView)));
    CHECK(!editor.erase(arena,5) && !editor.insert(arena,{15}));
    CHECK(editor.insert(arena,{11}) && inventoryView.count==3 && editor.rows[1].key==11);
    const auto old=inventoryView.data;
    CHECK(editor.insert(arena,{1}) && editor.erase(arena,11) && !editor.find(11));
    CHECK(!editor.erase(arena,11) && editor.erase(arena,1));
    CHECK(inventoryView.count==2 && inventoryView.data==Ptr(initial));
    CHECK(reinterpret_cast<catalog::Record<104>*>(old)[1].key==11);
    CHECK(editor.open(Ptr(&inventoryView)));
    inventoryView.count=1;
    CHECK(!editor.insert(arena,{21}) && inventoryView.data==Ptr(initial));
    catalog::Record<104> info{20};info.put(8,20u);info.put(64,9u);
    catalog::Record<64> item{20};item.put(16,20u);
    catalog::Record<40> price{20};
    catalog::Record<48> model{20},variant{20};
    price.put(24,Ptr(&variant));price.put(32,uint16_t(1));
    Record<400> itemsDb,moneyDb;
    itemsDb.store(88,catalog::List{Ptr(&info),1});
    itemsDb.store(272,catalog::List{Ptr(&model),1});
    moneyDb.store(24,catalog::List{Ptr(&item),1});
    moneyDb.store(48,catalog::List{Ptr(&price),1});
    catalog::WheelTables wheel;
    CHECK(wheel.connect(moneyDb.ptr(),itemsDb.ptr()));
    CHECK(!wheel.add(arena,{31,21,10,11,12,"test"}));
    itemsDb.store(280,uint16_t(2));
    CHECK(!wheel.add(arena,{31,20,10,11,12,"test"}));
    catalog::List rolled{};
    CHECK(sample(moneyDb.ptr(),48,rolled) && rolled.data==Ptr(&price) && rolled.count==1);
    itemsDb.store(280,uint16_t(1));
    CHECK(wheel.add(arena,{31,20,10,11,12,"test"}));
    CHECK(!wheel.add(arena,{31,20,12,10,11,"rejected"}));
    CHECK(wheel.items.find(31)->at<uint32_t>(64)==12 && info.at<uint32_t>(64)==9);
    CHECK(wheel.models.find(31)->at<uint32_t>(32)==11 && wheel.index.find(31)->at<uint32_t>(16)==31);
    CHECK(wheel.prices.find(31)->at<Ptr>(24)!=Ptr(&variant) && variant.key==20);
    uint32_t bits=0x12345670;
    double v=3;
    CHECK(driving::typed(Ptr(&bits),driving::Type::Mode,v,true) && bits==0x12345673);
    v=8;CHECK(!driving::typed(Ptr(&bits),driving::Type::Mode,v,true));
    v=0;CHECK(driving::typed(Ptr(&bits),driving::Type::Mode,v,false) && v==3);
    CHECK(driving::field("vehicle.gearbox.current_gear") && !driving::field("fake.field"));
    uint64_t license{};
    CHECK(!driving::plate("012345678",license) && !driving::plate("ABC!",license));
    CHECK(driving::plate("abc  12",license) && !std::memcmp(&license,"ABC  12 ",8));
    Record<0x1200> tyre;
    tyre.store(0x1198,uint8_t(16));tyre.store(0xa7c,.42f);tyre.store(20,9.f);
    driving::Wheel wheelData{};
    CHECK(driving::wheel_info(tyre.ptr(),wheelData) && wheelData.radius==.42f && wheelData.driven && wheelData.radians==9);
    CHECK(!driving::allowed(driving::steering,2) && !driving::allowed(driving::ratio,2) &&
        driving::allowed(driving::ratio,-2) && driving::allowed(driving::ratio+1,3));
    Record<72> names;
    names.store(4,23u);names.store(24,1u);names.store(28,12u);
    environment::State weather;
    environment::Row rows[2]{};
    CHECK(weather.index(names.ptr()) && !weather.assign(13,1) && weather.assign(12,3));
    CHECK(weather.assign(12,2) && weather.snapshot(rows)==1 && rows[0].slot==1 && rows[0].high==2);
    CHECK(!weather.drop(13) && weather.drop(12) && !weather.snapshot(rows));
    Record<0x1200> gun;
    Record<128> bearer;
    Record<32> clip;
    gun.store(0,Ptr(123456));gun.store(0xe90,77u);
    gun.store(0x11c8,bearer.ptr()+112);gun.store(0x11a8,clip.ptr());gun.store(0x1198,15u<<16);
    bearer.store(0,Ptr(123));clip.store(4,10);clip.store(12,5);clip.store(16,15);
    arms::Load load{};
    CHECK(!load.read(gun.ptr(),456,123456) && load.read(gun.ptr(),123,123456));
    CHECK(!load.update(11,20) && !load.update(10,9));
    clip.store(16,13);
    CHECK(!load.update(6,18) && load.read(gun.ptr(),123,123456) && load.data.rounds==5);
    CHECK(load.update(8,18) && load.read(gun.ptr(),123,123456) && load.data.rounds==8 && load.data.total==18);
    CHECK(arms::stat("recoil_error_time")==84 && !arms::stat("unknown"));
    Record<256> entities;
    entities.content[48]=3;entities.content[112]=4;entities.content[176]=3;entities.content[240]=3;
    uint32_t flags[]{5,7,0,7};
    world::Pool pool{entities.ptr(),64,4,3,0,0,0,uintptr_t(flags),4};
    int count=0;
    auto convert=[&](uintptr_t p){return vice::Entity{p,p==entities.ptr()+192?UINT64_MAX:1};};
    auto emit=[&](uintptr_t,vice::Entity){++count;};
    CHECK(world::each(pool,0,convert,emit) && count==1);
    CHECK(world::each(pool,2,convert,emit) && count==2);
    CHECK(!world::each(pool,3,convert,emit));
    pool.used=5;
    CHECK(!world::each(pool,1,convert,emit));
    auto space=static_cast<uint8_t *>(VirtualAlloc(nullptr,h.image_size,MEM_RESERVE,PAGE_NOACCESS));
    CHECK(space);
    h.image=Ptr(space);
    auto place=[&](size_t at,const void *p,size_t bytes){
        if (!VirtualAlloc(space+at,bytes,MEM_COMMIT,PAGE_READWRITE)) std::terminate();
        std::memcpy(space+at,p,bytes);
    };
    auto root=[&](size_t at,Ptr value){place(at,&value,sizeof value);};
    Record<312> catalog;
    catalog.store(0,1u);catalog.store(104,33u);catalog.store(208,0xff000008u);
    Record<128> manager;
    manager.store(88,catalog.ptr());manager.store(96,uint16_t(3));
    root(0xabb75a0,manager.ptr());
    CHECK(!items(h).size);
    const uint8_t code[]{0x48,0x83,0xec,0x28,0x48,0x85,0xd2,0x75,0x19,0x48,0x8b,0x05,0xc0,0xd6,0x87,7};
    place(0x3339ed0,code,sizeof code);
    auto index=items(h);
    CHECK(index.size==3 && index.at(1)==33 && index.at(2)==0xff000008u && !index.at(3));
    CHECK(index.info(1)==catalog.ptr()+8 && index.info(33)==catalog.ptr()+112 &&
        index.info(0xff000008)==catalog.ptr()+216 && !index.info(2) && !index.info(666) && !index.info(0));
    Record<200> pack;
    Record<48> parent;
    Record<64> child;
    pack.store(0x90,parent.ptr());
    Closet bag{};
    CHECK(closet(pack.ptr(),bag) && !bag.size);
    Ptr children[]{0,child.ptr()};
    parent.store(8,Ptr(children));parent.store(16,2u);
    child.store(56,index.info(33));catalog.store(120,87u);
    CHECK(closet(pack.ptr(),bag) && bag.size==2 && bag.at(1,true)==33 && !bag.at(0,true));
    CHECK(bag.at(1,false)==87 && bag.contains(87) && !bag.contains(0) && !bag.at(2,false));
    parent.store(16,4097u);
    CHECK(!closet(pack.ptr(),bag) && !bag.size);
    Record<128> db;
    Record<296> detail;
    Record<48> spec,slot;
    Record<40> bullet;
    bullet.store(32,uint8_t(5));
    db.store(32,0xfa000012u);
    db.store(40,detail.ptr());db.store(80,bullet.ptr());db.store(96,91u);
    Ptr sockets[]{slot.ptr()};
    detail.store(16,spec.ptr());detail.store(272,Ptr(sockets));detail.store(280,1u);
    spec.store(44,777u);slot.store(32,33u);slot.store(40,db.ptr()+64);
    uint32_t gunOffset=0,round=64;
    Index guns{h.image+0x63ea430,0xe3f5f1a0,0,24,1,Ptr(&gunOffset)};
    Index ammo{h.image+0x63e9010,0xa7900485,0,4,1,Ptr(&round)};
    root(0xab83ec0,db.ptr());root(0xa922fc0,Ptr(&guns));root(0xa922f80,Ptr(&ammo));
    const auto valid=inventory(h);
    CHECK(valid && valid->weapons_max==24 && valid->ammo_max==4 && valid->ammo.size()==1 &&
        valid->ammo[0].kind==5 && valid->ammo[0].key==91 && valid->weapons.size()==1);
    const auto row=valid->find(0xfa000012);
    CHECK(row && !valid->find(0) && row->group==777 && row->primary()==91 && row->slots[0].key==33);
    slot.store(40,Ptr(0));
    auto melee=inventory(h);
    CHECK(melee && !melee->weapons.front().primary() && row->primary()==91);
    detail.store(280,17u);CHECK(!inventory(h));detail.store(280,0u);
    ammo.used=7;CHECK(!inventory(h));ammo.used=1;
    guns.capacity=4097;CHECK(!inventory(h));guns.capacity=2;
    ammo.vft+=8;CHECK(!inventory(h));ammo.vft-=8;
    guns.offsets=UINTPTR_MAX;CHECK(!inventory(h));guns.offsets=Ptr(&gunOffset);
    h.stamp++;CHECK(!inventory(h) && !items(h).size);
    CHECK(VirtualFree(space,0,MEM_RELEASE));
}
