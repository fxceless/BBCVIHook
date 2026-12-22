void tick(){
    if(!request.pending() || !vice::script_thread())return;
    try{advance(GetTickCount64());}
    catch(...){request.phase=Phase::faulted;}
}
EXPORT BOOL getFlowState(State* out){
    if(!out)return FALSE;
    *out={};
    try{if(!snapshot.refresh(true))return FALSE;*out=snapshot.state;return TRUE;}
    catch(...){return FALSE;}
}
EXPORT int getFlowActiveNodes(uint32_t *out,int cap){
    try{
        if(cap<0 || !snapshot.refresh(true))return -1;
        if(out)std::copy_n(snapshot.ids.begin(),std::min<int>(cap,snapshot.state.nodes),out);
        return snapshot.state.nodes;
    }catch(...){return -1;}
}
EXPORT BOOL setFlowRunning(BOOL run){
    try{
        Session s;
        if(request.pending() || !s.find() || s.current.state.busy)return FALSE;
        auto &c=s.current;
        if(c.state.running)stoppedByUs=0;
        if((run!=0)==(c.state.running!=0))return TRUE;
        if(run && !c.state.ticking && stoppedByUs!=c.at)return FALSE;
        if(!s.toggle(run!=0))return FALSE;
        stoppedByUs=(!run && c.state.ticking)?c.at:0;
        snapshot.validUntil=0;
        return TRUE;
    }catch(...){return FALSE;}
}
EXPORT int flowRun(const char *line,char *out,int cap){
    auto result=[&](bool ok,const std::string& text){
        if(out && cap>0)strncpy_s(out,size_t(cap),text.c_str(),_TRUNCATE);
        return int(ok);
    };
    if(!vice::script_thread())return result(false,"requires a script frame");
    try{
        std::istringstream input(line?line:"");
        std::string op,key;input>>op>>key;
        auto parse=[](std::string_view text,uint32_t &value){
            bool hex=text.substr(0,2)=="0x" || text.substr(0,2)=="0X";
            if(hex)text.remove_prefix(2);
            if(text.empty())return false;
            auto r=std::from_chars(text.data(),text.data()+text.size(),value,hex?16:10);
            return r.ec==std::errc() && r.ptr==text.data()+text.size();
        };
        if(op=="start" || op=="stop"){
            auto ok=setFlowRunning(op=="start");
            return result(ok,ok?"controller updated":"controller unavailable or busy");
        }
        if(op=="arm" || op=="jump" || op=="run" || op=="pass"){
            uint32_t node{},code{};
            std::string choice,extra;
            input>>choice>>extra;
            auto ok=extra.empty() && parse(key,node) && (choice.empty() || (op=="pass" && parse(choice,code))) &&
                submit(node,op=="pass",code);
            return result(ok,ok?"queued":"invalid node or request busy");
        }
        if(op!="" && op!="status" && op!="ctl" && op!="active")return result(false,"unknown flow command");
        State state{};
        if(!getFlowState(&state))return result(false,"no active story controller");
        std::ostringstream os;
        os<<"running="<<state.running<<" ticking="<<state.ticking<<" busy="<<state.busy<<" active="<<state.nodes;
        if(op=="active"){
            unsigned limit=100;
            if(!key.empty() && !parse(key,limit))return result(false,"invalid count");
            for(auto id:snapshot.ids){if(!limit)break;--limit;os<<"\n0x"<<std::hex<<std::uppercase<<id;}
        }
        return result(true,os.str());
    }catch(...){return result(false,"story request failed");}
}
scripts::Status service(uint64_t id,scripts::Packet &packet){
    using namespace scripts;
    auto op=unsigned(id-base);
    unsigned count=op==9?2:(op==1 || op==7)?1:0;
    auto a=packet.args;
    if(!known(id) || packet.arg_count!=count || (count && a[0]>UINT32_MAX) || (count==2 && a[1]>4))return bad_request;
    if(!vice::script_thread() || !profile(host))return unavailable;
    packet.return_count=1;
    auto &v=packet.returns[0];
    try{
        switch(op){
            case 1:case 9:v=submit(uint32_t(a[0]),op==9,op==9?uint32_t(a[1]):0);break;
            case 3:v=request.node;packet.returns[1]=unsigned(request.phase);packet.return_count=2;break;
            case 4:v=vice::story_writes();break;
            case 5:case 6:case 7:case 8:
                if(!snapshot.refresh(op==8))return unavailable;
                if(op==5)v=snapshot.state.running;
                if(op==6)v=snapshot.ids.size();
                if(op==7)v=a[0]<snapshot.ids.size()?snapshot.ids[size_t(a[0])]:0;
                if(op==8)v=1;
                break;
            default:return bad_request;
        }
        return success;
    }catch(...){return failure;}
}
