uintptr_t pose_ped(lua_State *L,int index) {
    auto kind=lua_type(L,index);
    if (kind==LUA_TNUMBER) {
        double x=lua_tonumber(L,index);
        return x>=65536 && x<140737488355328. && std::floor(x)==x?uintptr_t(x):0;
    }
    vice::Entity id{};
    if(kind==LUA_TTABLE) {
        for (auto field:{"lo","hi"}){
            lua_getfield(L,index,field);
            double x=lua_tonumber(L,-1);
            bool valid=lua_type(L,-1)==LUA_TNUMBER && x>=0 && x<18446744073709551616. && std::floor(x)==x;
            lua_pop(L,1);
            if(!valid)return 0;
            (field[0]=='l'?id.low:id.high)=uint64_t(x);
        }
    } else if(kind==LUA_TSTRING) {
        size_t n;auto p=lua_tolstring(L,index,&n);
        bool prefix=n>=2 && p[0]=='0' && (p[1]=='X'||p[1]=='x');
        auto hex=[](const char* a,size_t len,uint64_t& v){
            auto rc=std::from_chars(a,a+len,v,16);
            return rc.ec==std::errc{} && rc.ptr==a+len;
        };
        if(n==16 && !prefix) std::memcpy(&id,p,sizeof id);
        else {
            if(prefix){n-=2;p+=2;}
            if(prefix && n>0 && n<=16 && hex(p,n,id.low) && id.low<140737488355328ull) return id.low;
            if(n!=32 || !hex(p,16,id.low) || !hex(p+16,16,id.high))return 0;
        }
    } else return 0;
    return ped_pointer(id);
}
int change_pose(lua_State *L) {
    unsigned op=luaL_checkinteger(L,1);
    auto owner=reinterpret_cast<uintptr_t>(&self(L));
    if(!op){lua_pushboolean(L,pose_ready());return 1;}
    auto ped=op==3?0:pose_ped(L,2);
    int n=lua_istable(L,3)?lua_objlen(L,3):0;
    if (n>1024 || (op==1 && n<1) || (op>3)) {lua_pushinteger(L,-1);return 1;}
    if (op!=3 && !ped){lua_pushinteger(L,-5);return 1;}
    std::vector<PoseRecord> rows(n);
    for(int i=0;i<n;++i){
        auto &r=rows[i];
        r.size=sizeof r;
        lua_rawgeti(L,3,i+1);
        auto read=[&](int j){
            lua_rawgeti(L,-1,j);
            double x=lua_tonumber(L,-1);lua_pop(L,1);
            return x;
        };
        lua_rawgeti(L,-1,1);
        if(lua_type(L,-1)==LUA_TSTRING){
            size_t len;auto key=lua_tolstring(L,-1,&len);
            uint32_t hash=0;
            for(size_t k=0;k<len;++k){
                auto c=static_cast<unsigned char>(key[k]);
                if (c>='a' && c<='z')c-=32;
                hash=hash*16+c;
                auto top=hash&0xf0000000u;
                hash=(hash^(top>>24))&~top;
            }
            r.bone=0x80000000u|(hash%0xfe8f+0x170);
        }else r.bone=uint32_t(lua_tonumber(L,-1));
        lua_pop(L,1);
        r.flags=unsigned(read(2));r.weight=float(read(3));r.ms=int64_t(read(4));
        for (int j=0;j<4;j++)r.rotation[j]=float(read(5+j));
        for (int j=0;j<3;j++){r.position[j]=float(read(9+j));r.scale[j]=float(read(12+j));}
        lua_pop(L,1);
    }
    lua_pushinteger(L,pose_change(op,ped,owner,0,rows.data(),unsigned(n)));
    return 1;
}
