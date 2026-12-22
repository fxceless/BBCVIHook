namespace {
int mapChoice(Key type,Key index){
    return catalogData().rows.select(type,index)?1:0;
}
struct MapHeap {
    Ptr heap{},serial{},base{};
    bool open(){
        constexpr uint8_t store[]{76,139,73,32,72,137,200,69,139,81,108,65,246,194,28,116};
        constexpr uint8_t added[]{86,87,83,72,131,236,96,72,141,84,36,32,72,199,2,0};
        if(!vice::script_thread() || !story::profile(host) || host.tls_index>=4096 ||
           !stock::matches(host,0x3dfdbb0,store) || !stock::matches(host,0x44d1310,added))return false;
        auto tls=read(__readgsqword(0x58),host.tls_index*8);
        heap=read(tls,0x1470);
        base=stock::anchor(host,0xabce178);
        return base && heap && read<uint8_t>(read(tls,0x1478),16)==1 && sample(heap,0x3978,serial);
    }
    bool valid()const{
        return read(heap,0x3978,~serial)==serial && stock::anchor(host,0xabce178)==base;
    }
    Ptr make(Ptr type)const{
        Ptr p{};
        __try{
            reinterpret_cast<void(*)(Ptr*,Ptr)>(host.image+0x7cd470)(&p,type);
            return valid() && p-base<=0x1fff70 && story::kind(p)==type?p:0;
        }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    }
    bool assign(Ptr array,Key i,Ptr value)const{
        __try{
            reinterpret_cast<void(*)(Ptr,Key,Ptr)>(host.image+0x3dfdbb0)(array,i,value);
            return read(array,40+8*i,~value)==value;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool fill(const NativeRows::Set &s,Ptr wrapper,Ptr model,NativeRows::Data row)const{
        // Both new instances must still be in the same young generation.
        if(!valid() || model-base>0x1fff70 || wrapper-base>0x1fff70 || !s.row)return false;
        __try{
            // Preserve only the verified stock fields through the flag at +28.
            std::memcpy(reinterpret_cast<void*>(model+8),reinterpret_cast<const void*>(s.row+8),21);
            *reinterpret_cast<Key*>(model+12)=s.count;
            if(row.picture)*reinterpret_cast<Name*>(model+16)=row.picture;
            *reinterpret_cast<Key*>(model+24)=row.label;
            *reinterpret_cast<Ptr*>(wrapper+8)=model;
            return true;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool publish(const NativeRows::Set &s,Key newSize)const{
        if(!valid() || read(s.object,32)!=s.list || read(s.list,8)!=s.array ||
            read<Key>(s.list,16)!=s.count || read<Key>(s.list,20)!=s.version)return false;
        __try{
            *reinterpret_cast<Key*>(s.list+20)=s.version+1;
            *reinterpret_cast<Key*>(s.list+16)=newSize;
            reinterpret_cast<void(*)(Ptr)>(host.image+0x44d1310)(s.object+32);
            return true;
        }__except(EXCEPTION_EXECUTE_HANDLER){return read<Key>(s.list,16)==newSize;}
    }
};
void refreshCategories(Category &db){
    if(!db.changed || !db.active)return;
    if(db.rows.first!=UINT32_MAX){
        MapHeap vm;NativeRows::Set s;
        if(!vm.open())return;
        if(!NativeRows::inspect(db.active,s) || !db.rows.retire(s,vm)){
            db.rows.clear();db.checked=true;db.changed=false;return;
        }
    }
    db.changed=false;db.checked=false;db.previous=db.stable=0;
}
void publishCategories(Category &db,const std::vector<Key> &order){
    if(db.checked || !host.api->set_label || order.size()<2)return;
    using Bind=int(*)(decltype(&mapChoice));
    static const auto service=reinterpret_cast<Bind>(GetProcAddress(GetModuleHandleW(L"bbc_mods.dll"),"bbc_sdk_map_events_v1"));
    if(!service || !service(mapChoice)){db.checked=true;return;}
    NativeRows::Set s;
    if(!NativeRows::inspect(db.active,s))return;
    if(db.previous!=s.count){db.previous=s.count;db.stable=0;return;}
    if(++db.stable<2)return;
    MapHeap vm;
    if(!vm.open())return;
    db.checked=true;
    const auto stockCount=s.count;
    size_t added=0;
    // Give roots priority when the title only has a few spare rows.
    for(bool child:{false,true})for(auto key:order){
        if(!key || added>=7)continue;
        const auto &g=db.groups.at(key);
        if(bool(g.parent)!=child)continue;
        if(!NativeRows::inspect(db.active,s) || s.count>=s.capacity)break;
        if(s.count!=stockCount+added)break;
        // Re-read the final original row after any VM collection. A new row
        // without artwork must never inherit another mod's custom icon.
        s.row=read(read(s.array,40+8*(stockCount-1)),8);
        if(!s.row)break;
        auto label=NativeRows::label(key);
        auto title=child?std::string("  ")+g.label:g.label;
        host.api->set_label(label,reinterpret_cast<const uint8_t*>(title.data()),title.size());
        if(!db.rows.append(s,{key,label,g.picture},vm))break;
        ++added;
    }
    if(host.api->log)host.api->log(("BBC native map filter rows "+std::to_string(added)).c_str());
}
}
