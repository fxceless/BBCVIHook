using TileApi=int32_t(*)(uint32_t,uint32_t,uint64_t);
TileApi tile_api() {
    static const auto request=reinterpret_cast<TileApi>(
        GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_tile_v1"));
    return request;
}
unsigned reserved_tiles() {
    auto f=tile_api();return f?unsigned(std::max(0,f(9,0,0))):0;
}
std::atomic<bool> screen_requested{},open_state{};
struct Overlay {Script *owner{};uint32_t token{};std::string label;} overlay;
std::array<float,4> calibrated{.775f,.445f,.175f,.485f};
int reason(lua_State *,const char *);
bool phone_out();
void remove_slot(unsigned);
void put_text(uint32_t,const std::string &);
using PhoneRequest=int32_t(*)(uint32_t,uint32_t);
PhoneRequest phone_api();
Json describe_app(const PhoneMenu::Entry &app) {
    return {{"id",app.id},{"tile_id",0xbbc700ffu+app.slot},{"label_hash",0xbbc701ffu+app.slot},
        {"slot",app.slot-1},{"custom",true},{"locked",app.locked},{"display_name",app.label}};
}
const PhoneMenu::Entry *current_app() {
    const auto f=tile_api();
    auto tile=f?uint32_t(f(5,0,0)):0;
    for (auto &a:phone.apps)
        if (!a.locked && (phone.active ? a.id==phone.focused : tile==0xbbc700ffu+a.slot)) return &a;
    return nullptr;
}
void phone_bind(lua_State *L) {
    bind(L,"messages",[](lua_State *l){
        std::vector<handset::Message> rows;
        if(!handset::messages(rows)){lua_pushboolean(l,false);lua_pushstring(l,"unavailable");return 2;}
        auto result=Json::array();
        for(auto &m:rows)result.push_back({{"slot",m.slot},{"message_hash",m.key},{"thread_hash",m.topic},{"state",m.state}});
        push_json(l,result);return 1;
    });
    bind(L,"screen_rect",[](lua_State *l){for (float v:calibrated) lua_pushnumber(l,v);return 4;});
    bind(L,"set_screen_rect",[](lua_State *l){
        auto x=num(l,1),y=num(l,2),w=num(l,3),h=num(l,4);
        if (!(x>=0 && y>=0 && w>0 && h>0 && x+w<=1 && y+h<=1)) return reason(l,"invalid_argument");
        calibrated={x,y,w,h};lua_pushboolean(l,true);return 1;
    });
    bind(L,"overlay_set",[](lua_State *l){
        auto token=luaL_optunsigned(l,1,0);
        bool show=lua_toboolean(l,2)!=0;
        if (overlay.owner && (overlay.owner!=&self(l) || (!show && token && token!=overlay.token)))
            return reason(l,"busy");
        std::string label=luaL_optstring(l,3,"");
        if (label.size()>127) return reason(l,"invalid_argument");
        if (show) overlay={&self(l),token,label};else overlay={};
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"home_apps",[](lua_State *l){
        auto result=Json::array();
        for (auto &entry:phone.apps) result.push_back(describe_app(entry));
        push_json(l,result);return 1;
    });
    bind(L,"unlocked_apps",[](lua_State *l){
        auto result=Json::array();
        for (auto &entry:phone.apps) if (!entry.locked) result.push_back(describe_app(entry));
        push_json(l,result);return 1;
    });
    bind(L,"home_status",[](lua_State *l){
        auto taken=reserved_tiles();
        for (auto &a:phone.apps) taken|=1u<<(a.slot-1);
        int count=0;
        for (int i=0;i<9;++i) if (!(taken&(1u<<i))) ++count;
        push_json(l,{{"page_index",0},{"page_count",1},{"overflow_mode","none"},{"free_slots",count}});
        return 1;
    });
    bind(L,"selected_app",[](lua_State *l){
        if (auto app=current_app()) {push_json(l,describe_app(*app));return 1;}
        return reason(l,"not_found");
    });
    bind(L,"open_app",[](lua_State *l){
        auto id=lua_type(l,1)==LUA_TNUMBER?luaL_checkinteger(l,1):0;
        auto name=id?std::string{}:string_arg(l,1);
        for (auto &entry:phone.apps) {
            if (id ? entry.id!=id : entry.name!=name && entry.label!=name) continue;
            if (entry.locked || overlay.owner || (phone.active && phone.focused!=entry.id)) return reason(l,"busy");
            if (!phone.visible && !(vice::host.current() && phone_out())) return reason(l,"unavailable");
            phone.focused=entry.id;
            phone.active=phone.visible=entry.pending=true;
            lua_pushboolean(l,true);return 1;
        }
        return reason(l,"not_found");
    });
    bind(L,"app_lock",[](lua_State *l){
        auto id=luaL_checkinteger(l,1);
        luaL_checktype(l,2,LUA_TBOOLEAN);
        bool lock=lua_toboolean(l,2)!=0;
        for (auto &a:phone.apps) if (a.id==id && a.owner==&self(l)) {
            if (lock && !a.locked) {
                remove_slot(a.slot);a.pending=false;
                if (a.id==phone.focused) {phone.focused=0;phone.active=false;}
            } else if (!lock && a.locked) {
                if (auto f=phone_api()) {
                    auto hash=f(1,a.slot);
                    if (hash==-1) return reason(l,"busy");
                    put_text(uint32_t(hash),a.label);
                }
            }
            a.locked=lock;
            lua_pushboolean(l,true);return 1;
        }
        return reason(l,"not_found");
    });
    bind(L,"screen_state",[](lua_State *l){
        auto a=current_app();
        auto open=phone.apps.empty()?(vice::host.current() && phone_out()):phone.visible;
        auto f=tile_api();
        auto tile=f && f(4,0,0)>=0?uint32_t(f(5,0,0)):0;
        auto kind=a?"vise_app":overlay.owner?"native_overlay":tile?"stock_app":"none";
        push_json(l,{{"home_active",open && !phone.active && !overlay.owner},{"home_fill_active",false},
            {"native_overlay_busy",overlay.owner!=nullptr},{"focused_app_id",a?uint32_t(a->id):tile},
            {"focused_app_kind",kind},{"focused_tile_id",a?0xbbc700ffu+a->slot:tile},
            {"focused_slot",a?int(a->slot)-1:-1},{"home_fill_generation",phone.last_generation},
            {"home_clear_generation",phone.last_generation},{"home_change_generation",phone.last_generation},
            {"overlay_token",overlay.token},{"overlay_label",overlay.label}});
        return 1;
    });
}
