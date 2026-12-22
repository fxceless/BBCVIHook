#pragma once
#include "story.h"
#include <map>
namespace handset {
using stock::Ptr;
using story::read;
constexpr uint64_t delivery=0x5649534554584d31ull;
struct Thread{uint32_t id;int count;uint32_t latest;int unread;};
struct Contact{uint32_t id,count,sims[4];};
struct Sim{uint32_t id,lead,latest;};
struct Message{uint32_t slot,key,topic,state;};
struct Tile{uint32_t id,flags;};
static_assert(sizeof(Contact)==24 && sizeof(Sim)==12 && sizeof(Thread)==16);
bool messages(std::vector<Message>&);
bool deliver(uint32_t);
void reset();
struct Log {
    std::map<uint32_t,std::vector<uint32_t>> history;
    std::map<uint32_t,uint32_t> state;
    std::vector<Thread> threads;
    std::vector<Message> slots;
    void finish(const std::vector<uint32_t>& order,bool hasState){
        std::map<uint32_t,uint32_t> owners;
        auto append=[&](uint32_t id){
            auto cursor=history.find(id);
            if(cursor==history.end())return;
            auto &list=cursor->second;
            int unread=0;
            for(auto key:list){
                owners[key]=id;
                auto it=state.find(key);
                if(it!=state.end() && (it->second&0xff000)==0x1000)unread++;
            }
            threads.push_back({id,int(list.size()),list.empty()?0:list.back(),hasState?unread:-1});
        };
        std::map<uint32_t,bool> seen;
        for(auto key:order)if(seen.emplace(key,true).second)append(key);
        for(auto &row:history)if(!seen.count(row.first))append(row.first);
        for(auto &m:slots)m.topic=owners[m.key];
    }
};
}
