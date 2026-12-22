#include "script_api.h"
#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <array>
#include <cfloat>
#include <cmath>
#include <set>
#include <mutex>
#include <json-json.hpp>
#include <fstream>
#include <map>
#include <vector>

using namespace vice;
namespace {
uint64_t mix(uint64_t x) {
    x=(x^(x>>33))*0xff51afd7ed558ccdULL;
    x=(x^(x>>33))*0xc4ceb9fe1a85ec53ULL;
    return x^(x>>33);
}
// Model names use the low word of MurmurHash3 x64_128, seed 0.
uint64_t model_id(std::string_view text) {
    constexpr uint64_t a=0x87c37b91114253d5ULL,b=0x4cf5ad432745937fULL;
    uint64_t h=0,g=0;
    const size_t len=text.size();
    while (!text.empty()) {
        uint64_t x=0,y=0;
        std::memcpy(&x,text.data(),std::min<size_t>(8,text.size()));
        if (text.size()>8) std::memcpy(&y,text.data()+8,std::min<size_t>(8,text.size()-8));
        h^=_rotl64(x*a,31)*b;
        if (text.size()>=16) h=(_rotl64(h,27)+g)*5+0x52dce729;
        g^=_rotl64(y*b,33)*a;
        if (text.size()<16) break;
        g=(_rotl64(g,31)+h)*5+0x38495ab5;
        text.remove_prefix(16);
    }
    h^=len;g^=len;
    h+=g;
    return mix(h)+mix(g+h);
}
using Parts=std::vector<uint32_t>;
std::map<uint64_t,Parts> models;
std::set<uint32_t> named_parts;
bool invoke(Entity vehicle,uint64_t id,BbcviResult &r,uint32_t part=0) {
    if (!host.current || !host.current() || (!vehicle.low && !vehicle.high)) return false;
    const uint64_t args[]{vehicle.low,vehicle.high,part};
    return host.api->invoke(id,args,part?3:2,BBCVI_RAW,&r)==BBCVI_OK;
}
const Parts *options(Entity vehicle) {
    BbcviResult r{};
    if (!invoke(vehicle,0xA03313B33C26950BULL,r) || !r.words[0] ||
        !invoke(vehicle,0x6DEF2C9A2589560CULL,r)) return nullptr;
    auto it=models.find(r.words[0]);
    return it==models.end()?nullptr:&it->second;
}
bool change(Entity vehicle,uint32_t part,bool add) {
    BbcviResult r{};
    if (!part || !invoke(vehicle,0xA03313B33C26950BULL,r) || !r.words[0]) return false;
    if (!invoke(vehicle,0x2A3EF9B7C56C783AULL,r,part)) return false;
    if (!!r.words[0]==add) return true;
    // These two natives enqueue changes and have no result cell.
    return invoke(vehicle,add?0xF8D9720AB9633C40ULL:0xBAF45734DD937C4EULL,r,part);
}
}
#define EXPORT extern "C" __declspec(dllexport)
#include "catalog.inc"
namespace scripts {
void load_parts(const fs::path &root_path) {
    Path text;
    const auto extra=root_path/"catalog";
    for (const auto &dir:{root_path/"vice"/"Kerosene",root_path.parent_path()/"Kerosene"}) {
        if (plain(dir) && fs::is_directory(dir)) {text=dir;break;}
    }
    models.clear();named_parts.clear();
    for (const auto &dir:{extra,text}) {
        if (dir.empty() || !plain(dir) || !plain(dir/"vehicle_model_parts.txt")) continue;
        std::ifstream file(dir/"vehicle_model_parts.txt");
        if (!file) continue;
        std::string line;
        while (std::getline(file,line) && models.size()<8192) {
            auto pos=line.find('|');
            if (!pos || pos==line.npos || line[0]=='#' || pos>100 || line.size()>65536) continue;
            auto &parts=models[model_id(std::string_view(line).substr(0,pos))];
            auto p=line.data()+pos+1;
            const auto end=line.data()+line.size();
            while (p<end && parts.size()<4096) {
                uint32_t value{};
                auto result=std::from_chars(p,end,value,16);
                if (result.ec!=std::errc{} || !value) break;
                parts.push_back(value);
                if (result.ptr==end || *result.ptr!=',') break;
                p=line.data()+(result.ptr-line.data())+1;
            }
            std::sort(parts.begin(),parts.end());
            parts.erase(std::unique(parts.begin(),parts.end()),parts.end());
            named_parts.insert(parts.begin(),parts.end());
        }
        break;
    }
    refresh_catalog(extra,text);
}
}
EXPORT int vehicleModFits(Entity vehicle,uint32_t part) {
    const auto *ids=options(vehicle);
    if (!ids || !part) return -1;
    if (std::binary_search(ids->begin(),ids->end(),part)) return 1;
    if (named_parts.count(part)) return 0;
    std::lock_guard lock(catalog_mutex);
    return stock_data.known.count(part)?1:-1;
}
EXPORT int getVehicleParts(Entity vehicle,uint32_t *out,int cap) {
    if (cap<0 || (cap && !out)) return -1;
    const auto *ids=options(vehicle);
    if (!ids || ids->empty()) return -1;
    int count=0;
    for (const auto part:*ids) {
        BbcviResult r{};
        if (!invoke(vehicle,0x2A3EF9B7C56C783AULL,r,part)) return -1;
        if (r.words[0]) {
            if (count<cap) out[count]=part;
            ++count;
        }
    }
    return count;
}
EXPORT BOOL addVehiclePart(Entity vehicle,uint32_t part) {return change(vehicle,part,true);}
EXPORT BOOL removeVehiclePart(Entity vehicle,uint32_t part) {return change(vehicle,part,false);}
