// Shared by script VMs through copies. No Lua reference escapes its owning VM.
using Clock=std::chrono::steady_clock;
const auto runtime_start=Clock::now();
double millis() {return std::chrono::duration<double,std::milli>(Clock::now()-runtime_start).count();}
struct Profile {
    uint64_t frames{};
    double last{},peak{},sum{};
    void add(double elapsed) {++frames;last=elapsed;peak=std::max(peak,last);sum+=last;}
    double mean() const {return frames ? sum/static_cast<double>(frames) : 0;}
} runtime_stats,performance;
std::map<const Script*,Profile> timings;
int stats(lua_State *L,bool detailed) {
    Json items=Json::array();
    size_t listeners=0,timers=0,keys=0;
    for (auto &p:scripts) {
        size_t handlers=0;
        for (auto &e:p->listeners) if (e.first.substr(0,6)=="event/") handlers+=e.second.size();
        listeners+=handlers;timers+=p->timers;keys+=p->store.size();
        if (detailed) {
            const auto &t=timings[p.get()];
            items.push_back({{"name",p->name},{"ticks",t.frames},{"last_ms",t.last},{"avg_ms",t.mean()},
                {"max_ms",t.peak},{"total_ms",t.sum},{"memory_kb",lua_gc(p->vm,LUA_GCCOUNT,0)},
                {"handlers",handlers},{"timers",p->timers}});
        }
    }
    if (detailed) {
        std::sort(items.begin(),items.end(),[](const Json &a,const Json &b){return a["avg_ms"]>b["avg_ms"];});
        push_json(L,{{"ticks",performance.frames},{"total_last_ms",performance.last},
            {"total_avg_ms",performance.mean()},{"total_max_ms",performance.peak},{"scripts",items}});
    } else push_json(L,{{"uptime_ms",millis()},{"ticks",runtime_stats.frames},{"scripts_loaded",scripts.size()},
        {"active_timers",timers},{"active_listeners",listeners},{"storage_keys",keys},
        {"last_tick_us",runtime_stats.last*1000},{"max_tick_us",runtime_stats.peak*1000}});
    return 1;
}
Script *provider(Script &caller,const std::string &key) {
    if (caller.exports.count(key)) return &caller;
    for (auto &p:scripts) if (p->active && p->exports.count(key)) return p.get();
    return nullptr;
}
int provide(lua_State *L) {
    auto &s=self(L);
    auto name=string_arg(L,1);
    luaL_checktype(L,2,LUA_TFUNCTION);
    if (name.empty() || name.size()>128 || name.find('\0')!=name.npos) luaL_error(L,"invalid export name");
    auto owner=provider(s,name);
    if (owner && owner->name!=s.name) luaL_error(L,"export already provided");
    if (s.exports.count(name)) lua_unref(L,s.exports.at(name));
    else if (s.exports.size()>=1024) luaL_error(L,"export limit");
    s.exports[name]=lua_ref(L,2);
    return 0;
}
int revoke(lua_State *L) {
    auto &refs=self(L).exports;
    auto it=refs.find(string_arg(L,1));
    if (it!=refs.end()) {lua_unref(L,it->second);refs.erase(it);lua_pushboolean(L,true);}
    else lua_pushboolean(L,false);
    return 1;
}
int exported_names(lua_State *L) {
    std::set<std::string> names;
    for (auto &p:scripts) if (p->active) for(auto &e:p->exports) names.insert(e.first);
    for (auto &e:self(L).exports) names.insert(e.first);
    push_json(L,Json(names));
    return 1;
}
struct Transfer {std::vector<Json> data;size_t budget;};
int read_values(lua_State *L) {
    auto &packet=*static_cast<Transfer*>(lua_tolightuserdata(L,1));
    if (lua_gettop(L)>17) luaL_error(L,"too many export results");
    for (int i=2;i<=lua_gettop(L);++i) packet.data.push_back(as_json(L,i,0,&packet.budget));
    return 0;
}
bool copy_results(lua_State *vm,int base,Transfer &packet) {
    const int n=lua_gettop(vm)-base;
    luaL_checkstack(vm,2,"result limit");
    lua_pushcfunction(vm,read_values,"copy values");
    lua_insert(vm,base+1);
    lua_pushlightuserdata(vm,&packet);
    lua_insert(vm,base+2);
    return lua_pcall(vm,n+1,0,0)==0;
}
int call_export(lua_State *L) {
    const auto name=string_arg(L,1);
    auto &caller=self(L);
    auto p=provider(caller,name);
    int count=lua_gettop(L)-1;
    if (!p || count>16 || p->busy || (p!=&caller && p->executing))
        luaL_error(L,"vise.exports.call('%s') failed: missing, cyclic or too many arguments",name.c_str());
    auto dest=p==&caller ? L : p->vm;
    size_t budget=1024;
    std::vector<Json> values;
    for (int i=0;i<count;++i) values.push_back(as_json(L,i+2,0,&budget));
    int base=lua_gettop(dest);
    if (!lua_checkstack(dest,32)) luaL_error(L,"export stack limit");
    lua_getref(dest,p->exports.at(name));
    for (auto &v:values) push_json(dest,v);
    auto previous=p->deadline;
    p->deadline=std::min(caller.deadline,GetTickCount64()+100);
    p->busy=true;
    Transfer answer{{},1024};
    bool ok=!lua_pcall(dest,count,LUA_MULTRET,0) && copy_results(dest,base,answer);
    p->busy=false;
    p->deadline=previous;
    std::string message;
    if (!ok) {const char *e=lua_tostring(dest,-1);message=e ? e : "invalid response";}
    lua_settop(dest,base);
    if (!ok) luaL_error(L,"vise.exports.call('%s') failed: %s",name.c_str(),message.c_str());
    luaL_checkstack(L,20,"export results");
    for (auto &v:answer.data) push_json(L,v);
    return int(answer.data.size());
}
void transfer_state(Script &from,Script &to) {
    if (from.keep==LUA_NOREF) return;
    auto L=from.vm;
    auto top=lua_gettop(L);
    from.deadline=GetTickCount64()+100;
    from.executing=true;
    lua_getref(L,from.keep);
    Transfer packet{{},262144};
    if (!lua_pcall(L,0,1,0) && copy_results(L,top,packet) && !packet.data.empty())
        to.hot=std::move(packet.data.front());
    else log("Could not retain state for "+from.name);
    from.executing=false;
    lua_settop(L,top);
}
int pad_snapshot(lua_State *L) {
    XINPUT_GAMEPAD state{};
    lua_pushboolean(L,getPadState(&state));
    auto stick=[](int v,int dead) {
        const int size=std::max(0,std::abs(v)-dead);
        return double(v<0?-size:size)/((v<0 ? 32768 : 32767)-dead);
    };
    lua_pushnumber(L,stick(state.sThumbLX,XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE));
    lua_pushnumber(L,stick(state.sThumbLY,XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE));
    lua_pushnumber(L,stick(state.sThumbRX,XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE));
    lua_pushnumber(L,stick(state.sThumbRY,XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE));
    lua_pushnumber(L,state.bLeftTrigger/255.);lua_pushnumber(L,state.bRightTrigger/255.);
    return 7;
}
using resource::model_key;
int resource_id(lua_State *L) {
    char key[24]{};
    std::snprintf(key,sizeof(key),"0x%016llX",model_key(string_arg(L,1)));
    lua_pushstring(L,key);return 1;
}
void service_api(lua_State *L) {
    bind(L,"mm3_64",resource_id);
    bind(L,"stats",[](lua_State *l){return stats(l,false);});
    lua_newtable(L);
    bind(L,"stats",[](lua_State *l){return stats(l,true);});
    bind(L,"now_ms",[](lua_State *l){lua_pushnumber(l,millis());return 1;});
    bind(L,"reset",[](lua_State *){timings.clear();performance={};return 0;});
    lua_setfield(L,-2,"perf");
    lua_newtable(L);
    bind(L,"provide",provide);bind(L,"revoke",revoke);bind(L,"list",exported_names);bind(L,"call",call_export);
    bind(L,"has",[](lua_State *l){lua_pushboolean(l,provider(self(l),string_arg(l,1))!=nullptr);return 1;});
    lua_setfield(L,-2,"exports");
    lua_newtable(L);
    bind(L,"keep",[](lua_State *l){
        auto &s=self(l);
        if (!lua_isnoneornil(l,1)) luaL_checktype(l,1,LUA_TFUNCTION);
        if (s.keep!=LUA_NOREF) lua_unref(l,s.keep);
        s.keep=lua_isfunction(l,1)?lua_ref(l,1):LUA_NOREF;
        return 0;
    });
    bind(L,"take",[](lua_State *l){
        auto &s=self(l);
        if (s.active) lua_pushnil(l);else push_json(l,s.hot);
        s.hot=nullptr;return 1;
    });
    lua_setfield(L,-2,"hot");
    bind(L,"_timers",[](lua_State *l){self(l).timers=luaL_checkunsigned(l,1);return 0;});
    bind(L,"_can_wait",[](lua_State *l){lua_pushboolean(l,!self(l).busy);return 1;});
    bind(L,"_pad",pad_snapshot);
    bind(L,"_pressed",[](lua_State *l){lua_pushboolean(l,key_pressed(luaL_checkunsigned(l,1)));return 1;});
}
