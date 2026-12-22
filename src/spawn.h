#pragma once
#include "vice.h"

namespace vice {
enum class Kind { object, person, vehicle };
struct Request {
    uint64_t id, type;
    uint32_t count;
    uint64_t args[14];
};
Request request(Kind kind, uint64_t model, Position pos, float yaw);
Request object_request(uint64_t model, Position pos, bool dynamic);
bool enqueue_object(uint64_t model, Position pos, bool dynamic);
enum class Grant { weapon, quantity, deferred };
Request inventory_request(Grant mode,Entity ped,uint32_t key,int count,int fit=2);
bool enqueue_item(Entity ped,uint32_t key,int count,int fit);
bool inventory_feature(bool writes);
uint32_t find_token(uintptr_t program, uint64_t type);
bool check_helpers(uintptr_t base, uint32_t stamp, uint32_t size);
struct Ticket {
    uintptr_t heap;
    uint64_t type;
    uint64_t storage[4];
    bool abandoned;
};
bool completed(const Ticket &ticket, Entity &result);
}
