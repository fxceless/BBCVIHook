#include "equipment.h"
#include "story.h"
namespace equipment {
namespace {
using vice::host;
using story::read;
std::map<uint32_t,Registration> library;
bool connect(Catalog &a,Catalog &b){
    constexpr uint8_t freeBytes[]{233,27,0,0,0,204,204};
    if(!vice::script_thread() || !stock::matches(host,0x4d9c130,freeBytes) || !build1021::verifies(host,0x4d9c140) || !stock::items(host).size)return false;
    auto base=stock::anchor(host,0xab83ec0);
    auto primary=stock::anchor(host,0xa922fc0),secondary=stock::anchor(host,0xaae38b8);
    if(read(primary)!=host.image+0x63ea430 || read<uint32_t>(primary,8)!=0xe3f5f1a0 || !secondary ||
       read(secondary)<host.image || read(secondary)-host.image>=host.image_size)return false;
    if(read<uint16_t>(primary,33) || read<uint16_t>(secondary,33))return false;
    return a.open(base,primary) && b.open(base,secondary) && a.header.used<4096 && b.header.used<4096;
}
Ptr allocate(size_t size){
    __try{return reinterpret_cast<Ptr(*)(size_t,size_t)>(host.image+0x4d9c140)(16,size);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
void release(Ptr buffer){
    if(!buffer)return;
    __try{reinterpret_cast<void(*)(Ptr)>(host.image+0x4d9c130)(buffer);}
    __except(EXCEPTION_EXECUTE_HANDLER){}
}
struct Buffer {
    Ptr ptr{};
    ~Buffer(){release(ptr);}
};
template<size_t N> bool derive(Ptr out,Ptr src,uint32_t id,Ptr link=0){
    catalog::Record<N> row{};
    if(!stock::sample(src,0,row))return false;
    row.put(32,id);row.put(25,uint8_t(1));row.put(26,uint8_t(0));
    if(link)row.put(40,link);
    std::memcpy(reinterpret_cast<void*>(out),&row,N);return true;
}
}
bool ready(){
    try{Catalog a,b;return library.size()<32 && connect(a,b);}catch(...){return false;}
}
const std::map<uint32_t,Registration>& entries(){return library;}
bool add(Registration &r){
    Catalog a,b;
    auto existing=library.find(r.key);
    if(existing!=library.end()){
        auto &old=existing->second;
        if(old.spec!=r.spec || old.source!=r.source || old.name!=r.name || old.icon!=r.icon)return false;
        r=old;return true;
    }
    if(library.size()>=32 || !connect(a,b) || !pair(a,b,r) || itemInfoHas(r.spec) ||
       (r.key!=r.spec && itemInfoHas(r.key)))return false;
    auto from=itemInfoHas(r.specModel)?r.specModel:r.weaponModel;
    if(!itemInfoHas(from))return false;
    auto bytes=224+4ull*(a.header.used+b.header.used+2);
    Buffer store{allocate(bytes)};
    if(!store.ptr || store.ptr<=a.base || store.ptr-a.base>UINT32_MAX-bytes)return false;
    auto w=store.ptr,s=w+160;
    auto first=reinterpret_cast<uint32_t*>(s+64);
    auto second=first+a.header.used+1;
    if(!derive<160>(w,a.entry(r.weaponModel),r.key) || !derive<64>(s,b.entry(r.specModel),r.spec,w) ||
       !a.prepare(r.key,w,first) || !b.prepare(r.spec,s,second))return false;
    auto next=library;
    next.emplace(r.key,r);
    if(!itemInfoAdd(r.spec,from))return false;
    bool alias=r.key!=r.spec && itemInfoAdd(r.key,from);
    bool published=false;
    try{
        if((r.key==r.spec || alias) && catalog::decorate(r.spec,r.label,r.name,r.original,r.icon,r.changes)){
            published=a.publish(first);
            if(published && b.publish(second)){
                store.ptr=0; // title retains both index arrays and both records
                next.at(r.key).changes=r.changes;
                library.swap(next);
                try{catalog::keep_item(r.key);catalog::keep_item(r.spec);}catch(...){}
                if(r.label && host.api->set_label)host.api->set_label(r.label,reinterpret_cast<const uint8_t*>(r.name.data()),r.name.size());
                return true;
            }
        }
    }catch(...){}
    if(published){a.publish(first,true);store.ptr=0;}
    if(alias)itemInfoRemove(r.key);
    itemInfoRemove(r.spec);return false;
}
}
