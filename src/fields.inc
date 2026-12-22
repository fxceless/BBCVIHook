namespace {
struct Evidence {uint32_t owner,key;Ptr record;};
struct Look {Evidence e;std::array<uint32_t,8> saved;};
using Key=std::pair<Ptr,unsigned>;
std::map<Key,Look> hidden;
template<class Fn> bool groups(Ptr base,Fn visit){
    struct Header{uint32_t count,pad;Ptr data;} h{};
    if(!sample(base,0,h)||h.count>1024 || (h.count && !h.data))return false;
    for(unsigned i=0;i<h.count;i++){
        struct Group {uint8_t used[16];struct Entry {uint32_t key,pad;Ptr link;} rows[16];} g{};
        if(!sample(h.data,272ull*i,g))return false;
        for(int k=0;k<16;k++)if(g.used[k]!=128 && g.rows[k].link && !visit(g.rows[k].key,g.rows[k].link))return false;
    }
    return true;
}
bool clear_heat(Ptr ped,const Evidence& e){
    __try {
        reinterpret_cast<void(*)(Ptr,Ptr,uint32_t,Ptr)>(host.image+0x2aed210)(ped,ped,e.key,e.record);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool heat(unsigned kind,bool write,double &number){
    if(write && number!=0 && (!kind || number!=1))return false;
    BbcviResult player{};
    if(!action(0x6471f11ff69d8a77ull,{},&player))return false;
    auto ped=scripts::ped_pointer({player.words[0],player.words[1]});
    uint32_t id{};
    if(!sample(ped,156,id))return false;
    auto heatData=component({ped,id},0xc7ff90);
    std::vector<Evidence> rows;
    unsigned lists=0;
    if(!heatData || !groups(heatData+88,[&](uint32_t owner,Ptr second){
        if(++lists>1024)return false;
        return groups(second,[&](uint32_t key,Ptr list){
            Ptr records{};uint32_t entries{};
            if(++lists>4096 || !sample(list,4,entries)||entries>256 || !sample(list,8,records))return false;
            for(unsigned i=0;i<entries;i++){
                Ptr rec{};uint32_t tag{},live{};
                if(sample(records,i*8,rec) && sample(rec,212,tag) && tag==0x6b1418b5 &&
                    sample(rec,4,live) && live==1)rows.push_back({owner,key,rec});
                if(rows.size()>4096)return false;
            }
            return true;
        });
    }))return false;
    constexpr unsigned sizes[]{1,8,3,2},offsets[]{208,16,48,112};
    constexpr uint32_t labels[]{0,0xdce6e966,0xb846a9f9,0x79899614,0x622eeb4e,0x5d81effb,0x9326a70c};
    if(!write)number=0;
    bool changed=false;
    for(auto &e:rows){
        auto target=e.record+offsets[kind];
        if(!kind){
            uint32_t hash{};
            if(!sample(target,0,hash))continue;
            if(write){
                if(hash && (e.owner&0x1ffff)==(id&0x1ffff) && clear_heat(ped,e)){
                    for(unsigned k=1;k<=3;k++)hidden.erase({e.record,k});
                    changed=true;
                }
            }else for(int n=1;n<=6;n++)if(hash==labels[n])number=std::max(number,double(n));
            continue;
        }
        Look current{e,{}};
        bool any=false;
        for(unsigned i=0;i<sizes[kind];i++){
            if(!sample(target,4*i,current.saved[i]))return false;
            if(current.saved[i])any=true;
        }
        if(!write){if(any)number=1;continue;}
        auto key=Key{e.record,kind};
        if(number==0 && any){
            hidden[key]=current;
            double zero=0;
            for(unsigned i=0;i<sizes[kind];i++)if(!typed(target+4*i,Type::Integer,zero,true))return false;
            changed=true;
        }else if(number==1){
            auto prior=hidden.find(key);
            if(prior==hidden.end())continue;
            auto &saved=prior->second;
            if(!any && saved.e.key==e.key && saved.e.owner==e.owner){
                for(unsigned i=0;i<sizes[kind];i++){
                    double word=saved.saved[i];
                    if(!typed(target+4*i,Type::Integer,word,true))return false;
                }
                changed=true;
            }
            hidden.erase(prior);
        }
    }
    return !write || changed;
}
void restore_heat(){
    if(hidden.empty())return;
    for(int part=1;part<=3;part++){double flag=1;heat(part,true,flag);}
    hidden.clear();
}
Ptr impact(Ptr ped){
    __try{return reinterpret_cast<Ptr(*)(Ptr)>(host.image+0x1b61240)(ped);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
bool access(Entity e,const char* name,double &v,bool set){
    auto f=field(name);
    if(!f || !vice::script_thread() || !field_profile(host))return false;
    Ptr base=0;
    switch(f->source){
        case Source::Weather:base=host.image;break;
        case Source::Relation:base=stock::anchor(host,0xa94b7a8);break;
        case Source::Carry:
            if(set && !(v>=0 && v<=50))return false;
            base=stock::player_inventory(host);break;
        case Source::Heat:return heat(f->offset,set,v);
        case Source::Impact:case Source::Locomotion:{
            auto ped=scripts::ped_pointer(e);uint32_t id{};
            if(!sample(ped,156,id)||(id&0x3e0000)!=0x60000)return false;
            if(f->source==Source::Impact)base=impact(ped);
            else{
                base=component({ped,id},0x4d9f7c0);
                Ptr owner{};
                if(!sample(base,0x14b0,owner)||owner!=ped)return false;
            }
            break;
        }
        case Source::Speed:base=component(resolve(e),0x4db7a10);break;
        case Source::Siren:base=component(resolve(e),0x4e9dbe0);break;
        case Source::Engine:
            if(!sample(component(resolve(e),0x50572a0),240,base))return false;
            break;
        case Source::Box:{
            base=component(resolve(e),0x5056860);
            int n{},first{},reverse{};
            if(!sample(base,228,n)||!sample(base,248,first)||!sample(base,244,reverse) ||
                n<1 || n>16 || first<0 || first>=n || reverse>=first)return false;
            break;
        }
    }
    return base && typed(base+f->offset,f->type,v,set);
}
}
EXPORT int gameFieldInfo(const char *name,char *out,int cap){
    auto f=field(name);
    if(!f){if(out && cap>0)strncpy_s(out,size_t(cap),"no game field of that name",_TRUNCATE);return -1;}
    if(!field_profile(host)){if(out && cap>0)strncpy_s(out,size_t(cap),"unavailable: unsupported game profile",_TRUNCATE);return 0;}
    const char *kind=f->type==Type::Float?"float":f->type==Type::Byte?"byte":f->type==Type::Word?"word":f->type==Type::Mode?"bits 0..2":"int";
    if(out && cap>0)_snprintf_s(out,size_t(cap),_TRUNCATE,"%s, %s, +0x%X",name,kind,f->offset);
    return 1;
}
EXPORT BOOL gameFieldGet(Entity e,const char *name,double *out){return out && access(e,name,*out,false);}
EXPORT BOOL gameFieldSet(Entity e,const char *name,double value){return access(e,name,value,true);}
