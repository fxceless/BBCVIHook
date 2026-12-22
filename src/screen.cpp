#include "screen.h"
#include "title_checks.h"
#include "story.h"
#include <map>
#include <mutex>
#include <set>
#include <atomic>

namespace scripts { bool prepare_store_site(uint32_t,size_t); }
namespace screen {
namespace {
using story::read;
using stock::Ptr;
using vice::host;
constexpr unsigned registration=0x44ccee0,unregistration=0x44ce460,changed=0x44cc9a0;
constexpr unsigned homeName=0x5af9e133,homeType=0x910d6a0f;
struct Word {
    std::set<void*> owners;
    Ptr field{},notice{};
    Key shown{};
    uint16_t original{},applied{};
    bool force{},header{},saved{};
    void *rowOwner{},*writer{};
    void forget(){field=notice=0;saved=false;shown=0;writer=nullptr;}
};
struct State {
    std::map<Key,Word> words;
    Ptr home{};
    void *owner{};
    Name paper{},previous{},applied{};
    bool active{},ready{};
    void switchTo(Ptr p){
        if(home==p)return;
        home=p;previous=applied=0;active=false;
        for(auto &[_,word]:words)word.forget();
    }
} state;
std::recursive_mutex gate;
bool valid(){
    auto p=state.home;
    return p && read<Key>(story::kind(p),24)==homeType;
}
template<class T> bool change(Ptr field,T before,T after,Ptr signal){
    if(!field || !signal || !valid())return false;
    const auto notify=fieldSignal();
    if(!notify)return false;
    __try{
        auto dst=reinterpret_cast<volatile T*>(field);
        if(*dst!=before)return false;
        if(before==after)return true;
        *dst=after;
        notify(signal);
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool applyRows(Key hash,Word &word){
    if(!word.field)return true;
    auto current=read<Key>(word.field);
    if(current!=hash && (!word.shown || current!=word.shown)){word.forget();return false;}
    Ptr flags=word.field-8;
    auto before=read<uint16_t>(flags,0,0xffff);
    if(before&0xfefe)return false;
    if(!word.force){
        if(!word.saved)return true;
        if(before==word.applied && !change(flags,before,word.original,flags))return false;
        word.saved=false;
        return true;
    }
    if(!word.saved || before!=word.applied)word.original=before;
    auto next=uint16_t(0x100|(word.header?1:0));
    if(!change(flags,before,next,flags))return false;
    word.saved=true;word.applied=next;
    return true;
}
bool setWord(Key key,Word &w,Key label){
    if(!w.field || !label)return false;
    Key current=read<Key>(w.field);
    if(current!=key && (!w.shown || current!=w.shown)){w.forget();return false;}
    if(!change(w.field,current,label,w.notice))return false;
    w.shown=label;
    return true;
}
void releaseWord(void *owner,Key hash,Word &w){
    if(w.writer==owner){setWord(hash,w,hash);w.writer=nullptr;}
    if(w.rowOwner==owner){w.force=false;applyRows(hash,w);w.rowOwner=nullptr;}
    w.owners.erase(owner);
}
}
void preparePhone(){
    if(!state.ready && fieldSignal())
        state.ready=scripts::prepare_store_site(registration,5) &&
            scripts::prepare_store_site(unregistration,5) && scripts::prepare_store_site(changed,6);
}
void fields(unsigned site,const uint64_t *args,int n)noexcept{
    if(!args || n<=0)return;
    std::lock_guard lock(gate);
    if(site==registration){
        if(n>=2 && Key(args[0])==0x2e7cbed6)mapObject(args[1],true);
        if(n>=2 && Key(args[0])==homeName && read<Key>(story::kind(args[1]),24)==homeType)state.switchTo(args[1]);
        return;
    }
    if(site==unregistration){mapObject(args[0],false);if(state.home==args[0])state.switchTo(0);return;}
    if(!state.home || site!=changed || !args[0] || state.words.empty() || !valid())return;
    for(unsigned offset:{0u,2u,4u}){
        auto id=read<Key>(args[0],offset);
        auto it=state.words.find(id);
        if(it==state.words.end())continue;
        auto &word=it->second;
        if(word.field!=args[0]+offset)word.forget();
        word.field=args[0]+offset;word.notice=args[0];
        break;
    }
}
void frame(){
    if(!state.ready)return;
    std::lock_guard lock(gate);
    if(!valid()){state.switchTo(0);return;}
    if(state.paper || state.active){
        auto ptr=state.home+88;
        Name actual{};
        if(stock::sample(ptr,0,actual)){
            if(!state.active || actual!=state.applied)state.previous=actual;
            auto target=state.paper?state.paper:state.previous;
            if(change(ptr,actual,target,ptr)){
                state.active=state.paper!=0;
                state.applied=target;
            }
        }
    }
    for(auto &[key,w]:state.words)if(w.field){
        if(w.force)applyRows(key,w);
        if(w.writer && w.shown && read<Key>(w.field)==key)setWord(key,w,w.shown);
    }
}
bool watch(void *owner,Key hash,bool enabled){
    std::lock_guard lock(gate);
    if(!owner || !hash || !state.ready)return false;
    auto &words=state.words;
    if(enabled){
        if(words.size()>=64 && !words.count(hash))return false;
        words[hash].owners.insert(owner);
    }else if(auto it=words.find(hash);it!=words.end()){
        releaseWord(owner,hash,it->second);
        if(it->second.owners.empty())words.erase(it);
    }
    return true;
}
bool show(void *owner,Key key,Key shown){
    std::lock_guard lock(gate);
    auto it=state.words.find(key);
    if(it==state.words.end() || !it->second.owners.count(owner) ||
        (it->second.writer && it->second.writer!=owner) || !setWord(key,it->second,shown))return false;
    it->second.writer=owner;
    return true;
}
bool rows(void *owner,Key hash,bool enabled,bool header){
    std::lock_guard lock(gate);
    auto it=state.words.find(hash);
    if(it==state.words.end() || !it->second.owners.count(owner))return false;
    if(it->second.rowOwner && it->second.rowOwner!=owner)return false;
    auto &w=it->second;
    const bool wasHeader=w.header,wasForced=w.force;
    auto previous=w.rowOwner;
    w.header=header;w.force=enabled;w.rowOwner=enabled?owner:nullptr;
    if(!applyRows(hash,w)){
        w.header=wasHeader;w.force=wasForced;w.rowOwner=previous;
        return false;
    }
    if(enabled)for(auto &[id,other]:state.words)if(id!=hash && other.force && other.rowOwner==owner){
        other.force=false;applyRows(id,other);other.rowOwner=nullptr;
    }
    return true;
}
bool wallpaper(void *owner,Name id){
    std::lock_guard lock(gate);
    if(!owner || !state.ready || (state.owner && state.owner!=owner))return false;
    state.paper=id;state.owner=id?owner:nullptr;
    return true;
}
void release(void *owner){
    {
        std::lock_guard lock(gate);
        if(state.owner==owner){state.paper=0;state.owner=nullptr;}
        for(auto it=state.words.begin();it!=state.words.end();){
            releaseWord(owner,it->first,it->second);
            if(it->second.owners.empty())it=state.words.erase(it);else ++it;
        }
    }
    cleanup(owner);
}
}
