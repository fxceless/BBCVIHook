#pragma once
#include "bbcvi.h"
#include <cstddef>
#include <filesystem>

namespace hook {
struct Entry {
    uint64_t id;
    uint32_t rva, id_offset;
};

struct alignas(32) Context {
    uint64_t *args;
    uint64_t *result;
    int32_t count;
    uint32_t reserved[59];
};
static_assert(offsetof(Context, result) == 8 && offsetof(Context, count) == 16);

using Handler = void (*)(Context *);
struct Host {
    void (*write)(const uint8_t *, size_t);
    BbcviSwitch add_switch;
    BbcviChoice add_choice;
    BbcviLabel label;
    Handler (*resolve)(const Entry &);
    bool (*eligible)();
};

const Entry *lookup(uint64_t id);
void log(const char *message);
void connect(Host host);
void load(const std::filesystem::path &directory, uintptr_t image = 0, uint32_t tls_index = UINT32_MAX);
void pump(uint32_t frame, uint64_t now);
}
