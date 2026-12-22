#include "vice.h"
#include "stations.h"
#include "panels.h"
#include <cmath>
#include <cstring>
#include <map>

#define EXPORT extern "C" __declspec(dllexport)
namespace {
using namespace vice;
struct Marker { Entity follow;uint32_t colour{}; };
std::map<int,Marker> markers;
bool effect{};
bool run(uint64_t id,std::initializer_list<uint64_t> args,BbcviResult *result=nullptr) {
    return script_thread() && host.api && host.api->invoke(id,args.begin(),uint32_t(args.size()),BBCVI_RAW,result)==BBCVI_OK;
}
bool flag(uint64_t id,std::initializer_list<uint64_t> args) {
    BbcviResult r{};
    return run(id,args,&r) && r.words[0]!=0;
}
bool owned(int id) {
    if (!script_thread() || !markers.count(id)) return false;
    if (flag(0xBF7F4C4E327D05E8ULL,{uint32_t(id)})) return true;
    markers.erase(id);return false;
}
uint32_t bits(float v) {
    uint32_t out;std::memcpy(&out,&v,4);return out;
}
bool coords(Entity e,Position &pos) {
    if (!(e.low|e.high) || !flag(0xD1F0E9882BD42914ULL,{e.low,e.high})) return false;
    BbcviResult r{};
    if (!run(0x6C660BB25792A0F9ULL,{e.low,e.high,1},&r)) return false;
    std::memcpy(&pos,r.words,sizeof(pos));
    return true;
}
bool finite3(Position p) {return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);}
uint64_t xy(Position p) {return bits(p.x)|(uint64_t(bits(p.y))<<32);}
int add(Position p,uint32_t style,Entity e) {
    if (!script_thread() || !finite3(p) || markers.size()>=1024) return 0;
    BbcviResult r{};
    if (!run(0x09692FFDAAB262ACULL,{style?style:0x85C4987Bu,xy(p),bits(p.z)},&r)) return 0;
    int id=int(r.words[0]);
    if (id) markers[id]={e};
    return id;
}
bool move_marker(int id,Position p) {
    return finite3(p) && flag(0x1DC2B631B0098B0AULL,{uint32_t(id),xy(p),bits(p.z)});
}
Entity current_vehicle() {
    BbcviResult ped{},car{};
    if (!run(0x6471F11FF69D8A77ULL,{},&ped) || !(ped.words[0]|ped.words[1]) ||
        !run(0xE5D157829F6B52FEULL,{ped.words[0],ped.words[1],0},&car)) return {};
    return {car.words[0],car.words[1]};
}
}
EXPORT uint32_t radioStationNow() {
    const auto car=current_vehicle();
    BbcviResult r{};
    if ((car.low|car.high) && run(0x54A9D57ABE784094ULL,{car.low,car.high},&r) && uint32_t(r.words[0]))
        return uint32_t(r.words[0]);
    return run(0x0329D4DB2FC4C2D5ULL,{},&r)?uint32_t(r.words[0]):0;
}
EXPORT BOOL radioStationTune(uint32_t station) {
    const auto car=current_vehicle();
    if (!(car.low|car.high)) return FALSE;
    // Let the title decide if the request is allowed in the current car.
    // Do not remove a radio override owned by a mission or another mod.
    BbcviResult status{};
    return run(0xBB4785FF35F169D8ULL,{car.low,car.high,station,0,0},&status) &&
        uint8_t(status.words[0])!=0;
}
EXPORT int mapMarkerAdd(Position p,uint32_t style) {return add(p,style,{});}
EXPORT int mapMarkerAddForEntity(Entity e,uint32_t style) {
    Position pos{};
    return coords(e,pos)?add(pos,style,e):0;
}
EXPORT BOOL mapMarkerMove(int id,Position p) {
    if (!owned(id) || !move_marker(id,p)) return FALSE;
    markers.at(id).follow={};return TRUE;
}
EXPORT BOOL mapMarkerRemove(int id) {
    if (!owned(id)) return FALSE;
    alignas(16) uint64_t slot[2]{uint32_t(id)};
    if (!run(0xB8555AB50D3C3625ULL,{reinterpret_cast<uintptr_t>(slot)})) return FALSE;
    markers.erase(id);return TRUE;
}
EXPORT BOOL mapMarkerName(int id,uint32_t name) {
    return owned(id) && run(0xDDBB343E2839E45EULL,{uint32_t(id),name});
}
EXPORT BOOL mapMarkerSprite(int id,uint32_t sprite) {
    return owned(id) && run(0xF812ADA38B08B2CDULL,{uint32_t(id),sprite,1});
}
EXPORT BOOL mapMarkerScale(int id,float scale) {
    return scale>0 && scale<=10 && owned(id) && flag(0x84D05DA82C78BBE9ULL,{uint32_t(id),bits(scale)});
}
EXPORT BOOL mapMarkerColour(int id,uint32_t colour) {
    if (!owned(id)) return FALSE;
    auto &old=markers.at(id).colour;
    if (old==colour) return TRUE;
    if (old && !flag(0xC2873E904FA62842ULL,{uint32_t(id),old})) return FALSE;
    old=0;
    if (colour && !flag(0x40E921D099D2C9B5ULL,{uint32_t(id),colour})) return FALSE;
    old=colour;return TRUE;
}
EXPORT void timecycleClear() {
    if (run(0x29CB6E04F1C0B50DULL,{})) effect=false;
}
EXPORT BOOL timecycleSet(uint32_t id,float amount) {
    if (!id || !std::isfinite(amount) || !run(0xDF6B189FEBC2F881ULL,{id})) return FALSE;
    effect=true;
    if (run(0x3AB3C0C80248B363ULL,{bits(amount)})) return TRUE;
    timecycleClear();return FALSE;
}
void vice::update_markers(bool clear) {
    stations::update(clear);
    if (clear && effect) timecycleClear();
    static ULONGLONG next{};
    const auto now=GetTickCount64();
    const bool sweep=now>=next;
    if (sweep) next=now+1000;
    for (auto it=markers.begin();it!=markers.end();) {
        auto &[id,m]=*it++;
        if (clear) {mapMarkerRemove(id);continue;}
        if (!(m.follow.low|m.follow.high)) {if (sweep) owned(id);continue;}
        if (!owned(id)) continue;
        Position p{};
        if (coords(m.follow,p)) move_marker(id,p);
        else m.follow={};
    }
}
