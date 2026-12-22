#pragma once
#include "stock.h"
namespace build1021 {
struct Site {uint32_t rva; uint8_t first[16];};
inline constexpr Site sites[]{
#include "title_checks.inc"
};
inline bool verifies(const vice::Host &h,uint32_t rva){
    for(auto &site:sites)if(site.rva==rva)return stock::matches(h,rva,site.first);
    return false;
}
inline bool image(const vice::Host &h){
    return verifies(h,0x3de1f10) && verifies(h,0x381a110) && verifies(h,0x205d410);
}
struct Name {const char *name;uint32_t rva;};
inline constexpr Name names[]{
    {"uilog.objective.set",0x44cd584},
    {"uilog.objective.clear",0x44bc7a0},
    {"uilog.hint.builder",0x44f2520},
    {"uilog.subtitle.add",0x27f76f0},
    {"uilog.subtitle.remove",0x27f7d40},
    {"uilog.subtitle.data",0xab83dc8},
    {"uilog.notice.tip_ctor",0x237ea50},
    {"uilog.notice.toast_ctor",0x5a7a130},
    {"uilog.prompt.lookup",0x29e8d30},
    {"uilog.prompt.set_text",0x508d30},
    {"text.label.lookup",0x37580d0},
    {"text.label.of",0xb85cf0},
    {"world.pool.peds",0xabb6918},
    {"world.pool.vehicles",0xabbe8c8},
    {"world.pool.objects",0xabbe2e8},
    {"world.pool.blips",0x7bc6828},
    {"entity.handle",0x2a6520},
    {"entity.ref",0x526e340},
    {"pickup.resolve",0x5897a00},
    {"item.definition",0x3338d40},
    {"item.lookup",0x2eb6ca0},
    {"inventory.local",0x2ede700},
    {"inventory.for_each",0x2eb7360},
    {"inventory.ready",0x129270},
    {"money.pay_credit",0x11fc930},
    {"money.pay_out",0x11fc840},
    {"shop.catalog",0xabb8e50},
    {"timecycle.vars",0xab7ed20},
    {"timecycle.manager",0xab468c0},
    {"timecycle.push",0x52a9890},
    {"script.call",0x3de1f10},
    {"ped.skeleton",0x4e258a0},
};
inline bool available(const vice::Host& h,uint32_t rva){
    if(rva<0x6000000)return verifies(h,rva);
    uint8_t flag{};
    return image(h) && rva<h.image_size && stock::sample(h.image,rva,flag);
}
}
