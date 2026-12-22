#include "script_api.h"
#include "shops.h"
#include "screen.h"
#include "saves.h"
#include "story_slots.h"
#include "resource_name.h"
#include "phone.h"
#include "handset.h"
#include "equipment.h"
#include "stations.h"
#include "mission.h"
#include "stock.h"
#include "catalog_edit.h"
#include "phone_tones.h"
#include "atlas.h"
#include "extension_menu.h"
#include "panels.h"
#include "settings.h"
#include <Windows.h>
#include <lua.h>
#include <lualib.h>
#include <luacode.h>
#include <json-json.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <charconv>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <vector>
#include <mmsystem.h>
#include <cstring>
#include <chrono>
#include <Xinput.h>
extern "C" BOOL getPadState(XINPUT_GAMEPAD *);
extern "C" void drawGradient(float,float,float,float,uint32_t,uint32_t,int,float,float);
extern "C" void drawTextFont(const char*,float,float,float,uint32_t,int,int);
extern "C" float getTextWidthFont(const char*,float,int);
extern "C" int createFont(const char*,int,BOOL);
extern "C" int createTextureFromPixels(const uint32_t*,int,int);
extern "C" void releaseTexture(int);
extern "C" int audioPlay(const wchar_t*,float,BOOL);
extern "C" BOOL audioStop(int);
extern "C" int audioPlaying(int);
extern "C" void bbc_pitch_channel(int,float);
extern "C" void bbc_mix_channel(int,float,float);

extern "C" void drawText(const char *,float,float,float,uint32_t,int);
extern "C" void drawRect(float,float,float,float,uint32_t);
extern "C" void drawLine(float,float,float,float,float,uint32_t);
extern "C" int createTexture(const char *);
extern "C" void drawImage(int,float,float,float,float,float);
extern "C" float getTextWidth(const char *,float);
namespace scripts {
int native_lua(lua_State *);
int read_script_bytes(lua_State *);
int read_script_string(lua_State *);
int resolve_lua(lua_State *);
void objectives_hud();
namespace {
using Json=nlohmann::json;
using namespace std::string_literals;
using Fn=lua_CFunction;
struct Script {
    Extensions extension;
    lua_State *vm{};
    std::string name;
    int list_cursor{};
    int keep{LUA_NOREF};
    unsigned timers{},clips{};
    std::set<uint32_t> canvases;
    std::set<int> pictures;
    std::set<int> prompts,pages;
    std::set<uint32_t> subtitles;
    std::set<int> sounds;
    std::set<uint32_t> stations;
    std::map<int,int> options;
    std::map<int,int> option_sections;
    std::map<std::string,int> exports;
    Json hot;
    bool busy{},executing{};
    std::set<uint32_t> banks,transferred_watches;
    std::set<uint32_t> animation_dicts;
    std::map<std::string,int> modules;
    struct Handler { int token,ref; };
    std::map<std::string,std::vector<Handler>> listeners;
    std::vector<std::pair<std::string,std::string>> startup_events;
    Json store=Json::object();
    bool dirty{},active{},write_error{};
    ULONGLONG deadline{},nativeAllowance{};
    bool reportedSlowCall{};
    ~Script() {if (vm) lua_close(vm);}
};
std::vector<std::unique_ptr<Script>> scripts;
fs::path sources;

Script &self(lua_State *L) {
    return *static_cast<Script *>(lua_callbacks(L)->userdata);
}
void interrupt(lua_State *L,int gc) {
    if (gc<0 && GetTickCount64()>self(L).deadline) luaL_error(L,"script time limit exceeded");
}
void bind(lua_State *L,const char *key,Fn f) {
    lua_pushcfunction(L,f,key); lua_setfield(L,-2,key);
}
std::string string_arg(lua_State *L,int i) {
    size_t len;
    const auto p=luaL_checklstring(L,i,&len);
    return {p,len};
}
bool leaf(const std::string &s) {
    return !s.empty() && s.size()<=128 && s.find_first_not_of(
        "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==s.npos;
}
int compile(lua_State *L,const fs::path &source) {
    std::error_code ec;
    if (fs::is_symlink(source,ec) || !fs::is_regular_file(source,ec) ||
        fs::file_size(source,ec)>4194304) {
        lua_pushstring(L,"source missing or oversized"); return 1;
    }
    std::ifstream file(source,std::ios::binary);
    std::string code{std::istreambuf_iterator<char>(file),{}};
    if (code.compare(0,3,"\xEF\xBB\xBF")==0) code.erase(0,3);
    size_t size=0;
    const bool store=code.find("_STORE_")!=code.npos;
    if(store || code.find(".shop")!=code.npos)shops::prepare(store);
    if(code.find("label_watch")!=code.npos || code.find("row_add")!=code.npos || code.find("wallpaper_set")!=code.npos)screen::preparePhone();
    if(code.find("picture_bind")!=code.npos || code.find("wallpaper_set")!=code.npos ||
        code.find("picture_set")!=code.npos || code.find("feed_post")!=code.npos ||
        code.find("sprite_add")!=code.npos || code.find("row_add")!=code.npos)screen::prepareImages();
    auto bytes=luau_compile(code.data(),code.size(),nullptr,&size);
    if (!bytes) {lua_pushstring(L,"Luau compilation failed"); return 1;}
    int status=luau_load(L,source.filename().u8string().c_str(),bytes,size,0);
    std::free(bytes);
    return status;
}
int require_module(lua_State *L) {
    auto module=string_arg(L,1);
    if (!leaf(module)) luaL_error(L,"expected a module name in scripts/lib");
    auto &script=self(L);
    auto it=script.modules.find(module);
    if (it!=script.modules.end()) {
        if (it->second==LUA_NOREF) luaL_error(L,"recursive require");
        lua_getref(L,it->second);
    } else {
        script.modules[module]=LUA_NOREF;
        auto file=sources/"lib"/(module+".luau");
        std::error_code ec;
        if (!fs::exists(file,ec) && !ec && (module=="list_menu_helpers" || module=="prompt_helpers"))
            file=root/"lib"/(module+".luau");
        if (compile(L,file) || lua_pcall(L,0,1,0)) {
            script.modules.erase(module);
            lua_error(L);
        }
        script.modules[module]=lua_ref(L,-1);
    }
    return 1;
}

Json as_json(lua_State *L,int i,int depth=0,size_t *remaining=nullptr) {
    size_t event_budget=32768;
    if (!remaining) remaining=&event_budget;
    if (!*remaining) luaL_error(L,"value node limit");
    --*remaining;
    if (depth>16) luaL_error(L,"event nesting limit");
    switch (lua_type(L,i)) {
    case LUA_TNIL: case LUA_TNONE: return nullptr;
    case LUA_TBOOLEAN: return lua_toboolean(L,i)!=0;
    case LUA_TNUMBER: {
        const double n=lua_tonumber(L,i);
        if (!std::isfinite(n)) luaL_error(L,"JSON needs a finite number");
        if (std::trunc(n)==n && std::abs(n)<=9007199254740991.) return static_cast<int64_t>(n);
        return n;
    }
    case LUA_TSTRING: return string_arg(L,i);
    case LUA_TTABLE: {
        const auto index=lua_absindex(L,i);
        auto data=Json::object();
        const int length=lua_objlen(L,index);
        bool array=length>0;
        luaL_checkstack(L,4,"table too deep");
        lua_pushnil(L);
        while (lua_next(L,index)) {
            std::string key;
            if (lua_type(L,-2)==LUA_TNUMBER) {
                const auto k=lua_tointeger(L,-2);
                key=std::to_string(k);
                if (k<=0 || k>length) array=false;
            } else if (lua_type(L,-2)==LUA_TSTRING) {
                key=string_arg(L,-2); array=false;
            } else luaL_error(L,"invalid table key");
            data[key]=as_json(L,-1,depth+1,remaining);
            lua_pop(L,1);
        }
        if (!array || data.size()!=size_t(length)) return data;
        auto result=Json::array();
        for (int k=1;k<=length;++k) result.push_back(data.at(std::to_string(k)));
        return result;
    }
    default: luaL_error(L,"unsupported event payload");
    }
}
void push_json(lua_State *L,const Json &j,int depth=0) {
    if (depth>16 || !lua_checkstack(L,4)) {lua_pushnil(L);return;}
    if (j.is_number()) lua_pushnumber(L,j.get<double>());
    else if (j.is_boolean()) lua_pushboolean(L,j.get<bool>());
    else if (j.is_string()) {
        const auto &s=j.get_ref<const std::string &>();
        lua_pushlstring(L,s.data(),s.size());
    } else if (j.is_array() || j.is_object()) {
        lua_newtable(L);
        int n=0;
        for (auto it=j.begin();it!=j.end();++it) {
            push_json(L,*it,depth+1);
            if (j.is_array()) lua_rawseti(L,-2,++n);
            else lua_setfield(L,-2,it.key().c_str());
        }
    } else lua_pushnil(L);
}
std::string encode(const Json &j) {return j.dump(-1,' ',false,Json::error_handler_t::replace);}
int store_get(lua_State *L) {
    const auto &data=self(L).store;
    auto it=data.find(string_arg(L,1));
    if (it==data.end()) lua_pushnil(L); else push_json(L,it.value());
    return 1;
}
bool write_storage(Script &s,Json update) {
    if (update.size()>256 || encode(update).size()>65536) return false;
    if (s.store!=update) {s.store=std::move(update);s.dirty=true;}
    return true;
}
int store_set(lua_State *L) {
    auto &script=self(L);
    const auto key=string_arg(L,1);
    auto update=script.store;
    if (lua_isnoneornil(L,2)) update.erase(key);
    else {
        size_t budget=1024;
        update[key]=as_json(L,2,0,&budget);
    }
    lua_pushboolean(L,write_storage(script,std::move(update)));
    return 1;
}
int store_remove(lua_State *L) {
    auto &s=self(L);
    const bool existed=s.store.erase(string_arg(L,1))!=0;
    if (existed) s.dirty=true;
    lua_pushboolean(L,existed);
    return 1;
}
int store_keys(lua_State *L) {
    auto &data=self(L).store;
    lua_createtable(L,int(data.size()),0);
    int i=0;
    for (auto it=data.begin();it!=data.end();++it) {
        lua_pushlstring(L,it.key().data(),it.key().size());
        lua_rawseti(L,-2,++i);
    }
    return 1;
}
bool redirected(const fs::path &p) {
    auto attr=GetFileAttributesW(p.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_REPARSE_POINT);
}
#include "save_blobs.inc"
bool save(Script &s) {
    if (!s.dirty) return true;
    const auto file=sources/".data"/(s.name+".json");
    if (redirected(file.parent_path()) || redirected(file)) return false;
    std::error_code ec;
    fs::create_directories(file.parent_path(),ec);
    if (ec || redirected(file.parent_path())) return false;
    const auto data=encode(s.store);
    const auto temp=fs::path(file.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".bbc.tmp");
    HANDLE out=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (out==INVALID_HANDLE_VALUE) return false;
    DWORD written{};
    bool ok=WriteFile(out,data.data(),DWORD(data.size()),&written,nullptr) && written==data.size();
    ok=CloseHandle(out) && ok;
    if (!ok || !MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    s.dirty=false;
    s.write_error=false;
    return true;
}
int listen(lua_State *L,const std::string &channel,int fn) {
    luaL_checktype(L,fn,LUA_TFUNCTION);
    auto &items=self(L).listeners[channel];
    static int token=0;
    if (items.size()>=512 || token==INT_MAX) luaL_error(L,"listener limit");
    items.push_back({++token,lua_ref(L,fn)});
    lua_pushinteger(L,token);return 1;
}
bool unsubscribe(Script &s,int token,bool event_only) {
    for (auto &[name,handlers]:s.listeners) {
        if (event_only && name.compare(0,6,"event/")!=0) continue;
        auto it=std::find_if(handlers.begin(),handlers.end(),[=](const auto &entry){return entry.token==token;});
        if (it==handlers.end()) continue;
        lua_unref(s.vm,it->ref);
        handlers.erase(it);
        return true;
    }
    return false;
}
int publish(lua_State *L) {
    auto &s=self(L);
    auto name=string_arg(L,1);
    auto value=lua_gettop(L)<2 ? "null" : encode(as_json(L,2));
    int count=-1;
    if (s.active) count=emit(name,value);
    else if (!name.empty() && name.size()<=topic_limit && name!="*" &&
             name.find('\0')==name.npos && value.size()<=payload_limit &&
             s.startup_events.size()<1024) {
        count=subscriber_count(name);
        s.startup_events.emplace_back(std::move(name),std::move(value));
    }
    if (count<0) {lua_pushnil(L);lua_pushstring(L,"invalid event or queue full");return 2;}
    lua_pushinteger(L,count);return 1;
}
#include "script_services.inc"
#include "filters.inc"
#include "addons.inc"
#include "motion_catalog.inc"
uint32_t hash_string(const std::string &key,bool fold=true) {
    uint32_t h=0;
    for (unsigned char c:key) {
        h+=(fold && c>='A' && c<='Z') ? c+32 : c;
        h+=h<<10;h^=h>>6;
    }
    h+=h<<3; h^=h>>11;
    return h+(h<<15);
}
#include "stock.inc"
int joaat(lua_State *L) {
    lua_pushunsigned(L,hash_string(string_arg(L,1)));return 1;
}
int bank(lua_State *L,int op) {
    uint32_t id{};
    if (lua_type(L,1)==LUA_TSTRING) {
        auto key=string_arg(L,1);
        if (key.size()>2 && key[0]=='0' && (key[1]=='X' || key[1]=='x')) {
            auto end=key.data()+key.size();
            auto parsed=std::from_chars(key.data()+2,end,id,16);
            if (parsed.ec!=std::errc{} || parsed.ptr!=end) {lua_pushboolean(L,false);return 1;}
        } else id=hash_string(key);
    } else id=luaL_checkunsigned(L,1);
    constexpr uint64_t handlers[]{0x214EBCB20C3E758FULL,0x49243ABE3D72C715ULL,0xFE4F0E7CBEA7E1B1ULL};
    uint64_t input=id;
    auto &banks=self(L).banks;
    if (op==0 && banks.count(id)) {lua_pushboolean(L,true);return 1;}
    BbcviResult result{};
    const bool ok=id && (op!=0 || banks.size()<64) && (op!=2 || banks.count(id)) &&
        vice::host.api->invoke(handlers[op],&input,1,BBCVI_RAW,&result)==BBCVI_OK;
    if (ok && op==0) banks.insert(id);
    if (ok && op==2) banks.erase(id);
    lua_pushboolean(L,ok && (op!=1 || result.words[0]));return 1;
}
int available(lua_State *L) {lua_pushboolean(L,1);return 1;}
std::pair<float,float> viewport() {
    RECT r{};
    DWORD pid=0;
    auto wnd=GetForegroundWindow();
    if (wnd && GetWindowThreadProcessId(wnd,&pid) && pid==GetCurrentProcessId() &&
        GetClientRect(wnd,&r) && r.right>0 && r.bottom>0) return {float(r.right),float(r.bottom)};
    return {1920.f,1080.f};
}
float num(lua_State *L,int idx) {return static_cast<float>(luaL_checknumber(L,idx));}
uint32_t rgba(lua_State *L,int i) {
    uint32_t color=0;
    for (int k=0;k<4;++k) color=(color<<8)|uint32_t(std::clamp(num(L,i+k),0.f,1.f)*255+0.5f);
    return color;
}
PhoneMenu phone;
#include "phone_apps.inc"
PhoneRequest phone_api() {
    static const auto service=reinterpret_cast<PhoneRequest>(
        GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_phone_v1"));
    return service && service(0,0)==1 ? service : nullptr;
}
struct Label {Script *owner;std::string text;};
std::map<uint32_t,Label> labels;
std::map<uint32_t,Script*> watches;
void put_text(uint32_t id,const std::string &text) {
    if (auto set=vice::host.api->set_label)
        set(id,text.empty()?nullptr:reinterpret_cast<const uint8_t*>(text.data()),text.size());
}
struct Contact { Script *owner{}; int id{}; };
std::array<Contact,16> contacts;
struct Call {
    Script *owner{};
    int id{},picture{-1};
    std::string name,detail;
    bool ringing{};
} call;
PhoneTone chime,ringtone;
int next_ui_id=1;
void remove_contact(Contact &c) {
    const auto slot=static_cast<uint32_t>(&c-contacts.data())+1;
    if (auto service=phone_api()) service(11,slot);
    put_text(0xbbc71500u+slot-1,{});
    c={};
}
void draw_call() {
    if (!call.owner) return;
    auto [w,h]=viewport();
    if (w<=0 || h<=0) return;
    drawRect(.038f,.11f,.234f,.081f,0x11161FF5u);
    const float icon=.059f*h/w;
    if (call.picture>=0) drawImage(call.picture,.046f,.121f,icon,.059f,1.f);
    const float x=call.picture<0 ? .049f : .055f+icon;
    auto line=[x](const std::string &label,float y,float size,uint32_t color){
        float width=getTextWidth(label.c_str(),size);
        if (width>.26f-x) size*=(.26f-x)/width;
        drawText(label.c_str(),x,y,size,color,0);
    };
    line(call.name,.12f,.024f,~0u);
    line(call.detail,.153f,.019f,0x97E9CAFFu);
}
void remove_slot(unsigned slot) {
    if (auto f=phone_api()) {f(2,slot);put_text(0xbbc70200u+slot-1,{});}
}
// Keep native feed handles on the BBC host. The script only sees a token
// private to its VM. No UI callback ever enters the Luau interpreter.
struct NoticeRequest {
    uint32_t duration_ms,buttons;
    char lines[5][256];
};
static_assert(sizeof(NoticeRequest)==1288);
using FeedService=int32_t(*)(uint32_t,uint32_t,const NoticeRequest*);
FeedService feed_api() {
    static auto service=reinterpret_cast<FeedService>(
        GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_notice_v1"));
    return service;
}
std::map<int,Script*> notifications;
void collect_notices(Script *remove=nullptr) {
    auto f=feed_api();
    if (!f) return;
    for (auto it=notifications.begin();it!=notifications.end();) {
        if (remove && it->second!=remove) {++it;continue;}
        const int result=f(remove?2:4,it->first,nullptr);
        if (remove || result==-1) it=notifications.erase(it);
        else ++it;
    }
}
int reason(lua_State *,const char *);
bool notice_line(lua_State *L,int index,char (&dst)[256]) {
    if (lua_isnoneornil(L,index)) return true;
    if (lua_type(L,index)!=LUA_TSTRING) return false;
    size_t n=0;
    auto str=lua_tolstring(L,index,&n);
    if (!str || n>255 || std::memchr(str,0,n) ||
        (n && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,str,int(n),nullptr,0))) return false;
    std::memcpy(dst,str,n);
    return true;
}
int post_notice(lua_State *L) {
    const auto f=feed_api();
    if (!f) return reason(L,"not_supported");
    const auto kind=string_arg(L,1);
    const bool modal=kind=="choice";
    if (!modal && kind!="card" && kind!="tip" && kind!="banner" && kind!="big" && kind!="toast")
        return reason(L,"not_supported");
    const double seconds=luaL_optnumber(L,5,modal?60.:6.);
    if (!std::isfinite(seconds) || seconds<=0 || seconds>300) return reason(L,"invalid_argument");
    NoticeRequest req{};
    req.duration_ms=static_cast<uint32_t>(std::ceil(seconds*1000.));
    if (!notice_line(L,2,req.lines[0]) || !notice_line(L,3,req.lines[1]) ||
        (!req.lines[0][0] && !req.lines[1][0])) return reason(L,"invalid_argument");
    if (modal) {
        if (!lua_istable(L,6)) return reason(L,"invalid_argument");
        const int count=lua_objlen(L,6);
        if (count<1 || count>3) return reason(L,"not_supported");
        req.buttons=count;
        for (int i=0;i<count;++i) {
            lua_rawgeti(L,6,i+1);
            if (lua_istable(L,-1)) {lua_getfield(L,-1,"text");lua_remove(L,-2);}
            const bool ok=notice_line(L,-1,req.lines[i+2]) && req.lines[i+2][0];
            lua_pop(L,1);
            if (!ok) return reason(L,"invalid_argument");
        }
    }
    if (notifications.size()>=32 || next_ui_id==INT_MAX) return reason(L,"capacity");
    const auto id=next_ui_id++;
    const int result=f(1,id,&req);
    if (result!=1) return reason(L,result==-2?"busy":result==-1?"invalid_argument":"unavailable");
    notifications.emplace(id,&self(L));
    static std::set<std::string> reported;
    if (reported.insert(kind).second) log("BBC native notice posted "+kind+" from "+self(L).name);
    lua_pushinteger(L,id);return 1;
}
int notice_action(lua_State *L,bool cancel) {
    const auto id=luaL_checkinteger(L,1);
    auto it=notifications.find(id);
    auto f=feed_api();
    if (!f || it==notifications.end() || it->second!=&self(L)) return reason(L,"not_found");
    const int result=f(cancel?2:3,id,nullptr);
    if (result==-1 || (cancel && result==1)) notifications.erase(it);
    if (result<0) return reason(L,result==-1?"not_found":"unavailable");
    if (cancel) lua_pushboolean(L,true);
    else if (!result) lua_pushnil(L);
    else {
        static bool reported=false;
        if (!reported) {log("BBC native notice answer delivered");reported=true;}
        lua_pushinteger(L,result);
    }
    return 1;
}
#include "pose_lua.inc"
#include "inbox.inc"
void release_ui(Script *owner) {
    pose_change(3,0,reinterpret_cast<uintptr_t>(owner),0);
    if (chime.owner==owner) chime.close();
    if (ringtone.owner==owner) ringtone.close();
    if (owner->extension.card) alertClose(owner->extension.card);
    inbox.remove(owner);
    screen::release(owner);
    shops::erase(owner);
    sidebar_release(owner);
    release_settings(owner);
    timings.erase(owner);
    filtering.remove(owner);
    for (uint64_t dict:owner->animation_dicts)
        vice::host.api->invoke(0xAC5CC2B9B89CEBAFULL,&dict,1,BBCVI_RAW,nullptr);
    owner->animation_dicts.clear();
    for (auto id:owner->canvases) vice::canvas_delete(owner,id);
    for (auto id:owner->pictures) releaseTexture(id);
    for (auto id:owner->prompts) hudPromptDelete(id);
    for (auto id:owner->pages) alertClose(id);
    for (auto id:owner->subtitles) hudSubtitleClear(id);
    for (auto id:owner->sounds) audioStop(id);
    for(auto id:owner->stations)radioStationRemove(id);
    collect_notices(owner);
    for (uint64_t id:owner->banks)
        vice::host.api->invoke(0xFE4F0E7CBEA7E1B1ULL,&id,1,BBCVI_RAW,nullptr);
    owner->banks.clear();
    for (auto &entry:phone.apps) if (entry.owner==owner) remove_slot(entry.slot);
    phone.forget(owner);
    if (overlay.owner==owner) overlay={};
    for (auto &c:contacts) if (c.owner==owner) remove_contact(c);
    if (call.owner==owner) call={};
    for (auto it=labels.begin();it!=labels.end();) {
        if (it->second.owner==owner) {put_text(it->first,{});it=labels.erase(it);}
        else ++it;
    }
    for (auto it=watches.begin();it!=watches.end();) {
        if (it->second!=owner) {++it;continue;}
        if (auto f=phone_api()) f(6,it->first);
        it=watches.erase(it);
    }
}
int set_text(lua_State *L,bool generated) {
    static uint32_t seq=0xbbe00000u;
    const auto id=generated ? ++seq : luaL_checkunsigned(L,1);
    auto text=string_arg(L,generated?1:2);
    if (!vice::host.api->set_label) {lua_pushnil(L);return 1;}
    auto it=labels.find(id);
    if (!id || text.empty() || text.size()>255 || text.find(char(0))!=text.npos ||
        (it!=labels.end() ? it->second.owner!=&self(L) : labels.size()>=256)) {
        lua_pushnil(L);return 1;
    }
    labels[id]={&self(L),text};
    put_text(id,text);
    if (generated) lua_pushunsigned(L,id);else lua_pushboolean(L,true);
    return 1;
}
int release_text(lua_State *L) {
    auto it=labels.find(luaL_checkunsigned(L,1));
    bool owned=it!=labels.end() && it->second.owner==&self(L);
    if (owned) {put_text(it->first,{});labels.erase(it);}
    lua_pushboolean(L,owned);return 1;
}
bool phone_out() {
    BbcviResult ped{},task{},mode{};
    const auto &api=*vice::host.api;
    if (api.invoke(BBCVI_PLAYER_PED_ID,nullptr,0,0,&ped)!=BBCVI_OK || !(ped.words[0]|ped.words[1]))
        return false;
    uint64_t args[]{ped.words[0],ped.words[1],0};
    if (api.invoke(0xA0567FFC02A30D36ULL,args,2,BBCVI_RAW,&mode)!=BBCVI_OK ||
        api.invoke(0x7D0DA88AD501AD08ULL,args,3,BBCVI_RAW,&task)!=BBCVI_OK) return false;
    const auto state=static_cast<int32_t>(mode.words[0]);
    return state==9 || (task.words[0] && (state>=0 || phone.visible));
}
void shortcut_frame() {
    bool layer=vice::phone_layer(false,0,0,0,0);
    if (layer || screen_requested.load()) open_state.store(phone_out());
    if (layer && open_state.load()) vice::phone_layer(true,calibrated[0],calibrated[1],calibrated[2],calibrated[3]);
    bool openInbox=false;
    if (auto f=tile_api()) {
        auto generation=f(4,0,0);
        if (generation>=0) {
            phone.last_generation=unsigned(generation);
            uint32_t focus=f(6,0,0);
            if (focus) {
                uint32_t item=f(7,0,0);
                if(inbox.native && focus==Inbox::iconId)openInbox=true;
                else emit("phone_select",Json{{"focused",focus},{"item",item},{"home",true}}.dump());
            }
        }
    }
    if (phone.apps.empty() && !inbox.native) {phone.advance(false,0,false);return;}
    unsigned slot=(key_down('O') || key_down(0xC6) || (key_down(0xC8) && key_down(0xCE))) ? 1 : 0;
    for (unsigned i=1;i<=phone.apps.size();++i) if (key_down('0'+i)) slot=i;
    const int selected=phone.advance(phone_out(),slot,key_down(0xC4) || key_down(VK_BACK));
    if(openInbox){phone.focused=inbox.app;phone.active=phone.visible=true;inbox.position=0;}
    if (selected) log("Phone shortcut selected "+std::to_string(selected));
    auto service=phone_api();
    if (service) for (auto &app:phone.apps) {
        if (service(3,app.slot)==1 && !app.locked) {
            phone.focused=app.id;
            app.pending=phone.active=phone.visible=true;
            log("Native phone app selected "+std::to_string(app.id));
        }
    }
    if(!overlay.owner && !layer)inbox.draw();
    if (!phone.visible || phone.active || overlay.owner || layer) return;
    auto [w,h]=viewport();
    float y=.20f;
    unsigned row=0;
    for (const auto &entry:phone.apps) {
        ++row;
        if (entry.locked || (service && service(7,entry.slot)==1)) continue;
        const std::string title=std::to_string(row)+(row==1?" / O / Y    ":"    ")+entry.label;
        drawRect(.025f,y,.22f,.049f,0x11161FF0u);
        if (entry.icon>=0) drawImage(entry.icon,.029f,y+.005f,.039f*h/w,.039f,1.f);
        drawText(title.c_str(),.033f+.042f*h/w,y+.012f,.021f,~0u,0);
        y+=.054f;
    }
}
int reason(lua_State *L,const char *message) {
    lua_pushnil(L);lua_pushstring(L,message);return 2;
}
int picture_load(lua_State *L) {
    try {
        const auto name=string_arg(L,1);
        auto p=fs::u8path(name);
        if (p.empty() || p.has_root_path() || name.find(':')!=name.npos || name.find('\0')!=name.npos)
            return reason(L,"invalid_path");
        auto file=sources;
        for (const auto &component:p) {
            if (component=="..") return reason(L,"invalid_path");
            file/=component;
            if (fs::is_symlink(file)) return reason(L,"invalid_path");
        }
        const auto ext=file.extension();
        if (ext!=".png" && ext!=".jpg" && ext!=".bmp" && ext!=".jpeg") return reason(L,"unsupported_format");
        const int id=createTexture(file.u8string().c_str());
        if (id<0) return reason(L,"not_found");
        auto &loaded=self(L).pictures;
        if(loaded.size()>=64 && !loaded.count(id))return reason(L,"out_of_memory");
        loaded.insert(id);
        lua_pushinteger(L,id);return 1;
    } catch (...) {return reason(L,"invalid_path");}
}
int add_contact(lua_State *L) {
    auto service=phone_api();
    if (!service || !vice::host.api->set_label) return reason(L,"not_supported");
    auto name=string_arg(L,1);
    if (name.empty() || name.size()>255 || name.find('\0')!=name.npos) return reason(L,"invalid_argument");
    if (next_ui_id==INT_MAX) return reason(L,"capacity");
    for (uint32_t i=0;i<contacts.size();++i) if (!contacts[i].owner) {
        auto key=static_cast<uint32_t>(service(10,i+1));
        if (key!=0xbbc71500u+i) continue;
        contacts[i]={&self(L),next_ui_id++};
        put_text(key,name);
        lua_pushinteger(L,contacts[i].id);
        return 1;
    }
    return reason(L,"capacity");
}
int find_contact(lua_State *L,bool remove) {
    int id=luaL_checkinteger(L,1);
    for (uint32_t i=0;i<contacts.size();++i) {
        auto &c=contacts[i];
        if (c.owner!=&self(L) || id!=c.id) continue;
        if (remove) {remove_contact(c);lua_pushboolean(L,true);return 1;}
        auto f=phone_api();
        int status=f?f(12,i+1):-1;
        if (status<0) {remove_contact(c);return reason(L,"not_found");}
        if (status>0) lua_pushinteger(L,id);
        else lua_pushnil(L);
        return 1;
    }
    return reason(L,"not_found");
}
int call_card(lua_State *L,bool update) {
    auto owner=&self(L);
    if (update) {
        auto id=luaL_checkinteger(L,1);
        if (owner!=call.owner || call.id!=id) return reason(L,"not_found");
    } else {
        if (call.owner) return reason(L,"busy");
        if (next_ui_id==INT_MAX) return reason(L,"capacity");
    }
    auto name=update && lua_isnoneornil(L,2) ? call.name : string_arg(L,update?2:1);
    auto detail=lua_isnoneornil(L,update?3:2) ? (update?call.detail:std::string{}) : string_arg(L,update?3:2);
    auto icon=luaL_optinteger(L,update?4:3,update?call.picture:-1);
    if (name.empty() || name.size()>255 || detail.size()>255) return reason(L,"invalid_argument");
    const int state_index=update?5:4;
    const bool ringing=lua_isnoneornil(L,state_index) ? (!update || call.ringing)
        : string_arg(L,state_index)=="ringing";
    call={owner,update?call.id:next_ui_id++,icon,std::move(name),std::move(detail),ringing};
    if (!ringing) ringtone.close();
    if (update) lua_pushboolean(L,true);
    else lua_pushinteger(L,call.id);
    return 1;
}
int bitmap_rgba(lua_State *L);
void failure(Script &s);
void option_changed(int id,void *context) {
    auto &s=*static_cast<Script*>(context);
    auto it=s.options.find(id);
    auto state=option_read(&s,id);
    if (!s.active || it==s.options.end() || state<0) return;
    s.executing=true;
    s.deadline=GetTickCount64()+100;
    lua_getref(s.vm,it->second);
    lua_pushboolean(s.vm,state);
    if (lua_pcall(s.vm,1,0,0)) failure(s);
    s.executing=false;
}
void remove_option(Script &s,int id) {
    if (s.options.count(id)) {lua_unref(s.vm,s.options[id]);s.options.erase(id);}
    s.option_sections.erase(id);
}
void extension_open(int,void *ptr) {
    auto &s=*static_cast<Script*>(ptr);
    auto &m=s.extension;
    if (!s.active || m.groups.empty()) return;
    if (m.card) alertClose(m.card);
    m.card=alertOpen(m.title().c_str(),"Script controls",m.labels().c_str());
}
int extension_sync(lua_State *L) {
    auto &s=self(L);
    auto &old=s.extension;
    auto input=string_arg(L,1);
    Extensions fresh;
    if (!fresh.parse(input)) {lua_pushboolean(L,false);return 1;}
    size_t total=input.size();
    for (auto &other:scripts) if (other->name!=s.name) {
        total+=other->extension.bytes;
        for (auto &a:other->extension.pages) for (auto &b:fresh.pages)
            if (a.id==b.id) {lua_pushboolean(L,false);return 1;}
    }
    if (total>32768) {lua_pushboolean(L,false);return 1;}
    if (old.card) alertClose(old.card);
    if (old.row && fresh.groups.empty()) sidebar_remove(&s,old.row);
    else fresh.row=old.row;
    fresh.sequence=old.sequence;
    fresh.command=std::move(old.command);
    old=std::move(fresh);
    lua_pushboolean(L,true);return 1;
}
void extension_tick(Script &s) {
    auto &m=s.extension;
    if (!m.groups.empty() && !m.row) {
        auto title=Extensions::short_label(m.pages[m.groups[0].section].title,120);
        m.row=sidebar_add(&s,title.c_str(),"",extension_open,&s);
        if (!m.row) {
            log("No pause row for extension "+s.name);
            m.row=-1;
        }
    }
    if (!m.card) return;
    auto answer=alertPoll(m.card);
    if (!answer) return;
    if (m.select(answer,GetCurrentProcessId())) extension_open(m.row,&s);
    else {alertClose(m.card);m.card=0;}
}
bool picture_key(lua_State *L,int pos,uint64_t& result){
    if(lua_isnoneornil(L,pos)){result=0;return true;}
    if(lua_type(L,pos)==LUA_TNUMBER){
        auto n=lua_tonumber(L,pos);
        if(!(n>=0 && n<9007199254740992.0 && n==std::floor(n)))return false;
        result=uint64_t(n);return true;
    }
    if(lua_type(L,pos)!=LUA_TSTRING)return false;
    auto text=string_arg(L,pos);
    auto hex=text.size()>2 && text[0]=='0' && (text[1]=='x' || text[1]=='X');
    auto end=text.data()+text.size();
    auto r=std::from_chars(text.data()+(hex?2:0),end,result,hex?16:10);
    return r.ec==std::errc() && r.ptr==end;
}
#include "shop_lua.inc"
#include "map_lua.inc"
void game_ui(lua_State *L) {
    lua_newtable(L);
    lua_newtable(L);
    bind(L,"station_add",[](lua_State *l){
        uint64_t picture{};
        auto name=string_arg(l,1);
        if(name.empty() || name.size()>127 || name.find('\0')!=name.npos || !picture_key(l,2,picture))
            return saveFailure(l,"invalid_arg");
        auto key=radioStationAdd(name.c_str(),name.c_str(),nullptr);
        if(!key)return saveFailure(l,"unavailable");
        if(picture && !radioStationIcon(key,picture)){radioStationRemove(key);return saveFailure(l,"invalid_arg");}
        self(l).stations.insert(key);lua_pushunsigned(l,key);return 1;
    });
    bind(L,"station_remove",[](lua_State *l){
        auto id=luaL_checkunsigned(l,1);
        if(!self(l).stations.count(id) || !radioStationRemove(id))return saveFailure(l,"not_found");
        self(l).stations.erase(id);lua_pushboolean(l,true);return 1;
    });
    bind(L,"tile_set",[](lua_State *l){
        uint64_t picture{};
        auto id=luaL_checkunsigned(l,1);
        if(!self(l).stations.count(id) || !picture_key(l,2,picture) || !radioStationIcon(id,picture))
            return saveFailure(l,"not_found");
        lua_pushboolean(l,true);return 1;
    });
    lua_setfield(L,-2,"radio");
    bind(L,"game_atlas",[](lua_State *l){
        int texture{},w{},h{};float em{};
        if (gameAtlas(&texture,&w,&h,&em)!=1) return reason(l,"unavailable");
        Json fonts=Json::array();
        const char *aliases[]={"plain","heavy","bold","light"};
        for (int i=0;i<int(std::size(aliases));++i) {
            char font[64]{};
            float up{},down{};
            if (!gameAtlasFont(i,font,sizeof font,&up,&down)) break;
            Json points=Json::array();
            for (unsigned code=32;code<256;++code) {
                vice::Glyph g{};
                if (!gameAtlasGlyph(font,code,&g)) continue;
                for (auto value:{code,unsigned(g.x),unsigned(g.y),unsigned(g.w),unsigned(g.h)}) points.push_back(value);
                points.push_back(-g.origin_x);points.push_back(g.advance);
            }
            fonts.push_back({{"face",aliases[i]},{"size",em},{"line",up+down},{"ascent",up},{"descent",down},
                {"pad",2},{"cap_top",up-em*.72f},{"cap",em*.72f},{"glyphs",std::move(points)}});
        }
        Json icons=Json::object();
        for(int i=0;;++i){
            char key[80];vice::Glyph icon{};
            if(!gameAtlasIconName(i,key,sizeof key))break;
            if(gameAtlasIcon(key,&icon))icons[key]={icon.x,icon.y,icon.w,icon.h};
        }
        push_json(l,{{"key",std::to_string(texture)},{"name","bbc_windows_font"},{"hash",hash_string("bbc_windows_font",true)},
            {"width",w},{"height",h},{"fonts",std::move(fonts)},{"icons",std::move(icons)},{"shapes",Json::object()}});
        return 1;
    });
    bind(L,"save_get",[](lua_State *l){return saveOp(l,0);});
    bind(L,"save_set",[](lua_State *l){return saveOp(l,1);});
    bind(L,"save_reset",[](lua_State *l){return saveOp(l,2);});
    bind(L,"mission_flag",[](lua_State *l){
        bool on{};
        if (!mission_state(vice::host,on)) return reason(l,"unavailable");
        lua_pushboolean(l,on);return 1;
    });
    bind(L,"available",available);
    bind(L,"status",[](lua_State *l){lua_pushstring(l,phone_api()?"BBC native phone service":"BBC overlay phone shortcuts");return 1;});
    if (feed_api()) {
        bind(L,"notice",post_notice);
        bind(L,"hud_poll",[](lua_State *l){return notice_action(l,false);});
        bind(L,"cancel",[](lua_State *l){return notice_action(l,true);});
    }
    mapApi(L);
    mediaApi(L);
    bind(L,"picture_load",picture_load);
    bind(L,"picture_rgba",bitmap_rgba);
    bind(L,"picture_release",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        if (!self(l).pictures.erase(id)) return reason(l,"not_found");
        inbox.remove(&self(l),id);
        screen::freePicture(&self(l),id);
        releaseTexture(id);lua_pushboolean(l,true);return 1;
    });
    bind(L,"phone_contact_add",add_contact);
    bind(L,"phone_contact_poll",[](lua_State *l){return find_contact(l,false);});
    bind(L,"phone_contact_remove",[](lua_State *l){return find_contact(l,true);});
    bind(L,"text_key",[](lua_State *l){return set_text(l,true);});
    bind(L,"text_key_release",release_text);
    bind(L,"text_override",[](lua_State *l){return set_text(l,false);});
    bind(L,"prompt",[](lua_State *l){
        auto id=hudPrompt(luaL_checkstring(l,1));
        if (!id) return reason(l,"unavailable");
        self(l).prompts.insert(id);lua_pushinteger(l,id);return 1;
    });
    bind(L,"prompt_pressed",[](lua_State *l){
        auto id=luaL_checkinteger(l,1);
        if (!self(l).prompts.count(id)) return reason(l,"not_found");
        lua_pushboolean(l,hudPromptPressed(id));return 1;
    });
    bind(L,"prompt_hide",[](lua_State *l){
        auto id=luaL_checkinteger(l,1);
        if (!self(l).prompts.erase(id)) return reason(l,"not_found");
        hudPromptDelete(id);lua_pushboolean(l,true);return 1;
    });
    bind(L,"_page",[](lua_State *l){
        int id=alertOpen(luaL_checkstring(l,1),luaL_checkstring(l,2),luaL_optstring(l,3,nullptr));
        if (!id) return reason(l,"unavailable");
        self(l).pages.insert(id);lua_pushinteger(l,id);return 1;
    });
    bind(L,"_update",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        if (!self(l).pages.count(id)) return reason(l,"not_found");
        lua_pushboolean(l,alertUpdate(id,luaL_optstring(l,2,nullptr),luaL_checkstring(l,3),luaL_optstring(l,4,nullptr)));
        return 1;
    });
    bind(L,"page_poll",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        if (!self(l).pages.count(id)) return reason(l,"not_found");
        int n=alertPoll(id);
        if (n<0) {self(l).pages.erase(id);return reason(l,"not_found");}
        if (!n) lua_pushnil(l);else lua_pushinteger(l,n);
        return 1;
    });
    bind(L,"page_close",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        if (!self(l).pages.erase(id)) return reason(l,"not_found");
        lua_pushboolean(l,alertClose(id));return 1;
    });
    bind(L,"text_clear",release_text);
    lua_newtable(L);
    bind(L,"call_show",[](lua_State *l){return call_card(l,false);});
    bind(L,"_call_id",[](lua_State *l){lua_pushinteger(l,call.owner==&self(l)?call.id:0);return 1;});
    bind(L,"contact_clear",[](lua_State *l){
        for (auto &c:contacts) if (c.owner==&self(l)) remove_contact(c);
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"call_update",[](lua_State *l){return call_card(l,true);});
    bind(L,"call_end",[](lua_State *l){
        auto id=luaL_optinteger(l,1,call.id);
        if (call.owner!=&self(l) || call.id!=id) return reason(l,"not_found");
        ringtone.close();call={};lua_pushboolean(l,true);return 1;
    });
    bind(L,"is_open",[](lua_State *l){
        lua_pushboolean(l,phone.apps.empty() ? (vice::host.current() && phone_out()) : phone.visible);
        return 1;
    });
    bind(L,"select_watch",[](lua_State *l) {
        auto f=phone_api();
        if (!f) return reason(l,"not_supported");
        const auto id=luaL_checkunsigned(l,1);
        const bool enable=lua_toboolean(l,2)!=0;
        if (!id) return reason(l,"invalid_argument");
        auto &owner=self(l);
        auto it=watches.find(id);
        if (it!=watches.end() && it->second!=&owner) {
            if (owner.active || it->second->name!=owner.name) return reason(l,"busy");
            // Stage a same-script transfer without draining the old VM's input.
            if (enable) owner.transferred_watches.insert(id);
            else owner.transferred_watches.erase(id);
            lua_pushboolean(l,true);return 1;
        }
        if (it==watches.end()) {
            if (!enable) return reason(l,"not_found");
            // Old hosts have a single slot. Never silently replace its owner.
            const auto limit=std::clamp(f(8,0),1,16);
            if (watches.size()>=size_t(limit)) return reason(l,"busy");
        }
        if (f(enable?4:6,id)<0) return reason(l,"not_found");
        if (enable) watches[id]=&owner;
        else watches.erase(it);
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"select_poll",[](lua_State *l) {
        auto f=phone_api();
        const auto id=luaL_checkunsigned(l,1);
        auto &owner=self(l);
        if (owner.transferred_watches.count(id)) {lua_pushinteger(l,0);return 1;}
        auto it=watches.find(id);
        if (!f || it==watches.end() || it->second!=&owner) return reason(l,"not_found");
        auto count=f(5,id);
        if (count<0) return reason(l,"not_found");
        lua_pushinteger(l,count);return 1;
    });
    phone_bind(L);
    bind(L,"_inbox",inboxRequest);
    phoneFields(L);
    bind(L,"app_add",[](lua_State *l){
        auto name=string_arg(l,1),label=lua_isnoneornil(l,2)?name:string_arg(l,2);
        if (name.size()>128 || label.size()>128) return reason(l,"invalid_argument");
        const int id=phone.add(&self(l),name,label,luaL_optinteger(l,3,-1),reserved_tiles());
        if (!id) return reason(l,"unavailable");
        if (auto f=phone_api()) for (auto &entry:phone.apps) if (entry.id==id) {
            if (entry.locked) break;
            const uint32_t key=uint32_t(f(1,entry.slot));
            if (key!=UINT32_MAX) put_text(key,entry.label);
        }
        lua_pushinteger(l,id);return 1;
    });
    bind(L,"app_poll",[](lua_State *l){
        const int selected=phone.poll(&self(l),luaL_checkinteger(l,1));
        if (selected<0) return reason(l,"not_found");
        if (selected) lua_pushinteger(l,selected); else lua_pushnil(l);
        return 1;
    });
    bind(L,"app_remove",[](lua_State *l){
        const int id=luaL_checkinteger(l,1);
        for (auto &e:phone.apps) if (e.owner==&self(l) && e.id==id) remove_slot(e.slot);
        lua_pushboolean(l,phone.poll(&self(l),id,true)>0);return 1;
    });
    lua_setfield(L,-2,"phone");
    lua_newtable(L);
    bind(L,"row_add",[](lua_State *l){
        const char *label=luaL_checkstring(l,1);
        auto id=sidebar_add(&self(l),label,label,nullptr,nullptr);
        if (!id) return reason(l,"unavailable");
        lua_pushinteger(l,id);return 1;
    });
    bind(L,"row_remove",[](lua_State *l){
        lua_pushboolean(l,sidebar_remove(&self(l),luaL_checkinteger(l,1)));return 1;
    });
    lua_setfield(L,-2,"pause");
    lua_newtable(L);
    bind(L,"section_add",[](lua_State *l){
        int id=section_add(&self(l),luaL_checkstring(l,1));
        if (!id) return reason(l,"unavailable");
        lua_pushinteger(l,id);return 1;
    });
    bind(L,"section_remove",[](lua_State *l){
        auto &s=self(l);
        int group=luaL_checkinteger(l,1);
        bool ok=section_remove(&s,group);
        if (ok) for (auto it=s.option_sections.begin();it!=s.option_sections.end();) {
            auto item=it++;
            if (item->second==group) remove_option(s,item->first);
        }
        lua_pushboolean(l,ok);return 1;
    });
    bind(L,"row_add",[](lua_State *l){
        auto &s=self(l);
        auto group=luaL_checkinteger(l,1);
        auto name=luaL_checkstring(l,2);
        if (!lua_isnoneornil(l,3) && (lua_isnumber(l,3) ? lua_tonumber(l,3)!=0 : string_arg(l,3)!="bool"))
            return reason(l,"not_supported");
        if (!lua_isnoneornil(l,5)) luaL_checktype(l,5,LUA_TFUNCTION);
        bool on=lua_isnumber(l,4) ? lua_tonumber(l,4)!=0 : lua_toboolean(l,4)!=0;
        int id=option_add(&s,group,name,on,option_changed,&s);
        if (!id) return reason(l,"unavailable");
        if (lua_isfunction(l,5)) s.options[id]=lua_ref(l,5);
        s.option_sections[id]=group;
        lua_pushinteger(l,id);return 1;
    });
    bind(L,"row_remove",[](lua_State *l){
        auto &s=self(l);int id=luaL_checkinteger(l,1);
        auto ok=option_remove(&s,id);
        if (ok) remove_option(s,id);
        lua_pushboolean(l,ok);return 1;
    });
    lua_setfield(L,-2,"settings");
    lua_setfield(L,-2,"gameui");
}
#include "script_graphics.inc"
bool globals(lua_State *L) {
    lua_pushcfunction(L,require_module,"require");lua_setglobal(L,"require");
    lua_newtable(L);
    bind(L,"log",[](lua_State *l){log(string_arg(l,1));return 0;});
    bind(L,"joaat",joaat);
    bind(L,"joaat_lit",[](lua_State *l){lua_pushunsigned(l,hash_string(string_arg(l,1),false));return 1;});
    service_api(L);
    filter_api(L);
    bind_weapons(L);
    bind_shops(L);
    lua_newtable(L);
    bind(L,"sync",extension_sync);
    bind(L,"poll_cmd",[](lua_State *l){
        auto &cmd=self(l).extension.command;
        if (cmd.empty()) lua_pushnil(l);else lua_pushlstring(l,cmd.data(),cmd.size());
        return 1;
    });
    lua_setfield(L,-2,"menu");
    addons_api(L);
    bind(L,"_motion_directory",motion_list);
    bind(L,"_animation_hold",[](lua_State *l){
        auto &keys=self(l).animation_dicts;
        auto key=luaL_checkunsigned(l,1);
        if (lua_toboolean(l,2)) keys.insert(key);
        else keys.erase(key);
        return 0;
    });
    bind(L,"on_tick",[](lua_State *l){return listen(l,"tick",1);});
    bind(L,"on_unload",[](lua_State *l){return listen(l,"unload",1);});
    lua_newtable(L);
    bind(L,"get",store_get);bind(L,"set",store_set);
    bind(L,"remove",store_remove);bind(L,"keys",store_keys);
    bind(L,"clear",[](lua_State *l){lua_pushboolean(l,write_storage(self(l),Json::object()));return 1;});
    lua_setfield(L,-2,"storage");
    lua_newtable(L);
    bind(L,"is_key_down",[](lua_State *l){lua_pushboolean(l,script_key(luaL_checkunsigned(l,1)));return 1;});
    lua_setfield(L,-2,"input");
    lua_newtable(L);
    bind(L,"on",[](lua_State *l){
        auto name=string_arg(l,1);
        if (name.empty() || name.size()>topic_limit || name.find('\0')!=name.npos)
            return reason(l,"invalid_argument");
        return listen(l,"event/"+name,2);
    });
    bind(L,"off",[](lua_State *l){
        lua_pushboolean(l,unsubscribe(self(l),luaL_checkinteger(l,1),true));return 1;
    });
    bind(L,"emit",publish);
    lua_setfield(L,-2,"events");
    lua_newtable(L);
    bind(L,"available",available);
    bind(L,"call",native_lua);bind(L,"resolve",resolve_lua);
    bind(L,"interface_call",[](lua_State *l) {
        auto hash=resolve_interface(luaL_checkunsigned(l,1),luaL_checkunsigned(l,2));
        if (!hash) return reason(l,"not_found");
        char name[20]="0x";
        auto end=std::to_chars(name+2,name+sizeof(name),hash,16);
        lua_pushlstring(l,name,end.ptr-name);
        lua_replace(l,2);
        lua_remove(l,1);
        return native_lua(l);
    });
    bind(L,"handle_valid",[](lua_State *l){
        bool ok=false;
        if (lua_type(l,1)==LUA_TSTRING && lua_objlen(l,1)==16)
            ok=string_arg(l,1).find_first_not_of('\0')!=std::string::npos;
        lua_pushboolean(l,ok);return 1;
    });
    lua_setfield(L,-2,"native");
    lua_newtable(L);
    bind(L,"available",available);
    bind(L,"_list_cursor",[](lua_State *l){
        if (lua_gettop(l)) self(l).list_cursor=std::clamp(luaL_checkinteger(l,1),0,256);
        lua_pushinteger(l,self(l).list_cursor);
        return 1;
    });
    bind(L,"on_hud",[](lua_State *l){return listen(l,"hud",1);});
    bind(L,"viewport_size",[](lua_State *l){auto [w,h]=viewport();lua_pushnumber(l,w);lua_pushnumber(l,h);return 2;});
    bind(L,"draw_game_atlas",[](lua_State *l){
        auto [w,h]=viewport();
        auto x=num(l,1),y=num(l,2),dx=num(l,3),dy=num(l,4);
        auto u=num(l,5),v=num(l,6),right=num(l,7),bottom=num(l,8);
        uint32_t tint{};
        for (int i=9;i<=12;++i) {
            auto n=luaL_optnumber(l,i,1.);
            if (!std::isfinite(n)) return reason(l,"invalid_argument");
            tint=tint<<8|uint32_t(std::clamp(n,0.,1.)*255+.5);
        }
        int id{},a{},b{};
        bool ok=dx>0 && dy>0 && u>=0 && v>=0 && right<=1 && bottom<=1 && right>u && bottom>v &&
            gameAtlas(&id,&a,&b,nullptr)==1;
        if (ok) vice::atlas_region(id,u*a,v*b,(right-u)*a,(bottom-v)*b,x/w,y/h,dx/w,dy/h,tint,0);
        lua_pushboolean(l,ok);return 1;
    });
    bind(L,"draw_rect",[](lua_State *l){
        auto [w,h]=viewport();drawRect(num(l,1)/w,num(l,2)/h,num(l,3)/w,num(l,4)/h,rgba(l,5));return 0;
    });
    bind(L,"draw_text",[](lua_State *l){
        auto [w,h]=viewport();drawText(luaL_checkstring(l,3),num(l,1)/w,num(l,2)/h,16.f/h,rgba(l,4),0);return 0;
    });
    bind(L,"measure_text",[](lua_State *l){
        auto [w,h]=viewport(); const char *s=luaL_checkstring(l,1);
        float size=w*getTextWidth(s,16.f/h);
        lua_pushnumber(l,size>0?size:8.f*float(std::strlen(s)));lua_pushnumber(l,16);return 2;
    });
    bind(L,"draw_line",[](lua_State *l){
        auto [w,h]=viewport();drawLine(num(l,1)/w,num(l,2)/h,num(l,3)/w,num(l,4)/h,
            float(luaL_optnumber(l,9,1))/h,rgba(l,5));return 0;
    });
    graphics_api(L);
    lua_setfield(L,-2,"ui");
    lua_newtable(L);
    bind(L,"bank_register",[](lua_State *l){return bank(l,0);});
    bind(L,"bank_loaded",[](lua_State *l){return bank(l,1);});
    bind(L,"bank_unregister",[](lua_State *l){return bank(l,2);});
    bind(L,"_start",[](lua_State *l){
        auto &s=self(l);
        if (!vice::host.image || s.sounds.size()>=32) return 0;
        auto name=string_arg(l,1);
        try {
            auto path=fs::u8path(name);
            if (name.find(':')!=name.npos || name.find('\0')!=name.npos || path.has_root_path() ||
                (path.extension()!=L".wav" && path.extension()!=L".opus")) return 0;
            auto file=sources;
            for (auto &component:path) {
                if (component=="..") return 0;
                file/=component;
                if (redirected(file)) return 0;
            }
            if (!fs::is_regular_file(file) || fs::file_size(file)>16*1024*1024) return 0;
            auto id=audioPlay(file.c_str(),0,lua_toboolean(l,2));
            if (!id) return 0;
            s.sounds.insert(id);lua_pushinteger(l,id);return 1;
        } catch (...) {return 0;}
    });
    bind(L,"_rate",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        if(self(l).sounds.count(id)) bbc_pitch_channel(id,num(l,2));
        return 0;
    });
    bind(L,"_mix",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        float gain=num(l,2),pan=num(l,3);
        if (self(l).sounds.count(id) && std::isfinite(gain) && std::isfinite(pan)) bbc_mix_channel(id,gain,pan);
        return 0;
    });
    bind(L,"playing",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        auto &sounds=self(l).sounds;
        bool alive=sounds.count(id) && audioPlaying(id)==1;
        if (!alive) sounds.erase(id);
        lua_pushboolean(l,alive);return 1;
    });
    bind(L,"_stop",[](lua_State *l){
        int id=luaL_checkinteger(l,1);
        lua_pushboolean(l,self(l).sounds.erase(id) && audioPlaying(id)==1 && audioStop(id));return 1;
    });
    bind(L,"play",[](lua_State *l) {
        if (!vice::host.image) {lua_pushnil(l);return 1;}
        auto path=fs::u8path(string_arg(l,1));
        if (path.has_root_path() || path.extension()!=L".wav" ||
            std::find(path.begin(),path.end(),fs::path(".."))!=path.end()) {lua_pushnil(l);return 1;}
        const auto started=GetTickCount64();
        const auto played=PlaySoundW((sources/path).c_str(),nullptr,SND_FILENAME|SND_ASYNC|SND_NODEFAULT);
        account_native_delay(l,started,"audio.play");
        lua_pushboolean(l,played);return 1;
    });
    lua_setfield(L,-2,"audio");
    lua_newtable(L);
    bind(L,"show",[](lua_State *l){
        int ms=luaL_optinteger(l,2,4000);
        auto id=hudSubtitle(luaL_checkstring(l,1),ms<=0?4000:std::min(ms,30000));
        if (!id) return reason(l,"unavailable");
        auto &ids=self(l).subtitles;
        if (ids.size()>=128) ids.erase(ids.begin());
        ids.insert(id);lua_pushunsigned(l,id);return 1;
    });
    bind(L,"clear",[](lua_State *l){
        auto &ids=self(l).subtitles;
        auto id=luaL_optunsigned(l,1,0);
        if (!id && !ids.empty()) id=*ids.rbegin();
        lua_pushboolean(l,ids.erase(id)>0 && hudSubtitleClear(id));return 1;
    });
    lua_setfield(L,-2,"subtitle");
    lua_newtable(L);
    bind(L,"read",read_script_bytes);
    bind(L,"read_string",read_script_string);
    lua_setfield(L,-2,"memory");
    game_ui(L);
    bind(L,"_pose",change_pose);
    lua_setglobal(L,"vise");
    static const auto bytecode=[]{
        const auto library=std::string(
#include "standard.inc"
#include "communications.inc"
#include "population.inc"
#include "motion.inc"
#include "pose.inc"
        )+std::string(
#include "story.inc"
        )+std::string(
#include "campaign.inc"
        );
        size_t n{};
        auto code=luau_compile(library.data(),library.size(),nullptr,&n);
        std::string bytes(code?code:"",code?n:0);
        std::free(code);
        return bytes;
    }();
    return !luau_load(L,"=BBCVIHook",bytecode.data(),bytecode.size(),0) && !lua_pcall(L,0,0,0);
}
void failure(Script &s) {
    auto error=lua_tostring(s.vm,-1);
    log(s.name+" "+(error?error:"script error"));
    lua_pop(s.vm,1);
}
void dispatch(Script &s,const std::string &channel,const Json *payload=nullptr) {
    if (!s.active) return;
    auto it=s.listeners.find(channel);
    if (it==s.listeners.end()) return;
    auto fns=it->second;
    if (channel=="unload") std::reverse(fns.begin(),fns.end());
    for (auto [token,ref]:fns) {
        // A previous listener may have just removed this one and reused its VM reference.
        if (std::none_of(it->second.begin(),it->second.end(),[=](const auto &h){return h.token==token;})) continue;
        auto L=s.vm;
        s.deadline=GetTickCount64()+100;
        s.nativeAllowance=channel=="tick"?400:0;
        lua_getref(L,ref);
        if (payload) push_json(L,*payload);
        s.executing=true;
        int error=lua_pcall(L,payload?1:0,0,0);
        s.executing=false;
        s.nativeAllowance=0;
        while (s.clips) {--s.clips;vice::pop_clip();}
        if (error) {
            failure(s);
            unsubscribe(s,token,false);
        }
    }
}
void stop_script(Script &script,const char *why="reload") {
    const Json reason=why;
    dispatch(script,"unload",&reason);
    script.active=false;
    release_ui(&script);
}
void launch(const fs::path &path) {
    auto script=std::make_unique<Script>();
    script->name=path.stem().u8string();
    if (!leaf(script->name)) {log("Unsupported script filename "+script->name);return;}
    auto prior=std::find_if(scripts.begin(),scripts.end(),[&](const auto &s){return s->name==script->name;});
    if (prior!=scripts.end() && !save(**prior)) {log("Keeping running script, pending storage "+script->name);return;}
    auto L=script->vm=luaL_newstate();
    if (!L) return;
    lua_callbacks(L)->userdata=script.get();
    lua_callbacks(L)->interrupt=interrupt;
    const auto config=sources/".data"/(script->name+".json");
    std::error_code ec;
    if (redirected(config.parent_path()) || redirected(config) || fs::exists(config,ec) &&
        (!fs::is_regular_file(config,ec) || fs::file_size(config,ec)>65536)) {
        log("Invalid script state, skipping "+script->name);
        return;
    }
    if (fs::is_regular_file(config,ec)) {
        std::ifstream in(config,std::ios::binary);
        auto data=Json::parse(in,nullptr,false);
        if (!data.is_object()) {log("Invalid script state, skipping "+script->name);return;}
        script->store=std::move(data);
    }
    script->deadline=GetTickCount64()+5000;
    if (prior!=scripts.end()) transfer_state(**prior,*script);
    luaL_openlibs(L);
    if (!globals(L)) {failure(*script);return;}
    luaL_sandbox(L);luaL_sandboxthread(L);
    if (compile(L,path) || lua_pcall(L,0,0,0)) {
        release_ui(script.get());
        failure(*script);
        if (prior!=scripts.end()) log("Kept previous script after init failure "+script->name);
        return;
    }
    if (!save(*script)) {
        release_ui(script.get());
        log("Rejected script storage commit "+script->name);
        return;
    }
    if (prior!=scripts.end()) {
        // The new store is committed before unloading the old VM. Carry any
        // last writes by the outgoing script into the replacement as well.
        auto &old=**prior;
        old.store=script->store;
        stop_script(old);
        if (old.dirty) {script->store=std::move(old.store);script->dirty=true;}
    }
    for (auto id:script->transferred_watches) {
        auto f=phone_api();
        if (f && f(4,id)>=0) watches[id]=script.get();
        else log("Could not restore phone selection for "+script->name);
    }
    script->transferred_watches.clear();
    script->active=true;
    for (auto &e:script->startup_events) if (emit(e.first,e.second)<0) log("Event queue full during script startup");
    script->startup_events.clear();
    log("Luau started "+script->name);
    if (prior==scripts.end()) scripts.push_back(std::move(script));
    else *prior=std::move(script);
}
}
// A cold game service can occupy several frames. Only credit time measured
// inside a slow host call. Never reset expired deadlines, extend nested exports,
// or let repeated calls grant more than 400 ms across the entire tick listener.
void account_native_delay(lua_State *L,uint64_t started,const char *operation) {
    const auto elapsed=GetTickCount64()-started;
    if (elapsed<32) return;
    auto &s=self(L);
    if (s.busy || !s.nativeAllowance || started>s.deadline) return;
    const auto credit=std::min(elapsed,s.nativeAllowance);
    s.nativeAllowance-=credit;
    s.deadline+=credit;
    if (!s.reportedSlowCall) {
        s.reportedSlowCall=true;
        log(s.name+" slow game call "+std::string(operation,std::min<size_t>(std::strlen(operation),96))+
            " took "+std::to_string(elapsed)+" ms, excluded "+std::to_string(credit)+" ms");
    }
}
namespace {
struct Layout {
    float w,h;
    void *owner;
    unsigned clips{};
    ~Layout() {while (clips) {--clips;vice::pop_clip();}}
};
uint32_t paint(float r,float g,float b,float a) {
    auto u=[](float x){return uint32_t(std::clamp(std::isfinite(x)?x:0.f,0.f,1.f)*255+.5f);};
    return u(r)<<24 | u(g)<<16 | u(b)<<8 | u(a);
}
using Text=View;
std::string content(Text t) {
    return t.data && t.len && t.len<=65536 ? std::string(t.data,t.len) : std::string{};
}
void label(void *v,float x,float y,Text t,float px,int32_t,float r,float g,float b,float a,int32_t align) {
    auto &s=*static_cast<Layout *>(v);
    drawText(content(t).c_str(),x/s.w,y/s.h,px/s.h,paint(r,g,b,a),align);
}
void measure(void *v,Text t,float px,int32_t,float *width,float *height) {
    auto &s=*static_cast<Layout *>(v);
    if (width) *width=s.w*getTextWidth(content(t).c_str(),px/s.h);
    if (height) *height=px;
}
void box(void *v,float x,float y,float w,float h,float r,float g,float b,float a,float) {
    auto &s=*static_cast<Layout *>(v);
    drawRect(x/s.w,y/s.h,w/s.w,h/s.h,paint(r,g,b,a));
}
}
extern "C" __declspec(dllexport) BOOL phoneAppAdd(uint32_t id,uint64_t icon) {
    auto f=tile_api();return f && id && vice::script_thread() && f(1,id,icon)==1;
}
extern "C" __declspec(dllexport) BOOL phoneAppRemove(uint32_t id) {
    auto f=tile_api();return f && id && f(2,id,0)==1;
}
extern "C" __declspec(dllexport) int phoneAppShown(uint32_t id) {
    auto f=tile_api();return f && id?f(3,id,0):-1;
}
extern "C" __declspec(dllexport) int phoneHomeGeneration() {
    auto f=tile_api();return f?f(4,0,0):-1;
}
extern "C" __declspec(dllexport) uint32_t phoneFocusedApp() {
    auto f=tile_api();return f && f(4,0,0)>=0?uint32_t(f(5,0,0)):0;
}
extern "C" __declspec(dllexport) BOOL phoneScreenOpen() {
    screen_requested.store(true);
    return open_state.load();
}
extern "C" BOOL phoneScreenShow(int);
void reset_client_tiles() {
    phoneScreenShow(0);
    if (auto f=tile_api()) f(8,0,0);
}
bool filter_spawn(lua_State *L,bool vehicle,uint64_t &model,vice::Position p,float yaw) {
    return filtering.run(L,vehicle,model,p,yaw);
}
bool inside_filter() {return filtering.running;}
bool list_highlight(lua_State *L,int index) {
    auto &s=self(L);
    if (!s.list_cursor) return false;
    if (index>=0 && index<256) s.list_cursor=index+1;
    return true;
}
void draw_hud(OnDraw callback,void *user,void *owner) {
    const auto [w,h]=viewport();
    Layout layout{w,h,owner};
    Canvas api{};
    api.size=sizeof(Canvas);
    api.ctx=&layout;
    api.viewport_width=w;api.viewport_height=h;
    api.draw_rect=box;
    api.draw_rect_outline=[](void *v,float x,float y,float dx,float dy,float r,float g,float b,float a,float,float t) {
        box(v,x,y,dx,t,r,g,b,a,0); box(v,x,y+dy-t,dx,t,r,g,b,a,0);
        box(v,x,y+t,t,dy-2*t,r,g,b,a,0); box(v,x+dx-t,y+t,t,dy-2*t,r,g,b,a,0);
    };
    api.draw_line=[](void *v,float x,float y,float u,float z,float r,float g,float b,float a,float t) {
        auto &s=*static_cast<Layout *>(v);
        drawLine(x/s.w,y/s.h,u/s.w,z/s.h,t/s.h,paint(r,g,b,a));
    };
    api.draw_text=[](void *v,float x,float y,Text t,float scale,float r,float g,float b,float a,int32_t align) {
        label(v,x,y,t,16*scale,0,r,g,b,a,align);
    };
    api.measure_text=[](void *v,Text t,float scale,float *dx,float *dy){measure(v,t,16*scale,0,dx,dy);};
    api.draw_text_px=label;
    api.measure_text_px=measure;
    api.gradient=[](void *v,float x,float y,float dx,float dy,float r,float g,float b,float a,
                    float u,float t,float p,float q,int32_t direction) {
        auto &s=*static_cast<Layout *>(v);
        vice::gradient(x/s.w,y/s.h,dx/s.w,dy/s.h,paint(r,g,b,a),paint(u,t,p,q),direction);
    };
    api.push=[](void *v,float x,float y,float dx,float dy) {
        auto &s=*static_cast<Layout *>(v);
        if (s.clips>=128) return;
        vice::clip(x/s.w,y/s.h,dx/s.w,dy/s.h);
        ++s.clips;
    };
    api.pop=[](void *v) {
        auto &s=*static_cast<Layout *>(v);
        if (s.clips) {--s.clips;vice::pop_clip();}
    };
    api.create=[](void *v,uint32_t dx,uint32_t dy) {return vice::canvas_new(static_cast<Layout*>(v)->owner,dx,dy);};
    api.update=[](void *v,uint32_t id,const uint8_t *p,size_t n,uint32_t stride) {
        return vice::canvas_update(static_cast<Layout*>(v)->owner,id,p,n,stride);
    };
    api.draw=[](void *v,uint32_t id,float x,float y,float dx,float dy,float r,float g,float b,float a) {
        auto &s=*static_cast<Layout *>(v);
        return vice::canvas_draw(s.owner,id,x/s.w,y/s.h,dx/s.w,dy/s.h,paint(r,g,b,a));
    };
    api.destroy=[](void *v,uint32_t id){vice::canvas_delete(static_cast<Layout*>(v)->owner,id);};
    callback(user,&api);
}
namespace {
std::map<std::pair<uint32_t,uint32_t>,uint64_t> interfaces;
std::map<std::string,uint64_t,std::less<>> profile_names;
uint32_t identifier(const Json &item) {
    if (item.is_number_unsigned() && item.get<uint64_t>()<=UINT32_MAX) return item.get<uint32_t>();
    if (item.is_string()) {
        const auto s=item.get<std::string>();
        uint32_t n{};
        if (s.size()>2 && s.size()<=10 && s.substr(0,2)=="0x") {
            auto result=std::from_chars(s.data()+2,s.data()+s.size(),n,16);
            if (result.ec==std::errc{} && result.ptr==s.data()+s.size()) return n;
        }
    }
    throw std::invalid_argument("invalid slot or type id");
}
}
uint64_t resolve_interface(uint32_t type,uint32_t slot) {
    auto i=interfaces.find({type,slot});
    return i==interfaces.end()?0:i->second;
}
uint64_t resolve_profile_name(std::string_view name) {
    auto it=profile_names.find(name);
    return it==profile_names.end()?0:it->second;
}
void load_interfaces(const fs::path &directory) {
    // Read standard data-only profiles as well as the compact BBC slot table.
    // Never treat a type id, slot, or address in a file as executable code.
    const auto profile=directory/"profiles"/"natives.1.0.2.1.json";
    for (const auto &path:{directory/"interfaces.json",profile}) {
        try {
            if (!fs::is_regular_file(path)) continue;
            if (redirected(path.parent_path()) || redirected(path) || fs::file_size(path)>4194304)
                throw std::invalid_argument("invalid file");
            std::ifstream file(path);
            const Json data=Json::parse(file);
            const bool standard=path==profile;
            if (standard && data.at("schema")!="vise.native_map.v1") throw std::invalid_argument("schema");
            if ((!standard || data.contains("build")) && data.at("build")!="1.0.2.1")
                throw std::invalid_argument("wrong build");
            const auto &rows=data.at(standard?"natives":"entries");
            if (!rows.is_array()) throw std::invalid_argument("entries");
            auto next=interfaces;
            auto aliases=profile_names;
            std::set<std::pair<uint32_t,uint32_t>> slots;
            size_t unmapped=0;
            for (const auto &row:rows) {
                const bool typed=row.contains("interface_type_id") || row.contains("method_slot");
                if (!typed && (!standard || !row.contains("hash"))) throw std::invalid_argument("missing slot");
                uint32_t type=0,slot=0;
                if (typed) {
                    type=identifier(row.at("interface_type_id"));
                    slot=identifier(row.at("method_slot"));
                    if (!type || !slots.emplace(type,slot).second) throw std::invalid_argument("invalid or duplicate slot");
                }
                std::string name;
                if (row.contains("name")) {
                    name=row.at("name").get<std::string>();
                    if (name.empty() || name.size()>1024 || name.find('\0')!=name.npos) throw std::invalid_argument("name");
                }
                const auto named=resolve(name);
                uint64_t hash=0;
                if (row.contains("hash")) {
                    const auto &value=row.at("hash");
                    if (value.is_number_unsigned()) hash=value.get<uint64_t>();
                    else {
                        auto key=value.get<std::string>();
                        if (standard && key.substr(0,2)!="0x") throw std::invalid_argument("invalid hash");
                        hash=resolve(key);
                    }
                    if (!hash || (named && named!=hash)) throw std::invalid_argument("conflicting hash");
                } else if (standard) hash=named;
                if (!hash || !vice::host.api->has_native(hash)) {
                    if (!standard) throw std::invalid_argument("missing native");
                    ++unmapped;
                    continue;
                }
                if (typed && !next.emplace(std::make_pair(type,slot),hash).second)
                    throw std::invalid_argument("slot conflict");
                if (!name.empty() && !named && !aliases.emplace(name,hash).second)
                    throw std::invalid_argument("alias conflict");
            }
            interfaces.swap(next);
            profile_names.swap(aliases);
            log("Loaded "+std::to_string(interfaces.size())+" interface bindings, "+
                std::to_string(profile_names.size())+" extra names, "+std::to_string(unmapped)+" unavailable");
        } catch (...) {log("Rejected "+path.filename().u8string()+", invalid bindings or build");}
    }
}
void initialize_luau() {
    sources=root/"scripts";
    // Hot reload keeps in-process generation tokens and pending saves.
    if(sources!=payloadRoot)openPayloads();
    if (!fs::is_directory(sources)) return;
    std::vector<fs::path> files;
    for (auto &f:fs::directory_iterator(sources))
        if (f.is_regular_file() && !f.is_symlink() && f.path().extension()==L".luau") files.push_back(f.path());
    std::sort(files.begin(),files.end());
    for (auto &p:files) {
        try {launch(p);} catch (...) {log("Luau initialization failed "+p.filename().u8string());}
    }
}
bool phone_cue(uint32_t cue,lua_State *vm) {
    auto owner=vm?&self(vm):nullptr;
    const auto token=call.ringing && (!owner || owner==call.owner)?call.id:0;
    return (cue==0xe078da14u?ringtone:chime).start(cue,token,owner);
}
void tick_luau(double dt) {
    pollPayloads();
    const auto now=GetTickCount64();
    ringtone.advance(call.ringing?call.id:0,now);
    chime.advance(0,now);
    catalog_checked=false;
    const auto start=millis();
    collect_notices();
    shortcut_frame();
    Json time=dt;
    for (auto &s:scripts) {
        const auto begin=millis();
        extension_tick(*s);
        dispatch(*s,"tick",&time);dispatch(*s,"hud");
        if (vice::menu_open()) dispatch(*s,"menu");
        timings[s.get()].add(millis()-begin);
        if (!save(*s) && !s->write_error) {
            s->write_error=true;
            log("Storage write failed for "+s->name);
        }
    }
    objectives_hud();
    draw_call();
    const double elapsed=millis()-start;
    runtime_stats.add(elapsed);performance.add(elapsed);
}
int listener_count(const std::string &name) {
    int count=0;
    const std::string topic="event/"+name;
    for (auto &s:scripts) {
        if (!s->active) continue;
        for (const auto &key:{topic,std::string("event/*")}) {
            auto found=s->listeners.find(key);
            if (found!=s->listeners.end()) count+=static_cast<int>(found->second.size());
        }
    }
    return count;
}
bool retained_panel(int id) {
    for (auto &s:scripts)
        if (s->active && (s->pages.count(id) || s->prompts.count(id) || s->subtitles.count(uint32_t(id)))) return true;
    return false;
}
void reload_luau() {
    reset_pending_events();
    if (sources.empty() || !fs::is_directory(sources)) return;
    for (auto it=scripts.begin();it!=scripts.end();) {
        std::error_code ec;
        if (!fs::exists(sources/((*it)->name+".luau"),ec) && !ec && save(**it)) {
            stop_script(**it,"removed");
            if (!save(**it)) log("Storage write failed during removal "+(*it)->name);
            it=scripts.erase(it);
        } else ++it;
    }
    initialize_luau();
}
void receive(const std::string &name,const std::string &payload) {
    auto data=Json::parse(payload,nullptr,false);
    if (data.is_discarded()) data=payload;
    if (name=="vise.vfs.anim_registered") register_motion(data);
    for (auto &s:scripts) {
        dispatch(*s,"event/"+name,&data);
        dispatch(*s,"event/*",&data);
    }
}
}
