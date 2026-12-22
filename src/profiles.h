#pragma once
#include "runtime.h"
#include <array>
#include <optional>

namespace hook {
struct Profile {
    const char *name;
    uint32_t stamp, image_size, entry_point;
    uint32_t unlock, lock, frame, ped, script;
    std::array<uint8_t, 6> unlock_entry;
    std::array<uint8_t, 10> script_entry;
    const Entry *entries;
    size_t count;
    // Only profiles with verified original bytes can match a cleared PE entry point.
    std::optional<std::array<uint8_t, 14>> mapped_entry{};
};

const Profile &active_profile();
const Profile *known_profiles(size_t &count);
const Entry *lookup(const Profile &p, uint64_t id);
void select_profile(const Profile &p);
bool valid_profile(const Profile &p);
}
