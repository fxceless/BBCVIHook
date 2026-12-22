#include "script_api.h"
#include <Windows.h>
#include <fstream>
#include <cstdio>
#include <json-json.hpp>
#include <cmath>
namespace vice {Host host{};}
using namespace vice;
extern "C" int getVehicleParts(Entity,uint32_t *,int);
extern "C" int vehicleModFits(Entity,uint32_t);
extern "C" BOOL addVehiclePart(Entity,uint32_t);
extern "C" BOOL removeVehiclePart(Entity,uint32_t);
extern "C" int catalogGet(const char*,char*,int);
extern "C" int catalogGetError(char*,int);
extern "C" BOOL vehiclePartValue(uint32_t,uint32_t,float*);
extern "C" BOOL paintNearest(int,uint32_t,uint32_t*,uint32_t*,float*);
extern "C" BOOL vehiclePaintNearest(Entity,int,uint32_t,uint32_t*,uint32_t*,float*);
static bool installed=true;
static int32_t simulate(uint64_t id,const uint64_t *args,uint32_t count,uint32_t flags,BbcviResult *out) {
    if (flags!=BBCVI_RAW || args[0]!=55 || args[1]!=66) return BBCVI_BAD_ARGUMENT;
    if (count==2 && id==0xA03313B33C26950BULL) out->words[0]=1;
    else if (count==2 && id==0x6DEF2C9A2589560CULL) out->words[0]=0x6B13B6B43F959856ULL;
    else if (count==3 && id==0x2A3EF9B7C56C783AULL) out->words[0]=installed && args[2]==0xabc;
    else if (count==3 && id==0xF8D9720AB9633C40ULL) installed=true;
    else if (count==3 && id==0xBAF45734DD937C4EULL) installed=false;
    else return BBCVI_UNKNOWN_NATIVE;
    return BBCVI_OK;
}
#define CHECK(x) do { if (!(x)) {std::fprintf(stderr,"Failed %s at %d\n",#x,__LINE__);return 1;} } while (0)
int wmain(int argc,wchar_t **argv) {
    namespace fs=std::filesystem;
    if (argc==2) {
        scripts::load_parts(argv[1]);
        for (auto kind:{"vehicle","ped","weapon","kit","part"}) {
            auto len=catalogGet(kind,nullptr,0);
            CHECK(len>1);
            std::vector<char> bytes(len+1);
            CHECK(catalogGet(kind,bytes.data(),len+1)==len);
            auto list=nlohmann::json::parse(bytes.data());
            CHECK(list.is_array() && list.size()>0);
            for (auto &record:list) CHECK(record.at("kind")==kind && !record.at("key").empty());
            std::printf("%s %zu records\n",kind,list.size());
        }
        CHECK(!scripts::catalog_feature("paintNearest") && !scripts::catalog_feature("vehiclePartValue"));
        return 0;
    }
    auto root=fs::current_path()/"vehicle-test";
    fs::create_directories(root/"vice/Kerosene");
    fs::create_directories(root/"catalog");
    std::ofstream(root/"vice/Kerosene/vehicle_model_parts.txt")<<"player_story000_00|ABC,123,ABC\nother|456\n";
    std::ofstream(root/"vice/Kerosene/peds.txt")<<"Character|player_story000_00||name=Test\n";
    std::ofstream(root/"catalog/paint.tsv")<<"ABC\tblack\t\tBlack\t1\t000000\nBCD\twhite\t\tWhite\t2\tffffff\n"
        "bad!\t\t\tBroken\t1\tzzzzzz\n";
    std::ofstream(root/"catalog/part-fields.tsv")<<"ABC\t3D37E0DF\t0.675\nDEF\t3D37E0DF\tnan\n";
    scripts::load_parts(root);
    CHECK(catalogGet("missing",nullptr,0)==-1 && catalogGetError(nullptr,0)>0);
    char small[3]{'X','Y',0};
    int len=catalogGet("ped",small,3);
    CHECK(len>3 && small[0]=='X' && !catalogGetError(nullptr,0));
    std::vector<char> bytes(len+1);
    CHECK(catalogGet("ped",bytes.data(),len+1)==len && !bytes[len]);
    auto ped=nlohmann::json::parse(bytes.data()).at(0);
    CHECK(ped["key"]=="6b13b6b43f959856" && ped["name"]=="Test");
    CHECK(catalogGet("shopitem",nullptr,0)==-1 && catalogGetError(small,3)>2 && !small[2]);
    float value{};
    uint32_t part=1,rgb{};
    CHECK(!paintNearest(-1,0,&part,&rgb,&value) && part==1 && !paintNearest(3,0,&part,&rgb,&value));
    CHECK(paintNearest(1,0xffffff,&part,&rgb,&value) && part==0xabc && rgb==0 && std::abs(value-100)<.01);
    CHECK(paintNearest(2,0xffffff,&part,&rgb,&value) && part==0xbcd && value==0);
    CHECK(vehiclePartValue(0xabc,0x3d37e0df,&value) && value==.675f && !vehiclePartValue(0xdef,0x3d37e0df,&value));
    Entity v{55,66};
    CHECK(getVehicleParts(v,nullptr,0)==-1);
    BbcviApi api{};
    api.invoke=simulate;
    host.api=&api;
    host.current=[] {return host.api;};
    uint32_t item{};
    CHECK(getVehicleParts(v,nullptr,0)==1);
    CHECK(getVehicleParts(v,&item,1)==1 && item==0xabc);
    CHECK(vehicleModFits(v,item)==1 && vehicleModFits(v,2)==-1);
    CHECK(vehicleModFits(v,0x456)==0 && vehicleModFits(v,0xbcd)==1);
    CHECK(removeVehiclePart(v,item) && getVehicleParts(v,nullptr,0)==0);
    CHECK(vehiclePaintNearest(v,1,0,nullptr,nullptr,nullptr) && installed);
    CHECK(removeVehiclePart(v,item));
    CHECK(addVehiclePart(v,item) && getVehicleParts(v,nullptr,0)==1);
}
