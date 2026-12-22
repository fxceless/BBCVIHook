#include "spawn.h"
#include <Windows.h>
#include <intrin.h>
#include <array>
#include <cmath>
#include <cstring>

namespace vice {
namespace {
using Address=uintptr_t;
using Signature=std::array<unsigned char,20>;
struct Routine {
    uint32_t offset;
    Signature prefix;
};
// Local 1.0.2.1 image fingerprints. Only the game owns task handles.
constexpr Routine retain{0x381a110,{65,87,65,86,65,84,86,87,83,72,131,236,56,72,137,215,139,5,6,234}};
constexpr Routine discard{0x205d410,{65,87,65,86,65,84,86,87,83,72,131,236,40,131,57,0,72,137,206,15}};
template<class T> T snapshot(Address base,size_t offset=0) {
    T data{};
    if (base<65536 || offset>UINTPTR_MAX-base) return {};
    SIZE_T bytes{};
    if (!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(base+offset),
                           &data,sizeof data,&bytes) || bytes!=sizeof data) return {};
    return data;
}
bool callable(Address addr) {
    if (addr<host.image || addr-host.image>=host.image_size) return false;
    MEMORY_BASIC_INFORMATION page{};
    return VirtualQuery(reinterpret_cast<const void*>(addr),&page,sizeof page) &&
        page.State==MEM_COMMIT && !(page.Protect&PAGE_GUARD) &&
        (page.Protect&(PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
struct ScriptState { Address heap,context; };
ScriptState local_state() {
    if (host.tls_index>=4096) return {};
    const Address block=snapshot<Address>(__readgsqword(0x58),host.tls_index*sizeof(Address));
    return snapshot<ScriptState>(block,0x1470);
}
uint32_t token_for(ScriptState state,uint64_t tag) {
    const auto methods=snapshot<Address>(state.context);
    if (methods<host.image || methods-host.image>=host.image_size) return 0;
    const auto method=snapshot<Address>(methods,4*sizeof(Address));
    if (!callable(method)) return 0;
    using Program=Address(*)(Address);
    return find_token(reinterpret_cast<Program>(method)(state.context),tag);
}
uint64_t bits(float f) {
    uint32_t raw;
    std::memcpy(&raw,&f,sizeof raw);
    return raw;
}
uint64_t tag_of(Address object) {
    return snapshot<uint64_t>(snapshot<Address>(object),16);
}
struct Recipe { uint64_t native,tag; unsigned count,position; };
constexpr Recipe recipes[]{
    {0xB5D931480F975EE7ULL,0x5A67CA801EB43EC7ULL,11,1},
    {0x84FAC91ED5FE7B56ULL,0x50C400F33D4A0D55ULL,14,1},
    {0xE964952958DEF7B3ULL,0xB160382E3F59FF92ULL,14,4}
};
}
Request request(Kind kind,uint64_t model,Position pos,float yaw) {
    const auto i=static_cast<unsigned>(kind);
    if (i>=std::size(recipes) || !model || !std::isfinite(pos.x) || !std::isfinite(pos.y) ||
        !std::isfinite(pos.z) || !std::isfinite(yaw)) return {};
    const Recipe &r=recipes[i];
    Request job{r.native,r.tag,r.count,{model}};
    job.args[r.position]=bits(pos.x)|(bits(pos.y)<<32);
    job.args[r.position+1]=bits(pos.z);
    if (kind!=Kind::object) job.args[r.position+2]=bits(yaw);
    if (kind==Kind::vehicle) {
        job.args[3]=uint64_t(UINT32_MAX)<<32;
        job.args[7]=(1u<<8)|(1u<<16);
        job.args[10]=bits(-1.f)<<32;
    } else {
        job.args[4]=1;
        if (kind==Kind::person) {
            job.args[6]=1;
            job.args[9]=uint32_t(-15793149);
            job.args[10]=1;
        }
    }
    return job;
}
Request object_request(uint64_t model, Position pos, bool dynamic) {
    if (std::abs(pos.x)>=32768.f || std::abs(pos.y)>=32768.f || std::abs(pos.z)>=2700.f)
        return {};
    auto job=request(Kind::object,model,pos,0.f);
    if (job.id) job.args[6]=dynamic;
    return job;
}
namespace {
constexpr uint64_t delivery_id=0xF6B90B9A3B4F8493ULL, delivery_type=0x8DD851918FCDCCA4ULL;
constexpr uint64_t bag_id=0x5C09919CEC2DCB5DULL, quantity_id=0x0368842118780FA2ULL,
                   possession_id=0x770BD74372134FD0ULL;
constexpr uint64_t pair32(uint32_t lo,uint32_t hi) {return lo | (uint64_t(hi)<<32);}
}
Request inventory_request(Grant mode,Entity ped,uint32_t key,int count,int fit) {
    if (!key || !(ped.low|ped.high) || count<1 || count>65535 || unsigned(fit)>3) return {};
    Request job{delivery_id,delivery_type,10,{ped.low,ped.high}};
    job.args[4]=key;
    job.args[6]=pair32(0,0xe4df46d5u); // Default pickup reason
    switch (mode) {
        case Grant::weapon: job.args[5]=pair32(2,UINT32_MAX);break;
        case Grant::quantity: job.args[5]=pair32(1,count);break;
        case Grant::deferred:
            // The queued script protocol uses the program's vehicle task
            // token. Its quantity, placement and replacement are independent.
            job.type=recipes[2].tag;
            job.args[5]=pair32(count,UINT32_MAX);
            job.args[7]=fit==3 ? 2 : pair32(fit!=0,fit);
            break;
        default:return {};
    }
    return job;
}
bool check_helpers(Address base,uint32_t stamp,uint32_t size) {
    if (size!=0xb06d000 || stamp!=0x6af783d4) return false;
    for (const Routine &r:{retain,discard})
        if (snapshot<Signature>(base,r.offset)!=r.prefix) return false;
    return true;
}
uint32_t find_token(Address program,uint64_t type) {
    struct Module { Address owner,unused; uint32_t begin,limit; };
    const unsigned count=snapshot<unsigned>(program,0x144);
    if (!type || !count || count>64) return 0;
    const auto groups=snapshot<Address>(program,0x148);
    for (size_t i=0;i<count;++i) {
        auto m=snapshot<Module>(groups,i*sizeof(Module));
        if (m.begin>=m.limit || m.limit>1000000) continue;
        const auto table=snapshot<Address>(m.owner,48);
        if (!table) continue;
        // Bound every read to a complete descriptor. Task types are per program.
        for (size_t j=0;j<m.limit-m.begin;++j) {
            auto descriptor=snapshot<std::array<uint64_t,17>>(table,j*136);
            if (descriptor[2]==type) return m.begin+static_cast<unsigned>(j);
        }
    }
    return 0;
}
bool completed(const Ticket &t,Entity &result) {
    struct SlotMap { Address data; uint32_t reserved,pitch; };
    struct Task { Address descriptor,unused; uint16_t pad; uint8_t status; uint8_t extra[13]; Address error; Entity value; };
    static_assert(offsetof(Task,value)==40 && offsetof(Task,status)==18);
    const auto map=snapshot<SlotMap>(t.heap,0x1610);
    if (!t.type || map.pitch<sizeof(Address) || map.pitch>256) return false;
    const size_t offset=map.pitch*((t.storage[0]&0x0ffffff0ULL)>>4);
    const Address current=snapshot<Address>(map.data,offset)&(UINT64_MAX>>8);
    const auto state=snapshot<Task>(current);
    if (state.status!=5 || snapshot<uint64_t>(state.descriptor,16)!=t.type) return false;
    result=state.error ? Entity{} : state.value;
    return true;
}
namespace {
// A pinned reference needs a stable address even across a scheduler switch.
std::array<Ticket,128> pending{};
bool consume(Ticket &ticket,Address heap,Entity &entity) {
    if (!heap || heap!=ticket.heap || !completed(ticket,entity)) return false;
    using Release=void(*)(uint64_t*);
    reinterpret_cast<Release>(host.image+discard.offset)(ticket.storage);
    ticket={};
    return true;
}
Ticket *submit(Request job) {
    if (!job.id || !host.current || !host.current() ||
        !check_helpers(host.image,host.stamp,host.image_size) ||
        !callable(host.image+retain.offset) || !callable(host.image+discard.offset)) return nullptr;
    const auto state=local_state();
    if (!snapshot<Address>(state.heap,0x1610)) return nullptr;
    const auto token=token_for(state,job.type);
    if (!token) return nullptr;
    job.args[job.count-1]=token;
    for (Ticket &t:pending) {
        if (t.heap) continue;
        BbcviResult output{};
        if (host.api->invoke(job.id,job.args,job.count,BBCVI_RAW,&output)!=BBCVI_OK) return nullptr;
        const auto actual=tag_of(output.words[0]);
        if (actual!=job.type && !(job.id==delivery_id && actual==delivery_type)) return nullptr;
        t={state.heap,actual,{},false};
        using Retain=void(*)(uint64_t*,Address);
        reinterpret_cast<Retain>(host.image+retain.offset)(t.storage,output.words[0]);
        if (uint32_t(t.storage[0])) return &t;
        t={};
        break;
    }
    return nullptr;
}
// A script asking for acceptance owns no handle. The frame collector releases
// the pinned ticket once the game finishes, including after a script reload.
bool defer(Request job) {
    auto ticket=submit(job);
    if (!ticket) return false;
    ticket->abandoned=true;
    return true;
}
bool finish(Request job,Entity &out) {
    out={};
    if (!host.wait) return false;
    Ticket *ticket=submit(job);
    if (!ticket) return FALSE;
    unsigned frames=0;
    while (!consume(*ticket,local_state().heap,out)) {
        if (++frames>300) {
            ticket->abandoned=true;
            host.api->log("Pending game task handed to completion queue");
            return FALSE;
        }
        host.wait(0);
    }
    return true;
}
BOOL create(Kind kind,uint64_t id,Position location,float facing,Entity *out) {
    if (!out || !finish(request(kind,id,location,facing),*out) || !(out->low|out->high)) return FALSE;
    if (kind==Kind::person) {
        const uint64_t args[]={out->low,out->high,1};
        if (host.api->invoke(BBCVI_SET_ENTITY_VISIBLE,args,3,0,nullptr)!=BBCVI_OK)
            host.api->log("Unable to set ped visibility");
    }
    return TRUE;
}
}
bool inventory_feature(bool writes) {
    if (!host.api || !host.api->has_native || !host.api->has_native(bag_id) ||
        !host.api->has_native(quantity_id)) return false;
    return !writes || (host.api->has_native(delivery_id) && host.api->has_native(possession_id) &&
        check_helpers(host.image,host.stamp,host.image_size));
}
extern "C" __declspec(dllexport) int itemCount(Entity ped,uint32_t key) {
    if (!key || !(ped.low|ped.high) || !host.current || !host.current() || !inventory_feature(false)) return -1;
    const uint64_t who[]{ped.low,ped.high};
    BbcviResult result{};
    if (host.api->invoke(bag_id,who,2,BBCVI_RAW,&result)!=BBCVI_OK ||
        uint32_t(result.words[0])==UINT32_MAX) return -1;
    const uint64_t item[]{uint32_t(result.words[0]),key,1};
    if (host.api->invoke(quantity_id,item,3,BBCVI_RAW,&result)!=BBCVI_OK) return -1;
    const auto amount=int32_t(result.words[0]);
    return amount<0?-1:amount;
}
bool enqueue_item(Entity ped,uint32_t key,int count,int fit) {
    return defer(inventory_request(Grant::deferred,ped,key,count,fit));
}
bool enqueue_object(uint64_t model,Position pos,bool dynamic) {
    auto job=object_request(model,pos,dynamic);
    if (!job.id || !host.current || !host.current()) return false;
    constexpr uint64_t request_model=0x9DB903CF05D701C5ULL;
    if (host.api->invoke(request_model,&model,1,BBCVI_RAW,nullptr)!=BBCVI_OK) return false;
    return defer(job);
}
namespace {
bool carries(Entity ped,uint32_t key,bool &value) {
    const uint64_t query[]{ped.low,ped.high,key,0,0};
    BbcviResult response{};
    if (host.api->invoke(possession_id,query,5,BBCVI_RAW,&response)!=BBCVI_OK) return false;
    value=uint8_t(response.words[0])!=0;
    return true;
}
BOOL deliver(Grant mode,Entity ped,uint32_t key,int count) {
    auto request=inventory_request(mode,ped,key,count);
    if (!request.id || !host.current || !host.current() || in_event() || in_menu_callback() ||
        !inventory_feature(true)) return FALSE;
    const int prior=itemCount(ped,key);
    bool held{},now{};
    if (mode==Grant::quantity && !carries(ped,key,held)) return FALSE;
    Entity awarded{};
    if (!finish(request,awarded) || (mode==Grant::quantity && !(awarded.low|awarded.high))) return FALSE;
    if (carries(ped,key,now) && now && !held) return TRUE;
    return prior>=0 && itemCount(ped,key)>prior;
}
}
extern "C" __declspec(dllexport) BOOL giveItem(Entity ped,uint32_t key,int count) {
    return deliver(Grant::quantity,ped,key,count);
}
extern "C" __declspec(dllexport) BOOL giveWeapon(Entity ped,uint32_t key) {
    return deliver(Grant::weapon,ped,key,1);
}
void collect_spawns() {
    Entity ignored{};
    for (auto &ticket:pending)
        if (ticket.abandoned) consume(ticket,local_state().heap,ignored);
}
extern "C" __declspec(dllexport) BOOL spawnObject(uint64_t id,Position location,Entity *out) {
    return create(Kind::object,id,location,0.f,out);
}
extern "C" __declspec(dllexport) BOOL spawnPed(uint64_t id,Position location,float facing,Entity *out) {
    return create(Kind::person,id,location,facing,out);
}
extern "C" __declspec(dllexport) BOOL spawnVehicle(uint64_t id,Position location,float facing,Entity *out) {
    return create(Kind::vehicle,id,location,facing,out);
}
}
