struct Previous {Ptr object{};float scale{};};
Previous scales[256]{};
bool fragment(Ptr p,bool enabled){
    uint8_t flags{};float scale{};
    if(!stock::sample(p,440,flags) || !stock::sample(p,468,scale) || !std::isfinite(scale))return false;
    Previous *saved=nullptr,*empty=nullptr;
    for(auto &s:scales){
        if(s.object==p)saved=&s;
        else if(!s.object)empty=&s;
    }
    if(saved && !(flags&16)){*saved={};empty=saved;saved=nullptr;}
    if(!enabled && !saved && scale!=1){
        if(!empty)return false;
        *empty={p,scale};
    }
    using Toggle=void(*)(Ptr,bool);
    reinterpret_cast<Toggle>(host.image+0xa0aa20)(p,!enabled);
    reinterpret_cast<Toggle>(host.image+0x268c0f0)(p,!enabled);
    if(!enabled || (flags&16))*reinterpret_cast<float*>(p+468)=!enabled?0.f:saved?saved->scale:1.f;
    if(saved && enabled)*saved={};
    return true;
}
int change_fragments(Entity e,bool enabled){
    if(!e.low)return 0;
    if(!check({0x7ba630,0x4e258f0,0xa0aa20,0x268c0f0}))return -1;
    alignas(16) Entity handle=e;
    __try{
        auto object=reinterpret_cast<Ptr(*)(Entity*)>(host.image+0x7ba630)(&handle);
        auto first=object?reinterpret_cast<Ptr(*)(Ptr)>(host.image+0x4e258f0)(object):0;
        if(!first)return 0;
        int total=fragment(first,enabled);
        auto part=read(read(first,368),1160);
        for(unsigned n=0;part && n<256;n++){
            auto next=read(part,1144);
            auto p=read(part,256);
            if(p && p!=first && fragment(p,enabled))++total;
            if(next==part)break;
            part=next;
        }
        return total;
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
