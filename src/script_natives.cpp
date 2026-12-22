#include "script_api.h"
#include "spawn.h"
#include "mission.h"
#include "story.h"
#include "saves.h"
#include "clothes.h"
#include "screen.h"
#include <Windows.h>
#include <lua.h>
#include <lualib.h>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <cmath>
#include <map>
#include <malloc.h>
#include <memory>
#include <json-json.hpp>
#include <array>
#include <deque>

using vice::Position;
using vice::Entity;
extern "C" BOOL spawnPed(uint64_t, Position, float, Entity *);
extern "C" BOOL spawnVehicle(uint64_t, Position, float, Entity *);
extern "C" int hudHint(const char*,const char*,float);
extern "C" void drawText(const char *,float,float,float,uint32_t,int);
namespace scripts {
using vice::host;
bool filter_spawn(lua_State *,bool,uint64_t &,Position,float);
bool inside_filter();
namespace {
std::map<uint32_t,std::string> labels,objectives;
uint32_t next_objective{};

// Luau byte buffers do not promise the alignment required by title SIMD
// loads/stores. Ordinary buffers start on a 16-byte boundary. Script structs
// (sbuf) need their field at +0x28 aligned, so the base is 8 mod 16.
struct NativeBuffers {
    struct Item { void *source; size_t size, offset; uint32_t slot; };
    Item items[BBCVI_MAX_ARGS];
    size_t count = 0, bytes = 0;

    void add(lua_State *L, void *ptr, size_t len, uint32_t slot, bool structure) {
        const size_t shift = structure ? 8 : 0;
        size_t offset = bytes + shift;
        for (size_t i = 0; i < count; ++i) {
            if (items[i].source != ptr) continue;
            // Repeated arguments must reference the same native storage.
            offset = items[i].offset;
            if (offset % 16 != shift) luaL_error(L,"conflicting buffer alignment");
            break;
        }
        if (offset >= bytes) bytes = (offset + len + 15) & ~size_t(15);
        items[count++] = {ptr, len, offset, slot};
    }

    int32_t invoke(lua_State *L, uint64_t id, uint64_t *args, uint32_t slots, BbcviResult *result) {
        alignas(16) uint8_t local[512];
        std::unique_ptr<void, decltype(&_aligned_free)> heap(nullptr, &_aligned_free);
        if (bytes > sizeof local) {
            heap.reset(_aligned_malloc(bytes,16));
            if (!heap) luaL_error(L,"native buffer allocation failed");
        }
        auto *storage = heap ? static_cast<uint8_t *>(heap.get()) : local;
        std::memset(storage,0,bytes);
        for (size_t i = 0; i < count; ++i) {
            const auto &item = items[i];
            std::memcpy(storage + item.offset, item.source, item.size);
            args[item.slot] = reinterpret_cast<uintptr_t>(storage + item.offset);
        }
        const auto status = host.api->invoke(id,args,slots,BBCVI_RAW,result);
        if (status == BBCVI_OK) {
            for (size_t i = 0; i < count; ++i) {
                const auto &item = items[i];
                std::memcpy(item.source, storage + item.offset, item.size);
            }
        }
        return status;
    }
};
uint64_t number(lua_State *L,int i,bool signed_value=false) {
    if (lua_type(L,i)==LUA_TNUMBER) {
        const double x=lua_tonumber(L,i);
        if (!std::isfinite(x) || x<(signed_value?-9007199254740991.:0.) || x>9007199254740991.)
            luaL_error(L,"use a string for exact 64-bit integers");
        return static_cast<uint64_t>(static_cast<int64_t>(x));
    }
    size_t length;
    const char *p=luaL_checklstring(L,i,&length);
    std::string_view s(p,length);
    const bool hex=s.size()>=2 && s[0]=='0' && (s[1]=='x' || s[1]=='X');
    if (hex) s.remove_prefix(2);
    if (signed_value && !hex) {
        int64_t value{};
        const auto r=std::from_chars(s.data(),s.data()+s.size(),value);
        if (r.ec!=std::errc{} || r.ptr!=s.data()+s.size()) luaL_error(L,"invalid i64");
        return static_cast<uint64_t>(value);
    }
    uint64_t value{};
    const auto r=std::from_chars(s.data(),s.data()+s.size(),value,hex?16:10);
    if (r.ec!=std::errc{} || r.ptr!=s.data()+s.size()) luaL_error(L,"invalid u64");
    return value;
}
float finite_arg(lua_State *L,int i) {
    const float f=static_cast<float>(luaL_checknumber(L,i));
    if (!std::isfinite(f)) luaL_error(L,"non-finite float");
    return f;
}
std::string_view token(std::string_view &s) {
    const auto comma=s.find(',');
    auto t=s.substr(0,comma);
    s=comma==s.npos ? std::string_view{} : s.substr(comma+1);
    const auto start=t.find_first_not_of(" \t\r\n");
    if (start==t.npos) return {};
    t=t.substr(start,t.find_last_not_of(" \t\r\n")-start+1);
    if (t=="bool") return "b";
    if (t=="handle") return "h";
    if (t=="vec3") return "v3";
    if (t=="buffer") return "buf";
    if (t=="string") return "str";
    return t;
}
void hex(lua_State *L,uint64_t v) {
    char buf[19];
    std::snprintf(buf,sizeof buf,"0x%016llX",static_cast<unsigned long long>(v));
    lua_pushstring(L,buf);
}
std::string text_buffer(lua_State *L,int index) {
    size_t size;
    const auto p=static_cast<const char *>(luaL_checkbuffer(L,index,&size));
    return {p,strnlen_s(p,std::min<size_t>(size,4096))};
}
bool copy_string(uintptr_t at,char *out,size_t &len) {
    len=0;
    while (len<4096) {
        const auto n=std::min<size_t>(4096-len,4096-(at&4095));
        if (!title_read(host,at,out+len,n)) return false;
        if (auto end=static_cast<const char*>(std::memchr(out+len,0,n))) {
            len=end-out;return true;
        }
        len+=n;at+=n;
    }
    return true;
}
int read_memory(lua_State *L,bool text) {
    auto ptr=number(L,1);
    char bytes[4096];
    size_t length=text?0:luaL_checkunsigned(L,2);
    if (text) {
        if (copy_string(ptr,bytes,length)) {lua_pushlstring(L,bytes,length);return 1;}
    } else if (length && length<=sizeof bytes && title_read(host,ptr,bytes,length)) {
        std::memcpy(lua_newbuffer(L,length),bytes,length);return 1;
    }
    lua_pushnil(L);return 1;
}
#include "community.inc"
void unpack_entity(lua_State *L,int pos,uint64_t *words) {
    if (lua_isnil(L,pos)) return;
    size_t size{};
    auto src=luaL_checklstring(L,pos,&size);
    if (size!=sizeof(Entity)) luaL_error(L,"handle length must be 16");
    std::memcpy(words,src,size);
}
int synthetic(lua_State *L,std::string_view name,std::string_view sig) {
    if(name=="VISE::_ADD_TEXT_MESSAGE" && sig=="u32->b"){
        Packet p{sizeof(Packet),1};
        p.args[0]=luaL_checkunsigned(L,3);
        if(game_service(resolve(name),p)!=success)luaL_error(L,"message store unavailable");
        lua_pushboolean(L,p.returns[0]!=0);return 1;
    }
    if(name=="VISE::_WARDROBE_ADD_ITEM" ||
       name=="VISE::_WARDROBE_GRANT" ||
       name=="VISE::_WARDROBE_GRANT_V" ||
       name=="VISE::_WARDROBE_SLOT_OF" ||
       name=="VISE::_ITEM_INFO_PRELOAD" ||
       name=="VISE::_ITEM_SET_NAME" ||
       name=="VISE::_ITEM_SET_ADD_LIKE" ||
       name=="VISE::_ITEM_SET_ADD_SECTION" ||
       name=="VISE::_ITEM_SET_ADD_TO_NODE" ||
       name=="VISE::_STORE_COUNTER_OPEN" ||
       name=="VISE::_STORE_ITEM_ADD" ||
       name=="VISE::_STORE_ITEM_INFO" ||
       name=="VISE::_STORE_OPEN_SECTION" ||
       name=="VISE::_STORE_RACKS_WATCH" ||
       name=="VISE::_STORE_KIT_LOADED"){
        auto id=resolve(name);
        Packet request{sizeof(Packet)};
        auto split=sig.find("->");
        if(split==sig.npos)luaL_error(L,"missing inventory signature");
        auto input=sig.substr(0,split),output=sig.substr(split+2);
        int arg=3;
        while(!input.empty()){
            auto pos=input.find(',');
            auto token=input.substr(0,pos);
            auto &n=request.arg_count;
            if(n>=5)luaL_error(L,"too many inventory arguments");
            if(token=="f32" && name=="VISE::_STORE_COUNTER_OPEN" && n<4){
                float x=finite_arg(L,arg);uint32_t value{};std::memcpy(&value,&x,4);
                request.args[n++]=value;
            }else
            if(token=="h" && !n && id==clothes::wardrobe_add_item){unpack_entity(L,arg,request.args);n=2;}
            else if(token=="buf" && n==1 && id==clothes::item_set_name){
                size_t len{};auto data=luaL_checkbuffer(L,arg,&len);
                if(!len || !std::memchr(data,0,len))luaL_error(L,"unterminated label");
                request.args[n++]=uintptr_t(data);
            }else if((token=="u32" || token=="u64" || token=="i32") && !(id==clothes::item_set_name && n==1)){
                request.args[n++]=token=="i32"?uint32_t(luaL_checkinteger(L,arg)):number(L,arg);
            }else luaL_error(L,"invalid inventory parameter");
            ++arg;
            if(pos==input.npos)break;
            input.remove_prefix(pos+1);
        }
        if((output!="b" && output!="i32" && output!="u32" && output!="u64") || arg!=lua_gettop(L)+1 ||
           game_service(id,request)!=success)luaL_error(L,"invalid or unavailable inventory service");
        auto value=uint32_t(request.returns[0]);
        if(output=="b")lua_pushboolean(L,value!=0);
        if(output=="i32")lua_pushinteger(L,int(value));
        if(output=="u32")lua_pushunsigned(L,value);
        if(output=="u64")hex(L,value);
        return 1;
    }
    if((name=="VISE::_LOAD_OUTFIT_COLLECTION" && (sig=="u32->b" || sig=="i32->b")) ||
       (name=="VISE::_GET_OUTFIT_COLLECTION_ITEM" && (sig=="i32,i32->u64" || sig=="u32,u32->u64")) ||
       (name=="VISE::_REQUEST_MODEL_OUTFIT" && sig=="u64,u32->h") ||
       (name=="VISE::_SET_ENTITY_CAN_BREAK" && (sig=="h,b->i32" || sig=="h,b->b")) ||
       (name=="VISE::_SET_INTERACTION_PROMPT_TEXT" && sig=="i32,buf->")){
        Packet req{sizeof(Packet),2};
        if(sig=="i32,buf->"){
            size_t size{};
            auto bytes=luaL_checkbuffer(L,4,&size);
            if(!size || !std::memchr(bytes,0,size))luaL_error(L,"prompt must be NUL terminated");
            req.args[0]=uint32_t(luaL_checkinteger(L,3));req.args[1]=uintptr_t(bytes);
        }else if(sig.substr(0,3)=="h,b"){
            unpack_entity(L,3,req.args);req.args[2]=lua_toboolean(L,4);req.arg_count=3;
        }else{
            req.args[0]=sig=="u64,u32->h"?number(L,3):luaL_checkunsigned(L,3);
            if(sig=="u32->b" || sig=="i32->b")req.arg_count=1;
            else req.args[1]=luaL_checkunsigned(L,4);
        }
        if(game_service(resolve(name),req)!=success)luaL_error(L,"title service unavailable");
        if(!req.return_count)return 0;
        if(req.return_count==2)lua_pushlstring(L,reinterpret_cast<const char*>(req.returns),16);
        else if(sig.back()=='4')hex(L,req.returns[0]);
        else if(sig.back()=='b')lua_pushboolean(L,req.returns[0]!=0);
        else lua_pushinteger(L,int(req.returns[0]));
        return 1;
    }
    if(name=="VISE::_FLOW_RUN" || name=="VISE::_FLOW_STATUS" || name=="VISE::_STORY_SAVE_WRITE_COUNT" ||
        name=="VISE::_FLOW_IS_RUNNING" || name=="VISE::_FLOW_ACTIVE_COUNT" || name=="VISE::_FLOW_ACTIVE_NODE" ||
        name=="VISE::_FLOW_REFRESH" || name=="VISE::_FLOW_PASS_NODE"){
        auto op=resolve(name);
        Packet req{sizeof(Packet)};
        auto index=unsigned(op-story::base);
        bool flag=index==1 || index==5 || index==8 || index==9;
        auto split=sig.find("->");
        if(split==sig.npos)luaL_error(L,"expected flow signature");
        auto input=sig.substr(0,split),output=sig.substr(split+2);
        req.arg_count=index==9?2u:(index==7 || index==1)?1u:0u;
        if((!req.arg_count && input!="") || (req.arg_count==1 && input!="u32") ||
            (req.arg_count==2 && input!="u32,i32" && input!="u32,u32"))luaL_error(L,"invalid flow arguments");
        for(unsigned j=0;j<req.arg_count;j++)req.args[j]=luaL_checkunsigned(L,3+j);
        if((flag && output!="b" && output!="i32" && output!="u32") ||
            (index==3 && output!="u32,i32" && output!="u32,u32") ||
            (index==4 && output!="u64" && output!="i64" && output!="u32") ||
            ((index==6 || index==7) && output!="u32" && output!="i32"))luaL_error(L,"invalid flow result");
        if(game_service(op,req)!=success)luaL_error(L,"story unavailable");
        if(output=="b")lua_pushboolean(L,req.returns[0]!=0);
        else lua_pushnumber(L,double(req.returns[0]));
        if(req.return_count>1)lua_pushinteger(L,int(req.returns[1]));
        return int(req.return_count);
    }
    if ((name=="VISE::_BANK_ROOM" && sig=="->i64") ||
        ((name=="VISE::_BANK_CREDIT" || name=="VISE::_BANK_DEBIT") && sig=="i64->i64") ||
        (name=="VISE::_ADD_CASH" && sig=="u32,i64->i64")){
        Packet req{sizeof(Packet)};
        if(sig=="u32,i64->i64"){req.args[0]=luaL_checkunsigned(L,3);req.arg_count=1;}
        if(sig!="->i64"){req.args[req.arg_count]=number(L,3+req.arg_count,true);++req.arg_count;}
        if(game_service(resolve(name),req)!=success)luaL_error(L,"cash requires a script tick");
        lua_pushnumber(L,double(int64_t(req.returns[0])));
        return 1;
    }
    if (name=="VISE::_SET_UPDATE_REMINDER" && (sig=="i32->i32" || sig=="b->i32" || sig=="->i32")){
        Packet req{sizeof(Packet),sig=="->i32"?0u:1u};
        if(req.arg_count)req.args[0]=sig=="b->i32"?lua_toboolean(L,3):luaL_checkinteger(L,3);
        if(game_service(resolve(name),req)!=success)luaL_error(L,"reminders require a script tick");
        lua_pushinteger(L,int(req.returns[0]));
        return 1;
    }
    if (name=="VISE::_ITEM_INFO_ADD" && sig=="u32,u32->i32"){
        Packet req{sizeof(Packet),2};
        req.args[0]=luaL_checkunsigned(L,3);
        req.args[1]=luaL_checkunsigned(L,4);
        if(game_service(resolve(name),req)!=success)luaL_error(L,"item registration requires a script tick");
        lua_pushinteger(L,int(req.returns[0]));
        return 1;
    }
    if ((name=="VISE::_GET_TIMECYCLE_VAR" && sig=="u32->f32") ||
        (name=="VISE::_SET_TIMECYCLE_VAR_OVERRIDE" && sig=="u32,f32->b") ||
        (name=="VISE::_CLEAR_TIMECYCLE_VAR_OVERRIDE" && sig=="u32->b")) {
        Packet req{sizeof(Packet),sig=="u32,f32->b"?2u:1u};
        req.args[0]=luaL_checkunsigned(L,3);
        float f{};
        if(req.arg_count==2){
            f=float(luaL_checknumber(L,4));
            std::memcpy(&req.args[1],&f,4);
        }
        if(game_service(resolve(name),req)!=success)luaL_error(L,"timecycle requires a script tick");
        if(sig=="u32->f32"){std::memcpy(&f,req.returns,4);lua_pushnumber(L,f);}
        else lua_pushboolean(L,req.returns[0]!=0);
        return 1;
    }
    if (name=="VISE::_PHONE_PLAY_SOUND" && sig=="u32->b" && lua_gettop(L)==3) {
        lua_pushboolean(L,phone_cue(luaL_checkunsigned(L,3),L));return 1;
    }
    if ((name=="VISE::_GET_BANK_BALANCE" || name=="VISE::_LX_BANK") && sig=="u32->i64" && lua_gettop(L)==3) {
        Packet data{sizeof(Packet),1};
        data.args[0]=number(L,3);
        if (game_service(resolve(name),data)!=success) luaL_error(L,"bank unavailable");
        lua_pushnumber(L,double(int64_t(data.returns[0])));return 1;
    }
    if (name=="VISE::_ITEM_INFO_FIND" || name=="VISE::_ITEM_INFO_COUNT" || name=="VISE::_ITEM_INFO_HASH_AT" ||
        name=="VISE::_WARDROBE_ITEM_COUNT" || name=="VISE::_WARDROBE_GET_ITEM" || name=="VISE::_WARDROBE_HAS_ITEM") {
        Packet data{sizeof(Packet)};
        bool flag=name=="VISE::_WARDROBE_HAS_ITEM",pointer=name=="VISE::_ITEM_INFO_FIND";
        int arg=3;
        if (name.substr(0,16)=="VISE::_WARDROBE_") {
            const auto prefix=sig.substr(0,sig.find_first_of(",-"));
            if (prefix=="h") {unpack_entity(L,arg++,data.args);data.arg_count=2;}
            else if (prefix=="u32" || prefix=="u64") {
                data.args[data.arg_count++]=number(L,arg++);
                if (prefix=="u32" && data.args[0]>UINT32_MAX) luaL_error(L,"inventory id outside u32");
            } else luaL_error(L,"expected ped or inventory");
            sig.remove_prefix(prefix.size());
            if (name!="VISE::_WARDROBE_ITEM_COUNT") {
                if (sig.empty() || sig.front()!=',') luaL_error(L,"missing item argument");
                sig.remove_prefix(1);
            }
        }
        if (name!="VISE::_ITEM_INFO_COUNT" && name!="VISE::_WARDROBE_ITEM_COUNT") {
            if (sig.substr(0,3)!="u32") luaL_error(L,"expected u32");
            sig.remove_prefix(3);
            data.args[data.arg_count++]=number(L,arg++);
        }
        if (arg!=lua_gettop(L)+1 || sig!=(flag?"->b":pointer?"->u64":"->u32"))
            luaL_error(L,"incorrect inventory signature");
        if (game_service(resolve(name),data)!=success) luaL_error(L,"inventory unavailable");
        if (flag) lua_pushboolean(L,data.returns[0]!=0);
        else if (pointer) hex(L,data.returns[0]);
        else lua_pushunsigned(L,uint32_t(data.returns[0]));
        return 1;
    }
    if (name=="VISE::_START_GPS_ROUTE" || name=="VISE::_GIVE_ITEM_TO_PED") {
        Packet request{sizeof(Packet)};
        const int top=lua_gettop(L);
        if (name=="VISE::_START_GPS_ROUTE") {
            if (sig!="i32,u32,u32,v3,h->i32" || top!=9) luaL_error(L,"expected slot, colour, flags, point and entity");
            request.arg_count=7;
            for (int i=0;i<3;i++) request.args[i]=number(L,3+i);
            const float point[]{finite_arg(L,6),finite_arg(L,7),finite_arg(L,8)};
            std::memcpy(request.args+3,point,sizeof point);
            unpack_entity(L,9,request.args+5);
        } else {
            if (!((top==5 && sig=="h,u32,i32->i32") || (top==6 && sig=="h,u32,i32,i32->i32")))
                luaL_error(L,"expected ped, item, count and optional fit");
            request.arg_count=top-1;
            unpack_entity(L,3,request.args);
            for (int i=4;i<=top;i++) request.args[i-2]=number(L,i);
        }
        auto status=game_service(resolve(name),request);
        if (status!=success) luaL_error(L,"invalid or unavailable game service %s",name.data());
        lua_pushinteger(L,int(request.returns[0]));return 1;
    }
    if (name.substr(0,14)=="VISE::_SOCIAL_") return community_call(L,name,sig);
    if (name=="VISE::_IS_MISSION_ACTIVE" && sig=="->b") {
        bool state{};
        if (!mission_state(host,state)) luaL_error(L,"mission state unavailable");
        lua_pushboolean(L,state);return 1;
    }
    if (name=="VISE::_GAME_IMAGE_BASE" && sig=="->u64") {
        if (host.image) hex(L,host.image);else lua_pushnil(L);
        return 1;
    }
    if (name=="VISE::_SHOW_HINT" && (sig=="buf,buf,f32,u32,u32,u32,u32->i32" || sig=="buf,buf,f32->i32")) {
        auto title=text_buffer(L,3),body=text_buffer(L,4);
        lua_pushinteger(L,hudHint(title.c_str(),body.c_str(),finite_arg(L,5)));return 1;
    }
    if (name=="VISE::_CREATE_OBJECT" && (sig=="u64,v3->i32" || sig=="u64,v3,b->i32")) {
        const bool hasFlag=sig=="u64,v3,b->i32";
        if (lua_gettop(L)!=(hasFlag?7:6)) luaL_error(L,"object argument count does not match signature");
        Position pos{finite_arg(L,4),finite_arg(L,5),finite_arg(L,6),0};
        const bool dynamic=!hasFlag || (lua_isboolean(L,7)?lua_toboolean(L,7):luaL_checkinteger(L,7)!=0);
        // The Luau ABI returns queue acceptance. Only the separate ASI
        // spawnObject export waits for a concrete entity handle.
        const auto model=number(L,3);
        const auto started=GetTickCount64();
        const bool queued=vice::enqueue_object(model,pos,dynamic);
        account_native_delay(L,started,"VISE::_CREATE_OBJECT");
        lua_pushinteger(L,queued);return 1;
    }
    if ((name=="VISE::_SHOW_SUBTITLE" && sig=="buf,i32->u32") ||
        (name=="VISE::_CLEAR_SUBTITLE" && sig=="u32->b")) {
        bool show=name=="VISE::_SHOW_SUBTITLE";
        if (show) {
            auto value=text_buffer(L,3);
            lua_getglobal(L,"vise");lua_getfield(L,-1,"subtitle");lua_getfield(L,-1,"show");
            lua_pushlstring(L,value.data(),value.size());lua_pushvalue(L,4);
        } else {
            lua_getglobal(L,"vise");lua_getfield(L,-1,"subtitle");lua_getfield(L,-1,"clear");
            lua_pushvalue(L,3);
        }
        lua_call(L,show?2:1,1);
        if (show && lua_isnil(L,-1)) lua_pushunsigned(L,0);
        return 1;
    }
    if ((name=="VISE::_CREATE_PED" || name=="VISE::_CREATE_VEHICLE") && sig=="u64,v3,f32->i32") {
        uint64_t key=number(L,3);
        Position pos{finite_arg(L,4),finite_arg(L,5),finite_arg(L,6),0};
        const auto yaw=finite_arg(L,7);
        bool car=name=="VISE::_CREATE_VEHICLE";
        if (!filter_spawn(L,car,key,pos,yaw)) {lua_pushinteger(L,car?-1:0);return 1;}
        Entity out{};
        lua_pushinteger(L,(name=="VISE::_CREATE_PED"?spawnPed:spawnVehicle)(key,pos,yaw,&out));
        return 1;
    }
    if (name=="VISE::_SHOW_OBJECTIVE" && sig=="buf,i32->u32") {
        auto text=text_buffer(L,3);
        if (objectives.size()>=16) objectives.erase(objectives.begin());
        objectives[++next_objective]=text;
        lua_pushunsigned(L,next_objective);
        return 1;
    }
    const auto id=luaL_checkunsigned(L,3);
    if (name=="VISE::_CLEAR_OBJECTIVE" && sig=="u32->b") {
        lua_pushboolean(L,objectives.erase(id)>0); return 1;
    }
    if (name=="VISE::_GET_TEXT_LABEL" && sig=="u32,buf,i32->i32") {
        size_t n;
        auto p=static_cast<char *>(luaL_checkbuffer(L,4,&n));
        const size_t limit=std::min<size_t>(luaL_checkunsigned(L,5),n);
        const auto it=labels.find(id);
        size_t bytes=0;
        if (limit) {
            if (it!=labels.end()) {
                bytes=std::min(limit-1,it->second.size());
                std::memcpy(p,it->second.data(),bytes);
            }
            p[bytes]=0;
        }
        lua_pushinteger(L,int(bytes)); return 1;
    }
    if ((name=="VISE::_SET_TEXT_LABEL" && sig=="u32,buf->b") ||
        (name=="VISE::_TEXT_SET" && sig=="u32,buf->i32") ||
        (name=="VISE::_CLEAR_TEXT_LABEL" && sig=="u32->b")) {
        if (name!="VISE::_CLEAR_TEXT_LABEL") labels[id]=text_buffer(L,4);
        else labels.erase(id);
        const auto it=labels.find(id);
        std::string_view val=it==labels.end() ? std::string_view{} : it->second;
        if (host.api->set_label)
            host.api->set_label(id,reinterpret_cast<const uint8_t *>(val.empty()?"":val.data()),val.size());
        if (sig=="u32,buf->i32") lua_pushinteger(L,!!host.api->set_label);
        else lua_pushboolean(L,!!host.api->set_label);
        return 1;
    }
    luaL_error(L,"unsupported service or signature");
}
}
int read_script_bytes(lua_State *L) {return read_memory(L,false);}
int read_script_string(lua_State *L) {return read_memory(L,true);}
void objectives_hud() {
    float y=.85f;
    for (const auto &o:objectives) {drawText(o.second.c_str(),.5f,y,.025f,~0u,1);y-=.032f;}
}
int resolve_lua(lua_State *L) {
    const auto id=resolve(luaL_checkstring(L,1));
    if (id) hex(L,id); else lua_pushnil(L);
    return 1;
}
bool list_highlight(lua_State *,int);
int native_lua(lua_State *L) {
    if (inside_filter()) luaL_error(L,"nested natives disabled in spawn callbacks");
    if (!host.current()) luaL_error(L,"native requires a script frame");
    const std::string_view name=luaL_checkstring(L,1), sig=luaL_checkstring(L,2);
    if (name.substr(0,6)=="VISE::") return synthetic(L,name,sig);
    const auto id=resolve(name);
    if (!id) luaL_error(L,"unresolved native %s",name.data());
    const auto arrow=sig.find("->");
    if (arrow==sig.npos) luaL_error(L,"missing return signature");
    auto in=sig.substr(0,arrow), out=sig.substr(arrow+2);
    // A script using the bundled HUD list has no corresponding in-game menu.
    if (id==0x2C6E0E183E98C78FULL && sig=="i32->" && lua_gettop(L)==3 &&
        list_highlight(L,luaL_checkinteger(L,3))) return 0;
    const bool shape = id == 0xAEF704E212175383ULL; // GET_SHAPE_TEST_RESULT
    const bool restore=id==vice::restorePendingId;
    if (restore && (in!="buf,buf" || (out!="b" && out!="i32" && out!="u32" && !out.empty())))
        luaL_error(L,"expected two restore output buffers");
    const bool motion=id==0xB818030E885E113AULL;
    if (motion && sig!="h,buf->") luaL_error(L,"expected an entity and animation record");
    const int top=lua_gettop(L);
    NativeBuffers buffers;
    uint64_t args[BBCVI_MAX_ARGS]{};
    uint32_t count=0;
    int i=3;
    while (!in.empty()) {
        const auto kind=token(in);
        if (i>top) luaL_error(L,"too few arguments");
        if (shape && !(count==0 ? (kind=="i32" || kind=="u32") :
                       count<=4 ? kind=="buf" : count==5 && kind=="b"))
            luaL_error(L,"invalid shape test argument");
        if (count>=input_words) luaL_error(L,"argument limit exceeded");
        if (kind=="v3" || kind=="h") {
            if (count+2>input_words) luaL_error(L,"argument limit exceeded");
            if (kind=="v3") {
                if (i+2>top) luaL_error(L,"missing vector components");
                const float v[]{finite_arg(L,i),finite_arg(L,i+1),finite_arg(L,i+2)};
                std::memcpy(args+count,v,sizeof v);
                i+=2;
            } else unpack_entity(L,i,args+count);
            ++count;
        } else if (kind=="f32") {
            float f=finite_arg(L,i);
            std::memcpy(args+count,&f,sizeof f);
        } else if (kind=="str") {
            if (lua_type(L,i)!=LUA_TSTRING) luaL_error(L,"expected string");
            size_t length{};
            const auto *p=luaL_checklstring(L,i,&length);
            if (std::memchr(p,0,length)) luaL_error(L,"embedded NUL in native string");
            luaL_checkstack(L,1,"native string copy");
            auto *copy=static_cast<char *>(lua_newbuffer(L,length+1));
            std::memcpy(copy,p,length);
            copy[length]=0;
            args[count]=reinterpret_cast<uintptr_t>(copy);
        } else if (kind=="u64" || kind=="i64") args[count]=number(L,i,kind=="i64");
        else if (kind=="b") args[count]=lua_isboolean(L,i)?lua_toboolean(L,i):luaL_checkinteger(L,i)!=0;
        else if (kind=="u32" || kind=="i32") args[count]=luaL_checkunsigned(L,i);
        else if (kind=="buf" || kind=="sbuf") {
            size_t len;
            auto ptr=luaL_checkbuffer(L,i,&len);
            if (!len) luaL_error(L,"empty buffer");
            if (restore && len<sizeof(uint32_t)) luaL_error(L,"restore output too small");
            if (motion && len<144) luaL_error(L,"animation record too small");
            if (shape && len < (count == 1 ? 4u : 16u)) luaL_error(L,"shape test output too small");
            buffers.add(L,ptr,len,count,kind=="sbuf");
        } else luaL_error(L,"unsupported argument");
        ++i; ++count;
    }
    if (i!=top+1) luaL_error(L,"argument count does not match signature");
    if (shape && (count!=6 || out!="i32")) luaL_error(L,"invalid shape test signature");
    std::string_view types[output_words]{};
    unsigned slots=0,returns=0;
    while (!out.empty()) {
        const auto t=token(out);
        if (t!="u64" && t!="i64" && t!="h" && t!="v3" && t!="f32" && t!="b" &&
            t!="u32" && t!="i32" && t!="str") luaL_error(L,"unsupported result");
        slots+=(t=="h" || t=="v3") ? 2u : 1u;
        if (slots>output_words) luaL_error(L,"result limit exceeded");
        types[returns++]=t;
    }
    BbcviResult r{};
    const auto started=GetTickCount64();
    const auto status=buffers.count ? buffers.invoke(L,id,args,count,&r)
                                    : host.api->invoke(id,args,count,BBCVI_RAW,&r);
    account_native_delay(L,started,name.data());
    if (status!=BBCVI_OK) luaL_error(L,"native refused %s (%d)",name.data(),status);
    if((id==0x09692ffdaab262acull || id==0x2591839edc08b3d0ull || id==0x15c345efbc2ed6f4ull) && count)
        screen::scaleMarker(uint32_t(args[0]),uint32_t(r.words[0]));
    luaL_checkstack(L,8,"native results");
    int pushed=0;
    const auto *word=r.words;
    for (unsigned j=0;j<returns;++j,++word) {
        const auto t=types[j];
        if (t=="h") {lua_pushlstring(L,reinterpret_cast<const char *>(word),16); ++word;}
        else if (t=="str") {
            char text[4096];size_t len{};
            if (copy_string(*word,text,len)) lua_pushlstring(L,text,len);
            else lua_pushnil(L);
        }
        else if (t=="b") lua_pushboolean(L,*word!=0);
        else if (t=="u64") hex(L,*word);
        else if (t=="i64") lua_pushnumber(L,static_cast<double>(static_cast<int64_t>(*word)));
        else if (t=="u32") lua_pushunsigned(L,static_cast<uint32_t>(*word));
        else if (t=="i32") lua_pushinteger(L,static_cast<int32_t>(*word));
        else {
            float v[3]{};
            std::memcpy(v,word,t=="v3"?sizeof v:sizeof(float));
            lua_pushnumber(L,v[0]);
            if (t=="v3") {lua_pushnumber(L,v[1]);lua_pushnumber(L,v[2]);pushed+=2;++word;}
        }
        ++pushed;
    }
    return pushed;
}
}
