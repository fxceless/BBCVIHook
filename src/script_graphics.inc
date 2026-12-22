int bitmap_rgba(lua_State *L) {
    const int w=luaL_checkinteger(L,2), h=luaL_checkinteger(L,3);
    size_t n{};
    const auto src=lua_isbuffer(L,4) ? static_cast<const uint8_t *>(luaL_checkbuffer(L,4,&n)) :
        reinterpret_cast<const uint8_t *>(luaL_checklstring(L,4,&n));
    if (w<1 || h<1 || w>2048 || h>2048 || n!=size_t(w*h)*4 || self(L).pictures.size()>=64)
        return reason(L,"invalid_argument");
    std::vector<uint32_t> pixels(w*h);
    for (size_t i=0;i<pixels.size();++i) {
        auto p=src+i*4;
        uint32_t a=p[3];
        auto pm=[=](uint32_t c){return (c*a+127)/255;};
        pixels[i]=(a<<24)|(pm(p[0])<<16)|(pm(p[1])<<8)|pm(p[2]);
    }
    int id=createTextureFromPixels(pixels.data(),w,h);
    if (id<0) return reason(L,"unavailable");
    self(L).pictures.insert(id);
    lua_pushinteger(L,id);return 1;
}
void graphics_api(lua_State *L) {
    bind(L,"on_menu",[](lua_State *l){return listen(l,"menu",1);});
    bind(L,"canvas_create",[](lua_State *l){
        auto &s=self(l);
        auto id=vice::canvas_new(&s,luaL_checkunsigned(l,1),luaL_checkunsigned(l,2));
        if (id) {s.canvases.insert(id);lua_pushunsigned(l,id);} else lua_pushnil(l);
        return 1;
    });
    bind(L,"canvas_update",[](lua_State *l){
        size_t n{};
        auto src=static_cast<const uint8_t*>(luaL_checkbuffer(l,2,&n));
        lua_pushboolean(l,vice::canvas_update(&self(l),luaL_checkunsigned(l,1),src,n,luaL_optunsigned(l,3,0)));
        return 1;
    });
    bind(L,"canvas_draw",[](lua_State *l){
        uint32_t tint{};
        for (int i=6;i<=9;++i) {
            auto c=luaL_optnumber(l,i,1);
            if (!std::isfinite(c)) luaL_error(l,"nonfinite color");
            tint=tint<<8 | uint32_t(std::clamp(c,0.,1.)*255+.5);
        }
        auto [w,h]=viewport();
        lua_pushboolean(l,vice::canvas_draw(&self(l),luaL_checkunsigned(l,1),num(l,2)/w,num(l,3)/h,
                            num(l,4)/w,num(l,5)/h,tint));return 1;
    });
    bind(L,"canvas_destroy",[](lua_State *l){
        auto &s=self(l);
        auto id=luaL_checkunsigned(l,1);
        bool owned=s.canvases.erase(id)>0;
        if (owned) vice::canvas_delete(&s,id);
        lua_pushboolean(l,owned);return 1;
    });
    bind(L,"push_clip_rect",[](lua_State *l){
        auto [w,h]=viewport();
        if (self(l).clips>=64) luaL_error(l,"clip nesting limit");
        vice::clip(num(l,1)/w,num(l,2)/h,num(l,3)/w,num(l,4)/h);
        ++self(l).clips;return 0;
    });
    bind(L,"pop_clip_rect",[](lua_State *l){
        if (self(l).clips) {--self(l).clips;vice::pop_clip();}return 0;
    });
    bind(L,"draw_rect_gradient",[](lua_State *l){
        auto [w,h]=viewport();
        vice::gradient(num(l,1)/w,num(l,2)/h,num(l,3)/w,num(l,4)/h,rgba(l,5),rgba(l,9),luaL_optinteger(l,13,0));
        lua_pushboolean(l,true);return 1;
    });
    bind(L,"draw_rect_outline",[](lua_State *l){
        auto [w,h]=viewport();
        auto color=rgba(l,5);
        drawGradient(num(l,1)/w,num(l,2)/h,num(l,3)/w,num(l,4)/h,color,color,0,
            float(luaL_optnumber(l,9,0))/h,std::max(1.f,float(luaL_optnumber(l,10,1)))/h);return 0;
    });
    bind(L,"_draw",[](lua_State *l){
        auto [w,h]=viewport();
        drawTextFont(luaL_checkstring(l,3),num(l,1)/w,num(l,2)/h,num(l,4)/h,rgba(l,5),
            luaL_optinteger(l,9,0),luaL_optinteger(l,10,0));lua_pushboolean(l,true);return 1;
    });
    bind(L,"_measure",[](lua_State *l){
        auto [w,h]=viewport();
        auto px=num(l,2);
        lua_pushnumber(l,w*getTextWidthFont(luaL_checkstring(l,1),px/h,luaL_optinteger(l,3,0)));
        lua_pushnumber(l,px);return 2;
    });
    bind(L,"_load",[](lua_State *l){
        auto name=string_arg(l,1);
        try {
            auto file=sources;
            const auto leaf_path=fs::u8path(name);
            if (name.find(':')!=name.npos || name.find('\0')!=name.npos || leaf_path.has_root_path()) return 0;
            for (auto &part:leaf_path) {
                if (part=="..") return 0;
                file/=part;
                if (redirected(file)) return 0;
            }
            if (file.extension()!=L".ttf" && file.extension()!=L".otf") return 0;
            if (!fs::is_regular_file(file) || fs::file_size(file)>16*1024*1024) return 0;
            auto id=createFont(file.u8string().c_str(),400,FALSE);
            if (id<0) return 0;
            lua_pushinteger(l,id);return 1;
        } catch (...) {return 0;}
    });
    bind(L,"draw_image",[](lua_State *l){
        auto [w,h]=viewport();
        auto x=num(l,2)/w,y=num(l,3)/h,bw=num(l,4)/w,bh=num(l,5)/h;
        auto color=rgba(l,6);
        if (picture_load(l)!=1) {lua_pushboolean(l,false);return 1;}
        auto id=lua_tointeger(l,-1);
        vice::image_tint(id,x,y,bw,bh,color);
        lua_pushboolean(l,true);return 1;
    });
}
