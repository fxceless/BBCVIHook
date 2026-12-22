#include "script_api.h"
#include "spawn.h"
#include "screen.h"
#include <fstream>
#include <array>
#include "stock.h"
#include "title_checks.h"
#include "world.h"
#include "releases.h"
#include "currency.h"
#include "driving.h"
#include "catalog_edit.h"
#include "armory.h"
#include "environment.h"
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include <cmath>
#include <deque>
#include <sstream>

#define EXPORT extern "C" __declspec(dllexport)
#include "assets.h"
extern "C" int getHookKey(int);
extern "C" void requestPluginReload();
namespace {
using namespace vice;
using std::string;
std::mutex lock;
int serial{};
uint32_t version{};
int requested{};
thread_local bool callback{};
struct Control {
    uint32_t size;
    int kind;
    const char *label,*choices;
    int value,low,high,step,page;
    void (*select)(int,int,int,void*);
    void *data;
};
static_assert(sizeof(Control)==64 && offsetof(Control,select)==48);
struct Item { Control wire; string label,choices; };
struct Page { HMODULE module; string title; std::vector<Item> items; };
struct Owner { HMODULE module; string name; uint32_t block; };
struct Claim { HMODULE module; string caption; std::set<int> keys; };
std::map<int,Page> pages;
std::map<int,Owner> owners;
std::map<int,Claim> claims;
std::vector<std::pair<string,uint32_t>> attempts;
using Key=std::pair<uint64_t,uint64_t>;
std::map<Key,string> tags;
bool exists(Entity e) {
    uint64_t words[]{e.low,e.high};
    BbcviResult r{};
    return (e.low || e.high) && host.api && host.api->invoke(0xD1F0E9882BD42914ULL,words,2,BBCVI_RAW,&r)==BBCVI_OK && r.words[0]!=0;
}
bool valid(const char *p,size_t max) {return p && *p && strnlen(p,max+1)<=max;}
int copy_to(const string &s,char *out,int cap) {
    if (out && cap>0) {
        auto n=std::min(s.size(),size_t(cap-1));
        while (n && n<s.size() && (s[n]&0xc0)==0x80) --n;
        std::memcpy(out,s.data(),n);
        out[n]=0;
    }
    return static_cast<int>(s.size());
}
Item *lookup(int page,int index) {
    auto p=pages.find(page);
    if (p==pages.end() || index<0 || size_t(index)>=p->second.items.size()) return nullptr;
    return &p->second.items[index];
}
void update(Item &i,int value) {
    auto &w=i.wire;
    switch(w.kind) {
    case 1:value=value!=0;break;
    case 2:value=std::clamp(value,0,static_cast<int>(std::count(i.choices.begin(),i.choices.end(),'\n')));break;
    case 3:value=std::clamp(value,w.low,w.high);break;
    default:return;
    }
    if (w.value!=value) {++version;w.value=value;}
}
string module_name(HMODULE module) {
    wchar_t path[1024]{};
    DWORD n=GetModuleFileNameW(module,path,1024);
    return !n || n>=1024 ? "plugin" : std::filesystem::path(path).filename().u8string();
}
template<class T> void drop(T &map,void *m) {
    for(auto i=map.begin();i!=map.end();) {
        if (i->second.module==m) i=map.erase(i);
        else ++i;
    }
}
std::map<int,Claim> snapshot() {
    auto list=claims;
    for (int i=0;i<2;++i) if (int key=getHookKey(i))
        list.emplace(-1-i,Claim{nullptr,i?"BBC reload":"BBC console",{key}});
    list.emplace(-3,Claim{nullptr,"BBC companion",{VK_F5}});
    list.emplace(-4,Claim{nullptr,"BBC first person",{VK_F10}});
    return list;
}
bool safe_invoke(Control c,int page,int index) {
    __try {c.select(page,index,c.kind?c.value:0,c.data);return true;}
    __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
}
}
namespace vice {
void forget_registry(void *m) {
    std::lock_guard guard(lock);
    const auto before=pages.size();
    drop(pages,m);drop(owners,m);drop(claims,m);
    if (before!=pages.size()) ++version;
    if (!pages.count(requested)) requested=0;
}
bool in_menu_callback() {return callback;}
uint32_t owned_input() {
    std::lock_guard guard(lock);
    return owners.empty()?0:owners.rbegin()->second.block;
}
bool suppressed(const void *caller) {
    std::lock_guard guard(lock);
    if (owners.size()<2) return false;
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(caller,&info,sizeof(info)) || info.AllocationBase==owners.rbegin()->second.module) return false;
    for (auto &entry:owners) if (entry.second.module==info.AllocationBase) return true;
    return false;
}
void collect_tags() {
    static ULONGLONG next{};
    const auto t=GetTickCount64();
    if (tags.empty() || t<next) return;
    next=t+1000;
    for (auto it=tags.begin();it!=tags.end();) {
        if (!exists({it->first.first,it->first.second})) it=tags.erase(it);
        else ++it;
    }
}
}
EXPORT int menuPageAdd(HMODULE module,const char *title) {
    if (!valid(title,128)) return 0;
    std::lock_guard guard(lock);
    if (serial==INT_MAX || pages.size()>=1024) return 0;
    pages.emplace(++serial,Page{module,title,{}});
    ++version;
    return serial;
}
EXPORT int menuItemAdd(int page,const Control *wire) {
    if (!wire || wire->size<sizeof(*wire) || !valid(wire->label,256) || wire->kind<0 || wire->kind>5 ||
        (wire->kind==2 && !valid(wire->choices,4096)) ||
        (wire->kind==3 && (wire->step<=0 || wire->low>wire->high))) return -1;
    std::lock_guard guard(lock);
    auto p=pages.find(page);
    if (p==pages.end() || p->second.items.size()>=2000 || (wire->kind==4 && !pages.count(wire->page))) return -1;
    auto &list=p->second.items;
    Item i{*wire,wire->label,wire->kind==2 ? wire->choices : ""};
    i.wire.label=i.wire.choices=nullptr;
    update(i,wire->value);
    list.push_back(std::move(i));
    ++version;
    return int(list.size())-1;
}
EXPORT BOOL menuItemSet(int page,int index,int value) {
    std::lock_guard guard(lock);
    auto i=lookup(page,index);
    if (!i || i->wire.kind<1 || i->wire.kind>3) return FALSE;
    update(*i,value);
    return TRUE;
}
EXPORT BOOL menuPageOpen(int page) {
    std::lock_guard guard(lock);
    if (!pages.count(page)) return FALSE;
    requested=page;
    return TRUE;
}
EXPORT int menuTakeOpen() {
    std::lock_guard guard(lock);
    auto id=requested;
    requested=0;
    return id;
}
EXPORT uint32_t menuRegistryVersion() {std::lock_guard guard(lock);return version;}
EXPORT int menuPageList(int *ids,int cap) {
    std::lock_guard guard(lock);
    if (ids) for (auto &p:pages) {if(cap<=0) break;--cap;*ids++=p.first;}
    return int(pages.size());
}
EXPORT int menuPageInfo(int id,char *name,int cap) {
    std::lock_guard guard(lock);
    auto p=pages.find(id);
    if (p==pages.end()) return -1;
    copy_to(p->second.title,name,cap);
    return int(p->second.items.size());
}
EXPORT int menuItemInfo(int page,int index,Control *out,char *name,int n,char *choices,int m) {
    std::lock_guard guard(lock);
    auto i=lookup(page,index);
    if (!i || !out || out->size<sizeof(Control)) return -1;
    *out=i->wire;
    out->select=nullptr;out->data=nullptr;
    copy_to(i->label,name,n);copy_to(i->choices,choices,m);
    return out->kind;
}
EXPORT BOOL menuItemUse(int page,int index,int value) {
    Control c{};
    {
        std::lock_guard guard(lock);
        auto i=lookup(page,index);
        if (!i || i->wire.kind>=4 || (i->wire.select && (!script_thread() || callback))) return FALSE;
        update(*i,value);
        c=i->wire;
    }
    if (!c.select) return TRUE;
    LARGE_INTEGER started{};
    QueryPerformanceCounter(&started);
    callback=true;
    bool ok=safe_invoke(c,page,index);
    callback=false;
    charge_callback(reinterpret_cast<const void*>(c.select),started.QuadPart);
    if (!ok) {
        std::lock_guard guard(lock);
        pages.erase(page);++version;
        if (requested==page) requested=0;
    }
    return ok;
}
EXPORT int inputOwnerPush(HMODULE module,const char *name,uint32_t mask) {
    if (!valid(name,100)) return 0;
    std::lock_guard guard(lock);
    if (owners.size()>=64 || serial==INT_MAX) return 0;
    owners.emplace(++serial,Owner{module,name,mask});
    return serial;
}
EXPORT BOOL inputOwnerPop(int id) {std::lock_guard guard(lock);return owners.erase(id)!=0;}
EXPORT BOOL inputOwnerIsTop(int id) {std::lock_guard guard(lock);return !owners.empty() && owners.rbegin()->first==id;}
EXPORT int inputOwnerTop(char *name,int cap) {
    std::lock_guard guard(lock);
    copy_to(owners.empty()?"":owners.rbegin()->second.name,name,cap);
    return owners.empty()?0:owners.rbegin()->first;
}
EXPORT int inputClaim(HMODULE m,const char *owner,const int *keys,int count,const char *label) {
    if (!keys || count<1 || count>3 || (owner && strnlen(owner,129)>128) || (label && strnlen(label,257)>256)) return 0;
    Claim c{m,(owner && *owner ? string(owner) : module_name(m))+" "+(label?label:""),{}};
    for(int i=0;i<count;++i) if (keys[i]<=0 || keys[i]>255 || !c.keys.insert(keys[i]).second) return 0;
    std::lock_guard guard(lock);
    if (claims.size()>=4096 || serial==INT_MAX) return 0;
    claims.emplace(++serial,std::move(c));
    return serial;
}
EXPORT void inputRelease(int id) {std::lock_guard guard(lock);claims.erase(id);}
EXPORT int inputConflicts(int id,char *out,int cap) {
    std::lock_guard guard(lock);
    auto c=claims.find(id);
    if (c==claims.end()) {copy_to("",out,cap);return -1;}
    string result;
    int count=0;
    for (auto &entry:snapshot()) if (entry.first!=id && entry.second.keys==c->second.keys) {
        result+=entry.second.caption+"\n";++count;
    }
    copy_to(result,out,cap);
    return count;
}
EXPORT int inputClaimsText(char *out,int cap) {
    std::lock_guard guard(lock);
    string result;
    for (auto &entry:snapshot()) {
        for (int k:entry.second.keys) result+=std::to_string(k)+" ";
        result+=entry.second.caption+"\n";
    }
    return copy_to(result,out,cap);
}
EXPORT BOOL entityOwnerSet(Entity e,const char *name) {
    if (!script_thread() || !exists(e)) return FALSE;
    Key key{e.low,e.high};
    if (!name || !*name) return tags.erase(key)!=0;
    if (!valid(name,64) || (tags.size()>=4096 && !tags.count(key))) return FALSE;
    tags[key]=name;return TRUE;
}
EXPORT int entityOwnerGet(Entity e,char *out,int cap) {
    if (!script_thread()) return 0;
    auto it=tags.find({e.low,e.high});
    return copy_to(it==tags.end()?"":it->second,out,cap);
}
EXPORT int entitiesOwnedBy(const char *name,Entity *out,int cap) {
    if (!script_thread()) return 0;
    int n=0;
    for (auto &t:tags) if (!name || !*name || t.second==name) {
        if (out && n<cap) out[n]={t.first.first,t.first.second};
        ++n;
    }
    return n;
}
#include "plugin_info.inc"
void vice::charge_callback(const void *address,int64_t start) {
    LARGE_INTEGER end{},rate{};
    QueryPerformanceCounter(&end);
    MEMORY_BASIC_INFORMATION segment{};
    if (start && QueryPerformanceFrequency(&rate) && VirtualQuery(address,&segment,sizeof segment)) {
        auto filename=module_name(static_cast<HMODULE>(segment.AllocationBase));
        bbc_vice_cost_v1(filename.c_str(),float((end.QuadPart-start)*1000./rate.QuadPart));
    }
}
EXPORT void bbc_vice_result_v1(const char *file,uint32_t error) {
    std::lock_guard guard(lock);
    if (file && attempts.size()<4096) {
        if (!error) clocks.try_emplace(file);
        attempts.emplace_back(file,error);
    }
}
EXPORT int getPluginCount() {std::lock_guard guard(lock);return int(attempts.size());}
EXPORT int getPluginInfo(int index,char *file,int cap,uint32_t *error) {
    std::lock_guard guard(lock);
    if (index<0 || size_t(index)>=attempts.size()) return -1;
    auto &a=attempts[index];
    if (error) *error=a.second;
    return copy_to(a.first,file,cap);
}
EXPORT void pluginsReload() { requestPluginReload(); }
EXPORT BOOL gameImageSet(void *base,uint64_t bytes){
    if(!base || bytes!=0xb06d000 || host.image || host.api)return FALSE;
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    if(!stock::sample(uintptr_t(base),0,dos) || dos.e_magic!=IMAGE_DOS_SIGNATURE ||
       ULONG(dos.e_lfanew)>65536 || !stock::sample(uintptr_t(base),dos.e_lfanew,nt) ||
       nt.Signature!=IMAGE_NT_SIGNATURE || nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       nt.OptionalHeader.SizeOfImage!=bytes)return FALSE;
    Host h{};h.image=uintptr_t(base);h.image_size=uint32_t(bytes);h.stamp=nt.FileHeader.TimeDateStamp;
    if(!build1021::image(h))return FALSE;
    static std::mutex image_guard;
    std::lock_guard guard(image_guard);
    if(host.image || host.api)return FALSE;
    host=h;
    return TRUE;
}
EXPORT void *gameFn(const char *name){
    if(valid(name,96))for(auto &entry:build1021::names){
        if(!std::strcmp(entry.name,name) && build1021::available(host,entry.rva))return reinterpret_cast<void*>(host.image+entry.rva);
    }
    return nullptr;
}
EXPORT int getPatterns(char *out,int cap){
    const build1021::Name core[]={{"pin",0x381a110},{"unpin",0x205d410},{"script_call",0x3de1f10},
        {"newobj",0x7cd470},{"young_space",0xabce178},{"old_space",0xabce1e8},{"autosave_job",0x78b2680}};
    std::string absent;
    int count=0;
    for(auto &item:core){
        if(build1021::available(host,item.rva))++count;
        else{if(!absent.empty())absent+=", ";absent+=item.name;}
    }
    return copy_to(std::to_string(count)+" of 7 engine patterns resolved"+(absent.empty()?"":"; not found: "+absent),out,cap);
}
EXPORT void *getGameImage(size_t *size) {
    if (size) *size=host.image_size;
    return reinterpret_cast<void*>(host.image);
}
EXPORT bool gameStoryKnown(){return stock::profile(host);}
EXPORT int getGameBuildName(char *out,int cap) {
    return copy_to(host.stamp==0x6AF783D4 ? "Xbox Series 1.0.2.1" : "",out,cap);
}
EXPORT int getHookBuild(char *out,int cap) {return copy_to("BBCVIHook 0.5.9.3 playtest",out,cap);}
EXPORT int getLayerName(char *out,int cap) {return copy_to(module_name(nullptr),out,cap);}
EXPORT int getLogPath(char *out,int cap) {
    return copy_to(scripts::root.empty()?string():(scripts::root/"vise.log").u8string(),out,cap);
}
EXPORT int getHookFeature(const char *name) {
    HMODULE module{};
    if (!valid(name,128) || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&getHookFeature),&module)
        || !GetProcAddress(module,name) || !std::strncmp(name,"bbc_",4)) return -1;
    if (!host.api || (!host.image && (!std::strncmp(name,"spawn",5) || !std::strcmp(name,"getGameImage")))) return 0;
    if (!std::strncmp(name,"textLabel",9) && !host.api->set_label) return 0;
    if (!std::strncmp(name,"uiPicture",9))return screen::imagesReady();
    if (!std::strncmp(name,"mapSprite",9) || !std::strcmp(name,"pictureDictionaryLoad"))return stock::profile(host);
    // Registration and validating blocks work offline. An actual title reader
    // must consume the registration before a streaming replacement can work.
    if (!std::strncmp(name,"textureSwap",11) || !std::strcmp(name,"textureReplace"))
        return packages::readerAvailable();
    if (!std::strncmp(name,"itemInfo",8) || !std::strncmp(name,"award",5) ||
        !std::strncmp(name,"itemPrice",9) || !std::strncmp(name,"shopItem",8)) return catalog::supported(host,name);
    if (!std::strncmp(name,"wheelItem",9))return wheel_feature();
    if (!std::strcmp(name,"itemCount")) return inventory_feature(false);
    if (!std::strcmp(name,"mapMarkerInfo") || !std::strcmp(name,"scriptList") ||
        !std::strcmp(name,"worldGetAll") || !std::strcmp(name,"poolCapacity") || !std::strncmp(name,"scriptSpawnCount",16))
        return world::supported(name);
    if (!std::strncmp(name,"timecycleVar",12)) return environment::supported(host);
    if (!std::strncmp(name,"pedAmmo",7)) return arms::ammunition(host);
    if (!std::strncmp(name,"weaponStat",10)) return arms::definitions(host);
    if (!std::strncmp(name,"pedBone",7)) return scripts::pose_ready();
    if (!std::strcmp(name,"catalogGet") || !std::strcmp(name,"vehiclePartValue") ||
        !std::strcmp(name,"paintNearest") || !std::strcmp(name,"vehiclePaintNearest"))
        return scripts::catalog_feature(name);
    if (!std::strncmp(name,"vehiclePlate",12))return driving::plate_capable(host);
    if (!std::strncmp(name,"gameField",9))return driving::supported(host);
    if (!std::strncmp(name,"cameraViewMode",14))return driving::camera_supported();
    if (!std::strncmp(name,"vehicleHandling",15) || !std::strcmp(name,"vehicleWheels") ||
        !std::strcmp(name,"vehiclePedal") || !std::strcmp(name,"vehicleSirenTraffic"))return driving::supported(host);
    if (!std::strcmp(name,"moneyAdd"))return currency::supported(host);
    if (!std::strcmp(name,"moneyGet")) {
        auto has=host.api->has_native;
        return has && has(0x6471F11FF69D8A77ULL) && has(0x5C09919CEC2DCB5DULL) && has(0xF130826A5222E183ULL);
    }
    if (!std::strcmp(name,"wardrobeItems")) return stock::has_closet(host);
    if (!std::strcmp(name,"radioStationNow") || !std::strcmp(name,"radioStationTune")) {
        auto has=host.api->has_native;
        if (!has || !has(0x6471F11FF69D8A77ULL) || !has(0xE5D157829F6B52FEULL)) return 0;
        return !std::strcmp(name,"radioStationNow")?
            has(0x54A9D57ABE784094ULL) && has(0x0329D4DB2FC4C2D5ULL) : has(0xBB4785FF35F169D8ULL);
    }
    if (!std::strcmp(name,"giveWeapon") || !std::strcmp(name,"giveItem")) return inventory_feature(true);
    if (!std::strncmp(name,"settings",8) && !host.api->register_switch) return 0;
    if (!std::strncmp(name,"phone",5) && std::strncmp(name,"phoneScreen",11)) {
        auto bbc=GetModuleHandleW(L"bbc_mods.dll");
        return bbc && GetProcAddress(bbc,"bbc_sdk_tile_v1")?1:0;
    }
    if (!std::strncmp(name,"hudHint",7) || !std::strncmp(name,"hudNotice",9)) {
        auto bbc=GetModuleHandleW(L"bbc_mods.dll");
        return bbc && GetProcAddress(bbc,"bbc_sdk_notice_v1") ? 1 : 0;
    }
    return 1;
}
