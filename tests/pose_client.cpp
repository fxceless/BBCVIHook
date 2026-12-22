// Optional local smoke test of VI Emotes initialization and its ready message.
// Load the local title as a read-only resource. Never run the title, tick
// the client, send input, or evaluate a game skeleton here.
#include "animation_jobs.h"
#include <Windows.h>
#include <filesystem>
#include <cstdio>
#include <string_view>
using namespace scripts;
namespace pass=scripts::pose_pass;
namespace jobs=scripts::animation_jobs;
namespace {
struct Descriptor {
    uint32_t size,flags;
    uint64_t rva;
    void *callback;
    void *original;
    const uint8_t* expected;
    uint32_t bytes,reserved;
};
static_assert(sizeof(Descriptor)==48);
uintptr_t image{};
OnEvent receive{};
void *client{};
bool ready{},bound{};
Handle eventHandle{};
uint32_t serial{};
std::string_view text(View v){return {v.data,v.len};}
void original(uintptr_t,uintptr_t,uintptr_t){std::abort();}
pass::Evaluate service(pass::Event){return original;}
Status cancel(void*,Handle){return success;}
Status listen(void*,View topic,OnEvent f,void* user,Handle *h){
    if(text(topic)=="vi_emotes:pose"){receive=f;client=user;}
    if(h)*h={++serial,1};
    return success;
}
Status send(void*,View topic,View body,uint32_t){
    if(text(topic)=="vi_emotes:pose_status" && text(body).find("\"ready\"")!=std::string_view::npos){
        ready=true;
        std::printf("Pose response %.*s\n",int(body.len),body.data);
    }
    return success;
}
uint8_t inactive(void*){std::abort();}
jobs::Job check_stage(size_t index,jobs::Job worker){
    const auto &stage=jobs::stages[index];
    if(worker!=jobs::workers[index] ||
       std::memcmp(reinterpret_cast<const void*>(image+stage.rva),stage.entry,sizeof stage.entry))
        return nullptr;
    return inactive;
}
Status offer(void* ctx,const void* p,Handle *h){
    auto &d=*static_cast<const Descriptor*>(p);
    if(!ctx || !h || d.size!=sizeof(d) || d.flags || d.reserved || d.bytes>32 || !d.callback)return bad_request;
    if(d.rva!=pass::titlePass){
        auto index=jobs::find(d.rva);
        if(index>=jobs::count || d.bytes!=12 || !d.original)return unsupported;
        auto result=jobs::subscribe(index,ctx,reinterpret_cast<jobs::Job>(d.callback),
                                    d.original,d.expected,d.bytes,h,check_stage);
        std::printf("Animation registration %s status %d, signature length %u\n",
                    jobs::stages[index].name,int(result),d.bytes);
        return result;
    }
    auto r=pass::subscribe(ctx,reinterpret_cast<pass::Evaluate>(d.callback),d.original,d.expected,d.bytes,h,service);
    std::printf("Skeleton service registration status %d, signature length %u\n",int(r),d.bytes);
    if(r==success){bound=true;eventHandle=*h;}
    return r;
}
}
int wmain(int argc,wchar_t **argv){
    if(argc!=3 || std::filesystem::path(argv[2]).filename()!=L"vi-emotes-pose.asi")return 1;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    std::setvbuf(stdout,nullptr,_IONBF,0);
    auto data=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE|LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    if(!data || !(uintptr_t(data)&2))return 2;
    image=uintptr_t(data)&~uintptr_t(3);
    auto header=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if(header->FileHeader.TimeDateStamp!=0x6af783d4 || header->OptionalHeader.SizeOfImage!=0xb06d000 ||
       std::memcmp(reinterpret_cast<const void*>(image+pass::titlePass),pass::signature,sizeof(pass::signature)))return 3;
    auto path=std::filesystem::absolute(argv[2]);
    auto mod=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    auto init=mod?reinterpret_cast<Start>(GetProcAddress(mod,"vise_plugin_init")):nullptr;
    if(!init)return 4;
    Api api{};
    api.size=sizeof(api);api.abi_major=1;api.abi_minor=10;api.ctx=&api;
    api.log=[](void*,Level,View line){std::printf("%.*s\n",int(line.len),line.data);};
    api.query_capability=[](void*,View tag,int32_t *out){*out=text(tag)=="hooks" || text(tag)=="events" || text(tag)=="target_image" || text(tag)=="tick";return success;};
    api.target_image=[](void*,Target *out){*out={sizeof(Target),0x6af783d4,image,0xb06d000,{"1.0.2.1",7}};return success;};
    api.register_hook=offer;
    api.unregister_hook=[](void*owner,Handle h){return jobs::owns(h.id)?jobs::remove(owner,h):pass::remove(owner,h);};
    api.subscribe_event=listen;api.emit_event=send;api.unsubscribe_event=cancel;
    api.register_tick=[](void*,OnUpdate,void*,Handle*h){if(h)*h={++serial,1};return success;};
    api.unregister_tick=cancel;
    api.register_script=[](void*,OnScript,void*,Handle*h){if(h)*h={++serial,1};return success;};
    api.unregister_script=cancel;
    api.is_menu_open=[](void*,int32_t *out){*out=0;return success;};
    Description info{sizeof(info),protocol_major,protocol_minor};
    auto status=init(&api,&info);
    std::printf("ABI status %d, subscribed %d, bound %d\n",int(status),int(receive!=nullptr),int(bound));
    if(status!=success || !receive || !bound)return 5;
    pass::start();
    jobs::start();
    for(const auto &slot:jobs::slots)
        if(slot.owner!=&api || slot.original!=inactive || !slot.active.load())return 7;
    std::puts("All four animation requests accepted");
    constexpr char channel[]="vi_emotes:pose";
    constexpr char hello[]="{\"cmd\":\"hello\"}";
    receive(client,{channel,sizeof(channel)-1},{hello,sizeof(hello)-1});
    auto stop=reinterpret_cast<void(*)(const Api*)>(GetProcAddress(mod,"vise_plugin_shutdown"));
    if(stop)stop(&api);
    pass::forget(&api);
    jobs::forget(&api);
    for(const auto &slot:jobs::slots)if(slot.owner || slot.active.load())return 8;
    if(!ready)return 6;
    std::puts("Original VI Emotes plugin returned ready");
}
