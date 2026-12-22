void reset(){nextRead=nextScan=nextHome=0;book={};home.clear();}
bool messages(std::vector<Message>& out){
    try{if(refresh() && book.arrays[states].address){out=book.log.slots;return true;}}
    catch(...){}
    return false;
}
EXPORT int phoneHomeStatus(uint32_t *ids,uint32_t *flags,int cap){
    if(!check() || cap<0 || (cap && (!ids || !flags)))return -1;
    try{
        tiles();
        for(int i=0;i<cap && size_t(i)<home.size();i++){ids[i]=home[i].id;flags[i]=home[i].flags;}
        return int(home.size());
    }catch(...){return -1;}
}
EXPORT int phoneHomeApps(uint32_t *ids,int cap){
    if(cap<0)return -1;
    uint32_t flags[64]{};
    return phoneHomeStatus(ids,flags,std::min(cap,64));
}
EXPORT int phoneThreads(Thread *dest,int cap){
    try{return refresh()?output(dest,cap,book.log.threads):-1;}catch(...){return -1;}
}
EXPORT int phoneMessages(uint32_t id,uint32_t *dest,int cap){
    try{
        if(!refresh())return -1;
        const auto &data=book.log.history;
        auto it=data.find(id);
        return it==data.end()?-1:output(dest,cap,it->second);
    }catch(...){return -1;}
}
EXPORT int phoneMessageState(uint32_t key){
    try{
        if(!refresh())return -1;
        auto it=book.log.state.find(key);
        return it==book.log.state.end()?-1:int(it->second);
    }catch(...){return -1;}
}
EXPORT int phoneContacts(Contact *out,int cap){
    try{return refresh() && book.arrays[contacts].address?output(out,cap,book.people):-1;}catch(...){return -1;}
}
EXPORT int phoneSims(Sim *out,int cap){
    try{return refresh() && book.arrays[sims].address?output(out,cap,book.cards):-1;}catch(...){return -1;}
}
EXPORT int phoneSimThreads(uint32_t id,uint32_t *dest,int cap){
    try{
        if(!refresh())return -1;
        auto it=book.bySim.find(id);
        return it==book.bySim.end()?-1:output(dest,cap,it->second);
    }catch(...){return -1;}
}
namespace {
bool commit(Line l,Ptr slot,uint32_t key){
    // Only append to an existing thread with spare capacity. Avoid replacing
    // GC references or moving unrelated saved messages.
    auto cell=reinterpret_cast<volatile LONG*>(l.array+40+l.count*4);
    auto size=reinterpret_cast<volatile LONG*>(l.list+16);
    auto saved=reinterpret_cast<volatile LONG64*>(slot);
    LONG64 row=LONG64(0x0010201000000000ull|key);
    __try{
        if(read(l.list,8)!=l.array || *size!=LONG(l.count) || *cell || *saved)return false;
        if(InterlockedCompareExchange64(saved,row,0))return false;
        if(InterlockedCompareExchange(cell,LONG(key),0)){
            InterlockedCompareExchange64(saved,0,row);return false;
        }
        if(InterlockedCompareExchange(size,LONG(l.count)+1,LONG(l.count))!=LONG(l.count)){
            InterlockedCompareExchange(cell,0,LONG(key));InterlockedCompareExchange64(saved,0,row);return false;
        }
        InterlockedIncrement(size+1);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
bool deliver(uint32_t key){
    try{
        if(!key || !build1021::verifies(host,0x1027e50) || !refresh(true) || book.log.state.count(key))return false;
        auto db=stock::anchor(host,0x92dfb80);
        auto groups=read<uint32_t>(db,32);
        auto data=read(db,40);
        if(!data || !groups || groups>65536 || (groups&(groups-1)))return false;
        uint32_t thread{};
        for(unsigned i=0;i<groups && !thread;i++){
            auto p=data+912ull*((i+(key>>7))&(groups-1));
            std::array<uint8_t,16> control{};
            if(!sample(p,0,control))return false;
            bool vacant=false;
            for(unsigned j=0;j<16;j++){
                vacant|=(control[j]&128)!=0;
                if(control[j]!=(key&127))continue;
                auto row=p+16+56*j;
                if(read<uint32_t>(row)==key && read<uint32_t>(row,16)==key)thread=read<uint32_t>(row,20);
            }
            if(vacant)break;
        }
        auto it=book.locations.find(thread);
        auto &saved=book.arrays[states];
        if(it==book.locations.end() || !saved.address || read<uint32_t>(db,4)!=saved.count)return false;
        auto line=it->second;
        if(!line.count || line.count>=read<uint32_t>(line.array,8) || line.list%8 || line.array%8)return false;
        auto index=read(db,16);
        auto count=read<uint16_t>(db,24);
        for(unsigned i=0;index && i<count;i++){
            auto row=index+40*i;
            if(read<uint32_t>(row)!=thread || read<uint32_t>(row,16)!=thread)continue;
            auto first=read<uint32_t>(row,32,UINT32_MAX),n=read<uint32_t>(row,36);
            if(n<=line.count || n>4096 || uint64_t(first)+n>saved.count)return false;
            for(unsigned j=0;j<n;j++){
                auto old=read(saved.row(first+j),0,UINT64_MAX);
                if(j<line.count ? uint32_t(old)!=book.log.history.at(thread)[j] : old!=0)return false;
            }
            nextRead=0;
            return commit(line,saved.row(first+line.count),key);
        }
    }catch(...){}
    return false;
}
