EXPORT void outfitRelease(uint32_t id){
    BbcviResult r{};
    if(valid(id))native(0x8d7fc24751107432ull,{id},r);
}
EXPORT uint32_t outfitSave(Entity e){
    BbcviResult r{};
    if(!scripts::ped_pointer(e) || !native(0xf3c87e2f9f2ff6b1ull,{},r))return 0;
    auto id=uint32_t(r.words[0]);
    if(!valid(id))return 0;
    if(native(0xb50c7619ae6b8700ull,{e.low,e.high,id},r) && uint8_t(r.words[0]))return id;
    outfitRelease(id);
    return 0;
}
EXPORT BOOL outfitApply(Entity e,uint32_t id){
    if(!canWait() || !valid(id) || !check({0x27993d0}) || !scripts::ped_pointer(e))return FALSE;
    auto deadline=GetTickCount64()+(ask(id)?5000:1000);
    BbcviResult r{};
    if(!native(0xafa09f8beeee7fb7ull,{id},r))return FALSE;
    auto lo=r.words[0],hi=uint64_t(uint32_t(r.words[1]));
    if(!(lo|hi))return FALSE;
    for(int n=0;n<360 && GetTickCount64()<=deadline;n++){
        if(!native(0xfcb8dfe9665755dbull,{lo,hi},r))return FALSE;
        if(uint8_t(r.words[0]))return apply(e,lo,hi,false);
        host.wait(0);
    }
    return FALSE;
}
EXPORT BOOL spawnPedOutfit(uint64_t hash,vice::Position pos,float heading,uint32_t id,Entity *out){
    return canWait() && out && valid(id) && spawnPed(hash,pos,heading,out) && outfitApply(*out,id);
}
EXPORT int pedWorn(Entity e,Piece *out,int cap){
    Avatar a;
    if(cap<0 || (cap && !out) || !check({0xfe83b0}) || !a.open(e))return -1;
    for(int i=0;i<std::min<int>(cap,a.size);++i){
        Ptr record{};
        if(!pieceAt(a.meta,i,out[i],record))return -1;
    }
    return int(a.size);
}
EXPORT int pedWornKeys(Entity e,Keyed *out,int cap){
    Avatar a;
    if(cap<0 || (cap && !out) || !check({0xfe83b0,0x1a67930}) || !a.open(e))return -1;
    for(int i=0;i<std::min<int>(cap,a.size);++i){
        Ptr record{};
        out[i]={};
        if(!pieceAt(a.meta,i,out[i].piece,record))return -1;
        out[i].present=a.build(out[i].piece.id,record,out[i].key);
    }
    return int(a.size);
}
EXPORT BOOL pedWornEquip(Entity e,const uint8_t *bytes){
    Key k{},out{};
    if(!bytes || !canWait() || !check({0x19e4dd0,0x7a0e80,0xfe83b0}))return FALSE;
    std::memcpy(&k,bytes,12);
    Avatar a;
    if(!k.id || (k.flags>>24)!=255 || !a.open(e))return FALSE;
    if(!loaded(k) && !fetch(k,0,out))return FALSE;
    auto end=GetTickCount64()+5000;
    for(int i=0;!loaded(k);i++){
        if(i>=360 || GetTickCount64()>end)return FALSE;
        host.wait(0);
    }
    apply(e,k.id|(uint64_t(k.pack)<<32),k.flags,true);
    for(int i=0;i<60 && a.open(e);i++){
        if(a.find(k.id,nullptr)==1)return TRUE;
        host.wait(0);
    }
    return FALSE;
}
EXPORT BOOL pedWornRemove(Entity e,uint32_t hash){return hash && remove(e,hash,nullptr);}
EXPORT BOOL pedWornRemoveCategories(Entity e,const uint32_t *categories,int count){
    if(!categories || count<1 || count>64)return FALSE;
    Group group{categories,unsigned(count),0};
    return remove(e,0,&group);
}
EXPORT int pedBody(Entity e,Slider *out,int cap){
    return cap<0 || (cap && !out)?-1:sliders(controls(e),out,cap);
}
EXPORT BOOL pedBodySet(Entity e,uint32_t key,float value){
    if(!key || !(value>=-10 && value<=10) || !check({0x4f95310}))return FALSE;
    auto data=controls(e);
    Slider field{};
    if(sliders(data,&field,1,key)!=1)return FALSE;
    __try{reinterpret_cast<void(*)(Ptr,uint32_t,float)>(host.image+0x4f95310)(data,key,value);}
    __except(EXCEPTION_EXECUTE_HANDLER){return FALSE;}
    return sliders(data,&field,1,key)==1 && std::fabs(value-field.value)<=0.0001f*std::max(1.f,std::fabs(value));
}
EXPORT int pedsDressed(Entity *out,int cap){
    if(cap<0 || (cap && !out) || !check({0xfe83b0}))return -1;
    watching=true;
    if(out)std::copy_n(changed.begin(),std::min<size_t>(cap,changed.size()),out);
    return int(changed.size());
}
void tick(){
    if(!watching || !check({0xfe83b0}))return;
    static std::map<Handle,uint64_t> observed;
    static bool initial=true;
    changed.clear();
    try{
        auto now=GetTickCount64();
        for(auto it=own.begin();it!=own.end();)if(it->second<=now)it=own.erase(it);else ++it;
        Entity pool[1024]{};
        int n=worldGetAll(0,pool,1024);
        if(n<0)return;
        std::map<Handle,uint64_t> next;
        for(int i=0;i<std::min(n,1024);i++){
            auto e=pool[i];Handle key{e.low,e.high};
            Avatar a;
            if(!a.open(e))continue;
            uint64_t fingerprint=a.meta^a.size;
            for(unsigned block=0;block<(a.size+2)/3;block++){
                auto base=read(a.meta,360+block*8);
                std::array<Ptr,15> pieces{};
                if(!stock::sample(base,0,pieces))continue;
                for(unsigned j=0;j<3 && 3*block+j<a.size;j++)
                    fingerprint=(fingerprint*65599)^pieces[j*5]^pieces[j*5+1];
            }
            next[key]=fingerprint;
            auto previous=observed.find(key);
            if(!initial && !own.count(key) && (previous==observed.end() || previous->second!=fingerprint))changed.push_back(e);
        }
        initial=false;observed.swap(next);
        if(!changed.empty())scripts::emit("ped_dressed","{\"count\":"+std::to_string(changed.size())+"}");
    }catch(...){changed.clear();}
}
scripts::Status service(uint64_t op,scripts::Packet &p){
    using namespace scripts;
    auto a=p.args;
    if(!known(op) || p.arg_count!=(op==load?1u:op==breaking?3u:2u))return bad_request;
    if(!stock::profile(host) || !vice::script_thread())return unavailable;
    p.return_count=1;
    auto &v=p.returns[0];v=0;
    if(op==load)v=ask(uint32_t(a[0]));
    if(op==model){
        Key result{};
        p.return_count=2;p.returns[1]=0;
        if(request(a[0],uint32_t(a[1]),result))std::memcpy(p.returns,&result,12);
    }
    if(op==item && !locked(false,uint32_t(a[0]),uint32_t(a[1]),nullptr,v))return unavailable;
    if(op==prompt){
        char text[256]{};
        unsigned n=0;
        for(;n<256;++n){
            if(!stock::sample(a[1],n,text[n]))return bad_request;
            if(!text[n])break;
            if(uint8_t(text[n])<32 || text[n]==127)return bad_request;
        }
        if(n==256 || (n && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,int(n),nullptr,0)))return bad_request;
        if(!locked(true,uint32_t(a[0]),0,text,v))return unavailable;
        p.return_count=0;
    }
    if(op==breaking){
        int n=change_fragments({a[0],a[1]},uint8_t(a[2])!=0);
        if(n<0)return unavailable;
        v=uint32_t(n);
    }
    return success;
}
