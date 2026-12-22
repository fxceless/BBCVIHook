#pragma once
#include <cstdint>
namespace vice {
// SCRIPT::_SAVEGAME_IS_RESTORE_PENDING has two required 32-bit outputs.
// Its separate boolean result is the only value used for tracking loads.
inline constexpr uint64_t restorePendingId=0x32F9620FEFF5CD24ULL;
// Waiting bits are value types only. No script pointers survive a frame.
struct RestoreCycle {
    bool pending{};
    uint64_t serial{};
    int current=-1,loading=-1,writing=-1;
    void observe(int load,int restore,int slot=-1){
        if(load==1 || restore==1){
            pending=true;
            if(slot>=0)loading=slot;
        }else if(load==0 && restore==0 && pending){
            current=slot>=0?slot:loading;
            loading=-1;++serial;pending=false;
        }else if(current<0 && slot>=0 && !pending)current=slot;
    }
};
const RestoreCycle& story_load();
struct SaveQueue {
    uint64_t until{},retry_until{};
    uint32_t pending{};
    uint32_t hold(uint64_t now,uint32_t ms) {
        until=now+ms;
        if (ms) retry_until=0;
        return pending;
    }
    bool intercept(uint64_t now,unsigned slot,bool plugin) {
        if (plugin || slot>=3 || now>=until) return false;
        pending|=1u<<slot;
        return true;
    }
    void drop(uint32_t bits) {pending&=~bits;if (!pending) retry_until=0;}
    uint32_t due(uint64_t now) {
        if (!pending || now<until) return 0;
        if (!retry_until) retry_until=now+10000;
        if (now>=retry_until) {drop(7);return 0;}
        return pending;
    }
};
void init_saves();
void update_saves();
uint64_t story_writes();
void flush_saves();
}
