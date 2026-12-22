#pragma once
#include "profiles.h"

namespace hook::title {
const Profile *identify(uintptr_t image, const Profile *profiles, size_t count);
bool matches(uintptr_t image, const Entry &entry);
bool profile_matches(uintptr_t image);
bool bind(uintptr_t image);
Handler resolve(const Entry &entry);
bool eligible();
}
