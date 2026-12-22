uint32_t hash_value(lua_State *l,int pos){
    return lua_type(l,pos)==LUA_TSTRING?hash_string(string_arg(l,pos)):luaL_checkunsigned(l,pos);
}
void bind_shops(lua_State *L){
    lua_newtable(L);
    bind(L,"is_available",[](lua_State *l){lua_pushboolean(l,shops::available());return 1;});
    bind(L,"add_item",[](lua_State *l){
        shops::Record r{};
        r.item=hash_value(l,1);
        if(!lua_isnoneornil(l,2)){
            luaL_checktype(l,2,LUA_TTABLE);
            lua_getfield(l,2,"filter_mask");r.mask=luaL_optunsigned(l,-1,0);lua_pop(l,1);
            lua_getfield(l,2,"price");r.price=luaL_optinteger(l,-1,-1);lua_pop(l,1);
            lua_getfield(l,2,"force_unlock");r.unlock=lua_isnil(l,-1) || lua_toboolean(l,-1);lua_pop(l,1);
            lua_getfield(l,2,"category");if(!lua_isnil(l,-1))r.category=hash_value(l,-1);lua_pop(l,1);
        }
        if(!r.item || r.mask>511 || r.price< -1)return saveFailure(l,"invalid_arg");
        if(!shops::put(&self(l),r))return saveFailure(l,shops::available()?"conflict":"unavailable");
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"remove_item",[](lua_State *l){
        auto item=hash_value(l,1);
        if(!item || !shops::erase(&self(l),item))return saveFailure(l,"not_found");
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"clear",[](lua_State *l){lua_pushboolean(l,shops::erase(&self(l)));return 1;});
    bind(L,"observed_count",[](lua_State *l){lua_pushinteger(l,int(shops::samples().size()));return 1;});
    bind(L,"observed_collections",[](lua_State *l){
        lua_newtable(l);
        int i=0;
        for(auto &s:shops::samples()){
            lua_newtable(l);
            lua_pushunsigned(l,s.slot);lua_setfield(l,-2,"collection_id");
            lua_pushnumber(l,double(s.sequence));lua_setfield(l,-2,"sequence");
            lua_pushunsigned(l,s.mask);lua_setfield(l,-2,"filter_hash");
            lua_pushunsigned(l,s.count);lua_setfield(l,-2,"item_count");
            lua_newtable(l);
            for(int j=0;j<48;j++){lua_pushunsigned(l,s.bytes[j]);lua_rawseti(l,-2,j+1);}
            lua_setfield(l,-2,"filter_bytes");
            lua_newtable(l);
            for(unsigned j=0;j<std::min(s.count,16u);j++){lua_pushunsigned(l,s.items[j]);lua_rawseti(l,-2,int(j+1));}
            lua_setfield(l,-2,"sample_hashes");
            lua_rawseti(l,-2,++i);
        }
        return 1;
    });
    lua_setfield(L,-2,"shop");
}
