// Shared phone history with a single tile, created on first use. Every
// record and image remains owned by the script that supplied it.
struct Inbox {
    struct Card {
        Script *owner;
        int kind,id,image;
        std::string title,body;
        uint32_t thread;
        uint64_t picture;
    };
    static constexpr uint32_t iconId=0xbbc75b01;
    std::vector<Card> cards;
    size_t position{};
    int app{};
    bool native{};
    bool ensure(uint64_t icon=0){
        if(native && !icon)return true;
        if(native || !app){
            if(auto f=tile_api(); f && f(1,iconId,icon)==1){
                native=true;
                put_text(iconId,"Inbox");
                if(!app && phone.serial<INT_MAX)app=++phone.serial;
                return app!=0;
            }
            if(native)return false;
        }
        if(!app){
            app=phone.add(this,"bbc_inbox","Inbox",-1,reserved_tiles());
            if(!app)return false;
            for(auto &e:phone.apps)if(e.id==app)if(auto f=phone_api()){
                auto label=uint32_t(f(1,e.slot));
                if(label!=UINT32_MAX)put_text(label,"Inbox");
            }
        }
        return true;
    }
    void remove(Script *owner,int image=-1,int kind=0,uint32_t key=0){
        bool changed=false;
        cards.erase(std::remove_if(cards.begin(),cards.end(),[&](Card &c){
            if(c.owner!=owner)return false;
            if(image>=0){
                if(c.image!=image)return false;
                c.image=-1;c.picture=0;changed=true;
                return c.kind==4;
            }
            if(kind && (c.kind!=kind || (key && c.thread!=key)))return false;
            changed=true;
            return true;
        }),cards.end());
        if(!changed)return;
        position=0;
        if(!cards.empty()){
            if(native)if(auto f=tile_api()){
                auto pic=std::find_if(cards.rbegin(),cards.rend(),[](const Card &c){return c.picture!=0;});
                f(1,iconId,pic==cards.rend()?0:pic->picture);
            }
            return;
        }
        if(!app)return;
        if(native){
            if(auto f=tile_api())f(2,iconId,0);
            put_text(iconId,{});
        }else{
            for(auto &e:phone.apps)if(e.id==app)remove_slot(e.slot);
            phone.forget(this);
        }
        if(phone.focused==app){phone.focused=0;phone.active=false;}
        app=0;native=false;
    }
    void draw(){
        if(!app || !phone.visible || !phone.active || phone.focused!=app || cards.empty())return;
        if(key_pressed(VK_RIGHT) || key_pressed(VK_DOWN) || key_pressed(0xc2))position=(position+1)%cards.size();
        if(key_pressed(VK_LEFT) || key_pressed(VK_UP) || key_pressed(0xc1))position=(position+cards.size()-1)%cards.size();
        auto &c=cards[cards.size()-1-position];
        auto [x,y,w,h]=calibrated;
        const char *names[]={"","Reminder","Message","Post","Photo"};
        auto text=[&](std::string line,float offset,float scale,uint32_t color){
            while(line.size()>3 && getTextWidth(line.c_str(),h*scale)>w*.87f){
                auto i=line.size()-1;
                while(i && (uint8_t(line[i])&192)==128)--i;
                line.resize(i);
            }
            drawText(line.c_str(),x+.06f*w,y+offset*h,scale*h,color,0);
        };
        drawRect(x,y,w,h,0x101923ff);
        text(std::string(names[c.kind])+"   "+std::to_string(position+1)+" / "+std::to_string(cards.size()),.05f,.041f,0x82dbd5ff);
        text(c.title,.15f,.049f,0xffffffff);
        if(c.image>=0)drawImage(c.image,x+.12f*w,y+.24f*h,.76f*w,.32f*h,1.f);
        size_t begin=0;
        for(float pos=c.image>=0?.59f:.26f;begin<c.body.size() && pos<.86f;pos+=.055f){
            size_t end=begin;
            while(end<c.body.size() && c.body[end]!='\n'){
                auto next=end+1;
                while(next<c.body.size() && (uint8_t(c.body[next])&192)==128)++next;
                if(end>begin && getTextWidth(c.body.substr(begin,next-begin).c_str(),.037f*h)>w*.86f)break;
                end=next;
            }
            text(c.body.substr(begin,end-begin),pos,.037f,0xe1ecf6ff);
            begin=end+(end<c.body.size() && c.body[end]=='\n');
        }
        text("Left / Right     Back",.92f,.032f,0x82dbd5ff);
    }
} inbox;
bool picture_key(lua_State *,int,uint64_t &);
int inboxRequest(lua_State *L){
    int kind=luaL_checkinteger(L,1);
    auto &client=self(L);
    if(kind==-2 || kind==-3){
        inbox.remove(&client,-1,-kind,luaL_optunsigned(L,2,0));return 0;
    }
    if(kind==0 || kind==-1){
        auto rows=Json::array();
        for(auto &c:inbox.cards)if(c.owner==&client && c.kind==(kind?2:1)){
            if(kind)rows.push_back({{"slot",c.id},{"message_hash",c.id},{"thread_hash",c.thread},
                {"thread",c.title},{"body",c.body},{"state",1}});
            else rows.push_back({{"id",c.id},{"title",c.title},{"body",c.body}});
        }
        push_json(L,rows);return 1;
    }
    if(kind<1 || kind>4)return saveFailure(L,"invalid_arg");
    if(!client.active)return saveFailure(L,"unavailable");
    uint64_t picture{};
    if(!picture_key(L,5,picture) || (kind==4 && !picture))return saveFailure(L,"invalid_arg");
    int image=-1;
    if(picture<=INT_MAX && client.pictures.count(int(picture))){
        image=int(picture);
        picture=screen::upload(&client,image);
    }
    if(kind==4 && image<0 && !tile_api())return saveFailure(L,"unavailable");
    if(!inbox.ensure(picture))return saveFailure(L,"busy");
    if(kind==4 && image<0 && !inbox.native)return saveFailure(L,"unavailable");
    if(inbox.cards.size()>=128)inbox.cards.erase(inbox.cards.begin());
    inbox.cards.push_back({&client,kind,luaL_checkinteger(L,2),image,string_arg(L,3),string_arg(L,4),
                            luaL_optunsigned(L,6,0),picture});
    inbox.position=0;
    lua_pushboolean(L,true);return 1;
}
