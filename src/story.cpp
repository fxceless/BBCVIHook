#include "story.h"
#include "title_checks.h"
#include "saves.h"
#include <intrin.h>
#include <sstream>
#include <charconv>

#define EXPORT extern "C" __declspec(dllexport)
namespace story {
namespace {
using vice::host;
constexpr uint32_t shared=0x08d17348, campaign=0x17ca1d94, modes=0x0e8e47d1, containers=0xb6cb0ceb;
constexpr uint32_t start=0x38b381,stop=0x38b3b8,isRunning=0x38b3ed;
bool disabled=false,entered=false;
struct Entry {uint32_t offset,pad;Ptr program;};
struct Vm {
    Ptr heap{},thread{},root{};
    bool open(){
        if(!vice::script_thread() || disabled || entered || !profile(host) || host.tls_index>=4096)return false;
        auto tls=read(__readgsqword(0x58),8ull*host.tls_index);
        heap=read(tls,0x1470);thread=read(tls,0x1478);
        root=read(thread,32);
        return heap && root && read<uint8_t>(thread,16)==1;
    }
    bool invoke(Ptr program,uint32_t off,const uint64_t *args,unsigned n,uint64_t *out,unsigned m){
        if(entered || disabled || !program || off>=read<uint32_t>(program,248) || read<uint8_t>(thread,16)!=1)return false;
        Entry fn{off,0,program};
        uint64_t temp{};
        using Run=void(*)(Ptr,Entry*,unsigned,const uint64_t*,uint64_t*,unsigned);
        auto state=reinterpret_cast<volatile uint8_t*>(thread+16);
        bool ok=false;
        entered=true;
        __try{
            __try{
                reinterpret_cast<Run>(host.image+0x3de1f10)(thread,&fn,n,n?args:&temp,m?out:&temp,m);
                ok=*state==2;
            }__finally{*state=1;}
        }__except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
        entered=false;
        if(!ok)disabled=true;
        return ok;
    }
    bool run(Ptr p,uint32_t off,std::initializer_list<uint64_t> in,uint64_t *out=nullptr){
        return invoke(p,off,in.begin(),unsigned(in.size()),out,out?1:0);
    }
};
Ptr wrapper(uint32_t id){
    constexpr uint8_t token[]{86,72,131,236,32,72,137,206,137,209,232,81,32,170};
    constexpr uint8_t lookup[]{86,72,131,236,32,133,201,117,8,49,192,72,131,196};
    if(!id || !vice::script_thread() || !stock::matches(host,0x54bfed0,token) || !stock::matches(host,0x4f61f30,lookup))return 0;
    __try{
        uint32_t index{};
        reinterpret_cast<void(*)(uint32_t*,uint32_t)>(host.image+0x54bfed0)(&index,id);
        if(!index)return 0;
        auto w=reinterpret_cast<Ptr(*)(uint32_t)>(host.image+0x4f61f30)(index);
        auto hash=read<uint32_t>(w,696);
        return hash && hash==read<uint32_t>(read(w,624),16) && read(w,704)?w:0;
    }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
struct Controller {
    Ptr at{},runner{},ctx{};
    State state{};
    std::vector<uint32_t> ids;
};
struct Session : Vm {
    Ptr common{},story{},ctl{},bind{},service{},holder{};
    Controller current;
    bool ready=false,conflict=false;
    std::vector<Ptr> links;
    bool inspect(Ptr p,Controller& out){
        if(!ctl || kind(p)!=ctl)return false;
        auto r=read(p,16),c=read(r,8);
        if(!r || !c || kind(r)!=type(common,15749) || kind(c)!=type(common,19552) ||
           !kind(read(p,8)) || kind(read(p,8))!=type(common,3830) ||
           !kind(read(p,32)) || kind(read(p,32))!=type(story,3869) ||
           !kind(read(c,16)) || kind(read(c,16))!=type(common,14843))return false;
        auto ticking=read<uint8_t>(r,32,2),busy=read<uint8_t>(p,56,2);
        Dictionary nodes;
        if(ticking>1 || busy>1 || !nodes.load(read(c,24)) || !nodes.list(out.ids))return false;
        out.at=p;out.runner=r;out.ctx=c;
        out.state={0,ticking,busy,int(out.ids.size())};
        return true;
    }
    void consider(Ptr p,Ptr tag){
        if(tag==ctl){
            Controller option;
            if(!inspect(p,option))return;
            if(option.state.ticking && current.state.ticking && current.at!=p)conflict=true;
            if(!current.at || option.state.ticking>current.state.ticking ||
               (option.state.ticking==current.state.ticking && option.ids.size()>current.ids.size()))
                current=std::move(option);
        }else if(tag==bind && links.size()<=32)links.push_back(p);
        else if(tag==service && !read<uint8_t>(p,68,1)){
            auto store=read(p,24);
            ready|=holder && kind(store)==holder && read<uint8_t>(store,36)==1;
        }
    }
    bool visit(Ptr startAt,Ptr &visited,size_t &budget){
        MEMORY_BASIC_INFORMATION span{};
        if(!startAt || !VirtualQuery(reinterpret_cast<void*>(startAt),&span,sizeof span))return false;
        auto begin=Ptr(span.AllocationBase);
        if(begin==visited)return true;
        visited=begin;
        // Only the two title-managed object arenas. Discard all borrowed object
        // addresses on return from this script tick.
        std::vector<Ptr> buffer(16384);
        for(Ptr p=begin;VirtualQuery(reinterpret_cast<void*>(p),&span,sizeof span) && Ptr(span.AllocationBase)==begin;){
            auto end=p+span.RegionSize;
            if(end<=p)return false;
            if(span.State==MEM_COMMIT && span.Protect==PAGE_READWRITE){
                if(span.RegionSize>budget)return false;
                budget-=span.RegionSize;
                while(p<end){
                    size_t n=std::min<size_t>(buffer.size(),(end-p)/8);
                    if(!n || !ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(p),buffer.data(),8*n,nullptr))return false;
                    for(size_t i=0;i<n;i++){
                        auto tag=buffer[i]&0x00ffffffffffffffull;
                        if(tag && (tag==ctl || tag==service || tag==bind))consider(p+8*i,tag);
                    }
                    p+=n*8;
                }
            }
            p=end;
        }
        return true;
    }
    bool running(){
        uint64_t answer{};
        if(!current.at || !run(common,isRunning,{current.at},&answer))return false;
        current.state.running=uint8_t(answer)!=0;
        return true;
    }
    bool find(Ptr cached=0){
        if(!open())return false;
        common=module(root,shared);story=module(root,campaign);
        if(!common || !story || !module(root,modes))return false;
        ctl=type(common,17881);bind=type(common,20563);service=type(common,7817);holder=type(common,11823);
        if(!ctl)return false;
        if(cached && inspect(cached,current))return running();
        Ptr seen=0;
        size_t budget=1ull<<30;
        if(!visit(stock::anchor(host,0xabce1e8),seen,budget) ||
           !visit(stock::anchor(host,0xabce178),seen,budget) || conflict)return false;
        return running();
    }
    bool toggle(bool on){
        return current.state.running==int(on) ||
            (run(common,on?start:stop,{current.at}) && running() && current.state.running==int(on));
    }
    bool pass(uint32_t node,unsigned code);
    bool jump(uint32_t node);
};
#include "progression.inc"
}
namespace {
Ptr allocate_award(Ptr record,Ptr attribute,Ptr heap,uint32_t award){
    Ptr serial{},object{};
    if(!sample(heap,0x3978,serial) || !build1021::verifies(host,0xaeb590))return 0;
    __try{
        using Allocate=void(*)(Ptr*,Ptr);
        reinterpret_cast<Allocate>(host.image+0x7cd470)(&object,record);
        if(!object)return 0;
        using Array=Ptr(*)(uint32_t,uint32_t,Ptr);
        auto values=reinterpret_cast<Array>(host.image+0xaeb590)(0,0,attribute);
        auto begin=stock::anchor(host,0xabce178);
        if(!begin || object-begin>0x1fffd8 || values-begin>0x1fffd8 ||
           read(heap,0x3978,~serial)!=serial || kind(object)!=record ||
           read<unsigned>(values,8,1) || read<unsigned>(values,16)!=12)return 0;
        struct Details {uint32_t reason,reserved,amount,id;Ptr fields;};
        *reinterpret_cast<Details*>(object+8)={0x43b7248b,0,0,award,values};
        return object;
    }__except(EXCEPTION_EXECUTE_HANDLER){disabled=true;return 0;}
}
}
EXPORT uint32_t itemAwardGrant(uint32_t award){
    Vm vm;
    if(!award || !vm.open() || !host.api)return 0;
    auto tables=module(module(vm.root,shared),0x48391b87);
    auto rec=type(tables,3079),value=type(tables,1626);
    if(read(rec,16)!=0xc2c570759322ba5bull || read(value,16)!=0x66acc9ff61642acbull)return 0;
    uint32_t inventory{},none{};
    if(!sample(stock::player_inventory(host),12,inventory) ||
       !scripts::title_read(host,host.image+0xab3cd80,&none,4))return 0;
    bool valid=true;
    auto ask=[&](uint64_t hash,std::initializer_list<uint64_t> a){
        BbcviResult r{};
        if(host.api->invoke(hash,a.begin(),uint32_t(a.size()),BBCVI_RAW,&r)!=BBCVI_OK)valid=false;
        return uint8_t(r.words[0])!=0;
    };
    if(!ask(0x966c9177b27f5c85ull,{inventory}) ||
       ask(0x97ef00ae2929fdb1ull,{inventory,award}) || ask(0x3e2baa92dad86190ull,{award,0}) ||
       (ask(0xdfd713058beeb473ull,{inventory}) && !ask(0xb3f7481910dab0e5ull,{award,0})) || !valid)return 0;
    uint64_t args[]{inventory,allocate_award(rec,value,vm.heap,award)};
    BbcviResult result{};
    if(!args[1] || host.api->invoke(0xd164f9540ba81328ull,args,2,BBCVI_RAW,&result)!=BBCVI_OK)return 0;
    auto ticket=uint32_t(result.words[0]);
    return ticket==none?0:ticket;
}
EXPORT void* scriptStatics(uint32_t id,uint32_t name){
    auto w=wrapper(id),p=read(w,624),data=read(w,704),table=read(p,328);
    auto n=read<uint32_t>(p,324);
    if(!w || !data || !table || n>512)return nullptr;
    for(unsigned i=0;i<n;i++){
        auto entry=table+i*24;
        if(name && read<uint32_t>(entry,8)!=name)continue;
        uint32_t delta{};
        uint8_t first{};
        if(sample(entry,12,delta) && sample(data,delta,first))return reinterpret_cast<void*>(data+delta);
        break;
    }
    return nullptr;
}
EXPORT BOOL scriptFunctionCall(uint32_t name,uint32_t offset,const uint64_t *args,int argc,uint64_t *out,int cap){
    Vm vm;
    if(unsigned(argc)>64 || unsigned(cap)>16 || (argc && !args) || (cap && !out) || !vm.open())return FALSE;
    auto p=name?module(vm.root,name):vm.root;
    return vm.invoke(p,offset,args,argc,out,cap);
}
EXPORT BOOL scriptNativeAs(uint32_t id,uint64_t native,const uint64_t *args,int argc,uint64_t *out,int cap){
    Vm vm;
    if(unsigned(argc)>32 || unsigned(cap)>4 || (argc && !args) || (cap && !out) || !vm.open() ||
       !host.api || !host.api->has_native(native))return FALSE;
    auto w=wrapper(id),saved=read(vm.thread,8);
    if(!w || !saved)return FALSE;
    BbcviResult result{};
    bool ok=false;
    auto target=reinterpret_cast<volatile Ptr*>(vm.thread+8);
    __try{
        __try{
            *target=w;
            ok=host.api->invoke(native,args,argc,BBCVI_RAW,&result)==BBCVI_OK;
        }__finally{*target=saved;}
    }__except(EXCEPTION_EXECUTE_HANDLER){return FALSE;}
    if(ok && cap)std::memcpy(out,result.words,8ull*cap);
    return ok;
}
#include "story_api.inc"
}
