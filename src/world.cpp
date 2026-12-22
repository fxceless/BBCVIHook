#include "world.h"
#include <cstring>
#include <unordered_set>
#define EXPORT extern "C" __declspec(dllexport)
namespace world {
namespace {
constexpr uint64_t player=0x6471F11FF69D8A77ULL,mission=0xB24B442EEC7E6F09ULL,
 owner=0x5B4D4934A2E49B9EULL,thread=0x9410969FAAADA3CBULL,script=0xCA4D7C2F8DB34762ULL;
Entity ref_for(uintptr_t item){
    alignas(16) Entity id{};
    using Make=void(*)(uintptr_t,Entity*,int);
    __try {reinterpret_cast<Make>(host.image+0x2a6520)(item,&id,0);return id;}
    __except(EXCEPTION_EXECUTE_HANDLER){return {};}
}
uintptr_t pickup_root(){
    using Registry=uintptr_t(*)();
    __try {return reinterpret_cast<Registry>(host.image+0xa54d90)();}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
Entity pickup(uintptr_t item) {
    uintptr_t vt{},type{},key{};
    if (!stock::sample(item,0,vt) || !scripts::title_read(host,vt+8,&type,8) ||
        !scripts::title_read(host,vt+40,&key,8) || type-host.image>=host.image_size ||
        key-host.image>=host.image_size) return {};
    using Kind=uint16_t(*)(uintptr_t);
    using Source=uintptr_t(*)(uintptr_t);
    using Pack=void(*)(uint64_t*,uintptr_t);
    alignas(16) uint64_t raw[4]{};
    __try {
        if (reinterpret_cast<Kind>(type)(item)!=6) return {};
        auto source=reinterpret_cast<Source>(key)(item);
        if (!source) return {};
        reinterpret_cast<Pack>(host.image+0xcb5fd0)(raw,source+8);
        return {raw[0],raw[1]};
    }__except(EXCEPTION_EXECUTE_HANDLER){return {};}
}
int enumerate(int kind,Entity* out,int cap) {
    int total=0;
    auto emit=[&](uintptr_t,Entity id){if(total<cap)out[total]=id; ++total;};
    if(kind==3) {
        uintptr_t link{};
        if(!pickup_supported(host) || !stock::sample(pickup_root(),32,link))return -1;
        std::unordered_set<uintptr_t> visited;
        while(link){
            struct Node{uintptr_t pad,value,next;} node{};
            if(visited.size()>=65536 || !visited.insert(link).second || !stock::sample(link,0,node))return -1;
            auto id=pickup(node.value);
            if(id.low||id.high)emit(node.value,id);
            link=node.next;
        }
    } else {
        Pool p{};
        if (!readable(host,kind,p) || !ref_supported(host) || !each(p,kind,ref_for,emit)) return -1;
    }
    return total;
}
bool call(uint64_t id,Entity input,BbcviResult& result,int words=2){
    uint64_t args[2]{input.low,input.high};
    return host.api->invoke(id,args,words,BBCVI_RAW,&result)==BBCVI_OK;
}
bool tally(int filter,std::vector<Ownership>& rows){
    if(!host.api || !script_thread() || !ref_supported(host))return false;
    BbcviResult me{};
    if(!call(player,{},me,0))return false;
    bool complete=true;
    for(int kind=0;kind<3;kind++){
        if(filter>=0 && filter!=kind)continue;
        Pool p{};
        if(!readable(host,kind,p) || !each(p,kind,ref_for,[&](uintptr_t,Entity id){
            if(!complete || (kind==0 && id.low==me.words[0] && id.high==me.words[1]))return;
            BbcviResult r{};
            if(!call(mission,id,r)){complete=false;return;}
            if(!(r.words[0]&255))return;
            if(!call(owner,id,r)){complete=false;return;}
            auto tid=uint32_t(r.words[0]);
            if(!tid)return;
            auto row=std::find_if(rows.begin(),rows.end(),[&](auto& t){return t.thread==tid;});
            if(row==rows.end()){
                if(!call(script,{tid,0},r,1)){complete=false;return;}
                rows.push_back({tid,uint32_t(r.words[0])});
                row=rows.end()-1;
            }
            row->counter(kind)++;
        }))return false;
    }
    return complete;
}
}
bool supported(const char* name){
    if(!std::strcmp(name,"mapMarkerInfo"))return marker_supported(host);
    if(!std::strcmp(name,"scriptList"))return stock::profile(host) && host.api && host.api->has_native &&
        host.api->has_native(0x232797B2C6C7D147ull) && host.api->has_native(0x817C8283C31C04E9ull) && host.api->has_native(script);
    if(!std::strcmp(name,"poolCapacity"))return stock::profile(host);
    if(!ref_supported(host))return false;
    if(!std::strcmp(name,"worldGetAll"))return pickup_supported(host);
    for(auto id:{player,mission,owner,thread,script})if(!host.api->has_native(id))return false;
    return true;
}
uintptr_t find_vehicle(Entity ref){
    Pool p{};
    if(!valid(ref)||!script_thread()||!ref_supported(host)||!readable(host,1,p))return 0;
    uintptr_t found{};
    each(p,1,[&](uintptr_t obj){return found?Entity{}:ref_for(obj);},[&](uintptr_t ptr,Entity id){
        if(id.low==ref.low && id.high==ref.high)found=ptr;
    });
    return found;
}
EXPORT BOOL mapMarkerInfo(int id,MarkerInfo *out) {
    return out && marker_supported(host) && marker(stock::anchor(host,0x7bc6828),id,*out);
}
EXPORT int scriptList(uint32_t *ids,uint32_t *names,int cap){
    if(!script_thread() || !supported("scriptList") || cap<0 || (cap && !ids))return -1;
    BbcviResult r{};
    if(!call(0x232797B2C6C7D147ull,{},r,0))return -1;
    for(int n=0;n<1024;n++){
        if(!call(0x817C8283C31C04E9ull,{},r,0))return -1;
        auto tid=uint32_t(r.words[0]);
        if(!tid)return n;
        if(n>=cap)continue;
        ids[n]=tid;
        if(names){
            if(!call(script,{tid,0},r,1))return -1;
            names[n]=uint32_t(r.words[0]);
        }
    }
    return 1024;
}
EXPORT BOOL poolCapacity(int kind,int *used,int *maxCount){
    Pool p{};
    if(!readable(host,kind,p))return FALSE;
    if(used)*used=int(p.used);
    if(maxCount)*maxCount=int(p.limit);
    return TRUE;
}
EXPORT int worldGetAll(int kind,Entity *out,int cap){
    if(!script_thread() || cap<0 || (cap && !out))return -1;
    try{return enumerate(kind,out,cap);}catch(...){return -1;}
}
EXPORT BOOL scriptSpawnCount(int kind,int *count,int *limit){
    if(kind<0||kind>=3||!script_thread()||!host.api)return FALSE;
    constexpr int limits[]{120,98,0};
    try{
        BbcviResult r{};
        std::vector<Ownership> rows;
        if(!call(thread,{},r,0)||!tally(kind,rows))return FALSE;
        int sum=0;
        for(auto& row:rows)if(row.thread==uint32_t(r.words[0]))sum+=row.counter(kind);
        if(count)*count=sum;
        if(limit)*limit=limits[kind];
        return TRUE;
    }catch(...){return FALSE;}
}
EXPORT int scriptSpawnCounts(Ownership *out,int cap){
    if(cap<0 || (cap && !out))return -1;
    try{
        std::vector<Ownership> rows;
        if(!tally(-1,rows))return -1;
        if(cap)std::copy_n(rows.begin(),std::min(cap,int(rows.size())),out);
        return int(rows.size());
    }catch(...){return -1;}
}
}
