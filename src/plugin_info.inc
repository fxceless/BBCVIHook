namespace {
// Time is charged only while a callback or fiber is running. The window
// includes frames where a client is asleep as zero-cost frames.
struct Meter {
    struct Point {ULONGLONG at;float ms;};
    std::deque<Point> frames;
    float current{};
    bool warned{};
    void prune(ULONGLONG now) {
        while (!frames.empty() && (frames.front().at+2000<now || frames.size()>=2048)) frames.pop_front();
    }
    float average(float *peak) {
        auto now=GetTickCount64();
        prune(now);
        float total=0,max=0;
        unsigned count=0;
        for (auto &p:frames) {
            max=std::max(max,p.ms);
            if (p.at+1000>=now) {total+=p.ms;++count;}
        }
        if (peak) *peak=max;
        return count?total/count:0;
    }
};
std::map<string,Meter> clocks;
std::map<string,string> needs;
}
EXPORT void bbc_vice_cost_v1(const char *name,float ms) {
    if (!name || !std::isfinite(ms) || ms<0) return;
    std::lock_guard guard(lock);
    auto it=clocks.find(name);
    if (it!=clocks.end()) it->second.current+=ms;
}
void vice::plugin_frame_costs() {
    std::vector<string> warnings;
    {
        std::lock_guard guard(lock);
        const auto now=GetTickCount64();
        for (auto &[name,c]:clocks) {
            c.prune(now);
            c.frames.push_back({now,c.current});
            if (!c.warned && c.current>5) {warnings.push_back(name);c.warned=true;}
            c.current=0;
        }
    }
    for (auto &name:warnings) if (host.api && host.api->log)
        host.api->log(("Plugin took over 5 ms in a frame: "+name).c_str());
}
EXPORT float getPluginTime(int index,float *most) {
    std::lock_guard guard(lock);
    if (most) *most=0;
    if (index<0 || size_t(index)>=attempts.size() || attempts[index].second) return -1;
    return clocks.at(attempts[index].first).average(most);
}
EXPORT int getPluginNeeds(int index,char *out,int cap) {
    std::lock_guard guard(lock);
    if (index<0 || size_t(index)>=attempts.size()) return -1;
    auto &entry=attempts[index];
    auto it=needs.find(entry.first);
    return copy_to(entry.second==0x20564802u && it!=needs.end()?it->second:string{},out,cap);
}
EXPORT BOOL bbc_vice_check_v1(const wchar_t *file) {
    namespace fs=std::filesystem;
    if (!file || !*file) return FALSE;
    auto path=fs::path(file);
    // Also prepare the resolver for native-only installs. Dynamic clients
    // often carry the export name as a GetProcAddress string.
    if(stock::profile(host) && !screen::imagesReady() && !vice::script_thread()){
        std::ifstream input(path,std::ios::binary);
        constexpr char name[]="uiPictureSwap";
        std::array<char,32768+sizeof name> chunk{};
        size_t carry=0;
        while(input){
            input.read(chunk.data()+carry,32768);
            size_t total=carry+size_t(input.gcount());
            if(std::string_view(chunk.data(),total).find(name)!=std::string_view::npos){
                screen::prepareImages();break;
            }
            carry=std::min(total,sizeof name-2);
            std::memmove(chunk.data(),chunk.data()+total-carry,carry);
        }
    }
    auto manifest=path;
    manifest.replace_extension(L".manifest.ini");
    if (GetFileAttributesW(manifest.c_str())==INVALID_FILE_ATTRIBUTES) return TRUE;
    auto filename=path.filename().u8string();
    string problems;
    auto reject=[&](const string &s) {if (!problems.empty()) problems+=" | ";problems+=s;};
    auto field=[&](const wchar_t *key) {
        wchar_t value[4096]{};
        auto n=GetPrivateProfileStringW(L"plugin",key,L"",value,4096,manifest.c_str());
        if (n==4095) reject("Manifest entry is too long");
        return std::wstring(value,n);
    };
    auto minimum=field(L"min_vicehook");
    if (!minimum.empty()) {
        unsigned x{},y{},z{};
        if (swscanf_s(minimum.c_str(),L"%u.%u.%u",&x,&y,&z)!=3 || x>0 || y>5 || (y==5 && z>9))
            reject("Requires ViceHook "+fs::path(minimum).u8string()+" or newer");
    }
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&bbc_vice_check_v1),&module);
    for (bool tool:{false,true}) {
        auto names=field(tool?L"tools":L"exports");
        for (auto &c:names) if (c==L',' || c==L';') c=L' ';
        std::wistringstream tokens(names);
        for (std::wstring token;tokens>>token;) {
            fs::path name(token);
            auto label=name.u8string();
            if (!tool) {
                if (!module || !GetProcAddress(module,label.c_str())) reject("Missing export "+label);
                continue;
            }
            if (name!=name.filename() || name.has_root_path() || token.find(L':')!=token.npos) {
                reject("Invalid tool name");continue;
            }
            std::error_code ec;
            auto dir=path.parent_path(),kit=dir.parent_path();
            wchar_t destination[32768]{};
            if (!fs::is_regular_file(dir/name,ec) && !fs::is_regular_file(kit/L"compat"/name,ec) &&
                !fs::is_regular_file(kit.parent_path()/name,ec) &&
                !SearchPathW(nullptr,token.c_str(),nullptr,32768,destination,nullptr))
                reject("Missing tool "+label);
        }
    }
    if (problems.empty()) {releases::manifest(file);return TRUE;}
    {
        std::lock_guard guard(lock);
        needs[filename]=problems;
    }
    if (host.api && host.api->log) host.api->log((filename+" skipped: "+problems).c_str());
    return FALSE;
}
