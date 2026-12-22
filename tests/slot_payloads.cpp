#include "story_slots.h"
#include "saves.h"
#include "vice.h"
#include <json-json.hpp>
#include <algorithm>
#include <map>
#include <cstdio>
namespace fs=std::filesystem;
namespace vice {
Host host{};
RestoreCycle cycle;
const RestoreCycle &story_load(){return cycle;}
uint64_t story_writes(){return 0;}
}
namespace fixture{
using Json=nlohmann::json;
fs::path sources;
void log(const std::string &s){std::puts(s.c_str());}
bool redirected(const fs::path &p){
    auto attr=GetFileAttributesW(p.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_REPARSE_POINT);
}
#define BBC_PAYLOAD_TEST
#include "save_blobs.inc"
void publish(const fs::path &root,int slot,int v,bool valid=true){
    auto name=slots::label(slot);
    auto p=root/(name+"~0123456789abcdef")/("v"+std::to_string(v));
    fs::create_directories(p);
    std::ofstream file(p/"manifest",std::ios::binary);
    for(auto word:{name,name,std::string("Save Game Data")}){
        uint32_t n=uint32_t(word.size());
        file.write(reinterpret_cast<char*>(&n),4);
        file.write(word.data(),n);
    }
    if(valid)std::ofstream(p/"0")<<"fixture";
}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"failed %s at %d\n",#x,__LINE__);return 1;}}while(false)
int run(const fs::path &root){
    sources=root/"mods"/"BBCVIHook"/"scripts";
    fs::create_directories(sources);
    auto profile=root/"data"/"7952987A"/"saves"/"0000000000000001"/"00000000-0000-0000-0000-00007952987a";
    CHECK(slots::number("SARC0016")==-1 && slots::number("PARC0001")==-1 && slots::number("SARC0015")==15);
    publish(profile,0,1);publish(profile,1,1);
    vice::host.image=1;
    auto &cycle=vice::cycle;
    openPayloads();CHECK(!syncPayloads());
    cycle.observe(0,0,0);CHECK(syncPayloads());
    payloads.records["credit"]="first";
    cycle.writing=1;session.tick(cycle,1,1);
    publish(profile,1,2,false);session.tick(cycle,1,300);
    CHECK(session.armed);
    publish(profile,1,2);session.tick(cycle,1,600);
    CHECK(!session.armed && !fs::exists(sources/".data"/"BBCVIHook.saves"));
    auto old=payloads.generation;
    payloads.records["credit"]="second";
    cycle.writing=15;session.tick(cycle,2,900);publish(profile,15,1);
    session.tick(cycle,2,1200);
    auto load=[&](int id){
        cycle.observe(1,0,id);if(syncPayloads())return false;
        cycle.observe(0,0,id);return syncPayloads();
    };
    CHECK(load(1) && payloads.records.at("credit")=="first" && payloads.generation>old);
    CHECK(load(0) && payloads.records.empty());
    CHECK(load(15) && payloads.records.at("credit")=="second");
    openPayloads();CHECK(syncPayloads() && payloads.records.at("credit")=="second");
    CHECK(load(1) && payloads.records.at("credit")=="first");
    std::puts("Manual saves, autosave, stalled commits and slot switch passed");
    return 0;
}
}
int main(int argc,char **argv){
    if(argc>1){
        // Optional read-only inspection of existing container manifests.
        if(argc!=3 || std::string(argv[1])!="--check-index")return 2;
        slots::Index index;
        if(!index.open(fs::path(argv[2])))return 3;
        int count=0;
        for(int i=0;i<16;i++)if(!index.file(i).empty()){
            ++count;
            std::printf("Recognized %s\n",slots::label(i).c_str());
        }
        std::printf("%d complete story slots recognized\n",count);
        return count?0:4;
    }
    auto root=fs::current_path()/("bbcvi-slot-fixture-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    if(!fs::create_directory(root))return 1;
    int ret=1;
    try{ret=fixture::run(root);}catch(const std::exception &error){std::fprintf(stderr,"Slot error: %s\n",error.what());}
    fs::remove_all(root);
    return ret;
}
