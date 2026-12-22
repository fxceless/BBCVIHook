#pragma once
#include "bbcvi.h"
#include <cstring>
#include <initializer_list>

namespace bbcvi {
struct Ref16 {
    uint64_t lo, hi;
    explicit operator bool() const { return (lo | hi) != 0; }
};

inline uint64_t float_slot(float x) {
    uint32_t u;
    std::memcpy(&u, &x, sizeof u);
    return u;
}

struct Vec4 {
    float x, y, z, w;
    uint64_t word(unsigned i) const {
        return i ? float_slot(z) | (float_slot(w) << 32)
                 : float_slot(x) | (float_slot(y) << 32);
    }
};
static_assert(sizeof(Vec4) == 16);

template <class T>
inline T from_word(const BbcviResult &r) {
    T value;
    std::memcpy(&value, r.words, sizeof value);
    return value;
}

struct Natives {
    const BbcviApi *api;

    int32_t call(uint64_t id, std::initializer_list<uint64_t> args, BbcviResult *out = nullptr) const {
        return api->invoke(id, args.begin(), static_cast<uint32_t>(args.size()), 0, out);
    }

    int32_t scalar(uint64_t id, std::initializer_list<uint64_t> args, uint32_t &out) const {
        BbcviResult r{};
        const auto status = call(id, args, &r);
        out = static_cast<uint32_t>(r.words[0]);
        return status;
    }

    int32_t ref(uint64_t id, std::initializer_list<uint64_t> args, Ref16 &out) const {
        BbcviResult r{};
        const auto status = call(id, args, &r);
        out = {r.words[0], r.words[1]};
        return status;
    }

#include "methods.inc"

    // Short names retained for scripts built against 0.1.
    int32_t game_timer(uint32_t &ms) const { return scalar(BBCVI_GET_GAME_TIMER, {}, ms); }
    int32_t frame_count(uint32_t &frame) const { return scalar(BBCVI_GET_FRAME_COUNT, {}, frame); }
    int32_t unscaled_timer(uint32_t &ms) const { return scalar(BBCVI_GET_UNSCALED_GAME_TIMER, {}, ms); }
    int32_t game_seconds(uint32_t &s) const { return scalar(BBCVI_GET_GAME_TIMER_IN_SECONDS, {}, s); }
    int32_t player_ped(Ref16 &ped) const { return ref(BBCVI_PLAYER_PED_ID, {}, ped); }
    int32_t anim_dict_exists(uint32_t dict, uint32_t &yes) const {
        return scalar(BBCVI_DOES_ANIM_DICT_EXIST, {dict}, yes);
    }
    int32_t anim_dict_loaded(uint32_t dict, uint32_t &yes) const {
        return scalar(BBCVI_HAS_ANIM_DICT_LOADED, {dict}, yes);
    }
    int32_t ped_group(Ref16 ped, Ref16 &group) const {
        return ref(BBCVI_GET_PED_GROUP_INDEX, {ped.lo, ped.hi}, group);
    }
    int32_t in_group(Ref16 ped, Ref16 group, bool leader, uint32_t &yes) const {
        return scalar(BBCVI_IS_PED_IN_GROUP_OF, {ped.lo, ped.hi, group.lo, group.hi, leader}, yes);
    }
    int32_t separation(Ref16 group, float range) const {
        return call(BBCVI_SET_GROUP_SEPARATION_RANGE, {group.lo, group.hi, float_slot(range)});
    }
    int32_t formation(Ref16 group, uint32_t type) const {
        return call(BBCVI_SET_GROUP_FORMATION, {group.lo, group.hi, type});
    }
    int32_t add_member(Ref16 ped, Ref16 group) const {
        return call(BBCVI_SET_PED_AS_GROUP_MEMBER, {ped.lo, ped.hi, group.lo, group.hi});
    }
    int32_t never_leave(Ref16 ped, Ref16 group, bool enable) const {
        return call(BBCVI_SET_PED_NEVER_LEAVES_GROUP, {ped.lo, ped.hi, group.lo, group.hi, enable});
    }
    int32_t remove_member(Ref16 ped) const {
        return call(BBCVI_REMOVE_PED_FROM_GROUP, {ped.lo, ped.hi});
    }
    int32_t ped_flag(Ref16 ped, uint32_t flag, bool enable) const {
        return call(BBCVI_SET_PED_CONFIG_FLAG, {ped.lo, ped.hi, flag, enable});
    }
    int32_t seat(Ref16 ped, Ref16 vehicle, int32_t seat_index) const {
        return call(BBCVI_SET_PED_INTO_VEHICLE,
                    {ped.lo, ped.hi, vehicle.lo, vehicle.hi, static_cast<uint32_t>(seat_index)});
    }
    int32_t clear_secondary(Ref16 ped) const {
        return call(BBCVI_CLEAR_PED_SECONDARY_TASK, {ped.lo, ped.hi});
    }
    int32_t clear_tasks(Ref16 ped, bool a, bool b, bool c, bool d, bool e) const {
        return call(BBCVI_CLEAR_PED_TASKS, {ped.lo, ped.hi, a, b, c, d, e});
    }
    int32_t clear_immediately(Ref16 ped, bool a, bool b) const {
        return call(BBCVI_CLEAR_PED_TASKS_IMMEDIATELY, {ped.lo, ped.hi, a, b});
    }
};
}
