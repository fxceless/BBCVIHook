#pragma once
#include "vice.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cstring>

namespace scripts {
// Only the loaded title image. A stale pointer, unmapped gap or a request
// crossing the end of the image must fail without touching outside memory.
inline bool title_read(const vice::Host &h,uintptr_t at,void *dst,size_t size) {
    if (!h.image || at<h.image || size>h.image_size || at-h.image>h.image_size-size ||
        size>UINTPTR_MAX-at) return false;
    SIZE_T copied{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),dst,size,&copied)
        && copied==size;
}
inline bool mission_state(const vice::Host &h,bool &active) {
    if (h.stamp!=0x6af783d4 || h.image_size!=0xb06d000) return false;
    // Local 1.0.2.1 setter and its one-byte story flag. Validate the exact
    // instructions before using the observed data location. Never call the setter.
    constexpr std::array<unsigned char,15> expected{
        56,13,82,176,250,5,116,6,136,13,74,176,250,5,195};
    std::array<unsigned char,15> actual{};
    unsigned char flag{};
    if (!title_read(h,h.image+0x3e95de0,actual.data(),actual.size()) || actual!=expected ||
        !title_read(h,h.image+0x9e40e38,&flag,1) || flag>1) return false;
    active=flag!=0;
    return true;
}
}
