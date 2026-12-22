// Dispatch only from the Luau game-thread bridge. The ambient population
// manager has no callback here. Never call a VM from a worker or a render task.
struct SpawnFilters {
    struct Rule { Script *vm;int ref,priority,token;bool vehicle,ped;int strikes{};bool isolated{}; };
    struct Counts { unsigned seen{},blocked{},changed{}; } ped,vehicle;
    int serial{};
    unsigned faults{},timeouts{},skips{};
    bool enabled=true,running=false;
    std::vector<Rule> list;
    auto find(int token) {
        return std::find_if(list.begin(),list.end(),[token](auto &f){return f.token==token;});
    }
    unsigned remove(Script *s,int token=0) {
        unsigned n=0;
        for (auto it=list.begin();it!=list.end();) {
            if (it->vm!=s || (token && it->token!=token)) {++it;continue;}
            lua_unref(s->vm,it->ref);
            it=list.erase(it);++n;
        }
        return n;
    }
    Json stats() const {
        const auto q=std::count_if(list.begin(),list.end(),[](auto &e){return e.isolated;});
        return {{"enabled",enabled},{"active_filters",list.size()-q},{"quarantined_filters",q},
            {"game_ped_hook_active",false},{"game_vehicle_hook_active",false},
            {"ped_seen",ped.seen},{"ped_blocked",ped.blocked},{"ped_replaced",ped.changed},
            {"vehicle_seen",vehicle.seen},{"vehicle_blocked",vehicle.blocked},{"vehicle_replaced",vehicle.changed},
            {"filter_faults",faults},{"filter_timeouts",timeouts},{"recursion_skips",skips}};
    }
    bool run(lua_State *caller,bool car,uint64_t &model,vice::Position pos,float yaw) {
        if (!enabled) return true;
        if (running) {++skips;return true;}
        auto &counter=car?vehicle:ped;
        ++counter.seen;
        if (list.empty()) return true;
        struct Reset {bool &busy;~Reset(){busy=false;}} guard{running};
        running=true;
        auto hex=[](uint64_t n) {
            char key[19];std::snprintf(key,sizeof key,"0x%016llX",n);return std::string(key);
        };
        const auto original=model;
        const auto before=list;
        for (auto f:before) {
            if (!(car?f.vehicle:f.ped) || f.isolated || !f.vm->active || find(f.token)==list.end()) continue;
            bool own=&self(caller)==f.vm;
            if (!own && (f.vm->busy || f.vm->executing)) {++skips;continue;}
            auto L=own?caller:f.vm->vm;
            auto top=lua_gettop(L);
            lua_getref(L,f.ref);
            push_json(L,{{"kind",car?"vehicle":"ped"},{"source","vise_native"},
                {"model",hex(model)},{"original_model",hex(original)},
                {"x",pos.x},{"y",pos.y},{"z",pos.z},{"heading",yaw}});
            const auto saved=f.vm->deadline;
            f.vm->deadline=GetTickCount64()+10;
            const auto start=millis();
            auto failed=lua_pcall(L,1,1,0)!=0;
            const auto elapsed=millis()-start;
            f.vm->deadline=saved;
            std::string action=!failed && lua_type(L,-1)==LUA_TSTRING ? lua_tostring(L,-1) : "";
            lua_settop(L,top);
            auto it=find(f.token);
            if (failed || elapsed>=10 || (elapsed>=2 && it!=list.end() && ++it->strikes>=3)) {
                if (elapsed>=2) ++timeouts;else ++faults;
                if (it!=list.end()) it->isolated=true;
                log("Disabled failing spawn filter in "+f.vm->name);
                continue;
            }
            if (action=="block") {++counter.blocked;return false;}
            if (action.size()==18 && action.substr(0,2)=="0x") {
                uint64_t next{};
                auto result=std::from_chars(action.data()+2,action.data()+18,next,16);
                if (result.ec==std::errc{} && result.ptr==action.data()+18 && next) model=next;
            }
        }
        if (model!=original) ++counter.changed;
        return true;
    }
} filtering;
void filter_api(lua_State *L) {
    lua_newtable(L);
    bind(L,"available",[](lua_State *l){
        // The public availability probe is used to arm ambient traffic mods.
        lua_pushboolean(l,false);return 1;
    });
    bind(L,"is_enabled",[](lua_State *l){lua_pushboolean(l,filtering.enabled);return 1;});
    bind(L,"set_enabled",[](lua_State *l){
        luaL_checktype(l,1,LUA_TBOOLEAN);
        filtering.enabled=lua_toboolean(l,1)!=0;
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"stats",[](lua_State *l){push_json(l,filtering.stats());return 1;});
    bind(L,"remove",[](lua_State *l){
        int n=luaL_checkinteger(l,1);
        lua_pushboolean(l,n>0 && filtering.remove(&self(l),n));return 1;
    });
    bind(L,"clear",[](lua_State *l){lua_pushinteger(l,filtering.remove(&self(l)));return 1;});
    bind(L,"_filter",[](lua_State *l){
        luaL_checktype(l,1,LUA_TFUNCTION);
        auto kind=string_arg(l,2);
        int priority=luaL_optinteger(l,3,0);
        if (filtering.list.size()>=64 || filtering.serial==INT_MAX) {
            lua_pushboolean(l,false);lua_pushstring(l,"capacity");return 2;
        }
        auto &rules=filtering.list;
        auto where=std::find_if(rules.begin(),rules.end(),[priority](auto &r){return r.priority>priority;});
        rules.insert(where,{&self(l),lua_ref(l,1),priority,++filtering.serial,kind!="ped",kind!="vehicle"});
        lua_pushinteger(l,filtering.serial);return 1;
    });
    lua_setfield(L,-2,"spawn");
}
