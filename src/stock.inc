// Only scalar copies survive a tick. All VMs use the same snapshot so a
// catalog query made from each row of a menu does not rescan the game.
std::optional<stock::Catalog> current_catalog;
bool catalog_checked{};
const stock::Catalog *catalog_now() {
    if (!catalog_checked) {
        current_catalog=stock::inventory(vice::host);
        catalog_checked=true;
    }
    return current_catalog?&*current_catalog:nullptr;
}
Json weapon_data(const stock::Weapon &w) {
    Json row={{"hash",w.key},{"group_hash",w.group},{"default_ammo",w.primary()},{"ammo_slots",Json::array()}};
    for (const auto &slot:w.slots) row["ammo_slots"].push_back({{"slot_hash",slot.key},{"ammo_hash",slot.round}});
    for (const char *family:{"GROUP_MELEE","GROUP_HEAVY","GROUP_THROWN","GROUP_PISTOL","GROUP_SNIPER",
            "GROUP_REVOLVER","GROUP_RIFLE","GROUP_SHOTGUN","GROUP_SMG","GROUP_LAUNCHER"})
        if (hash_string(family)==w.group) {row["group"]=family;break;}
    return row;
}
int list_arms(lua_State *L,bool rounds) {
    auto catalog=catalog_now();
    auto list=Json::array();
    unsigned capacity=0;
    if (catalog) {
        if (rounds) {
            capacity=catalog->ammo_max;
            for (const auto &round:catalog->ammo) {
                Json row={{"hash",round.key}};
                if (round.kind>=0) row["kind"]=round.kind;
                list.push_back(std::move(row));
            }
        } else {
            capacity=catalog->weapons_max;
            for (const auto &weapon:catalog->weapons) list.push_back(weapon_data(weapon));
        }
    }
    const auto count=list.size();
    Json response={{"available",catalog!=nullptr},{"capacity",capacity},{"count",count}};
    response[rounds?"ammo":"weapons"]=std::move(list);
    push_json(L,response);
    return 1;
}
int lookup_arm(lua_State *L,bool primary) {
    uint32_t key{};
    if (lua_type(L,1)==LUA_TNUMBER) {
        const auto n=lua_tonumber(L,1);
        if (!std::isfinite(n) || n<0 || n>UINT32_MAX || n!=std::floor(n)) {lua_pushnil(L);return 1;}
        key=uint32_t(n);
    } else if (lua_type(L,1)==LUA_TSTRING) key=hash_string(string_arg(L,1));
    else luaL_error(L,"expected a number or weapon name");
    const auto index=catalog_now();
    const auto row=index?index->find(key):nullptr;
    if (!row || (primary && !row->primary())) lua_pushnil(L);
    else if (primary) lua_pushunsigned(L,row->primary());
    else push_json(L,weapon_data(*row));
    return 1;
}
int wheel_register(lua_State *L){
    catalog::WheelEntry entry{};
    entry.id=luaL_checkunsigned(L,1);
    entry.base=luaL_checkunsigned(L,2);
    if(!entry.base)entry.base=0xa6023444u;
    entry.icon=luaL_checkunsigned(L,3);
    entry.model=luaL_checkunsigned(L,4);
    entry.name=string_arg(L,5);
    if(!entry.name.empty()){
        char id[32]{};
        std::snprintf(id,sizeof id,"VISE_WHEEL_%08X",entry.id);
        entry.label=hash_string(id);
        if(!entry.label)entry.label=1;
    }
    bool ok=false;
    try{
        ok=entry.id && entry.name.size()<=256 && entry.name.find('\0')==std::string::npos &&
            catalog::register_wheel(entry);
    }catch(...){}
    lua_pushboolean(L,ok);
    if(ok)return 1;
    lua_pushstring(L,entry.id?"catalog unavailable or template rejected":"invalid_arg");
    return 2;
}
Json arm_registration(const equipment::Registration &r){
    Json data={{"weapon_hash",r.key},{"spec_hash",r.spec},{"item_hash",r.spec},{"label_text",r.label},
        {"template_weapon_hash",r.weaponModel},{"template_spec_hash",r.specModel},{"icon_swapped",r.changes},{"droppable",true}};
    if(!r.name.empty())data["label"]=r.name;
    if(!r.art.empty())data["icon"]=r.art;
    if(r.icon)data["icon_key"]="0x"+model_hex(r.icon);
    if(r.original)data["template_icon_key"]="0x"+model_hex(r.original);
    return data;
}
int add_arm(lua_State *L){
    auto key=luaL_checkunsigned(L,1),spec=luaL_checkunsigned(L,2),from=luaL_checkunsigned(L,3);
    equipment::Registration request{};
    request.key=key;request.spec=spec;request.source=from;
    request.name=string_arg(L,4);
    if(!request.name.empty()){
        char label[32]{};
        std::snprintf(label,sizeof label,"vise_item_%08x",spec);
        request.label=hash_string(label);
    }
    request.art=string_arg(L,5);
    auto parse=[](std::string s,uint64_t &out){
        if(s.empty())return true;
        if(s.size()>18 || s.size()<3 || s[0]!='0' || (s[1]!='x' && s[1]!='X'))return false;
        auto end=s.data()+s.size();
        auto r=std::from_chars(s.data()+2,end,out,16);
        return r.ec==std::errc() && r.ptr==end && out;
    };
    bool ok=false;
    try{
        ok=parse(string_arg(L,6),request.icon) && parse(string_arg(L,7),request.original) &&
            request.name.size()<=255 && request.art.size()<=255 && equipment::add(request);
    }catch(...){}
    lua_pushboolean(L,ok);
    if(ok){catalog_checked=false;push_json(L,arm_registration(request));}
    else lua_pushstring(L,"catalog unavailable or template rejected");
    return 2;
}
void bind_weapons(lua_State *L) {
    lua_newtable(L);
    bind(L,"is_available",[](lua_State *l){
        try{lua_pushboolean(l,catalog::ready());}catch(...){lua_pushboolean(l,false);}return 1;
    });
    bind(L,"_register",wheel_register);
    bind(L,"list_registered",[](lua_State *l){
        auto result=Json::array();
        for(auto &entry:catalog::registrations()){
            Json row={{"item_id",entry.id},{"template_id",entry.base},{"icon_hash",entry.icon},
                {"model_hash",entry.model},{"name_label",entry.label}};
            if(!entry.name.empty())row["name"]=entry.name;
            result.push_back(std::move(row));
        }
        push_json(l,result);
        return 1;
    });
    lua_setfield(L,-2,"item");
    lua_newtable(L);
    bind(L,"is_available",[](lua_State *l){lua_pushboolean(l,catalog_now()!=nullptr);return 1;});
    bind(L,"find",[](lua_State *l){return lookup_arm(l,false);});
    bind(L,"default_ammo",[](lua_State *l){return lookup_arm(l,true);});
    bind(L,"catalog",[](lua_State *l){return list_arms(l,false);});
    bind(L,"can_register",[](lua_State *l){lua_pushboolean(l,equipment::ready());return 1;});
    bind(L,"_create",add_arm);
    bind(L,"registered_count",[](lua_State *l){lua_pushinteger(l,int(equipment::entries().size()));return 1;});
    bind(L,"list_registered",[](lua_State *l){
        auto data=Json::array();
        for(auto &[_,row]:equipment::entries())data.push_back(arm_registration(row));
        push_json(l,data);return 1;
    });
    bind(L,"ammo_catalog",[](lua_State *l){return list_arms(l,true);});
    lua_setfield(L,-2,"weapon");
}
