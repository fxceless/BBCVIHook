#include "releases.h"
#include "script_api.h"
#include <winhttp.h>
#include <json-json.hpp>
#include <filesystem>
#include <thread>
#include <mutex>
#include <map>
#include <vector>
#pragma comment(lib,"winhttp.lib")
#define EXPORT extern "C" __declspec(dllexport)
extern "C" void drawText(const char*,float,float,float,uint32_t,int);
namespace releases {
namespace fs=std::filesystem;
namespace {
struct Entry {Version result{};std::string repo,prefix;};
struct Tracker {
    std::mutex gate;
    std::map<std::wstring,Entry> sources;
    std::vector<Version> results;
    fs::path settings;
    int answer=-1,status=0,requests=0;
    bool remind=true,autoCheck=false;
    ULONGLONG last=0,first=0;
    unsigned generation{};
};
Tracker& tracker(){static auto *s=new Tracker;return *s;}
struct Http {
    HINTERNET h;
    ~Http(){if(h)WinHttpCloseHandle(h);}
};
std::string read(const fs::path &ini,const wchar_t *section,const wchar_t *field){
    wchar_t buf[512]{};
    auto size=GetPrivateProfileStringW(section,field,L"",buf,512,ini.c_str());
    if(size>=511)return {};
    return fs::path(buf).u8string();
}
template<size_t N> void copy(char (&out)[N],const std::string &s){
    auto n=std::min(N-1,s.size());std::memcpy(out,s.data(),n);out[n]=0;
}
void fetch(Entry &e,unsigned generation){
    if(!repository(e.repo))return;
    Http session{WinHttpOpen(L"BBCVIHook/0.5.9.3",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if(!session.h)return;
    WinHttpSetTimeouts(session.h,3500,3500,3500,5000);
    Http github{WinHttpConnect(session.h,L"api.github.com",INTERNET_DEFAULT_HTTPS_PORT,0)};
    if(!github.h)return;
    auto uri=L"/repos/"+std::wstring(e.repo.begin(),e.repo.end())+L"/releases/latest";
    Http rq{WinHttpOpenRequest(github.h,L"GET",uri.c_str(),nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE)};
    if(!rq.h)return;
    DWORD disable=WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_AUTHENTICATION;
    if(!WinHttpSetOption(rq.h,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable))return;
    {
        auto &s=tracker();std::lock_guard lock(s.gate);
        if(s.answer!=1 || generation!=s.generation)return;
        ++s.requests;
    }
    if(!WinHttpSendRequest(rq.h,nullptr,0,nullptr,0,0,0) || !WinHttpReceiveResponse(rq.h,nullptr))return;
    DWORD code{},size=sizeof code;
    if(!WinHttpQueryHeaders(rq.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&size,nullptr)||code!=200)return;
    std::string data;
    for(;;){
        char part[8192];DWORD n{};
        if(!WinHttpReadData(rq.h,part,sizeof part,&n)||data.size()+n>1048576)return;
        if(!n)break;
        data.append(part,n);
    }
    auto doc=nlohmann::json::parse(data,nullptr,false);
    if(!doc.is_object())return;
    auto tag=doc.value("tag_name",""),url=doc.value("html_url","");
    if(tag.empty() || url.rfind("https://github.com/",0)!=0)return;
    auto &v=e.result;
    copy(v.latest,tag);copy(v.url,url);v.answered=1;
    v.newer=newer(tag,v.current);
    if(e.prefix.empty() || !doc.contains("assets"))return;
    for(auto &file:doc["assets"]){
        auto name=file.value("name","");
        if(name.rfind(e.prefix,0))continue;
        copy(v.file,name);
        auto digest=file.value("digest","");
        if(digest.size()==71 && !digest.rfind("sha256:",0) &&
            digest.find_first_not_of("abcdefABCDEF0123456789",7)==digest.npos)copy(v.digest,digest.substr(7));
        break;
    }
}
void check(std::vector<Entry> list,unsigned generation){
    auto &s=tracker();
    try{
        std::vector<Version> results;
        for(auto& e:list){
            {std::lock_guard lock(s.gate);if(s.answer!=1 || s.generation!=generation)break;}
            try{fetch(e,generation);}catch(...){}
            results.push_back(e.result);
        }
        std::lock_guard lock(s.gate);
        if(generation==s.generation && s.answer==1)s.results.swap(results);
        s.status=2;
    }catch(...){std::lock_guard lock(s.gate);s.status=2;}
}
}
void start(const wchar_t *root){
    auto &s=tracker();std::lock_guard lock(s.gate);
    s.settings=fs::path(root)/"BBCVIHook.ini";
    auto preference=read(s.settings,L"updates",L"check");
    s.answer=preference=="1"?1:preference=="0"?0:-1;
    s.first=GetTickCount64();
    auto& bbc=s.sources[L""];
    copy(bbc.result.name,"BBCVIHook");copy(bbc.result.current,"0.5.9.3");
    bbc.repo=read(s.settings,L"updates",L"github");
    bbc.prefix="BBCVIHook";
}
void manifest(const wchar_t *file){
    fs::path path=file;
    auto ini=path;ini.replace_extension(L".manifest.ini");
    Entry e;
    e.repo=read(ini,L"plugin",L"github");
    if(!repository(e.repo))return;
    e.prefix=read(ini,L"plugin",L"asset");
    copy(e.result.name,path.filename().u8string());
    copy(e.result.current,read(ini,L"plugin",L"version"));
    auto &s=tracker();std::lock_guard lock(s.gate);
    if(s.sources.size()<256)s.sources[path.wstring()]=e;
}
EXPORT int updatesState(){
    auto &s=tracker();std::lock_guard lock(s.gate);return s.answer;
}
EXPORT void updatesAnswer(BOOL yes){
    auto &s=tracker();std::lock_guard lock(s.gate);
    if(s.settings.empty())return;
    s.answer=yes?1:0;
    ++s.generation;
    if(!yes)s.results.clear();
    WritePrivateProfileStringW(L"updates",L"check",yes?L"1":L"0",s.settings.c_str());
}
EXPORT BOOL updatesCheck(){
    auto &s=tracker();std::lock_guard lock(s.gate);
    const auto now=GetTickCount64();
    if(s.answer!=1 || s.status==1 || (s.last && now-s.last<60000))return FALSE;
    try{
        std::vector<Entry> entries;
        for(auto &pair:s.sources)entries.push_back(pair.second);
        std::thread(check,std::move(entries),s.generation).detach();
        s.status=1;s.last=now;s.autoCheck=true;return TRUE;
    }catch(...){return FALSE;}
}
EXPORT int updatesStatus(int *count){
    auto &s=tracker();std::lock_guard lock(s.gate);
    if(count)*count=s.requests;
    return s.status;
}
EXPORT int updatesList(Version *out,int cap){
    auto &s=tracker();std::lock_guard lock(s.gate);
    if(out && cap>0)std::copy_n(s.results.begin(),std::min(int(s.results.size()),cap),out);
    return int(s.results.size());
}
bool reminder(int flag){
    auto &s=tracker();std::lock_guard lock(s.gate);
    if(flag>=0)s.remind=flag!=0;
    return s.remind;
}
void tick(){
    auto &s=tracker();
    bool startNow=false,alert=false;
    {
        std::lock_guard lock(s.gate);
        if(s.answer!=1)return;
        startNow=!s.autoCheck && GetTickCount64()-s.first>15000;
        alert=s.remind && std::any_of(s.results.begin(),s.results.end(),[](const auto& v){return v.newer!=0;});
    }
    if(startNow)updatesCheck();
    if(alert)drawText("Mod update available",.97f,.93f,.018f,0xffdf88ff,2);
}
}
