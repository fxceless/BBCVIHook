bool screenResult(lua_State *L,bool ok){
    if(!ok)return false;
    lua_pushboolean(L,true);return true;
}
uint32_t mapKey(lua_State *L,const char *name,uint32_t fallback=0,bool *seen=nullptr){
    lua_getfield(L,2,name);
    bool supplied=!lua_isnil(L,-1);
    if(seen)*seen=supplied;
    auto key=supplied?hash_value(L,-1):fallback;
    lua_pop(L,1);return key;
}
std::string mapString(lua_State *L,const char *name){
    lua_getfield(L,2,name);
    auto value=lua_isnil(L,-1)?std::string{}:string_arg(L,-1);
    lua_pop(L,1);return value;
}
bool mapPixels(lua_State *L,screen::Pixels &out,bool mask=false,const std::string &file={}){
    auto name=file.empty()?mapString(L,"image"):file;
    if(!name.empty()){
        try{
            auto path=fs::u8path(name);
            if(path.has_root_path() || name.find(':')!=name.npos || name.find('\0')!=name.npos)return false;
            auto p=sources;
            for(auto &part:path){
                if(part=="..")return false;
                p/=part;
                if(fs::is_symlink(p))return false;
            }
            auto ext=p.extension();
            if(ext!=".png" && ext!=".gif" && ext!=".jpg" && ext!=".jpeg" && ext!=".bmp")return false;
            auto index=createTexture(p.u8string().c_str());
            return index>=0 && screen::snapshot(index,out);
        }catch(...){return false;}
    }
    auto w=mapKey(L,mask?"mask_width":"width"),h=mapKey(L,mask?"mask_height":"height");
    if(!w || !h || w>2048 || h>2048)return false;
    lua_getfield(L,2,mask?"mask_rgba":"rgba");
    size_t n{};
    const void *data=lua_isbuffer(L,-1)?luaL_checkbuffer(L,-1,&n):
        lua_type(L,-1)==LUA_TSTRING?static_cast<const void*>(lua_tolstring(L,-1,&n)):nullptr;
    bool ok=data && n==size_t(w)*h*4;
    if(ok){
        out.w=int(w);out.h=int(h);out.rgba.resize(size_t(w)*h);
        std::memcpy(out.rgba.data(),data,n);
    }
    lua_pop(L,1);return ok;
}
bool spriteImage(lua_State *L,screen::Pixels &result,bool &house){
    auto frame=mapString(L,"frame"),shape=mapString(L,"shape"),fit=mapString(L,"fit");
    if((!frame.empty() && !shape.empty()) || (!frame.empty() && frame!="safehouse" && frame!="bank" && frame!="none") ||
       (!fit.empty() && fit!="inside" && fit!="cover" && fit!="contain"))return false;
    auto rim=mapKey(L,"rim",8),border=mapKey(L,"rim_color",0xffffff),ground=mapKey(L,"ground",0x1e2632);
    screen::Pixels src{},mask{};
    if(rim>32 || border>0xffffff || ground>0xffffff || !mapPixels(L,src))return false;
    house=shape.empty() && (frame.empty() || frame=="safehouse");
    if(!shape.empty() && shape!="circle" && shape!="rounded" && shape!="diamond" &&
       shape!="hexagon" && shape!="shield" && shape!="pin"){
        if(!mapPixels(L,mask,true,shape=="silhouette"?"":shape))return false;
    }
    auto color=[](unsigned rgb){return 0xff000000u|((rgb&255)<<16)|(rgb&0xff00)|((rgb>>16)&255);};
    auto sample=[](const screen::Pixels &p,double u,double v){
        int x=std::clamp(int((u+1)*.5*p.w),0,p.w-1),y=std::clamp(int((v+1)*.5*p.h),0,p.h-1);
        return p.rgba[size_t(y)*p.w+x];
    };
    auto contains=[&](double u,double v){
        double x=std::abs(u),y=std::abs(v);
        if(x>1 || y>1)return false;
        if(mask.w)return (sample(mask,u,v)>>24)>=128;
        if(shape=="circle")return x*x+y*y<=1;
        if(shape=="diamond")return x+y<=1;
        if(shape=="hexagon")return y<=.87 && x+.57735*y<=1;
        if(shape=="shield")return x<.93 && v<1-.78*x && v>-.99+.23*x;
        if(shape=="pin")return (x*x+(v+.28)*(v+.28)<.51) || (v>=0 && x<.75*(1-v));
        if(shape=="rounded")return std::hypot(std::max(0.,x-.65),std::max(0.,y-.65))<=.35;
        return true;
    };
    auto scale=shape.empty()?1.:1.-rim/64.;
    auto limit=scale;
    if(!shape.empty() && (fit.empty() || fit=="inside"))limit*=shape=="diamond"?.5:shape=="pin"?.48:.70;
    auto coverage=(fit=="cover" || (shape.empty() && frame!="none"))?std::min(src.w,src.h):std::max(src.w,src.h);
    result={128,128,std::vector<uint32_t>(16384)};
    for(int y=0;y<128;y++)for(int x=0;x<128;x++){
        double u=(x+.5)/64.-1.,v=(y+.5)/64.-1.;
        if(!contains(u,v))continue;
        auto &pixel=result.rgba[y*128+x];
        if(!shape.empty() && !contains(u/scale,v/scale)){pixel=color(border);continue;}
        pixel=shape.empty()?src.rgba.front():color(ground);
        double a=u/limit*coverage/src.w,b=(v+(shape=="pin"?.28:0))/limit*coverage/src.h;
        if(std::abs(a)>1 || std::abs(b)>1)continue;
        auto rgba=sample(src,a,b);
        if(shape.empty())pixel=rgba;
        else{
            auto alpha=rgba>>24;
            for(int k=0;k<24;k+=8){
                auto value=(((rgba>>k)&255)*alpha+((pixel>>k)&255)*(255-alpha)+127)/255;
                pixel=(pixel&~(255u<<k))|(value<<k);
            }
        }
    }
    return true;
}
int mapResult(lua_State *L,uint32_t key){
    if(!key)return saveFailure(L,"unavailable");
    lua_pushunsigned(L,key);return 1;
}
void mapApi(lua_State *L){
    lua_newtable(L);
    bind(L,"style_add",[](lua_State *l){
        luaL_checktype(l,2,LUA_TTABLE);
        screen::Style s{};
        s.parent=mapKey(l,"parent",s.parent);s.sprite=mapKey(l,"sprite");s.category=mapKey(l,"category");
        s.glyph=mapKey(l,"sprite_color",0,&s.color);s.border=mapKey(l,"frame_color",0,&s.frame);
        lua_getfield(l,2,"size");s.scale=float(luaL_optnumber(l,-1,1));lua_pop(l,1);
        if(!(s.scale>=.5f && s.scale<=2) || s.glyph>0xffffff || s.border>0xffffff)return saveFailure(l,"invalid_arg");
        return mapResult(l,screen::addStyle(&self(l),string_arg(l,1),s));
    });
    bind(L,"sprite_add",[](lua_State *l){
        luaL_checktype(l,2,LUA_TTABLE);
        screen::Pixels p{};bool house{};
        if(!spriteImage(l,p,house))return saveFailure(l,"invalid_arg");
        return mapResult(l,screen::addSprite(&self(l),string_arg(l,1),p,house));
    });
    bind(L,"row_add",[](lua_State *l){
        luaL_checktype(l,2,LUA_TTABLE);
        auto label=mapString(l,"label"),file=mapString(l,"image");
        auto parent=mapKey(l,"parent");screen::Pixels p{};
        lua_getfield(l,2,"glyph");bool glyph=lua_toboolean(l,-1)!=0;lua_pop(l,1);
        if(label.empty() || (parent && (glyph || !file.empty())) || (!file.empty() && !mapPixels(l,p)))return saveFailure(l,"invalid_arg");
        if(glyph)for(auto &pixel:p.rgba)pixel|=0xffffff;
        return mapResult(l,screen::addRow(&self(l),string_arg(l,1),label,parent,p.w?&p:nullptr));
    });
    bind(L,"sprite_swap",[](lua_State *l){
        return screenResult(l,screen::swap(&self(l),hash_value(l,1),luaL_optunsigned(l,2,0)))?1:saveFailure(l,"not_found");
    });
    bind(L,"style_remove",[](lua_State *l){return screenResult(l,screen::remove(&self(l),0,luaL_checkunsigned(l,1)))?1:saveFailure(l,"not_found");});
    bind(L,"sprite_remove",[](lua_State *l){return screenResult(l,screen::remove(&self(l),1,luaL_checkunsigned(l,1)))?1:saveFailure(l,"not_found");});
    bind(L,"row_remove",[](lua_State *l){return screenResult(l,screen::remove(&self(l),2,luaL_checkunsigned(l,1)))?1:saveFailure(l,"not_found");});
    lua_setfield(L,-2,"map");
}
void mediaApi(lua_State *L){
    bind(L,"texture_set",[](lua_State *l){
        uint64_t key{};
        if(!picture_key(l,1,key) || !key || (key<=INT_MAX && self(l).pictures.count(int(key))))return reason(l,"invalid_arg");
        int state=screen::request(&self(l),key);
        if(state<0)return reason(l,state==-2?"out_of_memory":"not_found");
        lua_pushboolean(l,state);return 1;
    });
    bind(L,"texture_set_release",[](lua_State *l){
        uint64_t key{};
        if(!picture_key(l,1,key) || !key)return saveFailure(l,"invalid_arg");
        return screenResult(l,screen::drop(&self(l),key))?1:saveFailure(l,"not_found");
    });
    bind(L,"picture_bind",[](lua_State *l){
        uint64_t key{},image{};
        if(!picture_key(l,1,key) || !key || !picture_key(l,2,image))return saveFailure(l,"invalid_arg");
        bool clear=lua_isnoneornil(l,2);
        if(!clear && (image>INT_MAX || !self(l).pictures.count(int(image))))return saveFailure(l,"not_found");
        return screenResult(l,screen::bindPicture(&self(l),key,clear?-1:int(image)))?1:saveFailure(l,"unavailable");
    });
}
void phoneFields(lua_State *L){
    bind(L,"label_watch",[](lua_State *l){
        auto key=luaL_checkunsigned(l,1);
        if(!key)return saveFailure(l,"invalid_arg");
        return screenResult(l,screen::watch(&self(l),key,lua_isnoneornil(l,2) || lua_toboolean(l,2)))?1:saveFailure(l,"unavailable");
    });
    bind(L,"label_show",[](lua_State *l){
        auto key=luaL_checkunsigned(l,1),value=luaL_checkunsigned(l,2);
        if(!key || !value)return saveFailure(l,"invalid_arg");
        return screenResult(l,screen::show(&self(l),key,value))?1:saveFailure(l,"unavailable");
    });
    bind(L,"label_rows",[](lua_State *l){
        auto key=luaL_checkunsigned(l,1);
        if(!key)return saveFailure(l,"invalid_arg");
        bool on=lua_isnoneornil(l,2) || lua_toboolean(l,2);
        bool header=lua_isnoneornil(l,3) || lua_toboolean(l,3);
        return screenResult(l,screen::rows(&self(l),key,on,header))?1:saveFailure(l,"unavailable");
    });
    bind(L,"wallpaper_set",[](lua_State *l){
        uint64_t key{};
        if(!picture_key(l,1,key))return saveFailure(l,"invalid_arg");
        if(key<=INT_MAX && self(l).pictures.count(int(key))){
            key=screen::upload(&self(l),int(key));if(!key)return saveFailure(l,"unavailable");
        }
        return screenResult(l,screen::wallpaper(&self(l),key))?1:saveFailure(l,"unavailable");
    });
}
