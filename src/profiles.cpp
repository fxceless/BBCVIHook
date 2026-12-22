#include "profiles.h"
#include <algorithm>
#include <iterator>

namespace hook {
namespace {
constexpr Entry xbox_1021[] = {
#include "index.inc"
};
static_assert(std::size(xbox_1021) == 6829);

// Add a separately reviewed row and catalog for each supported title build.
// Launcher versions do not change these offsets. Never guess a nearest match.
constexpr Profile supported[] = {
    {"1.0.2.1", 0x6AF783D4, 0x0B06D000, 0x056A1EC8,
     0x04D9DAB0, 0x0AAD44E0, 0x0ABBEF44, 0x0AB56E38, 0x00A54D90,
     {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10},
     {0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x74, 0x24, 0x2C},
     xbox_1021, std::size(xbox_1021),
     std::array<uint8_t, 14>{0x48, 0x83, 0xEC, 0x28, 0xE8, 0x0B, 0x00, 0x00,
                             0x00, 0x48, 0x83, 0xC4, 0x28, 0xE9}},
};
const Profile *active = supported;
}

const Profile &active_profile() { return *active; }
const Profile *known_profiles(size_t &count) {
    count = std::size(supported);
    return supported;
}

bool valid_profile(const Profile &p) {
    auto fits = [&p](uint64_t start, uint64_t size) {
        return start >= 0x1000 && start + size <= p.image_size;
    };
    if (!p.name || !*p.name || !p.count || !p.entries ||
        !fits(p.entry_point, p.mapped_entry ? p.mapped_entry->size() : 1) ||
        !fits(p.unlock, p.unlock_entry.size()) || !fits(p.lock, 0x14) ||
        !fits(p.frame, 4) || !fits(p.ped, 8) || !fits(p.script, p.script_entry.size()))
        return false;
    uint64_t last = 0;
    for (size_t i = 0; i < p.count; ++i) {
        auto &e = p.entries[i];
        if (e.id <= last || !e.id_offset || !fits(e.rva, uint64_t(e.id_offset) + 8)) return false;
        last = e.id;
    }
    return true;
}

// Called once by the loader after matching the title, before scripts are loaded.
void select_profile(const Profile &p) { active = &p; }

const Entry *lookup(const Profile &p, uint64_t id) {
    const auto end = p.entries + p.count;
    const auto it = std::lower_bound(p.entries, end, id,
        [](const Entry &e, uint64_t key) { return e.id < key; });
    return it != end && it->id == id ? it : nullptr;
}
const Entry *lookup(uint64_t id) { return lookup(active_profile(), id); }
}
