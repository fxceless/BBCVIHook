#pragma once
#include "vice.h"
#include <initializer_list>
#include <Windows.h>

namespace scripts {
// Independent notification and ringtone handles. Only play the three
// standard cues, and tie a looping ringtone to the active call.
struct PhoneTone {
    int32_t sound{-1},bank{-1};
    int call{};
    uint64_t since{};
    const void *owner{};
    static bool send(uint64_t id,std::initializer_list<uint64_t> args,int32_t *out=nullptr) {
        BbcviResult value{};
        if (!vice::host.api || vice::host.api->invoke(id,args.begin(),uint32_t(args.size()),BBCVI_RAW,&value)!=BBCVI_OK)
            return false;
        if (out) *out=int32_t(value.words[0]);
        return true;
    }
    void close() {
        if (sound>=0) {
            send(0x39C7B1995522E6E6ULL,{uint32_t(sound),0});
            send(0x06400395719392FDULL,{uint32_t(sound)});
        }
        if (bank>=0) send(0x8CEF1452C8BFAFA2ULL,{uint32_t(bank)});
        *this={};
    }
    void advance(int ringing,uint64_t now) {
        if (sound<0) return;
        if (call && call!=ringing) {close();return;}
        if (now-since<250) return;
        int32_t playing{};
        if (now-since>120000 || !send(0xCC76678D9B79D22DULL,{uint32_t(sound)},&playing) || !playing) close();
    }
    bool start(uint32_t cue,int token,const void *source) {
        if (cue==0xe078da14u) {
            if (!token) return false;
            if (token==call && sound>=0) return true;
        } else if (cue!=0x175d347au && cue!=0xc45824e7u) return false;
        else token=0;
        auto api=vice::host.api;
        if (!api || !api->has_native) return false;
        for (uint64_t id:{0x39C7B1995522E6E6ULL,0x06400395719392FDULL,0x8CEF1452C8BFAFA2ULL,0xCC76678D9B79D22DULL})
            if (!api->has_native(id)) return false;
        close();
        if (!send(0x75974C32670BA685ULL,{0x028C8633u,0},&bank) || bank<0) return false;
        // Game audio structs start with an 8-byte header before aligned data.
        alignas(16) uint64_t options[16]{};
        const auto params=uintptr_t(options+1);
        int32_t found{};
        if (!send(0xD98399CEB2DD4D4BULL,{uint32_t(bank),cue},&found) || !found ||
            !send(0xEA8BDD2E7DA931BAULL,{uint32_t(bank),cue,params},&sound) || sound<0 ||
            !send(0x7D02B81E75B54F63ULL,{uint32_t(sound)}) ||
            !send(0x8EC3AB43B3C128B2ULL,{uint32_t(sound),params})) {
            close();return false;
        }
        since=GetTickCount64();call=token;owner=source;
        return true;
    }
};
}
