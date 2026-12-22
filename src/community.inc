// Transient community records shared by the script VMs on the script thread.
// Copy into a snapshot so a script never holds pointers into another VM.
using Document=nlohmann::json;
struct Community {
    using Key=uint32_t;
    using Rows=std::map<Key,Document>;
    Rows profiles,posts,comments;
    std::deque<std::array<Key,3>> pending;
    Key serial{};
    void event(Key type,Key id=0,Key detail=0) {
        if (pending.size()==64) pending.pop_front();
        pending.push_back({type,id,detail});
    }
    void drop_post(Key id) {
        for (auto i=comments.begin();i!=comments.end();) {
            if (i->second.at("post_id")==id) i=comments.erase(i);
            else ++i;
        }
        posts.erase(id);
        event(4,id);
    }
    bool remove(Key kind,Key id) {
        if (kind==3) return comments.erase(id)>0;
        if (kind==2 && posts.count(id)) {drop_post(id);return true;}
        if (kind!=1 || !profiles.erase(id)) return false;
        for (auto i=posts.begin();i!=posts.end();) {
            auto &p=*i++;
            if (p.second.at("profile_id")==id) drop_post(p.first);
        }
        event(2,id);return true;
    }
    std::string snapshot() const {
        auto users=Document::array(),entries=Document::array();
        for (auto &p:profiles) users.push_back(p.second);
        for (auto i=posts.rbegin();i!=posts.rend();++i) {
            auto post=i->second;
            auto replies=Document::array();
            for (auto &c:comments) if (c.second.at("post_id")==i->first) replies.push_back(c.second);
            post["comments"]=std::move(replies);
            entries.push_back(std::move(post));
        }
        Document doc={{"ok",true},{"closed",false},{"profiles",std::move(users)},{"posts",std::move(entries)},
            {"game",{{"catalog_matched",false},{"feed_writer",false},{"push_disabled",true},{"ui_lock_rva","0x0"}}}};
        return doc.dump(-1,' ',false,Document::error_handler_t::replace);
    }
};
Community feed;
std::string key_text(uint64_t key,int digits=16) {
    char out[24];
    std::snprintf(out,sizeof out,"0x%0*llX",digits,key);
    return out;
}
int community_call(lua_State *L,std::string_view name,std::string_view sig) {
    auto id=[&](int i){return luaL_checkunsigned(L,i+3);};
    auto str=[&](int i){return text_buffer(L,i+3);};
    auto integer=[&](int n){lua_pushinteger(L,n);return 1;};
    auto yes=[&](bool value){lua_pushboolean(L,value);return 1;};
    auto created=[&](uint32_t key){lua_pushunsigned(L,key);return 1;};
    if (name=="VISE::_SOCIAL_REGISTER_PROFILE" && sig=="buf,buf,buf,u64,u32,u32,u32,u32,u32->u32") {
        auto handle=str(0),display=str(1),bio=str(2);
        auto flags=id(8);
        if (handle.empty() || handle.size()>24 || display.size()>48 || bio.size()>160) return integer(0);
        uint32_t key{};
        for (auto &p:feed.profiles) if (p.second.at("handle")==handle) {key=p.first;break;}
        if (!key) {
            if (feed.profiles.size()>=64) return integer(0);
            key=++feed.serial;
        }
        feed.profiles[key]={{"id",key},{"handle",handle},{"display_name",display},{"bio",bio},
            {"avatar_key",key_text(number(L,6))},{"followers",std::min(1000000000u,id(4))},
            {"following",std::min(1000000000u,id(5))},{"contact_id",id(6)},{"contact_hash",key_text(id(7),8)},
            {"verified",bool(flags&1)},{"persist",bool(flags&2)}};
        feed.event(1,key);return created(key);
    }
    if (name=="VISE::_SOCIAL_ADD_POST" && sig=="u32,u64,buf,buf,buf,u32,u32,buf->u32") {
        auto user=id(0),flags=id(6);
        auto caption=str(2),location=str(3),stamp=str(4),tag=str(7);
        if (!feed.profiles.count(user) || feed.posts.size()>=128 || caption.size()>280 ||
            location.size()>48 || stamp.size()>32 || tag.size()>24) return integer(0);
        auto key=++feed.serial;
        feed.posts[key]={{"id",key},{"profile_id",user},{"image_key",key_text(number(L,4))},
            {"caption",caption},{"location",location},{"timestamp_label",stamp},{"key",tag},
            {"likes",std::min(1000000000u,id(5))},{"liked_by_player",bool(flags&1)},
            {"allow_comments",!(flags&2)},{"persist",bool(flags&4)},{"has_uv",false},
            {"uv",{0,0,1,1}},{"on_interact",""}};
        feed.event(3,key,user);return created(key);
    }
    if (name=="VISE::_SOCIAL_ADD_COMMENT" && sig=="u32,u32,buf,buf,buf,u32->u32") {
        auto post=id(0),user=id(1),flags=id(5);
        auto handle=str(2),body=str(3),stamp=str(4);
        if (user && !feed.profiles.count(user)) return integer(0);
        if (user && handle.empty()) handle=feed.profiles.at(user).at("handle").get<std::string>();
        if (!feed.posts.count(post) || feed.posts.at(post).at("allow_comments")==false ||
            handle.size()>24 || body.empty() || body.size()>240 || stamp.size()>32 ||
            feed.comments.size()>=256 || std::count_if(feed.comments.begin(),feed.comments.end(),
                [post](auto &c){return c.second.at("post_id")==post;})>=32) return integer(0);
        auto key=++feed.serial;
        feed.comments[key]={{"id",key},{"post_id",post},{"author_profile_id",user},{"author_handle",handle},
            {"body",body},{"timestamp_label",stamp},{"is_player",bool(flags&2)},{"persist",bool(flags&4)},
            {"likes",0u},{"liked_by_player",bool(flags&1)}};
        feed.event(5,key,post);return created(key);
    }
    if (name=="VISE::_SOCIAL_SET_LIKE" && sig=="u32,u32,b->i32") {
        auto kind=id(0),key=id(1);
        auto &rows=kind==2?feed.posts:feed.comments;
        if ((kind!=2 && kind!=3) || !rows.count(key)) return integer(-1);
        auto &row=rows.at(key);
        bool liked=lua_isboolean(L,5)?lua_toboolean(L,5)!=0:id(2)!=0;
        int n=row.at("likes").get<int>();
        if (row.at("liked_by_player")!=liked) {
            n=std::clamp(n+(liked?1:-1),0,1000000000);
            row["likes"]=n;row["liked_by_player"]=liked;
            feed.event(kind+4,key,n);
        }
        return integer(n);
    }
    if (name=="VISE::_SOCIAL_POLL_EVENT" && sig=="->u32,u32,u32") {
        std::array<uint32_t,3> e{};
        if (!feed.pending.empty()) {e=feed.pending.front();feed.pending.pop_front();}
        for (auto value:e) lua_pushunsigned(L,value);
        return 3;
    }
    if (name=="VISE::_SOCIAL_CLEAR" && sig=="->b") {
        feed.posts.clear();feed.profiles.clear();feed.comments.clear();feed.pending.clear();
        feed.event(9);return yes(true);
    }
    if (name=="VISE::_SOCIAL_REMOVE" && sig=="u32,u32->b") return yes(feed.remove(id(0),id(1)));
    if (name=="VISE::_SOCIAL_SNAPSHOT" && sig=="buf,i32->i32") {
        size_t size{};
        auto dst=luaL_checkbuffer(L,3,&size);
        auto cap=luaL_checkinteger(L,4);
        auto json=feed.snapshot();
        auto need=json.size()+1;
        if (need>262144 || cap<0) return integer(-1);
        if (size>=need && size_t(cap)>=need) std::memcpy(dst,json.c_str(),need);
        return integer(int(need));
    }
    if (name=="VISE::_SOCIAL_SET_IMAGE" && sig=="u32,u64,f32,f32,f32,f32->b") {
        auto post=id(0);
        float u=finite_arg(L,5),v=finite_arg(L,6),w=finite_arg(L,7),h=finite_arg(L,8);
        if (!feed.posts.count(post) || u<0 || v<0 || w<=0 || h<=0 || u+w>1.00001 || v+h>1.00001) return yes(false);
        auto &row=feed.posts.at(post);
        row["image_key"]=key_text(number(L,4));row["uv"]={u,v,w,h};row["has_uv"]=true;
        return yes(true);
    }
    if (name=="VISE::_SOCIAL_SET_INTERACT" && sig=="u32,buf->b") {
        auto post=id(0);auto meta=str(1);
        if (!feed.posts.count(post) || meta.size()>64) return yes(false);
        feed.posts.at(post)["on_interact"]=meta;
        return yes(true);
    }
    luaL_error(L,"unsupported community service or signature");
}
