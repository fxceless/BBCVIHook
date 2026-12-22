#include "runtime.h"
#include <cstdio>
#include <chrono>
#include <thread>
#include <cstring>
#include <string>

namespace {
uint32_t frame, reads, resumes, ready, faults;
void write_log(const uint8_t *s, size_t n) {
    const auto line = std::string(reinterpret_cast<const char *>(s), n);
    std::puts(line.c_str());
    if (line.find("ClockASI resumed from frame 1 at 4") != std::string::npos) ++resumes;
    if (line.find("long run completed") != std::string::npos) ++ready;
    if (line.find("Exception in") != std::string::npos) ++faults;
}
void native(hook::Context *ctx) {
    ++reads;
    ctx->result[0] = frame;
    hook::pump(frame + 1, UINT64_MAX);
}
// Report bad alignment without issuing the game's faulting aligned store.
void shape_result(hook::Context *ctx) {
    auto *a = ctx->args;
    if (ctx->count != 6 || a[0] != 1479 || a[5]) return;
    for (int i = 1; i <= 4; ++i)
        if (!a[i] || (a[i] & 15)) return;
    const float point[4]{1, 2, 3, 0}, normal[4]{4, 5, 6, 0};
    const uint32_t hit = 1;
    std::memcpy(reinterpret_cast<void *>(a[1]), &hit, sizeof hit);
    std::memcpy(reinterpret_cast<void *>(a[2]), point, sizeof point);
    std::memcpy(reinterpret_cast<void *>(a[3]), normal, sizeof normal);
    std::memset(reinterpret_cast<void *>(a[4]), 42, 16);
    ctx->result[0] = 2;
}
void audio_struct(hook::Context *ctx) {
    if (ctx->count != 2 || !ctx->args[1] || ((ctx->args[1] + 0x28) & 15)) return;
    auto *record = reinterpret_cast<uint8_t *>(ctx->args[1]);
    if (record[3] == 77) record[0x28] = 91;
}
void scalar_probe(hook::Context *ctx) {
    auto *a=ctx->args;
    if (ctx->count!=4 || !a[0] || std::strcmp(reinterpret_cast<const char *>(a[0]),"abc") ||
        a[1]!=static_cast<uint64_t>(-7) || a[2]!=42 || a[3]!=1) return;
    ctx->result[0]=a[1]; ctx->result[1]=a[2];
    ctx->result[2]=1;
}
bool queued{},valid_motion{};
uint32_t graph_value{};
void query_animation(hook::Context *c) {
    c->result[0]=c->count==1 && (c->args[0]==55 || (c->args[0]==56 && queued));
}
void request_animation(hook::Context *c) {queued=c->count==1 && c->args[0]==56;}
void clear_animation(hook::Context *) {queued=false;}
void play_animation(hook::Context *c) {
    if (c->count!=3 || !c->args[2] || (c->args[2]&15)) return;
    auto p=reinterpret_cast<const uint8_t*>(c->args[2]);
    valid_motion=c->args[0]==0x3434343434343434ULL && c->args[1]==c->args[0] &&
        p[8]==55 && p[12]==66 && p[56]==17 && p[72]==15 && p[0x88]==0;
    if (p[8]==56 && p[12]==77 && queued) write_log(reinterpret_cast<const uint8_t*>("queued animation passed"),23);
}
void graph_set(hook::Context *c) {if (c->count==5 && c->args[2]==42 && c->args[4]==3) graph_value=uint32_t(c->args[3]);}
void graph_get(hook::Context *c) {if (c->count==3 && c->args[2]==42) c->result[0]=graph_value;}
void transition(hook::Context *c) {c->result[0]=valid_motion && c->count==4 && c->args[3]==1;}
void init_route(hook::Context *c) {
    if (c->count!=1 || !c->args[0]) return;
    auto data=reinterpret_cast<uint32_t*>(c->args[0]);
    data[7]=91;data[8]=4;data[10]=99;
}
bool valid_route{};
void start_route(hook::Context *c) {
    valid_route=false;
    if (c->count!=1 || !c->args[0]) return;
    auto data=reinterpret_cast<uint32_t*>(c->args[0]);
    uintptr_t ref{};
    std::memcpy(&ref,data+12,sizeof ref);
    if (ref<65536 || (ref&15)!=8 || data[10] || data[11]) return;
    auto target=reinterpret_cast<uint64_t*>(ref);
    if (!target[0] || reinterpret_cast<uint64_t*>(target[0])[2]!=0x97EAD593B2EF6F44ULL ||
        target[1]!=0x400000003F800000ULL || target[2]!=0x40400000) return;
    valid_route=(data[2]==255 && data[7]==91 && data[8]==4 && !target[3] && !target[4]) ||
        (data[2]==8 && data[7]==0xfeed0001 && data[8]==11 &&
         target[3]==0x3434343434343434ULL && target[3]==target[4]);
}
void check_route(hook::Context *c) { c->result[0]=valid_route;valid_route=false; }
bool services{};
unsigned bank_handles{},rings{};
void test_player(hook::Context *c) {c->result[0]=41;c->result[1]=13;}
void test_bag(hook::Context *c) {
    if (c->count==2 && c->args[0]==41 && c->args[1]==13) c->result[0]=521;
}
void test_account(hook::Context *c) {
    c->result[0]=UINT64_MAX;
    if (c->count!=3 || c->args[0]!=521 || c->args[1]!=0x7c407083) return;
    if (c->args[2]==0x545aa73a) c->result[0]=900;
    if (c->args[2]==0x3cc9bcdc) c->result[0]=51;
}
void test_open_bank(hook::Context *c) {
    c->result[0]=UINT64_MAX;
    if (c->count==2 && c->args[0]==0x028c8633 && !c->args[1] && bank_handles<2) {
        ++bank_handles;c->result[0]=45;
    }
}
void test_close_bank(hook::Context *c) {
    if (c->count==1 && c->args[0]==45 && bank_handles) --bank_handles;
}
void test_sound(hook::Context *c) {
    c->result[0]=UINT64_MAX;
    if (c->count!=3 || c->args[0]!=45 || !c->args[2] || (c->args[2]&15)!=8) return;
    if (c->args[1]==0xe078da14) {
        if (++rings>1) return;
        c->result[0]=70;
    } else if (c->args[1]==0x175d347a || (c->args[1]==0xc45824e7 && !rings)) c->result[0]=71;
}
void test_sound_state(hook::Context *c) { c->result[0]=1; }
void test_stop(hook::Context *c) { if (c->count==2 && c->args[0]==70 && !c->args[1]) rings=0; }
// Input for the optional original-script replay only. Drive the first wheel
// page through the same game controls a player uses, then walk to cancel.
bool dance_replay{},streamed{};
void dance_button(hook::Context *c) {
    const bool holding=(frame>=70 && frame<120) || (frame>=200 && frame<250) ||
                       (frame>=350 && frame<400) || (frame>=550 && frame<600);
    c->result[0]=holding && c->count==2 && c->args[1]==0xAD7FCC5B;
}
void dance_axis(hook::Context *c) {
    float axis=0;
    const uint32_t key=c->count==2?uint32_t(c->args[1]):0;
    if (key==0xA6B769E9) axis=frame<150?0.f:frame<300?.71f:frame<500?-1.f:.71f;
    if (key==0x27A5EBC0) axis=frame<150?-1.f:frame<300?-.71f:frame<500?0.f:-.71f;
    if (key==0x5418D8AB && frame>=460 && frame<490) axis=-1.f;
    std::memcpy(c->result,&axis,sizeof axis);
}
void dance_coords(hook::Context *c) {
    const float coords[3]{2.f,3.f,4.f};
    std::memcpy(c->result,coords,sizeof coords);
}
void stream_prop(hook::Context *) {
    if (streamed) return;
    streamed=true;
    std::puts("Replay delayed first model request by 240 ms");
    std::this_thread::sleep_for(std::chrono::milliseconds(240));
}
hook::Handler resolve(const hook::Entry &entry) {
    if (dance_replay) switch (entry.id) {
    case 0x6471F11FF69D8A77ULL:return test_player;
    case 0xD1F0E9882BD42914ULL:case 0xF848F103C6D37271ULL:return test_sound_state;
    case 0x6C660BB25792A0F9ULL:return dance_coords;
    case 0x9DB903CF05D701C5ULL:return stream_prop;
    case 0x6A8DA5B50C5DE432ULL:return dance_button;
    case 0xACD84A9C13C36472ULL:return dance_axis;
    }
    if (services) switch (entry.id) {
    case 0x6471F11FF69D8A77ULL:return test_player;
    case 0x5C09919CEC2DCB5DULL:return test_bag;
    case 0xF130826A5222E183ULL:return test_account;
    case 0x75974C32670BA685ULL:return test_open_bank;
    case 0x8CEF1452C8BFAFA2ULL:return test_close_bank;
    case 0xEA8BDD2E7DA931BAULL:return test_sound;
    case 0x39C7B1995522E6E6ULL:return test_stop;
    case 0xD98399CEB2DD4D4BULL:case 0x06400395719392FDULL:
    case 0xCC76678D9B79D22DULL:case 0x7D02B81E75B54F63ULL:return test_sound_state;
    }
    switch (entry.id) {
    case 0x899A7A8AEDA43CE7ULL:return init_route;
    case 0x4099BB3CF947ADCEULL:return start_route;
    case 0x41605FF979625534ULL:return check_route;
    case 0xFF64BF35D8009017ULL:return query_animation;
    case 0xCDE06B4B579D5D52ULL:return request_animation;
    case 0xAC5CC2B9B89CEBAFULL:return clear_animation;
    case 0xB818030E885E113AULL:return play_animation;
    case 0xE734F08A346BFE06ULL:case 0xB0141D42BC83F724ULL:
    case 0xB3C09450A0ACFEF3ULL:case 0x30E9A1F2589D3629ULL:return graph_set;
    case 0x67D296BAB670D188ULL:case 0xEE704BA1A91A72B2ULL:
    case 0xEA39920003C072AFULL:case 0x4406F5C340A186E4ULL:return graph_get;
    case 0x78C7A7C05A6882F3ULL:case 0xAEAA97FF9C8439D2ULL:return graph_get;
    case 0x12066AC5987D965FULL:return transition;
    }
    if (entry.id == 0x2FAB58182347222AULL) return scalar_probe;
    if (entry.id == 0xAEF704E212175383ULL) return shape_result;
    if (entry.id == 0x8EC3AB43B3C128B2ULL) return audio_struct;
    return entry.id == BBCVI_GET_FRAME_COUNT ? native : nullptr;
}
}
#define EXPORT extern "C" __declspec(dllexport)
EXPORT void open_test(const wchar_t *dir) {
    dance_replay=std::filesystem::is_regular_file(std::filesystem::path(dir)/"scripts/bbc_replay_probe.luau");
    services=std::filesystem::is_regular_file(std::filesystem::path(dir)/"scripts/aa_services.luau");
    hook::connect({write_log,
        [](const char*,const char*,const char*,const char*,bool(*get)(),void(*set)(bool)){
            if (!get()) set(true);
            if (get()) set(false);
        }, nullptr, [](uint32_t,const uint8_t*,size_t){}, resolve, [] { return true; }});
    hook::load(dir);
}
EXPORT void advance_test(uint32_t next, uint64_t now) {
    frame = next;
    hook::pump(next, now);
}
EXPORT bool check_test(uint32_t expected_reads, uint32_t expected_resumes, uint32_t expected_ready) {
    std::printf("reads %u, resumes %u, finished %u, exceptions %u\n", reads, resumes, ready, faults);
    return reads == expected_reads && resumes == expected_resumes && ready == expected_ready && faults == 1;
}
