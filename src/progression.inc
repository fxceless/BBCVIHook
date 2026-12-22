bool Session::pass(uint32_t node,unsigned code){
    if(links.size()>32 || std::find(current.ids.begin(),current.ids.end(),node)==current.ids.end())return false;
    Ptr executor=0;
    for(auto link:links){
        if(read(link,8)!=current.runner)continue;
        auto e=read(link,16);
        if(!kind(e) || kind(e)!=type(common,12027))continue;
        if(executor)return false;
        executor=e;
    }
    Dictionary tasks;
    if(!executor || !tasks.load(read(executor,40)) || !tasks.size || tasks.value<tasks.key+4 || tasks.value+16>tasks.stride)return false;
    Ptr task=0;
    if(!tasks.each([&](uint32_t k,Ptr row){
        if(k!=node)return true;
        auto descriptor=read(row,tasks.value);
        if(task || !kind(descriptor) || kind(descriptor)!=type(common,15850) || read<uint32_t>(descriptor,8)!=node)return false;
        task=read(row,tasks.value+8);
        return task!=0;
    }))return false;
    auto record=type(story,4883);
    if(!task || kind(task)!=record || read(record,16)!=0xc9b96da99e566ec4ull || read<uint32_t>(task,8)!=node ||
       read<uint32_t>(task,120,1) || read<uint8_t>(task,126)!=1 || !(read(task,88)|read(task,96)))return false;
    auto waiter=read(task,16);
    auto content=kind(read(task,112));
    if(!kind(waiter) || kind(waiter)!=type(common,22700) || !read(waiter,16) || !content || !read(task,80))return false;
    constexpr unsigned choices[]{1316,2293,537,1430,4424};
    for(unsigned i=code;i<5;i++)if(content==type(story,choices[i]))return run(story,0x14823c,{task,code,1});
    return false;
}
Ptr allocate(Ptr typeId){
    Ptr p=0;
    __try{reinterpret_cast<void(*)(Ptr*,Ptr)>(host.image+0x7cd470)(&p,typeId);return p;}
    __except(EXCEPTION_EXECUTE_HANDLER){disabled=true;return 0;}
}
bool Session::jump(uint32_t node){
    if(!ready || !current.state.running || read<uint32_t>(common,248)<=0x7bc90e)return false;
    auto collections=module(root,containers);
    auto setType=type(collections,8699);
    if(!setType || read(setType,16)!=0xca428a12394ddaccull || read<int32_t>(setType,108,-1)<0 ||
       read<uint32_t>(collections,248)<=0x1efc10)return false;
    auto young=stock::anchor(host,0xabce178);
    uint64_t epoch{};
    if(!young || !sample(heap,0x3978,epoch))return false;
    auto set=allocate(setType);
    auto stable=[&](){
        return set>=young && set-young<0x200000-32 && epoch==read(heap,0x3978,~epoch) &&
            kind(set)==setType && kind(current.at)==ctl && read(current.at,16)==current.runner;
    };
    uint64_t comparer{},added{},task{};
    if(!stable() || !run(collections,0x3426c,{},&comparer) || !comparer || !stable())return false;
    struct Fields{uint32_t used,total;int32_t vacant;uint32_t revision;Ptr comparer;};
    Fields fields{0,0,-1,0,comparer};
    std::memcpy(reinterpret_cast<void*>(set+8),&fields,sizeof fields);
    if(!run(collections,0x1efc10,{set,node},&added) || !uint8_t(added) || !stable())return false;
    if(!run(common,stop,{current.at}))return false;
    if(running() && !current.state.running && stable() && read(set,24)==comparer &&
       run(common,0x7bc90e,{current.at,set,30,0,1},&task) && task)return true;
    if(!disabled && kind(current.at)==ctl && !read<uint8_t>(current.at,56,1))toggle(true);
    return false;
}
Request request;
struct Snapshot {
    Ptr identity{};
    uint64_t validUntil{},retry{};
    State state{};
    std::vector<uint32_t> ids;
    void keep(const Session& s,uint64_t now){
        identity=s.current.at;state=s.current.state;ids=s.current.ids;validUntil=now+500;retry=0;
    }
    bool refresh(bool force){
        auto now=GetTickCount64();
        if(!vice::script_thread() || disabled || entered)return false;
        if(identity && now<validUntil && !force)return true;
        if(now<retry)return false;
        Session s;
        if(!s.find(identity)){identity=0;retry=now+100;return false;}
        keep(s,now);return true;
    }
} snapshot;
Ptr stoppedByUs{};
uint64_t started{};
bool sawBusy{};
bool safe(){
    bool active{};
    uint64_t index=0;
    BbcviResult hero{},saving{};
    if(!scripts::mission_state(host,active) || active || !host.api || !host.current || !host.current() ||
       host.api->invoke(0x6bb683fc651cce47ull,&index,1,BBCVI_RAW,&hero)!=BBCVI_OK ||
       host.api->invoke(0xf5b05e48c919637eull,nullptr,0,BBCVI_RAW,&saving)!=BBCVI_OK || saving.words[0])return false;
    auto key=uint32_t(hero.words[0]);
    return key==0x072b3ff4 || key==0xd058819f;
}
bool submit(uint32_t id,bool pass,uint32_t code){
    return !disabled && !entered && vice::script_thread() && profile(host) && request.submit(GetTickCount64(),id,pass,code);
}
void advance(uint64_t now){
    if(now>=request.deadline){request.finish(Phase::unavailable,now);return;}
    if(now<request.next)return;
    request.next=now+150;
    Session s;
    if(!s.find(request.phase==Phase::running?snapshot.identity:0)){
        if(disabled)request.finish(Phase::faulted,now);
        return;
    }
    snapshot.keep(s,now);
    auto &c=s.current;
    if(request.phase==Phase::running){
        if(c.state.busy){sawBusy=true;return;}
        if(!sawBusy && now-started<500)return;
        if(!c.state.running){
            if(!s.toggle(true))request.finish(Phase::faulted,now);
            else request.finish(Phase::blocked,now);
            return;
        }
        auto has=[&](const auto& list){return std::find(list.begin(),list.end(),request.node)!=list.end();};
        Dictionary done;
        std::vector<uint32_t> completed;
        bool found=has(c.ids) || (done.load(read(c.ctx,32)) && done.list(completed) && has(completed));
        if(found || now-started>2000)request.finish(found?Phase::completed:Phase::blocked,now);
        return;
    }
    if(c.state.busy || !c.state.ticking || !safe()){request.finish(Phase::blocked,now);return;}
    bool ok=request.passing?s.pass(request.node,request.code):s.jump(request.node);
    snapshot.validUntil=0;
    if(!ok){request.finish(disabled?Phase::faulted:Phase::blocked,now);return;}
    if(request.passing){request.finish(Phase::completed,now);return;}
    started=now;
    sawBusy=read<uint8_t>(c.at,56)!=0;
    request.phase=Phase::running;request.deadline=now+300000;
}
