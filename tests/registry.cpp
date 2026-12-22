#include "vice.h"
#include <Windows.h>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

using namespace vice;
extern "C" {
int rpfModInfo(char*,int);
int rpfModJobState(int);
int rpfModJobOutput(int,char*,int);
int rpfModInstall(const char*);
int rpfModUninstall(const char*);
int updatesState();
int updatesStatus(int*);
BOOL updatesCheck();
int updatesList(void*,int);
}
struct Item {
    uint32_t size;
    int kind;
    const char *label,*options;
    int value,low,high,step,page;
    void (*select)(int,int,int,void*);
    void *context;
};
extern "C" {
float getPluginTime(int,float*);
int getPluginNeeds(int,char*,int);
void bbc_vice_result_v1(const char*,uint32_t);
void bbc_vice_cost_v1(const char*,float);
BOOL bbc_vice_check_v1(const wchar_t*);
BOOL phoneAppAdd(uint32_t,uint64_t);
BOOL phoneAppRemove(uint32_t);
int phoneAppShown(uint32_t);
int phoneHomeGeneration();
uint32_t phoneFocusedApp();
int hudHint(const char*,const char*,float);
void hudHintClear(int);
int hudMessageStatus(int);
BOOL audioState(int,uint64_t*,float*);
bool bbc_vice_bind_v1(const Host*,const wchar_t*);
void bbc_vice_start_v1();
void bbc_vice_frame_v1();
int menuPageAdd(HMODULE,const char*);
int menuItemAdd(int,const Item*);
int menuPageInfo(int,char*,int);
int menuPageList(int*,int);
BOOL menuItemUse(int,int,int);
BOOL menuItemSet(int,int,int);
int menuItemInfo(int,int,Item*,char*,int,char*,int);
uint32_t menuRegistryVersion();
BOOL menuPageOpen(int);
int menuTakeOpen();
int inputClaim(HMODULE,const char*,const int*,int,const char*);
void inputRelease(int);
int inputConflicts(int,char*,int);
int inputOwnerTop(char*,int);
BOOL inputOwnerIsTop(int);
int inputOwnerPush(HMODULE,const char*,uint32_t);
BOOL inputOwnerPop(int);
int getHookFeature(const char*);
uint32_t radioStationNow();
int64_t moneyGet(int);
BOOL radioStationTune(uint32_t);
int getGameBuildName(char*,int);
int getHookBuild(char*,int);
BOOL textLabelSet(uint32_t,const char*);
int textLabelGet(uint32_t,char*,int);
void textLabelClear(uint32_t);
int mapMarkerAdd(Position,uint32_t);
int mapMarkerAddForEntity(Entity,uint32_t);
BOOL mapMarkerMove(int,Position);
BOOL mapMarkerName(int,uint32_t);
BOOL mapMarkerColour(int,uint32_t);
BOOL mapMarkerScale(int,float);
BOOL mapMarkerSprite(int,uint32_t);
BOOL mapMarkerRemove(int);
BOOL entityOwnerSet(Entity,const char*);
int entityOwnerGet(Entity,char*,int);
int entitiesOwnedBy(const char*,Entity*,int);
BOOL timecycleSet(uint32_t,float);
void timecycleClear();
BOOL hudObjective(const char*,int);
BOOL hudObjectiveClear();
int hudObjectiveGet(char*,int);
int alertOpen(const char*,const char*,const char*);
BOOL alertUpdate(int,const char*,const char*,const char*);
int alertPoll(int);
int alertState(int);
BOOL alertClose(int);
int settingsSectionAdd(const char*);
BOOL settingsSectionRemove(int);
int settingsRowAdd(int,const char*,void(*)(int,void*),void*);
BOOL settingsRowRemove(int);
int pauseRowAdd(const char*,const char*,void(*)(int,void*),void*);
BOOL pauseRowRemove(int);
}
#define CHECK(x) if (!(x)) {std::fprintf(stderr,"Failed %d: %s\n",__LINE__,#x);return 1;}
namespace {
int marker=20,callbacks,labels,moves,changes,clears;
BbcviApi api{};
void (*toggle)(bool);
int triggered{};
bool driving{};
uint32_t station{};
int32_t simulate(uint64_t id,const uint64_t *a,uint32_t n,uint32_t,BbcviResult *r) {
    if (r) r->words[0]=1;
    switch(id) {
        case 0x6471F11FF69D8A77ULL:r->words[0]=31;r->words[1]=47;break;
        case 0x5C09919CEC2DCB5DULL:
            if (n!=2 || a[0]!=31 || a[1]!=47) return BBCVI_BAD_ARGUMENT;
            r->words[0]=0xc0000002;break;
        case 0xF130826A5222E183ULL:
            if (n!=3 || a[0]!=0xc0000002 || a[1]!=0x7c407083) return BBCVI_BAD_ARGUMENT;
            switch(a[2]) {
                case 0x96f2de61:r->words[0]=33;break;
                case 0xa1768710:r->words[0]=31;break;
                case 0x545aa73a:r->words[0]=15;break;
                case 0x3cc9bcdc:r->words[0]=0x123456789LL;break;
                default:return BBCVI_BAD_ARGUMENT;
            }
            break;
        case 0xE5D157829F6B52FEULL:
            if (n!=3 || a[0]!=31 || a[1]!=47 || a[2]) return BBCVI_BAD_ARGUMENT;
            r->words[0]=driving?123:0;r->words[1]=driving?77:0;break;
        case 0x0329D4DB2FC4C2D5ULL:r->words[0]=8;break;
        case 0x54A9D57ABE784094ULL:
            if (n!=2 || a[0]!=123 || a[1]!=77) return BBCVI_BAD_ARGUMENT;
            r->words[0]=station;break;
        case 0xBB4785FF35F169D8ULL:
            if (n!=5 || a[0]!=123 || a[1]!=77 || a[3] || a[4]) return BBCVI_BAD_ARGUMENT;
            if (a[2]==1) r->words[0]=0;
            else station=uint32_t(a[2]);
            break;
        case 0x333B03B7D4BE2E66ULL:
            if (n!=2 || a[0]!=7 || a[1]!=1) return BBCVI_BAD_ARGUMENT;
            r->words[0]=12;break;
        case 0xD1F0E9882BD42914ULL: if (n!=2 || a[0]!=41) return BBCVI_BAD_ARGUMENT;break;
        case 0x6C660BB25792A0F9ULL: {
            Position p{1,2,3,0};std::memcpy(r->words,&p,sizeof(p));break;
        }
        case 0x09692FFDAAB262ACULL:
            if (n!=3 || a[1]!=0x400000003f800000ULL || a[2]!=0x40400000u) return BBCVI_BAD_ARGUMENT;
            r->words[0]=++marker;break;
        case 0x1DC2B631B0098B0AULL:++moves;break;
        case 0xB8555AB50D3C3625ULL:if (!n || !*reinterpret_cast<uint32_t*>(a[0])) return BBCVI_BAD_ARGUMENT;break;
        case 0xDF6B189FEBC2F881ULL:++changes;break;
        case 0x29CB6E04F1C0B50DULL:++clears;break;
    }
    return BBCVI_OK;
}
void choose(int page,int index,int value,void *p) {
    if (p==&callbacks && value==2 && menuItemSet(page,index,1)) ++callbacks;
}
}
int main() {
    CHECK(LoadLibraryA(TEST_BBC))
    api.abi=BBCVI_ABI;api.size=sizeof(api);
    api.log=[](const char*){};
    api.invoke=simulate;
    api.has_native=[](uint64_t){return true;};
    api.register_switch=[](const char*,const char*,const char*,const char*,bool(*)(),void(*set)(bool)){toggle=set;};
    api.set_label=[](uint32_t,const uint8_t*,size_t){++labels;};
    Host source{sizeof(Host),&api,[](void*,Entry){},[](uint32_t){},[](uint64_t){},[](uint64_t){},
        []()->const uint64_t*{return nullptr;},[]()->const BbcviApi*{return &api;},0,0,0x6AF783D4};
    CHECK(bbc_vice_bind_v1(&source,nullptr))
    int requests=-1;
    CHECK(updatesState()==-1 && !updatesCheck() && updatesStatus(&requests)==0 && requests==0 && updatesList(nullptr,0)==0)
    char report[512]{};
    CHECK(rpfModInfo(report,512)>0 && std::strstr(report,"mods:") && rpfModJobState(-10)==-2)
    CHECK(rpfModJobOutput(-10,report,512)==-1 && !*report)
    int aJob=rpfModInstall(nullptr),bJob=rpfModUninstall("../not-a-package");
    CHECK(aJob>0 && bJob>aJob)
    for(int pause=0;pause<100 && rpfModJobState(bJob)>=0;pause++)Sleep(10);
    CHECK(rpfModJobState(aJob)==-1 && rpfModJobState(bJob)==-1 && rpfModJobOutput(aJob,report,512)>0)
    CHECK(!phoneAppAdd(7,42) && !audioState(-1,nullptr,nullptr))
    char out[80]{};
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("bbc-manifest-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(dir))
    auto ini=dir/"Probe.manifest.ini";
    std::ofstream(ini)<<"[plugin]\nexports=menuItemUse, notAMethod\ntools=missing_bbc_test.exe\nmin_vicehook=99.1.0\n";
    CHECK(!bbc_vice_check_v1((dir/"Probe.asi").c_str()))
    bbc_vice_result_v1("Probe.asi",0x20564802u);
    char errors[512]{};
    CHECK(getPluginNeeds(0,errors,512)>0 && strstr(errors,"notAMethod") && strstr(errors,"missing_bbc_test") && strstr(errors,"99.1.0"))
    CHECK(getPluginTime(0,nullptr)<0 && getPluginNeeds(2,out,80)==-1)
    std::ofstream(dir/"Works.manifest.ini")<<"[plugin]\nexports=menuItemUse, getPluginTime\nmin_vicehook=0.5.5\n";
    CHECK(bbc_vice_check_v1((dir/"Works.asi").c_str()))
    fs::remove(ini);fs::remove(dir/"Works.manifest.ini");fs::remove(dir);
    bbc_vice_result_v1("Works.asi",0);
    CHECK(getPluginNeeds(1,out,80)==0 && !out[0])
    bbc_vice_cost_v1("Works.asi",2.25f);bbc_vice_cost_v1("Works.asi",1.25f);
    CHECK(getHookFeature("inputClaim")==1 && getHookFeature("notAnExport")==-1)
    CHECK(!getHookFeature("textureSwapAdd") && !getHookFeature("textureReplace") && !getHookFeature("uiPictureSwap"))
    CHECK(getGameBuildName(out,4)>4 && !strcmp(out,"Xbo") && getHookBuild(out,80)>8)
    CHECK(textLabelSet(123,"Hello") && textLabelGet(123,out,4)==5 && !strcmp(out,"Hel"))
    textLabelClear(123);
    CHECK(labels==2 && !textLabelGet(123,out,80))
    int first=inputOwnerPush(nullptr,"Shop",3),last=inputOwnerPush(nullptr,"Confirm",7);
    CHECK(first && last && !inputOwnerIsTop(first) && inputOwnerTop(out,80)==last && !strcmp(out,"Confirm"))
    CHECK(inputOwnerPop(last) && inputOwnerIsTop(first) && inputOwnerPop(first) && !inputOwnerPop(first))
    int keys[]{VK_SHIFT,'Z'}, reverse[]{'Z',VK_SHIFT};
    int tooMany[]{VK_SHIFT,VK_MENU,VK_CONTROL,'Z'};
    CHECK(!inputClaim(nullptr,"test",tooMany,4,"invalid"))
    int a=inputClaim(nullptr,"one",keys,2,"Open"),b=inputClaim(nullptr,"two",reverse,2,"Map");
    CHECK(a && b && inputConflicts(a,out,80)==1 && strstr(out,"Map"))
    inputRelease(b);
    CHECK(inputConflicts(a,out,80)==0 && inputConflicts(b,out,80)==-1)
    keys[0]=VK_F5;
    CHECK(inputConflicts(inputClaim(nullptr,"mod",keys,1,"Use"),out,80)==1)
    auto page=menuPageAdd(nullptr,"Shop");
    Item item{sizeof(Item),2,"Product","a\nb\nc",0,0,0,0,0,choose,&callbacks};
    CHECK(page && menuItemAdd(page,&item)==0 && menuPageList(nullptr,0)==1 && menuPageInfo(page,out,80)==1)
    CHECK(menuPageOpen(page) && menuTakeOpen()==page && !menuTakeOpen())
    auto version=menuRegistryVersion();
    CHECK(!menuItemUse(page,0,2) && !mapMarkerAdd({1,2,3,0},0))
    int group=settingsSectionAdd("Test");
    int row=settingsRowAdd(group,"Toggle",[](int,void*){++triggered;},nullptr);
    CHECK(row && toggle)
    toggle(true);
    auto pause=pauseRowAdd("Test","Pause",[](int,void*){++triggered;},nullptr);
    CHECK(pause && toggle)
    toggle(true);
    CHECK(!triggered)
    CHECK(!radioStationNow() && !radioStationTune(999))
    CHECK(moneyGet(0)==-1)
    bbc_vice_start_v1();
    CHECK(moneyGet(-1)==-1 && moneyGet(4)==-1 && moneyGet(0)==33 && moneyGet(1)==31 &&
        moneyGet(2)==15 && moneyGet(3)==0x123456789LL && getHookFeature("moneyGet")==1)
    CHECK(!radioStationTune(999) && radioStationNow()==8)
    driving=true;
    CHECK(radioStationTune(0xfacade09) && radioStationNow()==0xfacade09)
    CHECK(!radioStationTune(1) && radioStationNow()==0xfacade09)
    CHECK(radioStationTune(0) && radioStationNow()==8)
    driving=false;
    CHECK(!phoneAppAdd(0,42) && phoneAppAdd(9,42) && phoneHomeGeneration()==18)
    CHECK(phoneAppShown(9)==2 && phoneFocusedApp()==9 && phoneAppRemove(9) && phoneAppShown(9)<0)
    int notification=hudHint("Title","Test",1.f);
    CHECK(notification && hudMessageStatus(notification)==12)
    hudHintClear(notification);
    CHECK(hudMessageStatus(notification)==-1)
    CHECK(triggered==2 && pauseRowRemove(pause) && settingsRowRemove(row) && settingsSectionRemove(group))
    CHECK(menuItemUse(page,0,5) && callbacks==1 && menuRegistryVersion()>version)
    CHECK(menuItemInfo(page,0,&item,out,80,nullptr,0)==2 && !item.select && !item.context && item.value==1)
    CHECK(hudObjective("Task",3000) && hudObjectiveGet(out,80)==4 && hudObjectiveClear())
    int prompt=alertOpen("Test","Body","A\nB");
    CHECK(prompt && alertState(prompt)==1 && !alertPoll(prompt) && alertUpdate(prompt,nullptr,"Edited",nullptr))
    CHECK(alertClose(prompt) && alertState(prompt)==-1 && !alertOpen("X","Y","a\nb\nc\nd\ne"))
    Entity e{41,2},target{};
    CHECK(entityOwnerSet(e,"mod") && entitiesOwnedBy("mod",&target,1)==1 && target.low==41 && target.high==2)
    CHECK(entityOwnerGet(e,out,80)==3 && entityOwnerSet(e,nullptr) && !entityOwnerSet(e,nullptr))
    int id=mapMarkerAddForEntity(e,0);
    CHECK(id==21 && !mapMarkerMove(999,{}) && mapMarkerName(id,12) && mapMarkerSprite(id,42))
    CHECK(mapMarkerColour(id,11) && mapMarkerColour(id,0) && mapMarkerScale(id,2) && !mapMarkerScale(id,11))
    CHECK(!mapMarkerAdd({NAN,2,3,0},1) && timecycleSet(123,.3f))
    timecycleClear();
    CHECK(changes==1 && clears==1)
    bbc_vice_frame_v1();
    float most{};
    CHECK(getPluginTime(1,&most)==3.5f && most==3.5f)
    bbc_vice_start_v1();
    CHECK(moves==1 && mapMarkerMove(id,{4,5,6,0}) && moves==2)
    bbc_vice_frame_v1();
    bbc_vice_start_v1();
    CHECK(moves==2 && mapMarkerRemove(id) && !mapMarkerRemove(id))
    bbc_vice_frame_v1();
}
