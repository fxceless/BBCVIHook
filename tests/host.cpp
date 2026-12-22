// Test double for the BBC SDK. Records a callback without modifying any code.
#include "title.h"
#include <cstdio>
#include <cstring>

namespace {
using Unlock = void (*)(uintptr_t);
Unlock installed;
uint32_t installs, releases, starts;
bool reject;
void previous(uintptr_t) { ++releases; }
}

#define EXPORT extern "C" __declspec(dllexport)
EXPORT uint32_t bbc_sdk_version() { return 1; }
struct TestNotice {
    uint32_t ms,buttons;
    char line[5][256];
};
static_assert(sizeof(TestNotice)==1288);
EXPORT int32_t bbc_sdk_notice_v1(uint32_t op,uint32_t id,const TestNotice *req) {
    struct Item {uint32_t token,answer;bool expire;};
    static Item items[32]{};
    if (!id) return -1;
    if (op==1) {
        if (!req || !req->ms || req->buttons>3) return -1;
        if (req->buttons==3 && (std::strcmp(req->line[2],"One") || std::strcmp(req->line[3],"Two") ||
            std::strcmp(req->line[4],"Three") || req->ms!=15000)) return -1;
        for (auto &item:items) if (!item.token) {
            item={id,req->buttons==3?2u:0u,req->ms==1};
            std::printf("Fixture: native notice buttons %u\n",req->buttons);
            return 1;
        }
        return -2;
    }
    for (auto &item:items) if (item.token==id) {
        if (op==2) {item={};return 1;}
        if (op==4 && item.expire) {item={};return -1;}
        if (op==3) {auto answer=item.answer;item.answer=0;return answer;}
        return 1;
    }
    return -1;
}
EXPORT int32_t bbc_sdk_tile_v1(uint32_t op,uint32_t arg,uint64_t icon) {
    static uint32_t id=0;
    switch (op) {
    case 1: if (icon!=42 || !arg) return -1;id=arg;return 1;
    case 2: if (!arg || arg!=id) return -1;id=0;return 1;
    case 3: return id && id==arg?2:-1;
    case 4: return 18;
    case 5: return int32_t(id);
    case 6: case 7: return 0;
    case 8: id=0;return 1;
    case 9: return id?256:0;
    }
    return -1;
}
EXPORT int32_t bbc_sdk_phone_v1(uint32_t op,uint32_t arg) {
    static uint32_t watch[16]{};
    if (op==0) return 1;
    if (op>=10 && op<=12) {
        static int polls[16]{};
        if (!arg || arg>16) return -1;
        auto &n=polls[arg-1];
        if (op==10 && !n) {n=1;return static_cast<int32_t>(0xbbc71500+arg-1);}
        if (op==11 && n) {n=0;return 1;}
        if (op==12 && n) return ++n==3;
        return -1;
    }
    if (op==1) return static_cast<int32_t>(0xbbc70200+arg-1);
    if (op==8) return 16;
    if (op>=4 && op<=6 && arg) {
        for (auto &key:watch) if (key==arg) {
            if (op==6) key=0;
            return op==4?1:0;
        }
        if (op==4) for (auto &key:watch) if (!key) {key=arg;return 1;}
        return -1;
    }
    return 0;
}
EXPORT int32_t bbc_sdk_pause_v1(uint32_t op,uint32_t slot,uint32_t generation) {
    // Keep slot 1 on the switch fallback and send two UI events to slot 2.
    static uint32_t owner{}, clicks{};
    if (slot!=2 || !generation) return -1;
    if (op==1 && !owner) {owner=generation;clicks=0;return static_cast<int32_t>(0xbbc71601);}
    if (owner!=generation) return -1;
    if (op==2) {owner=0;return 1;}
    if (op==3) return ++clicks<=2;
    return -1;
}
EXPORT void bbc_sdk_log(const uint8_t *s, size_t n) {
    std::printf("%.*s\n", static_cast<int>(n), reinterpret_cast<const char *>(s));
}
EXPORT void bbc_sdk_register_switch(const char *, const char *, const char *, const char *,
                                    bool (*)(), void (*)(bool)) { ++starts; }
EXPORT void bbc_sdk_register_choice(const char *, const char *, const char *, const char *,
                                    BbcviValues, size_t (*)(), void (*)(size_t)) {}
EXPORT void bbc_sdk_set_dynamic_label(uint32_t, const uint8_t *, size_t) {}
EXPORT int32_t bbc_sdk_detour(uintptr_t, const uint8_t *entry, size_t n, const size_t *rip, size_t count,
                              uintptr_t replacement, uintptr_t *next) {
    ++installs;
    const uint8_t expected[]{0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10};
    if (reject || rip || count || n != 6 ||
        std::memcmp(entry, expected, n)) return -1;
    installed = reinterpret_cast<Unlock>(replacement);
    *next = reinterpret_cast<uintptr_t>(&previous);
    return 0;
}

EXPORT void deny_hook() { reject = true; }
EXPORT void simulate_unlock(uintptr_t lock) { installed(lock); }
EXPORT bool counts(uint32_t attempts, uint32_t scripts, uint32_t calls) {
    return installs == attempts && starts == scripts && releases == calls;
}
#ifdef BBC_TEST_FRAME
namespace { void (*frame_callback)(){}; }
EXPORT int32_t bbc_sdk_script_frame_v1(void (*fn)()) {
    if (!fn || reject || frame_callback) return -1;
    frame_callback=fn;
    return 0;
}
EXPORT void simulate_frame() { if (frame_callback) frame_callback(); }
#endif
