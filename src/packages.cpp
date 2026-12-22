#include "script_api.h"
#include "preview.h"
#include "assets.h"
#include <set>
extern "C" int createTextureFromPixels(const uint32_t*,int,int);
extern "C" void releaseTexture(int);
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cctype>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <fstream>
#include <sstream>
#define EXPORT extern "C" __declspec(dllexport)
namespace packages {
namespace fs=std::filesystem;
namespace {
int copy(const std::string& s,char *out,int cap){
    if(out && cap>0){
        size_t n=std::min(size_t(cap-1),s.size());
        std::memcpy(out,s.data(),n);
        out[n]=0;
    }
    return int(s.size());
}
fs::path folder(){
    if(!scripts::root.empty())return scripts::root;
    HMODULE module{};wchar_t path[32768]{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
       reinterpret_cast<LPCWSTR>(&folder),&module) || !GetModuleFileNameW(module,path,32768))return {};
    return fs::path(path).parent_path();
}
struct Config {
    fs::path root=folder(),exe,game;
    Config(){
        for(auto name:{"BBCVIHook.ini","ViceHook.ini"}){
            auto file=root/name;
            auto read=[&](const wchar_t* key,fs::path &dst){
                wchar_t value[4096]{};
                if(dst.empty() && GetPrivateProfileStringW(L"vicerpf",key,L"",value,4096,file.c_str())){
                    fs::path p(value);dst=p.is_absolute()?p:root/p;
                }
            };
            read(L"exe",exe);read(L"game",game);
        }
        if(exe.empty())exe=root/"tools"/"vicerpf.exe";
        if(game.empty() && fs::is_regular_file(root/"game_scarlett_master.exe"))game=root;
        // A launcher install keeps the game in a separate directory. Read only
        // paths.gameDir. Never select an executable helper from launcher JSON.
        if(game.empty() && root.filename()==L"BBCVIHook" && root.parent_path().filename()==L"mods"){
            try{
                auto launcher=root.parent_path().parent_path()/"launcher-config.json";
                auto bytes=preview::file(launcher,1024*1024);
                auto doc=preview::Json::parse(bytes.begin(),bytes.end());
                auto path=fs::u8path(doc.at("paths").at("gameDir").get<std::string>());
                if(path.is_absolute() &&
                   path.root_name().wstring().size()==2 && fs::is_regular_file(path/"game_scarlett_master.exe"))
                    game=path.lexically_normal();
            }catch(...){/* Optional launcher configuration. */}
        }
    }
    std::string info() const {
        return "vicerpf: "+(fs::is_regular_file(exe)?exe.u8string():"not configured")+
            "\ngame: "+(game.empty()?"not configured":game.u8string())+
            "\nmods: "+root.u8string()+"\nloader: "+(fs::is_regular_file(root/"vicerpf_mods.dll")?"present":"not installed");
    }
};
struct Job {
    int kind;
    std::string value,output;
    int state{};
};
struct Queue {
    std::mutex gate;
    std::map<int,std::shared_ptr<Job>> history;
    std::deque<std::shared_ptr<Job>> work;
    int serial{};
    bool running{};
};
Queue& queue(){static auto *q=new Queue;return *q;}
void append(Job &job,const std::string &line){
    auto &q=queue();std::lock_guard lock(q.gate);
    if(job.output.size()<4194304)job.output.append(line,0,4194304-job.output.size());
}
struct Handle {
    HANDLE value{};
    ~Handle(){close();}
    void close(){if(value && value!=INVALID_HANDLE_VALUE)CloseHandle(value);value=nullptr;}
};
bool launchTool(Job &job,const Config &cfg,std::vector<std::wstring> args);
bool execute(Job& job){
    Config cfg;
    if(!fs::is_regular_file(cfg.exe) || _wcsicmp(cfg.exe.filename().c_str(),L"vicerpf.exe")){
        append(job,"The optional vicerpf.exe tool is not configured.\n");return false;
    }
    std::vector<std::wstring> args{cfg.exe.wstring(),L"mod"};
    if(job.kind==0){args.push_back(L"list");args.push_back(L"--json");}
    else{
        if(cfg.game.empty() || !fs::is_regular_file(cfg.game/"game_scarlett_master.exe")){
            append(job,"Set [vicerpf] game to a game directory.\n");return false;
        }
        auto path=fs::u8path(job.value);
        if(path.empty() || path.native()[0]==L'-'){append(job,"Invalid mod argument.\n");return false;}
        args.push_back(job.kind==1?L"install":L"uninstall");
        args.push_back(cfg.game.wstring());
        if(job.kind==1){
            if(path.is_relative())path=cfg.root/path;
            if(!fs::exists(path)){append(job,"Missing mod package.\n");return false;}
            path=fs::canonical(path);
        }else if(path.has_parent_path() || path.has_root_name() || path=="." || path==".."){
            append(job,"Expected a manifest name.\n");return false;
        }
        args.push_back(path.wstring());
    }
    args.push_back(L"--mods");args.push_back(cfg.root.wstring());
    return launchTool(job,cfg,std::move(args));
}
bool launchTool(Job &job,const Config &cfg,std::vector<std::wstring> args){
    if(!fs::is_regular_file(cfg.exe) || _wcsicmp(cfg.exe.filename().c_str(),L"vicerpf.exe")){
        append(job,"Configure the optional vicerpf.exe tool.");return false;
    }
    std::wstring command;
    for(const auto &arg:args){
        if(arg.find_first_of(L"\"\r\n")!=arg.npos){append(job,"Invalid argument.\n");return false;}
        if(!command.empty())command+=L' ';
        command+=L'"';command+=arg;
        for(auto i=arg.rbegin();i!=arg.rend() && *i==L'\\';++i)command+=L'\\';
        command+=L'"';
    }
    SECURITY_ATTRIBUTES attrs{sizeof(attrs),nullptr,TRUE};
    Handle input,output,readEnd,process,thread;
    if(!CreatePipe(&readEnd.value,&output.value,&attrs,0) || !SetHandleInformation(readEnd.value,HANDLE_FLAG_INHERIT,0))return false;
    input.value=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&attrs,OPEN_EXISTING,0,nullptr);
    if(input.value==INVALID_HANDLE_VALUE)return false;
    STARTUPINFOEXW start{};
    start.StartupInfo.cb=sizeof(start);
    start.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    start.StartupInfo.hStdOutput=start.StartupInfo.hStdError=output.value;start.StartupInfo.hStdInput=input.value;
    SIZE_T need{};
    InitializeProcThreadAttributeList(nullptr,1,0,&need);
    std::vector<unsigned char> storage(need);
    start.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if(!InitializeProcThreadAttributeList(start.lpAttributeList,1,0,&need))return false;
    HANDLE shared[]{input.value,output.value};
    PROCESS_INFORMATION pi{};
    bool ok=UpdateProcThreadAttribute(start.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,shared,sizeof shared,nullptr,nullptr) &&
        CreateProcessW(cfg.exe.c_str(),command.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,
            nullptr,cfg.root.c_str(),&start.StartupInfo,&pi);
    DeleteProcThreadAttributeList(start.lpAttributeList);
    if(!ok){append(job,"Could not start the archive tool.\n");return false;}
    process.value=pi.hProcess;thread.value=pi.hThread;
    output.close();input.close();
    char chunk[8192];DWORD n{};
    while(ReadFile(readEnd.value,chunk,sizeof chunk,&n,nullptr) && n)append(job,std::string(chunk,n));
    WaitForSingleObject(process.value,INFINITE);
    DWORD status{};
    return GetExitCodeProcess(process.value,&status) && status==0;
}
void work(){
    auto &q=queue();
    for(;;){
        std::shared_ptr<Job> job;
        {
            std::lock_guard lock(q.gate);
            if(q.work.empty()){q.running=false;return;}
            job=q.work.front();q.work.pop_front();job->state=1;
        }
        bool ok=false;
        try{ok=execute(*job);}catch(...){append(*job,"Invalid package path or tool failure.\n");}
        std::lock_guard lock(q.gate);
        if(!ok && job->output.empty())job->output="Package operation failed.\n";
        job->state=ok?2:-1;
    }
}
int submit(int kind,const char *input){
    try{
        auto &q=queue();
        std::lock_guard lock(q.gate);
        if(q.work.size()>=255 || q.serial==INT_MAX)return 0;
        auto job=std::make_shared<Job>();job->kind=kind;
        if(input && strnlen(input,32768)<32768)job->value=input;
        int id=++q.serial;
        q.history[id]=job;
        if(q.history.size()>256)q.history.erase(q.history.begin());
        q.work.push_back(job);
        if(!q.running){
            try{std::thread(work).detach();q.running=true;}
            catch(...){q.work.pop_back();job->state=-1;job->output="Worker unavailable.\n";}
        }
        return id;
    }catch(...){return 0;}
}
}
namespace {
#include "asset_jobs.inc"
struct Archive {
    std::string data,index;
    uint16_t files{};
    static void write(std::string& dest,uint32_t value,int width=4){
        for(int n=0;n<width;n++){dest.push_back(char(value&255));value>>=8;}
    }
    static uint32_t checksum(const std::string &s){
        static const auto table=[]{
            std::array<uint32_t,256> lut{};
            for(uint32_t i=0;i<256;i++){
                uint32_t x=i;
                for(int j=0;j<8;j++) x=(x>>1)^((x&1)?0xedb88320:0);
                lut[i]=x;
            }
            return lut;
        }();
        uint32_t state=~0u;
        for(unsigned char c:s)state=(state>>8)^table[(state^c)&255];
        return ~state;
    }
    void put(const std::string& name,const std::string& content){
        if(name.size()>512 || data.size()+content.size()>33554432 || files>=128)return;
        auto offset=uint32_t(data.size());
        std::string shared;
        write(shared,20,2);write(shared,2048,2);write(shared,0,2);
        write(shared,0,2);write(shared,33,2);
        write(shared,checksum(content));
        write(shared,uint32_t(content.size()));write(shared,uint32_t(content.size()));
        write(shared,uint32_t(name.size()),2);write(shared,0,2);
        write(data,0x04034b50);data+=shared;data+=name;data+=content;
        write(index,0x02014b50);write(index,20,2);index+=shared;
        index.append(10,'\0');write(index,offset);index+=name;
        ++files;
    }
    void complete(){
        auto offset=uint32_t(data.size());data+=index;
        write(data,0x06054b50);write(data,0);write(data,files,2);write(data,files,2);
        write(data,uint32_t(index.size()));write(data,offset);write(data,0,2);
    }
};
std::string scrub(std::string text){
    wchar_t home[32768]{};
    if(GetEnvironmentVariableW(L"USERPROFILE",home,32768)){
        auto path=fs::path(home).u8string();
        for(int round=0;round<2 && !path.empty();round++){
            size_t start=0;
            while((start=text.find(path,start))!=text.npos){text.replace(start,path.size(),"%USERPROFILE%");start+=13;}
            std::replace(path.begin(),path.end(),'\\','/');
        }
    }
    std::istringstream lines(text);std::string out,line;
    while(std::getline(lines,line)){
        auto lower=line;
        std::transform(lower.begin(),lower.end(),lower.begin(),[](unsigned char c){return char(std::tolower(c));});
        for(auto word:{"password","authorization:","access_token","api_key","apikey","refresh_token","client_secret","cookie:"})
            if(lower.find(word)!=lower.npos){line="[private setting removed]";break;}
        out+=line;out+='\n';
    }
    return out;
}
void collect(Archive &zip,const fs::path &root){
    std::ostringstream info,mods;
    info<<"BBCVIHook 0.5.9.4\nTitle stamp "<<std::hex<<vice::host.stamp<<"\nImage size "<<vice::host.image_size
        <<"\nNative count "<<std::dec<<vice::host.native_count<<"\n"<<Config{}.info()<<"\n";
    auto add=[&](const fs::path& file,const std::string &name,size_t cap){
        if(!fs::is_regular_file(file) || fs::is_symlink(file))return;
        std::ifstream input(file,std::ios::binary|std::ios::ate);
        if(!input || input.tellg()<0)return;
        auto n=std::min(size_t(input.tellg()),cap);
        std::string bytes(n,'\0');input.seekg(-std::streamoff(n),std::ios::end);
        if(input.read(bytes.data(),std::streamsize(n)) && bytes.find('\0')==bytes.npos)zip.put(name,scrub(std::move(bytes)));
    };
    size_t seen=0;
    for(auto &entry:fs::recursive_directory_iterator(root,fs::directory_options::skip_permission_denied)){
        if(++seen>50000)break;
        if(entry.is_symlink() || !entry.is_regular_file())continue;
        auto path=entry.path();
        auto relative=path.lexically_relative(root).generic_u8string();
        if(relative.rfind("BBCVIHook-support-",0)==0 || relative.rfind("scripts/.data/",0)==0)continue;
        std::error_code ec;
        auto n=entry.file_size(ec);if(ec)continue;
        auto stamp=entry.last_write_time(ec);if(ec)continue;
        mods<<relative<<"\t"<<n<<"\t"<<stamp.time_since_epoch().count()<<"\n";
        if(path.extension()==".asi" || path.extension()==".dll")info<<"Plugin "<<relative<<"\n";
        if(path.parent_path()==root || path.parent_path()==root/"logs" || path.parent_path()==root/"vice"){
            if(path.extension()==".log" || path.filename()=="crash.txt" || path.extension()==".ini")
                add(path,relative,path.filename()=="vise.log"?4194304:1048576);
        }
    }
    zip.put("info.txt",scrub(info.str()));
    zip.put("mods.txt",scrub(mods.str()));
}
}
EXPORT BOOL supportBundle(char *out,int cap){
    copy("",out,cap);
    try{
        auto root=folder();
        if(root.empty() || !fs::is_directory(root))return FALSE;
        Archive archive;
        collect(archive,root);
        archive.complete();
        SYSTEMTIME t{};GetLocalTime(&t);
        char name[128];
        std::snprintf(name,sizeof name,"BBCVIHook-support-%04d%02d%02d-%02d%02d%02d-%03d.zip",
            t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
        auto path=root/name;
        Handle file;
        file.value=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file.value==INVALID_HANDLE_VALUE)return FALSE;
        DWORD len{};
        if(!WriteFile(file.value,archive.data.data(),DWORD(archive.data.size()),&len,nullptr) || len!=archive.data.size()){
            file.close();DeleteFileW(path.c_str());return FALSE;
        }
        copy(path.u8string(),out,cap);return TRUE;
    }catch(...){return FALSE;}
}
bool readerAvailable(){return assets().reader.load();}
void connect_reader(){
    if(!vice::host.image || vice::host.stamp!=0x6af783d4 || vice::host.image_size!=0xb06d000)return;
    using Register=int(*)(decltype(&bbc_texture_source_v1));
    auto connect=reinterpret_cast<Register>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_stream_v1"));
    bool ok=connect && connect(bbc_texture_source_v1)==1;
    assets().reader=ok;
    if(vice::host.api->log)vice::host.api->log(ok?"BBC title texture reader connected":"BBC title texture reader unavailable");
}
void release_assets(){
    auto &a=assets();std::lock_guard lock(a.lock);
    for(auto &[_,entry]:a.previews)if(entry->texture>=0)releaseTexture(entry->texture);
    a.swaps.clear();a.has_swaps=false;a.work.clear();a.previews.clear();a.budget=0;a.issue.clear();
}
EXPORT int rpfModList(){return submit(0,nullptr);}
EXPORT int rpfModInstall(const char *path){return submit(1,path);}
EXPORT int rpfModUninstall(const char *name){return submit(2,name);}
EXPORT int rpfModInfo(char *out,int cap){
    try{return copy(Config{}.info(),out,cap);}catch(...){return copy("Archive configuration unavailable",out,cap);}
}
EXPORT int rpfModJobState(int key){
    auto &q=queue();std::lock_guard lock(q.gate);
    auto it=q.history.find(key);
    return it!=q.history.end()?it->second->state:-2;
}
EXPORT int rpfModJobOutput(int key,char* out,int cap){
    auto &q=queue();std::lock_guard lock(q.gate);
    auto it=q.history.find(key);
    if(it==q.history.end()){copy("",out,cap);return -1;}
    return copy(it->second->output,out,cap);
}
}
