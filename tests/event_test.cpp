// Disposable clients only. No installed mod, save or game process is opened.
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include <cstdio>
extern "C" void open_test(const wchar_t *);
extern "C" void advance_test(uint32_t,uint64_t);
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"Failed %s at %d\n",#x,__LINE__);return 1;} } while (0)
namespace fs=std::filesystem;
using Callback=void (*)(const char*,const char*,void*);
using Subscribe=int (*)(HMODULE,const char*,Callback,void*);
using Unsubscribe=BOOL (*)(int);
using Emit=BOOL (*)(const char*,const char*);
using Reload=void (*)();
using Wait=void (*)(DWORD);
static Unsubscribe off;
static Emit emit;
static Wait pause_script;
static int canceled;
static std::vector<std::string> calls;
static std::string contents(const fs::path &p) {
    std::ifstream in(p,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
static void listener(const char *topic,const char *payload,void *ctx) {
    if (ctx) {calls.push_back("canceled");return;}
    calls.push_back(std::string(topic)+"/"+payload);
    if (std::string(topic)=="in") {
        if (!off(canceled)) calls.push_back("cancel failed");
        pause_script(50000); // Must not suspend the host's pump.
        if (!emit("follow","raw text")) calls.push_back("reply failed");
    }
}
static void count_event(const char*,const char*,void *ctx) {++*static_cast<int*>(ctx);}
int wmain(int argc,wchar_t **argv) {
    CHECK(argc==5);
    const std::wstring mode=argv[1];
    CHECK(LoadLibraryW(argv[3]));
    auto dir=fs::absolute(argv[0]).parent_path()/("fixture-"+std::to_string(GetCurrentProcessId())+
        "-"+std::to_string(GetTickCount64()))/"bbc";
    CHECK(fs::create_directories(dir/"compat"));
    fs::copy_file(argv[2],dir/"compat/ViceHook.dll");
    fs::copy_file(fs::path(argv[2]).parent_path()/"vise-luau.asi",dir/"compat/vise-luau.asi");
    CHECK(fs::create_directories(dir/"vice"));
    const auto source=dir/"scripts/sample.luau";
    if (mode!=L"standalone") CHECK(fs::create_directories(source.parent_path()));
    const bool profile=mode==L"profile" || mode==L"conflict" || mode==L"wrong_build";
    if (mode==L"notices") {
        std::ofstream(source)<<R"lua(
local g=vise.gameui
local frame,choice,expiring=0
vise.on_tick(function()
    frame+=1
    if frame==1 then
        assert(not g.notice("choice","Title","Body",nil,10,{"A","B","C","D"}))
        assert(not g.notice("card","Title",string.rep("x",256)))
        assert(not g.notice("card","Title","Body",nil,-1))
        assert(not g.notice("unknown","Title","Body"))
        local card=assert(g.notice("card","Customer","Order received",nil,14))
        assert(g.cancel(card) and not g.cancel(card))
        expiring=assert(g.notice("tip","","Temporary",nil,0.001))
        choice=assert(g.notice("choice","Title","Body",nil,15,{"One",{text="Two"},"Three"}))
        vise.events.emit("token",choice)
    elseif frame==2 then
        assert(select(2,g.hud_poll(expiring))=="not_found")
        assert(g.hud_poll(choice)==2 and g.hud_poll(choice)==nil)
        assert(g.cancel(choice) and not g.cancel(choice))
        vise.log("notice lifetime passed")
    end
end)
)lua";
        std::ofstream(dir/"scripts/other.luau")<<R"lua(
vise.events.on("token",function(id)
    local g=vise.gameui
    assert(select(2,g.cancel(id))=="not_found")
    assert(select(2,g.hud_poll(id))=="not_found")
    vise.log("notice isolated")
end)
)lua";
    } else if (profile) {
        CHECK(fs::create_directories(dir/"profiles"));
        auto path=dir/"profiles/natives.1.0.2.1.json";
        std::ofstream map(path);
        map<<R"({"schema":"vise.native_map.v1","build":")"<<(mode==L"wrong_build"?"0.0.1":"1.0.2.1")<<R"(","natives":[
            {"name":"Fixture::Frame","hash":"0x030EFF3E882056A7","interface_type_id":"0x41","method_slot":0},
            {"name":"MISC::GET_FRAME_COUNT","interface_type_id":65,"method_slot":"0x1"},
            {"name":"NoKnownTarget","interface_type_id":65,"method_slot":2})";
        if (mode==L"conflict") map<<R"(,{"name":"MISC::GET_FRAME_COUNT","interface_type_id":65,"method_slot":0})";
        map<<"]}";
        std::ofstream(source)<<(mode==L"profile" ? "local loaded=true\n" : "local loaded=false\n")<<R"lua(
vise.on_tick(function()
    local n=vise.native
    assert(n.resolve("MISC::GET_FRAME_COUNT")=="0x030EFF3E882056A7")
    if loaded then
        assert(n.resolve("Fixture::Frame")==n.resolve("MISC::GET_FRAME_COUNT"))
        assert(n.interface_call(65,0,"->u32")==1 and n.interface_call(65,1,"->u32")==1)
    else
        assert(not n.resolve("Fixture::Frame"))
        assert(select(2,n.interface_call(65,0,"->u32"))=="not_found")
    end
    assert(select(2,n.interface_call(65,2,"->u32"))=="not_found")
    vise.log("profile check passed")
end)
)lua";
    } else if (mode==L"events") {
        CHECK(fs::create_directories(dir/"plugins"));
        fs::copy_file(argv[4],dir/"plugins/fixture.dll");
        std::ofstream(source)<<R"lua(
local doomed
local live=vise.events.on("in",function(data)
    assert(data.n==7)
    assert(vise.events.off(doomed))
    vise.events.on("in",function() vise.log("too early") end)
    assert(not vise.events.off(doomed))
    assert(vise.events.emit("out",{n=data.n+1})==1)
    vise.log("native entered Luau")
end)
doomed=vise.events.on("in",function() vise.log("canceled ran") end)
vise.events.on("follow",function(data)
    assert(data=="raw text")
    vise.log("deferred text")
end)
)lua";
    } else if (mode==L"replacement") {
        std::ofstream(source)<<R"lua(
local db=vise.storage
assert(vise.gameui.phone.select_watch(900,true))
assert(db.clear())
assert(db.set("old","kept"))
assert(db.set("temporary",true))
assert(db.remove("temporary") and not db.remove("temporary"))
assert(#db.keys()==1 and db.keys()[1]=="old")
local too_many={}
for i=1,1024 do too_many[i]=i end
assert(not pcall(db.set,"big",too_many) and db.get("big")==nil)
assert(not db.set("big",string.rep("Z",65536)))
vise.events.on("check",function()
    assert(vise.gameui.phone.select_poll(900)==0)
    vise.log("old still running")
end)
vise.on_unload(function() vise.log("old retired") end)
)lua";
    }
    open_test(dir.c_str());
    const auto dll=GetModuleHandleW(L"ViceHook.dll");
    CHECK(dll);
    auto on=reinterpret_cast<Subscribe>(GetProcAddress(dll,"eventSubscribe"));
    off=reinterpret_cast<Unsubscribe>(GetProcAddress(dll,"eventUnsubscribe"));
    emit=reinterpret_cast<Emit>(GetProcAddress(dll,"eventEmit"));
    pause_script=reinterpret_cast<Wait>(GetProcAddress(dll,"scriptWait"));
    auto reload=reinterpret_cast<Reload>(GetProcAddress(dll,"requestPluginReload"));
    CHECK(on && off && emit && reload && pause_script);
    auto mod=GetModuleHandleW(nullptr);
    auto log=dir/"vise.log";
    if (mode==L"notices") {
        advance_test(1,16);
        advance_test(2,32);
        auto report=contents(log);
        CHECK(report.find("notice lifetime passed")!=report.npos && report.find("notice isolated")!=report.npos);
    } else if (profile) {
        advance_test(1,16);
        auto report=contents(log);
        CHECK(report.find("profile check passed")!=report.npos);
        CHECK((report.find("Rejected natives.1.0.2.1.json")!=report.npos)==(mode!=L"profile"));
    } else if (mode==L"standalone") {
        int seen=0;
        const int id=on(mod,"*",count_event,&seen);
        CHECK(id>0 && !emit("*",nullptr) && !emit("bad topic","x") && !emit("bad","\xff"));
        CHECK(!emit("long",std::string(32769,'x').c_str()));
        CHECK(!emit(std::string(129,'a').c_str(),"x"));
        CHECK(emit(std::string(128,'a').c_str(),std::string(32768,'x').c_str()));
        for (int i=1;i<1024;++i) CHECK(emit("burst",nullptr));
        CHECK(!emit("overflow",nullptr) && seen==0);
        advance_test(1,16);
        CHECK(seen==1024 && off(id) && !off(id));
        CHECK(emit("dropped","true"));
        advance_test(2,32);
        CHECK(seen==1024);
    } else if (mode==L"events") {
        CHECK(on(mod,"in",listener,nullptr));
        canceled=on(mod,"in",listener,mod);
        CHECK(canceled && on(mod,"out",listener,nullptr) && on(mod,"bbc_abi",listener,nullptr));
        bool posted=false;
        std::thread worker([&](){
            posted=emit("in","{\"n\":7}") && emit("bbc_probe","{\"count\":23}");
        });
        worker.join();
        CHECK(posted && calls.empty());
        advance_test(1,16);
        CHECK(calls.size()==2 && calls[0]=="in/{\"n\":7}" && calls[1]=="bbc_abi/\"hello\"");
        auto first=contents(log);
        CHECK(first.find("native entered Luau")!=first.npos && first.find("C event received")!=first.npos);
        CHECK(first.find("deferred text")==first.npos && first.find("canceled ran")==first.npos);
        advance_test(1,17);
        CHECK(calls.size()==2);
        advance_test(2,32);
        auto second=contents(log);
        CHECK(calls.size()==3 && calls.back()=="out/{\"n\":8}");
        CHECK(second.find("deferred text")!=second.npos && second.find("too early")==second.npos);
    } else {
        const auto file=dir/"scripts/.data/sample.json";
        const auto saved=contents(file);
        CHECK(saved=="{\"old\":\"kept\"}");
        CHECK(on(mod,"leak",listener,nullptr));
        std::ofstream(source)<<R"lua(
assert(vise.gameui.phone.select_watch(900,true))
assert(vise.storage.set("old","corrupt"))
vise.events.emit("leak","bad")
error("reject this replacement")
)lua";
        reload();
        advance_test(1,16);
        CHECK(emit("check","{}"));
        advance_test(2,32);
        auto after=contents(log);
        CHECK(after.find("Kept previous script")!=after.npos && after.find("old still running")!=after.npos);
        CHECK(after.find("old retired")==after.npos && contents(file)==saved && calls.empty());
        // Deny atomic replacement by holding a read-only handle without delete sharing.
        HANDLE blocker=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        CHECK(blocker!=INVALID_HANDLE_VALUE);
        std::ofstream(source)<<R"lua(
assert(vise.gameui.phone.select_watch(900,true))
assert(vise.storage.get("old")=="kept")
assert(vise.storage.set("old","updated"))
vise.events.on("check",function()
    assert(vise.gameui.phone.select_poll(900)==0)
    vise.log("replacement active")
end)
)lua";
        reload();
        advance_test(3,48);
        CHECK(emit("check","{}"));
        advance_test(4,64);
        CloseHandle(blocker);
        after=contents(log);
        CHECK(after.find("Rejected script storage commit")!=after.npos && contents(file)==saved);
        CHECK(after.find("old retired")==after.npos && after.find("replacement active")==after.npos);
        CHECK(after.find("old still running")!=after.rfind("old still running"));
        reload();
        advance_test(5,80);
        CHECK(emit("check","{}"));
        advance_test(6,96);
        after=contents(log);
        CHECK(after.find("old retired")!=after.npos && after.find("old retired")==after.rfind("old retired"));
        CHECK(after.find("replacement active")!=after.npos && contents(file)=="{\"old\":\"updated\"}");
    }
    CHECK(contents(log).find("assertion failed")==std::string::npos);
    std::puts("Shared event and reload fixture passed");
}
