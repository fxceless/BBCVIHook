// Script-owned payloads stay in a private companion file. The game save
// provider is never rewritten, and a failed write preserves the previous file.
struct Payloads {
    uint64_t generation{};
    std::map<std::string,std::string> records;
    bool loaded=false;
    std::string filename="BBCVIHook.saves";
    fs::path path()const{return sources/L".data"/filename;}
    static bool valid(const std::string& key){
        return !key.empty() && key.size()<=64 && key!="Save Game Data" && key!="Save Game Header" &&
            std::all_of(key.begin(),key.end(),[](uint8_t ch){return ch>=32 && ch<=126;});
    }
    bool read(){
        if(loaded)return true;
        auto p=path();
        if(redirected(p.parent_path()) || redirected(p))return false;
        std::error_code ec;
        if(!fs::exists(p,ec))return loaded=!ec;
        auto size=fs::file_size(p,ec);
        if(ec || !size || size>131072)return false;
        std::vector<uint8_t> bytes(size);
        std::ifstream in(p,std::ios::binary);
        if(!in.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(size)))return false;
        auto obj=Json::from_cbor(bytes,true,false);
        if(!obj.is_array() || obj.size()!=2 || !obj[0].is_number_unsigned() || !obj[1].is_object() ||
            obj[1].size()>16 || obj[0].get<uint64_t>()>9007199254740991ull)return false;
        std::map<std::string,std::string> rows;
        for(auto &it:obj[1].items()){
            if(!valid(it.key()) || !it.value().is_binary())return false;
            const auto &data=it.value().get_binary();
            if(data.size()>4096)return false;
            rows.emplace(it.key(),std::string(data.begin(),data.end()));
        }
        records.swap(rows);generation=obj[0].get<uint64_t>();loaded=true;return true;
    }
    bool write(){
        auto p=path();
        if(redirected(p.parent_path()) || redirected(p))return false;
        std::error_code ec;
        fs::create_directories(p.parent_path(),ec);
        if(ec || redirected(p.parent_path()))return false;
        Json values=Json::object();
        for(auto &[key,data]:records)values[key]=Json::binary(std::vector<uint8_t>(data.begin(),data.end()));
        auto bytes=Json::to_cbor(Json::array({generation,values}));
        auto tmp=p.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        DWORD size{};
        bool done=WriteFile(h,bytes.data(),DWORD(bytes.size()),&size,nullptr) && size==bytes.size();
        done=CloseHandle(h) && done;
        if(done && MoveFileExW(tmp.c_str(),p.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFileW(tmp.c_str());return false;
    }
} payloads;
fs::path payloadRoot;
uint64_t loadedSerial{};
struct SaveSession{
    slots::Index index;
    bool live{},armed{},initialized{};
    uint64_t writes{},due{},expires{},retrySelect{},retrySerial{};
    int retrySlot=-1;
    Payloads staged;
    void open(){
        *this={};payloads={};payloadRoot=sources;
        writes=vice::story_writes();loadedSerial=vice::story_load().serial;
        live=vice::host.image!=0;
        if(!live)return;
        try{
            auto dir=sources.parent_path().parent_path().parent_path();
            if(!index.open(dir/"data"/"7952987A"/"saves"))
                log("Story payloads need a single recognized local profile");
        }catch(...){index={};log("Story save index could not be read");}
    }
    bool select(const vice::RestoreCycle &state){
        if(!live)return payloads.read();
        if(state.pending)return false;
        if(initialized && loadedSerial==state.serial)return true;
        if(state.current<0)return false;
        // Avoid enumerating incomplete directories on every script tick.
        auto now=GetTickCount64();
        if(retrySlot==state.current && retrySerial==state.serial && now<retrySelect)return false;
        retrySlot=state.current;retrySerial=state.serial;retrySelect=now+500;
        if(index.base.empty()){
            auto dir=sources.parent_path().parent_path().parent_path();
            if(!index.open(dir/"data"/"7952987A"/"saves"))return false;
        }else index.rows=index.scan();
        auto id=index.file(state.current);
        if(id.empty())return false;
        Payloads fresh;fresh.filename=id;
        if(!fresh.read())return false;
        auto latest=std::max(fresh.generation,payloads.generation);
        if(latest>=9007199254740991ull)return false;
        fresh.generation=latest+1;
        payloads=std::move(fresh);
        loadedSerial=state.serial;initialized=true;
        log("BBC script payloads selected "+slots::label(state.current));
        return true;
    }
    void tick(const vice::RestoreCycle &state,uint64_t count,uint64_t now){
        if(!live)return;
        if(state.pending || loadedSerial!=state.serial){armed=false;writes=count;}
        if(!select(state))return;
        if(count!=writes){
            writes=count;armed=true;staged=payloads;due=now;expires=now+30000;
        }
        if(!armed || now<due)return;
        if(now>expires){armed=false;log("No matching committed story save for script data");return;}
        due=now+200;
        auto next=index.scan();
        auto slot=index.changed(next,state.writing);
        if(slot<0)return;
        staged.filename=next[slot].file(slot,index.account);
        if(staged.filename.empty() || !staged.write())return;
        index.rows=next;armed=false;
        log("BBC script payloads committed for "+slots::label(slot));
    }
} session;
void openPayloads(){session.open();}
bool syncPayloads(){return session.select(vice::story_load());}
void pollPayloads(){
    try{session.tick(vice::story_load(),vice::story_writes(),GetTickCount64());}
    catch(...){session.due=GetTickCount64()+1000;}
}
#ifndef BBC_PAYLOAD_TEST
int saveFailure(lua_State *L,const char *reason){
    lua_pushboolean(L,false);lua_pushstring(L,reason);return 2;
}
int saveOp(lua_State *L,int op){
    if(op && !self(L).active)luaL_error(L,"write script save data from a tick");
    try {
        if(!syncPayloads() && !(op==2 && session.live && !session.index.base.empty() &&
            !vice::story_load().pending && vice::story_load().current<0))return saveFailure(L,"not_read");
        if(op==2){
            if(payloads.generation>=9007199254740991ull)return saveFailure(L,"out_of_memory");
            Payloads empty{payloads.generation+1,{},true};
            if(!session.live && !empty.write())return saveFailure(L,"io_error");
            if(session.live){session.armed=false;session.initialized=true;loadedSerial=vice::story_load().serial;}
            payloads=std::move(empty);
            emit("vise.save.new_game",Json{{"generation",payloads.generation}}.dump());
            lua_pushnumber(L,double(payloads.generation));return 1;
        }
        auto key=string_arg(L,1);
        if(!Payloads::valid(key))return saveFailure(L,"invalid_arg");
        auto it=payloads.records.find(key);
        if(!op){
            lua_pushnumber(L,double(payloads.generation));
            if(it==payloads.records.end())lua_pushnil(L);
            else lua_pushlstring(L,it->second.data(),it->second.size());
            return 2;
        }
        if(luaL_checknumber(L,2)!=double(payloads.generation))return saveFailure(L,"not_found");
        auto data=string_arg(L,3);
        if(data.size()>4096)return saveFailure(L,"invalid_arg");
        if(it==payloads.records.end() && payloads.records.size()>=16)return saveFailure(L,"out_of_memory");
        if(it==payloads.records.end() || it->second!=data){
            auto staged=payloads;
            if(data.empty())staged.records.erase(key);else staged.records[key]=std::move(data);
            if(!session.live && !staged.write())return saveFailure(L,"io_error");
            payloads=std::move(staged);
        }
        lua_pushboolean(L,true);return 1;
    }catch(...){return saveFailure(L,"io_error");}
}
#endif
