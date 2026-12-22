#include "title_checks.h"
#include <array>
#include <charconv>
#include <psapi.h>
#include <string_view>
#include <algorithm>
#define EXPORT extern "C" __declspec(dllexport)
namespace {
using vice::host;
struct Asset {char name[256];uint32_t hash,type;uint64_t key;uint32_t index,flags;};
static_assert(sizeof(Asset)==280);
using List=uint32_t(*)(Asset*,uint32_t);
bool copy(void* dst,const void* src,size_t n){
    __try{std::memmove(dst,src,n);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool range(const void *addr,size_t n,bool writing){
    if(!n || n>64u*1024*1024 || n>host.image_size || uintptr_t(addr)-host.image>host.image_size-n ||
       !build1021::image(host))return false;
    auto cursor=uintptr_t(addr);
    while(cursor<uintptr_t(addr)+n){
        MEMORY_BASIC_INFORMATION page{};
        if(!VirtualQuery(reinterpret_cast<void*>(cursor),&page,sizeof page) ||
           page.State!=MEM_COMMIT || page.AllocationBase!=reinterpret_cast<void*>(host.image) ||
           (page.Protect&(PAGE_GUARD|PAGE_NOACCESS)) ||
           (writing && page.Protect!=PAGE_READWRITE && page.Protect!=PAGE_WRITECOPY))return false;
        cursor=uintptr_t(page.BaseAddress)+page.RegionSize;
    }
    return true;
}
struct Signature {
    unsigned char bytes[256]{},mask[256]{};
    unsigned length{},pivot{};
    bool parse(std::string_view text){
        unsigned fixed=0;
        while(!text.empty()){
            auto off=text.find_first_not_of(" \t\n\r");
            if(off==text.npos)break;
            if(length==256)return false;
            text.remove_prefix(off);
            auto token=text.substr(0,text.find_first_of(" \t\n\r"));
            if(token!="?" && token!="??"){
                if(token.size()!=2)return false;
                auto end=token.data()+token.size();
                auto status=std::from_chars(token.data(),end,bytes[length],16);
                if(status.ec!=std::errc{} || status.ptr!=end)return false;
                if(!fixed)pivot=length;
                mask[length]=255;
                ++fixed;
            }
            ++length;text.remove_prefix(token.size());
        }
        return fixed>=4;
    }
    void search(const unsigned char *at,size_t n,const void *&first,int &hits)const{
        while(n>=length && hits<16){
            auto next=static_cast<const unsigned char*>(std::memchr(at+pivot,bytes[pivot],n-length+1));
            if(!next)break;
            auto start=next-pivot;
            unsigned i=0;
            while(i<length && (!mask[i] || start[i]==bytes[i]))++i;
            if(i==length && !hits++)first=start;
            n-=size_t(start-at)+1;at=start+1;
        }
    }
};
}
EXPORT BOOL memRead(const void* address,void* out,size_t n){
    return out && range(address,n,false) && copy(out,address,n);
}
EXPORT BOOL memWrite(void* address,const void* data,size_t n){
    return data && vice::script_thread() && range(address,n,true) && copy(address,data,n);
}
EXPORT void* patternFind(const char *spec,int* count){
    if(count)*count=0;
    Signature pattern;
    if(!spec || strnlen(spec,2049)>2048 || !pattern.parse(spec) || !build1021::image(host))return nullptr;
    int matches=0;
    const void *found=nullptr;
    // Examine just the readable code pages of the identified title image.
    for(uintptr_t p=host.image;p<host.image+host.image_size && matches<16;){
        MEMORY_BASIC_INFORMATION page{};
        if(!VirtualQuery(reinterpret_cast<void*>(p),&page,sizeof page))break;
        auto next=std::min(uintptr_t(page.BaseAddress)+page.RegionSize,host.image+host.image_size);
        if(next<=p)break;
        if(page.State==MEM_COMMIT && page.Protect==PAGE_EXECUTE_READ && uintptr_t(page.AllocationBase)==host.image)
            pattern.search(reinterpret_cast<const unsigned char*>(p),next-p,found,matches);
        p=next;
    }
    if(count)*count=matches;
    return const_cast<void*>(found);
}
EXPORT int streamFiles(uint32_t filter,Asset *out,int cap){
    if(cap<0)return -1;
    std::array<HMODULE,1024> modules{};
    DWORD bytes{};
    if(!EnumProcessModules(GetCurrentProcess(),modules.data(),sizeof modules,&bytes))return -1;
    for(size_t i=0;i<std::min(modules.size(),bytes/sizeof(HMODULE));i++){
        auto list=reinterpret_cast<List>(GetProcAddress(modules[i],"vicerpf_stream_files"));
        if(!list)continue;
        try{
            auto size=list(nullptr,0);
            if(size>262144)return -1;
            std::vector<Asset> rows(size+32);
            auto got=list(rows.data(),uint32_t(rows.size()));
            if(got>rows.size())return -1;
            int n=0;
            for(size_t k=0;k<got;k++)if(!filter || rows[k].type==filter){
                rows[k].name[255]=0;
                if(out && n<cap)out[n]=rows[k];
                ++n;
            }
            return n;
        }catch(...){return -1;}
    }
    return -1;
}
