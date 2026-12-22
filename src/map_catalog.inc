extern "C" void drawRect(float,float,float,float,uint32_t);
extern "C" void drawImage(int,float,float,float,float,float);
extern "C" void drawText(const char*,float,float,float,uint32_t,int);
namespace {
using SpriteRecord=catalog::Record<112>;
using Index=catalog::Record<16>;
using Look=catalog::Record<40>;
struct Owner {void *owner;std::string label;};
struct Symbol {Owner who;Texture value;Ptr entry;};
struct Option {Owner who;Key parent;std::string label;int image;Name picture{};};
struct Applied {Owner who;Style value;};
struct Replacement {void *owner;Key source;Ptr original;};
struct Category {
    catalog::Arena arena;
    catalog::Sorted<16> icons;
    catalog::Sorted<40> styles;
    std::map<Key,Symbol> symbols;
    std::map<Key,Replacement> edits;
    std::map<Key,Applied> definitions;
    std::map<Key,Option> groups;
    Ptr active{};
    Filter filter;
    NativeRows rows;
    uint32_t stable{},previous{};
    bool checked{},changed{};
};
Category& catalogData(){static auto *state=new Category;return *state;}
bool iconsReady(){
    return vice::script_thread() && build1021::verifies(host,0x1cc3750) &&
        catalogData().icons.open(host.image+0x999a9c8);
}
bool stylesReady(){
    return vice::script_thread() && build1021::verifies(host,0x13cac80) &&
        build1021::verifies(host,0x1fbda90) && build1021::verifies(host,0x1fbdac0) &&
        catalogData().styles.open(host.image+0x999aa00);
}
bool correct(const std::string &name){
    return !name.empty() && name.size()<=127 &&
        std::none_of(name.begin(),name.end(),[](unsigned char c){return c<32 || c==127;});
}
Ptr makeRecord(Texture art,bool house){
    auto &db=catalogData();
    auto parent=db.icons.find(house?0x9386a142:0x8a7166bc);
    if(!parent || !art)return 0;
    auto original=parent->at<Ptr>(8);
    SpriteRecord copy{};
    if(!sample(original,0,copy) || copy.at<Ptr>(0)-host.image>=host.image_size ||
        copy.at<Name>(8)!=0x6d1cc0f2d54799bbull)return 0;
    auto record=db.arena.reserve<SpriteRecord>(1);
    if(!record)return 0;
    *record=copy;
    record->put(8,art.set);record->put(64,art.texture);
    return Ptr(record);
}
bool redirect(Key key,Ptr record){
    auto &db=catalogData();
    auto current=db.icons.find(key);
    if(!current || !record)return false;
    auto list=db.icons.rows;
    list[size_t(current-db.icons.rows.data())].put(8,record);
    return db.icons.publish(db.arena,std::move(list));
}
Key insert(void *owner,const std::string &name,Key key,Texture t,bool house){
    auto &db=catalogData();
    if(!key || !t || !iconsReady() || db.icons.find(key) || db.symbols.size()>=128)return 0;
    auto slot=makeRecord(t,house);
    if(!slot)return 0;
    Index item{};item.key=key;item.put(8,slot);
    if(!db.icons.insert(db.arena,item))return 0;
    db.symbols[key]={{owner,name},t,slot};
    return key;
}
template<class T> Key vacant(const T &list,Key base,Key count){
    for(Key i=0;i<count;i++)if(!list.count(base+i))return base+i;
    return 0;
}
bool replace(void *owner,Key stock,Key source,Ptr entry){
    auto &db=catalogData();
    if(!stock || !iconsReady() || db.symbols.count(stock))return false;
    auto it=db.edits.find(stock);
    if(it!=db.edits.end() && it->second.owner!=owner)return false;
    auto row=db.icons.find(stock);
    if(!row)return false;
    if(!entry){
        if(it==db.edits.end() || !redirect(stock,it->second.original))return false;
        db.edits.erase(it);return true;
    }
    auto original=it==db.edits.end()?row->at<Ptr>(8):it->second.original;
    if(!redirect(stock,entry))return false;
    db.edits[stock]={owner,source,original};
    return true;
}
struct Component {Ptr vt;Key key,pad;};
struct Tint {Ptr vt,mask;Key color,raw;};
struct Layout {Ptr parts[4];Component symbol,group;Tint colors[2];};
static_assert(sizeof(Tint)==24 && sizeof(Component)==16);
}
Key addStyle(void *owner,std::string name,Style s){
    std::lock_guard guard(lock);
    if(!correct(name) || !(s.scale>=.5f && s.scale<=2) || !stylesReady())return 0;
    auto &db=catalogData();
    if(!s.parent)s.parent=0xfa79d23f;
    if(!db.styles.find(s.parent) || db.definitions.count(s.parent))return 0;
    auto key=vacant(db.definitions,0x4d53544c,64);
    for(auto &[k,v]:db.definitions)if(v.who.owner==owner && v.who.label==name)key=k;
    if(!key || (!db.definitions.count(key) && db.styles.find(key)))return 0;
    auto spec=db.arena.reserve<Layout>(1);
    if(!spec)return 0;
    Key used{};
    if(s.sprite){
        spec->symbol={host.image+0x63161f0,s.sprite,0};spec->parts[used++]=Ptr(&spec->symbol);
        if(!s.color && db.symbols.count(s.sprite)){s.glyph=0xffffff;s.color=true;}
    }
    if(s.category){spec->group={host.image+0x6319f40,s.category,0};spec->parts[used++]=Ptr(&spec->group);}
    auto tint=[&](int i,Key rgb){
        Key value=(rgb&0xff00)|((rgb&255)<<16)|((rgb>>16)&255);
        spec->colors[i]={host.image+0x63163c0,8ull<<i,value,1};
        spec->parts[used++]=Ptr(spec->colors+i);
    };
    if(s.color)tint(0,s.glyph);
    if(s.frame)tint(1,s.border);
    Look row{};row.key=key;row.put(8,s.parent);row.put(20,used);row.put(24,Ptr(spec->parts));
    if(auto old=db.styles.find(key)){
        auto next=db.styles.rows;
        next[size_t(old-db.styles.rows.data())]=row;
        if(!db.styles.publish(db.arena,std::move(next)))return 0;
    }else if(!db.styles.insert(db.arena,row))return 0;
    db.definitions[key]={{owner,name},s};return key;
}
Key addSprite(void*owner,std::string name,const Pixels& p,bool house){
    std::lock_guard guard(lock);
    if(!correct(name) || !iconsReady())return 0;
    auto &db=catalogData();
    for(auto &[k,v]:db.symbols)if(v.who.owner==owner && v.who.label==name){
        auto art=publish(p);
        auto entry=makeRecord(art,house);
        if(!entry || !redirect(k,entry))return 0;
        v.value=art;v.entry=entry;
        for(auto &[key,replaced]:db.edits)if(replaced.source==k)redirect(key,entry);
        return k;
    }
    auto key=vacant(db.symbols,0x4d535052,64);
    return key?insert(owner,name,key,publish(p),house):0;
}
bool swap(void *owner,Key stock,Key source){
    std::lock_guard guard(lock);
    auto &db=catalogData();
    if(!source)return replace(owner,stock,0,0);
    auto it=db.symbols.find(source);
    return it!=db.symbols.end() && it->second.who.owner==owner && replace(owner,stock,source,it->second.entry);
}
Key addRow(void *owner,std::string name,std::string label,Key parent,const Pixels *icon){
    std::lock_guard guard(lock);
    auto &db=catalogData();
    if(!owner || !correct(name) || !correct(label) || !stock::profile(host) ||
        (parent && (icon || !db.groups.count(parent) || db.groups[parent].parent ||
         db.groups[parent].who.owner!=owner)))return 0;
    Key key=vacant(db.groups,0x4d524f57,64);
    int roots=0;
    for(auto &[k,row]:db.groups){
        if(!row.parent)roots++;
        if(row.who.owner==owner && row.who.label==name)key=k;
    }
    if(!key || parent==key)return 0;
    auto old=db.groups.find(key);
    if(!parent && (old==db.groups.end() || old->second.parent) && roots>=7)return 0;
    if(parent && old!=db.groups.end() && !old->second.parent)
        for(auto &[_,child]:db.groups)if(child.parent==key)return 0;
    int texture=-1;
    if(icon){
        auto pixels=icon->rgba;
        for(auto &c:pixels){
            auto a=c>>24;
            c=(a<<24)|(((c&255)*a/255)<<16)|((((c>>8)&255)*a/255)<<8)|(((c>>16)&255)*a/255);
        }
        texture=createTextureFromPixels(pixels.data(),icon->w,icon->h);
        if(texture<0)return 0;
    }
    if(db.groups.count(key) && db.groups[key].image>=0)releaseTexture(db.groups[key].image);
    if(old!=db.groups.end() && old->second.parent!=parent)db.filter.reset();
    Name picture{};
    if(icon && texture>=0)picture=upload(owner,texture);
    if(old==db.groups.end() || old->second.label!=label || old->second.parent!=parent ||
        old->second.picture!=picture)db.changed=true;
    db.groups[key]={{owner,name},parent,label,texture,picture};
    return key;
}
bool remove(void *owner,int type,Key id){
    std::lock_guard guard(lock);
    auto &db=catalogData();
    if(type==0){
        auto it=db.definitions.find(id);
        if(it==db.definitions.end() || it->second.who.owner!=owner || !db.styles.erase(db.arena,id))return false;
        db.definitions.erase(it);return true;
    }
    if(type==1){
        auto it=db.symbols.find(id);
        if(it==db.symbols.end() || it->second.who.owner!=owner)return false;
        for(auto &[_,entry]:db.edits)if(entry.source==id)return false;
        if(!db.icons.erase(db.arena,id))return false;
        db.symbols.erase(it);return true;
    }
    auto it=db.groups.find(id);
    if(it==db.groups.end() || it->second.who.owner!=owner)return false;
    for(auto &[_,child]:db.groups)if(child.parent==id)return false;
    if(it->second.image>=0)releaseTexture(it->second.image);
    db.filter.reset();
    db.changed=true;
    db.groups.erase(it);return true;
}
static bool changeScale(Key marker,float value){
    Key bits{};std::memcpy(&bits,&value,4);
    Name args[]{marker,bits};
    BbcviResult result{};
    return host.api->invoke(0x84d05da82c78bbe9ull,args,2,BBCVI_RAW,&result)==BBCVI_OK;
}
void scaleMarker(Key style,Key marker){
    std::lock_guard guard(lock);
    auto &db=catalogData();
    auto it=db.definitions.find(style);
    if(!marker || it==db.definitions.end())return;
    const auto &s=it->second.value;
    if(db.groups.count(s.category))db.filter.remember(marker,style,s.category);
    if(s.scale!=1)changeScale(marker,s.scale);
}
#include "native_map.inc"
void mapObject(Ptr obj,bool enabled){
    auto &db=catalogData();
    std::lock_guard guard(lock);
    if(enabled && read<Key>(story::kind(obj),24)==0x057ec478){
        if(obj==db.active)return;
        db.active=obj;
    }else if(!enabled && obj==db.active)db.active=0;
    else return;
    db.filter.reset();db.rows.clear();db.checked=db.changed=false;db.stable=db.previous=0;
}
// Fall back to the BBC legend on unsupported or full map models.
void legend(){
    auto &db=catalogData();
    std::lock_guard guard(lock);
    refreshCategories(db);
    const bool open=db.active && !db.groups.empty() && read<Key>(story::kind(db.active),24)==0x057ec478;
    auto &filter=db.filter;
    if(!open)filter.reset();
    if(!open && !filter.pending())return;
    std::vector<Key> order;
    bool supported=world::marker_supported(host);
    if(open){
        order.push_back(0);
        for(auto &[key,row]:db.groups)if(!row.parent){
            order.push_back(key);
            for(auto &[id,child]:db.groups)if(child.parent==key)order.push_back(id);
        }
        publishCategories(db,order);
        auto selected=db.rows.pending.exchange(UINT32_MAX);
        if(selected!=UINT32_MAX)filter.choose(selected);
        int delta=0;
        if(supported && scripts::key_down(VK_CONTROL)){
            delta=int(scripts::key_pressed(VK_NEXT))-int(scripts::key_pressed(VK_PRIOR));
            if(scripts::key_pressed(VK_HOME)){filter.reset();delta=0;}
        }
        filter.move(order,delta);
    }
    if(filter.pending() && supported){
        auto base=stock::anchor(host,0x7bc6828);
        if(base)filter.update(db.groups,[base](Key id,Key style,Key group,float& scale){
            world::MarkerInfo m{};
            if(!world::marker(base,int(id),m) || m.style!=style || m.category!=group)return false;
            scale=m.scale;return true;
        },changeScale);
    }
    if(!open)return;
    if(order.size()>1 && db.rows.first!=UINT32_MAX && order.size()-1<=db.rows.mapping.size() &&
       db.rows.mapping[order.size()-2]!=0 && !scripts::key_down(VK_CONTROL))return;
    size_t focus=std::find(order.begin(),order.end(),filter.selection)-order.begin();
    size_t first=focus/16*16;
    float y=.155f;
    for(size_t i=first;i<std::min(first+16,order.size());++i){
        auto row=i?&db.groups.at(order[i]):nullptr;
        drawRect(.773f,y,.198f,.035f,i==focus?0x216373ed:0x14191fea);
        if(row && row->image>=0)drawImage(row->image,.778f,y+.004f,.016f,.027f,1);
        drawText(row?row->label.c_str():"All mod markers",row && row->parent?.814f:.8f,y+.006f,.019f,0xffffffff,0);
        y+=.036f;
    }
    if(supported){
        drawRect(.773f,y,.198f,.035f,0x14191fea);
        drawText("Ctrl + PgUp / PgDn     Ctrl + Home = all",.779f,y+.007f,.015f,0xe6f3faff,0);
    }
}
void cleanup(void *owner){
    std::lock_guard guard(lock);
    auto &db=catalogData();
    for(auto it=db.edits.begin();it!=db.edits.end();){
        auto cur=it++;if(cur->second.owner==owner)replace(owner,cur->first,0,0);
    }
    auto clear=[&](auto& table,int kind){
        for(auto it=table.begin();it!=table.end();){
            auto cur=it++;
            if(cur->second.who.owner==owner)remove(owner,kind,cur->first);
        }
    };
    clear(db.definitions,0);clear(db.symbols,1);clear(db.groups,2);clear(db.groups,2);
    for(auto it=aliases.begin();it!=aliases.end();)
        if(it->second.owner==owner)it=aliases.erase(it);else ++it;
    for(auto it=uploads.begin();it!=uploads.end();)
        if(it->first.first==owner)it=uploads.erase(it);else ++it;
    for(auto it=sets.begin();it!=sets.end();){auto key=(it++)->first;drop(owner,key);}
}
EXPORT Key mapSpriteAdd(const char *dictionary,const char *texture){
    if(!valid(texture) || pictureDictionaryLoad(dictionary)!=1)return 0;
    std::lock_guard guard(lock);
    auto name=std::string("vh:")+dictionary+"/"+texture;
    Key key=hash(name);
    auto &db=catalogData();
    auto it=db.symbols.find(key);
    if(it!=db.symbols.end())return !it->second.who.owner?key:0;
    return insert(nullptr,name,key,{id(dictionary),hash(texture)},false);
}
EXPORT BOOL mapSpriteSwap(Key key,const char *dictionary,const char *texture){
    if(!key || !valid(texture) || pictureDictionaryLoad(dictionary)!=1)return FALSE;
    std::lock_guard guard(lock);
    if(!iconsReady())return FALSE;
    auto entry=makeRecord({id(dictionary),hash(texture)},false);
    return entry && replace(nullptr,key,0,entry);
}
EXPORT void mapSpriteRestore(Key key){
    std::lock_guard guard(lock);
    auto &db=catalogData();
    if(db.edits.count(key))replace(nullptr,key,0,0);else remove(nullptr,1,key);
}
