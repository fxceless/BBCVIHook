#include <Windows.h>
#include <string>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdint>
extern "C" void open_test(const wchar_t *);
extern "C" void advance_test(uint32_t, uint64_t);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d\n", #x, __LINE__); return 1; } } while (0)
int wmain(int argc,wchar_t **argv) {
    namespace fs=std::filesystem;
    CHECK(argc==3 || argc==4);
    CHECK(LoadLibraryA(TEST_BBC));
    auto dir=fs::absolute(argv[0]).parent_path() /
        (std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64())) / "scripts-host";
    CHECK(fs::create_directories(dir/"compat"));
    CHECK(fs::create_directories(dir/"scripts/lib"));
    fs::copy(BBC_HELPERS_DIR,dir/"lib",fs::copy_options::recursive);
    fs::copy_file(argv[1],dir/"compat/ViceHook.dll");
    fs::copy_file(fs::path(argv[1]).parent_path()/"vise-luau.asi",dir/"compat/vise-luau.asi");
    CHECK(fs::create_directories(dir/"plugins"));
    CHECK(fs::create_directories(dir/"vice"));
    fs::copy_file(TEST_CLIENT_A,dir/"vice/mixed_a.asi");
    fs::copy_file(TEST_CLIENT_B,dir/"vice/mixed_b.dll");
    fs::copy_file(TEST_CLOCK,dir/"ClockASI.asi");
    fs::copy_file(argv[2],dir/"plugins/fixture.asi");
    const auto fixtures=fs::path(argv[2]).parent_path();
    fs::copy_file(fixtures/"vise_current.dll",dir/"plugins/current.dll");
    fs::copy_file(fixtures/"vise_decline.dll",dir/"plugins/decline.asi");
    if (argc==4) {
        for (auto &p:fs::recursive_directory_iterator(argv[3])) {
            if (!p.is_regular_file() || p.is_symlink() || p.path().extension()!=L".luau") continue;
            auto to=dir/"scripts"/fs::relative(p.path(),argv[3]);
            fs::create_directories(to.parent_path());
            fs::copy_file(p.path(),to);
        }
    }
    if (fs::is_regular_file(dir/"scripts/ad_filters.luau")) {
        fs::create_directories(dir/"stream/VehicleForge");
        std::ofstream(dir/"stream/VehicleForge/addons.tsv")
            << "foo\te271865701f54561\tEarlier\nfake\te271865701f54561\tBad\nfoo\te271865701f54561\tRoad Test\n";
    }
    const bool phone_client=argc==4 && fs::is_regular_file(dir/"scripts/drug_menu.luau") &&
        fs::is_regular_file(dir/"scripts/drug_tile.luau");
    if (phone_client) {
        const auto portrait=fs::path(argv[3])/"drug_plug_contact.png";
        if (fs::is_regular_file(portrait)) fs::copy_file(portrait,dir/"scripts/drug_plug_contact.png");
        const auto icon=fs::path(argv[3])/"drug_tile_round.png";
        if (fs::is_regular_file(icon)) fs::copy_file(icon,dir/"scripts/drug_tile_round.png");
        // Exercise the real menu's public message contract in the disposable host.
        std::ofstream(dir/"scripts/fixture_phone.luau") << R"(
local sent=false
local calling=false
vise.events.on("drug_state",function(state)
    if string.find(state,"M|The Plug: ",1,true)==1 and not calling then
        calling=true
        vise.log("contact delivered message")
    end
end)
vise.events.on("drug_menu",function(state)
    if sent and string.match(state,"|1$") then vise.log("phone client entered app") end
end)
vise.on_tick(function()
    if not sent and vise.native.call("MISC::GET_FRAME_COUNT","->u32")==135 then
        sent=vise.events.emit("drug_menu_open","app")>0
    end
end)
)";
    }
    std::ofstream(dir/"interfaces.json") << R"({"build":"1.0.2.1","entries":[
        {"interface_type_id":"0x1234","method_slot":0,"hash":"MISC::GET_FRAME_COUNT"}]})";
    std::ofstream(dir/"scripts/lib/clock.luau") << "return { tag='BBC' }";
    std::ofstream(dir/"scripts/bbc_probe.luau") << R"(
assert(require("clock").tag == "BBC")
local P=require("prompt_helpers")
local M=require("list_menu_helpers")
assert(P.on(nil,"Invalid")==nil)
local id=P.at(0,0,1,"Talk")
assert(P.exists(id) and P.set_text(id,"Trade") and not P.pressed(id))
assert(P.remove(id) and not P.exists(id))
local apps=vise.gameui.phone
local g=vise.gameui
local row=assert(g.phone_contact_add("BBC Contact","Test",0))
assert(g.phone_contact_poll(row)==nil)
assert(g.phone_contact_poll(row)==row and not g.phone_contact_poll(row))
assert(g.phone_contact_remove(row) and select(2,g.phone_contact_poll(row))=="not_found")
local call=assert(apps.call_show("Caller","Ringing"))
assert(select(2,apps.call_show("Other","Waiting"))=="busy")
assert(apps.call_update(call,"Caller","Connected"))
assert(apps.call_end(call) and not apps.call_end(call))
local k=vise.gameui.text_key("BBC test")
assert(k and vise.gameui.text_key_release(k))
assert(apps.select_watch(100,true) and apps.select_poll(100)==0)
assert(apps.select_watch(100,false))
if vise.storage.get("record") then
    local checked=false
    vise.on_tick(function()
        if not checked then
            checked=true
            assert(vise.storage.get("unloaded"))
            vise.log("reload persisted")
        end
    end)
end
vise.on_unload(function(reason) vise.storage.set("unloaded",reason=="reload") end)
local slot=apps.app_add("shop","Shop")
assert(slot>0 and apps.app_poll(slot)==nil and apps.app_remove(slot))
assert(select(2,apps.app_poll(slot))=="not_found")
assert(not vise.gameui.picture_load("../outside.png"))
assert(M.open({{text="One",enabled=false},"Two"},{highlight=2,stay_open=true}))
assert(M.is_open() and M.highlighted()==2 and not M.is_enabled(1))
assert(M.set_enabled(1,true) and M.is_enabled(1))
assert(not pcall(require, "../bad"))
assert(vise.native.resolve("MISC::GET_FRAME_COUNT") == "0x030EFF3E882056A7")
assert(vise.joaat("INPUT_ATTACK") == 0x07ce1e61)
assert(vise.native.handle_valid(string.rep("a",16)))
assert(not vise.native.handle_valid(string.rep("\0",16)))
assert(vise.storage.set("record",{steps={4,5,6}}))
assert(vise.storage.get("record").steps[2]==5)
vise.on_tick(function(dt)
    local frame=vise.native.call("MISC::GET_FRAME_COUNT","->u32")
    if frame==1 then
        assert(vise.native.interface_call(0x1234,0,"->u32")==1)
        assert(select(2,vise.native.interface_call(0x1234,1,"->u32"))=="not_found")
        assert(vise.events.emit("bbc_unused_topic")==0)
        assert(vise.events.emit("bbc_probe",{count=23})==2)
    end
    if frame==1 then vise.native.call("HUD::_SET_ENTITY_LIST_MENU_HIGHLIGHT","i32->",0) end
    if frame==2 then
        assert(M.highlighted()==1 and M.close() and not M.is_open())
        vise.log("clock probe passed")
    end
    local n="MISC::GET_MODEL_DIMENSIONS"
    local sig="string, i64, u64, bool -> i64, u64, bool"
    local a,b,c=vise.native.call(n,sig,"abc","-7","42",true)
    assert(a==-7 and b=="0x000000000000002A" and c)
    assert(not pcall(vise.native.call,n,sig,"a\0b",-7,"42",true))
    assert(not pcall(vise.native.call,n,"->vec3,handle,u32"))
    assert(not pcall(vise.native.call,n,"vec3->",1,0/0,3))
    for i=1,16 do
        local hit, at, normal, entity = buffer.create(16), buffer.create(32), buffer.create(32), buffer.create(32)
        local shape = i%2==0 and "0xAEF704E212175383" or "SHAPETEST::GET_SHAPE_TEST_RESULT"
        local sig = i%2==0 and "i32,buf,buf,buf,buf,b->i32" or "i32,buffer,buffer,buffer,buffer,bool->i32"
        local status = vise.native.call(shape,sig,1479,hit,at,normal,entity,false)
        assert(status==2 and buffer.readi32(hit,0)==1)
        assert(buffer.readf32(at,8)==3 and buffer.readf32(normal,8)==6)
        assert(buffer.readu8(entity,15)==42 and buffer.readu8(entity,16)==0)
        assert(not pcall(vise.native.call,shape,sig,1478,hit,buffer.create(12),normal,entity,false))
        assert(vise.native.call(shape,sig,1479,hit,at,at,entity,false)==2)
        assert(buffer.readf32(at,8)==6)
    end
    for _,n in {64,4096} do
        local audio = buffer.create(n)
        buffer.writeu8(audio,3,77)
        vise.native.call("AUDIO::_AUDIO_SOUNDBANK_SOUND_PLAY","i32,sbuf->",1,audio)
        assert(buffer.readu8(audio,0x28)==91)
    end
    if frame==30 then vise.log("aligned buffer probe passed") end
end)
)";
    std::ofstream(dir/"scripts/bbc_receiver.luau") << R"(
vise.events.on("bbc_abi",function(value)
    assert(value=="hello")
    vise.log("C plugin sent event")
end)
vise.events.on("bbc_probe", function(event)
    assert(event.count == 23)
    vise.log("event probe passed")
end)
)";
    open_test(dir.c_str());
    const bool long_run=phone_client || fs::is_regular_file(dir/"scripts/bbc_replay_probe.luau");
    const uint32_t frames=long_run ? 800u : 30u;
    auto a=GetModuleHandleW(L"mixed_a.asi"),b=GetModuleHandleW(L"mixed_b.dll");
    CHECK(a && b && GetModuleHandleW(L"ClockASI.asi"));
    auto first=reinterpret_cast<int(*)()>(GetProcAddress(a,"progress"));
    auto second=reinterpret_cast<int(*)()>(GetProcAddress(b,"progress"));
    auto cycles=reinterpret_cast<int(*)()>(GetProcAddress(a,"cycles"));
    auto reg=reinterpret_cast<void(*)(bool)>(GetProcAddress(b,"registration"));
    CHECK(first && second && reg && cycles);
    reg(true);
    for(uint32_t n=1;n<=frames;++n) {
        // Run the native sleep fixture at 5ms intervals until its first resume.
        uint64_t ms=n<=3 ? n*5 : n*16;
        // The Luau host measures real elapsed time independently of the ASI scheduler.
        if (long_run) Sleep(16);
        advance_test(n,ms);
        advance_test(n,ms+1);
    }
    CHECK(first()==2 && second()==2 && cycles()==1000);
    auto reload=reinterpret_cast<void(*)()>(GetProcAddress(GetModuleHandleW(L"ViceHook.dll"),"requestPluginReload"));
    CHECK(reload);
    reload();
    advance_test(frames+1,16*(frames+1));
    advance_test(frames+2,16*(frames+2));
    CHECK(cycles()==2001 && second()==2);
    std::printf("Mixed ASI, native ABI and Luau clients survived %u duplicate frame pairs and reload\n",frames);
    std::ifstream f(dir/"vise.log");
    std::string content{std::istreambuf_iterator<char>(f),{}};
    CHECK(content.find("pose table passed")!=std::string::npos);
    CHECK(content.find("SDK 1.10 init passed")!=std::string::npos);
    CHECK(content.find("reload persisted")!=std::string::npos);
    CHECK(content.find("BBC Luau input provider slots ready")!=std::string::npos);
    CHECK(content.find("assertion failed")==std::string::npos);
    auto first_pause=content.find("pause page accepted");
    CHECK(first_pause!=std::string::npos);
    auto panel=content.find("owner panel drew",first_pause+1);
    CHECK(panel!=std::string::npos && content.find("owner panel drew",panel+1)==std::string::npos);
    CHECK(content.find("pause page accepted",panel+1)!=std::string::npos);
    if (phone_client) {
        if (fs::is_regular_file(dir/"scripts/drug_plug_contact.png")) {
            const auto start=content.find("calling The Plug");
            CHECK(start!=std::string::npos);
            CHECK(content.find("contact delivered message",start)!=std::string::npos);
            CHECK(content.find("BBC native notice posted tip from drug_ui")!=std::string::npos);
            CHECK(content.find("calling The Plug",start+1)==std::string::npos);
        }
        CHECK(content.find("phone client entered app")!=std::string::npos);
        CHECK(content.find("tile is on the phone")!=std::string::npos);
        CHECK(content.find("the phone's own Select")!=std::string::npos);
    }
    CHECK(content.find("fiber resumed")!=std::string::npos);
    CHECK(content.find("timed tick passed")!=std::string::npos);
    CHECK(content.find("hud passed")!=std::string::npos);
    CHECK(content.find("unexpected callback")==std::string::npos);
    CHECK(content.find("Rejected decline.asi")!=std::string::npos);
    CHECK(content.find("aligned buffer probe passed")!=std::string::npos);
    CHECK(content.find("clock probe passed")!=std::string::npos);
    CHECK(content.find("event probe passed")!=std::string::npos);
    CHECK(content.find("C event received")!=std::string::npos);
    CHECK(content.find("C plugin sent event")!=std::string::npos);
    if (argc==4) {
        if (fs::is_regular_file(dir/"scripts/aa_services.luau")) {
            for (auto marker:{"services client passed","services resumed","services restarted","services reload passed",
                              "community tests passed","filter tests passed","motion and atlas passed","pose and audio contracts passed","route and inventory passed",
                              "bank balances and phone sound passed","map and story catalog passed"})
                CHECK(content.find(marker)!=std::string::npos);
        }
        for (auto &p:fs::directory_iterator(argv[3])) if (p.path().extension()==L".luau")
            CHECK(content.find("Luau started "+p.path().stem().u8string()+"\n")!=std::string::npos);
    }
    CHECK(fs::exists(dir/"scripts/.data/bbc_probe.json"));
}
