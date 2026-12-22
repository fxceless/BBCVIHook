struct ImageTask {std::string kind,id;int size;std::vector<uint32_t> pixels;std::string error;int texture=-1;bool ready{};};
struct Piece {
    uint64_t offset;
    uint32_t stored;
    preview::Bytes raw;
    const uint8_t *loan{};
    uint32_t bytes{};
};
struct Swap {std::string name;std::vector<Piece> pieces;int reads{};};
struct Assets {
    std::mutex lock;
    std::string issue;
    std::map<std::string,std::shared_ptr<ImageTask>> previews;
    std::deque<std::shared_ptr<ImageTask>> work;
    bool busy{};
    std::map<int,Swap> swaps;
    int serial{};
    std::atomic_bool reader{},has_swaps{};
    std::vector<preview::Bytes> pinned;
    uint64_t pinnedBytes{};
    size_t budget{};
};
Assets &assets(){static auto *a=new Assets;return *a;}
void previewWorker(){
    auto &a=assets();
    for(;;){
        std::shared_ptr<ImageTask> current;
        {std::lock_guard lock(a.lock);
            if(a.work.empty()){a.busy=false;return;}
            current=a.work.front();a.work.pop_front();}
        auto &t=*current;
        try{
            Config cfg;
            auto path=cfg.root/"cache"/"models"/t.kind/(t.id+".glb");
            if(!fs::is_regular_file(path)){
                if(cfg.game.empty())throw std::runtime_error("Set [vicerpf] game for model previews");
                fs::create_directories(path.parent_path());
                auto temp=path.parent_path()/(t.id+"-"+std::to_string(GetCurrentProcessId())+".glb");
                Job job{};
                if(!launchTool(job,cfg,{cfg.exe.wstring(),L"catalog",L"glb",cfg.game.wstring(),
                    fs::u8path(t.kind).wstring(),fs::u8path(t.id).wstring(),L"-o",temp.wstring()}))
                    throw std::runtime_error(job.output.empty()?"GLB export failed":job.output.substr(0,512));
                auto bytes=preview::file(temp,268435456);
                t.pixels=preview::Scene(bytes).render(t.size);
                std::error_code ec;fs::rename(temp,path,ec);
            }else{
                auto bytes=preview::file(path,268435456);
                t.pixels=preview::Scene(bytes).render(t.size);
            }
        }catch(const std::exception& ex){t.error=ex.what();}
        catch(...){t.error="Model preview unavailable";}
        std::lock_guard lock(a.lock);t.ready=true;
    }
}
EXPORT int thumbGet(const char *kind,const char *key,int size){
    auto &a=assets();std::lock_guard lock(a.lock);
    auto fail=[&](const std::string &reason){a.issue=reason;return -1;};
    try{
        if(!kind || (std::strcmp(kind,"vehicle") && std::strcmp(kind,"ped") && std::strcmp(kind,"weapon")))
            return fail("Expected vehicle, ped or weapon");
        size_t n=key?strnlen(key,17):0;
        if((n!=16 && n!=8) || strspn(key,"0123456789abcdef")!=n)return fail("Expected 8 or 16 lowercase hex digits");
        if(size<16 || size>1024)return fail("Invalid preview size");
        std::string name=std::string(kind)+"/"+key+"/"+std::to_string(size);
        auto it=a.previews.find(name);
        if(it==a.previews.end()){
            if(a.work.size()>=64 || a.previews.size()>=512 || a.budget+size_t(size)*size*4>128u*1024*1024)
                return fail("Preview capacity reached");
            auto image=std::make_shared<ImageTask>();
            image->kind=kind;image->id=key;image->size=size;
            a.work.push_back(image);
            if(!a.busy){
                try{std::thread(previewWorker).detach();a.busy=true;}
                catch(...){a.work.pop_back();return fail("Preview worker could not start");}
            }
            a.previews[name]=image;a.budget+=size_t(size)*size*4;
            return -2;
        }
        auto &t=*it->second;
        if(!t.ready)return -2;
        if(!t.error.empty())return fail(t.error);
        if(t.texture<0){
            t.texture=createTextureFromPixels(t.pixels.data(),size,size);
            if(t.texture<0)return fail("Preview texture creation failed");
            std::vector<uint32_t>().swap(t.pixels);
        }
        a.issue.clear();
        return t.texture;
    }catch(...){return fail("Preview allocation failed");}
}
EXPORT int thumbGetError(char *out,int cap){
    auto &a=assets();std::lock_guard lock(a.lock);return copy(a.issue,out,cap);
}
std::string storeName(const char *name){
    if(!name || !*name)return {};
    auto result=fs::u8path(name).filename().u8string();
    for(char &c:result)if(c>='A' && c<='Z')c+=32;
    if(result.size()<=5 || result.size()>255 || result.substr(result.size()-5)!=".ttpf")
        throw std::runtime_error("Invalid texture store");
    return result;
}
int installSwap(Swap &&swap){
    auto &a=assets();std::lock_guard lock(a.lock);
    if(vice::host.image && !a.reader)return 0;
    if(a.serial==INT_MAX || a.swaps.size()>=2048 || swap.pieces.empty())return 0;
    uint64_t total=a.pinnedBytes;
    for(auto &p:swap.pieces)p.bytes=uint32_t(p.raw.size());
    auto add=[&](const Swap &s){for(auto &p:s.pieces)total+=p.raw.size();};
    add(swap);for(auto &[_,other]:a.swaps)add(other);
    if(total>256ull*1024*1024)return 0;
    auto id=++a.serial;a.swaps.emplace(id,std::move(swap));a.has_swaps=true;return id;
}
// Contract for the title texture reader. Empty names on registrations allow
// an exact range match in any texture store. The newest match wins.
int match(const char *name,uint64_t offset,uint32_t stored,uint32_t size,void *dest,const uint8_t **loan){
    if(!stored || !size || !assets().has_swaps)return 0;
    try{
        auto label=storeName(name);
        if(label.empty() || offset>UINT64_MAX-stored)return 0;
        auto &a=assets();
        std::lock_guard lock(a.lock);
        for(auto i=a.swaps.rbegin();i!=a.swaps.rend();++i){
            auto &s=i->second;
            if(!s.name.empty() && s.name!=label)continue;
            for(auto &p:s.pieces)if(p.offset==offset && p.stored==stored && p.bytes==size){
                if(loan){
                    // Enqueue copies the request but the decoder consumes its
                    // source asynchronously. Retirement must survive reload.
                    if(!p.loan){
                        if(a.pinned.size()>=65536)return 0;
                        a.pinned.push_back(std::move(p.raw));
                        p.loan=a.pinned.back().data();a.pinnedBytes+=size;
                    }
                    *loan=p.loan;
                }else std::memcpy(dest,p.loan?p.loan:p.raw.data(),size);
                if(s.reads<INT_MAX)++s.reads;
                return i->first;
            }
        }
    }catch(...){}
    return 0;
}
EXPORT int bbc_texture_read_v1(const char *name,uint64_t offset,uint32_t stored,void *dest,uint32_t size){
    return dest?match(name,offset,stored,size,dest,nullptr):0;
}
EXPORT const uint8_t *bbc_texture_source_v1(const char *name,uint64_t offset,uint32_t stored,uint32_t size){
    const uint8_t *data{};
    match(name,offset,stored,size,nullptr,&data);
    return data;
}
EXPORT int textureSwapAdd(const char* name,uint64_t offset,uint32_t stored,uint32_t size,const void *data){
    if(!data || !stored || !size || size>64*1024*1024 || offset>UINT64_MAX-stored)return 0;
    try{
        Swap group{storeName(name),{}};
        Piece part{offset,stored,preview::Bytes(size)};
        std::memcpy(part.raw.data(),data,size);
        group.pieces.push_back(std::move(part));
        return installSwap(std::move(group));
    }catch(...){return 0;}
}
EXPORT BOOL textureSwapRemove(int id){
    auto &a=assets();std::lock_guard lock(a.lock);
    auto removed=a.swaps.erase(id);
    a.has_swaps=!a.swaps.empty();
    return removed!=0;
}
EXPORT int textureSwapReads(int id){
    auto &a=assets();std::lock_guard lock(a.lock);
    auto it=a.swaps.find(id);return it==a.swaps.end()?-1:it->second.reads;
}
EXPORT int textureReplace(const char *store,uint64_t key,const char *png){
    if(!store || !*store || !key || !png || !*png || (vice::host.image && !assets().reader))return 0;
    try{
        Config cfg;
        auto path=fs::u8path(store),image=fs::absolute(fs::u8path(png));
        if(path.has_root_path() || std::find(path.begin(),path.end(),"..")!=path.end() ||
           cfg.game.empty() || !fs::is_regular_file(cfg.game/path) || !fs::is_regular_file(image) ||
           _wcsicmp(image.extension().c_str(),L".png"))return 0;
        Swap group{storeName(store),{}};
        wchar_t hash[17]{};swprintf_s(hash,L"%016llx",key);
        static std::atomic_uint next{};
        auto out=cfg.root/"cache"/"textures"/(std::wstring(hash)+L"-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++next));
        if(!fs::create_directories(out))return 0;
        Job job{};
        if(!launchTool(job,cfg,{cfg.exe.wstring(),L"texture",L"encode",L"--store",(cfg.game/path).wstring(),
            L"--key",hash,image.wstring(),L"-o",out.wstring()}))return 0;
        auto bytes=preview::file(out/"chunks.json",1048576);
        auto doc=preview::Json::parse(bytes.begin(),bytes.end());
        auto &list=doc.at("chunks");
        if(!list.is_array() || list.empty() || list.size()>512)return 0;
        uint64_t total=0;
        for(auto &v:list){
            auto p=fs::u8path(v.at("file").get<std::string>());
            if(p.empty() || p.has_root_path() || p.has_parent_path() || p=="." || p=="..")return 0;
            auto size=v.at("size").get<uint64_t>(),stored=v.at("stored").get<uint64_t>(),offset=v.at("offset").get<uint64_t>();
            if(!size || size>64*1024*1024 || !stored || stored>UINT32_MAX || offset>UINT64_MAX-stored ||
               (total+=size)>256ull*1024*1024)return 0;
            auto raw=preview::file(out/p,size_t(size));if(raw.size()!=size)return 0;
            group.pieces.push_back({offset,uint32_t(stored),std::move(raw)});
        }
        return installSwap(std::move(group));
    }catch(...){return 0;}
}
