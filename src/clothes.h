#pragma once
#include "script_api.h"
#include "stock.h"
namespace clothes {
enum Operation:uint64_t {
    wardrobe_add_item=0x5649534557524441ull,
    wardrobe_grant=0x5649534557475254ull,
    wardrobe_grant_v=0x5649534557475256ull,
    wardrobe_slot_of=0x5649534557534c54ull,
    item_info_preload=0x5649534549505245ull,
    item_set_name=0x56495345494e414dull,
    item_set_add_like=0x564953455341444cull,
    item_set_add_section=0x5649534553414453ull,
    item_set_add_to_node=0x564953455341544eull,
    store_kit_loaded=0x56495345534b4954ull,
};
inline bool known(uint64_t id){
    switch(id){
        case wardrobe_add_item:
        case wardrobe_grant:
        case wardrobe_grant_v:
        case wardrobe_slot_of:
        case item_info_preload:
        case item_set_name:
        case item_set_add_like:
        case item_set_add_section:
        case item_set_add_to_node:
        case store_kit_loaded:
            return true;
        default:return false;
    }
}
uintptr_t inventory(vice::Entity ped);
scripts::Status service(uint64_t,scripts::Packet&);
void tick();
void reset();
}
