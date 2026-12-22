#include "title.h"
#include <Windows.h>
#include <cstdio>
#include <vector>

extern "C" void bbc_mod_init(uintptr_t, uint32_t);
#ifdef BBC_TEST_FRAME
extern "C" void simulate_frame();
#endif
extern "C" void deny_hook();
extern "C" void simulate_unlock(uintptr_t);
extern "C" bool counts(uint32_t, uint32_t, uint32_t);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d\n", #x, __LINE__); return 1; } } while (0)

namespace hook::title {
static uint32_t ticks;
static uintptr_t image;
bool bind(uintptr_t base) { image = base; return true; }
bool eligible() { return true; }
Handler resolve(const Entry &entry) {
    if (entry.id != BBCVI_GET_GAME_TIMER) return nullptr;
    return [](Context *ctx) {
        ++ticks;
        ctx->result[0] = 99;
#ifdef BBC_TEST_FRAME
        simulate_frame();
#else
        simulate_unlock(image + active_profile().lock);
#endif
    };
}
}

int main(int argc, char **) {
    using namespace hook::title;
    const size_t frame_rva = hook::active_profile().frame;
    const size_t lock_rva = hook::active_profile().lock;
    // Sparse dummy data for the two fields that the production adapter reads.
    auto *p = static_cast<uint8_t *>(VirtualAlloc(nullptr, frame_rva + 4, MEM_RESERVE, PAGE_READWRITE));
    CHECK(p);
    auto *depth = static_cast<uint32_t *>(VirtualAlloc(p + lock_rva + 16, 4, MEM_COMMIT, PAGE_READWRITE));
    auto *frame = static_cast<uint32_t *>(VirtualAlloc(p + frame_rva, 4, MEM_COMMIT, PAGE_READWRITE));
    CHECK(depth && frame);
    const auto base = reinterpret_cast<uintptr_t>(p);
    const auto lock = base + lock_rva;
    if (argc > 1) deny_hook();
    bbc_mod_init(base, 23);
    bbc_mod_init(base, 23);
#ifdef BBC_TEST_FRAME
    if (argc > 1) {
        CHECK(counts(0,0,0));
        return 0;
    }
    CHECK(counts(0,1,0));
    *reinterpret_cast<uint32_t *>(lock + 16) = 3;
    for (uint32_t i=1;i<=1000;++i) {
        *reinterpret_cast<uint32_t *>(base+frame_rva)=i;
        simulate_frame();
        simulate_frame();
        CHECK(ticks==i);
    }
    CHECK(counts(0,1,0));
#else
    if (argc > 1) {
        CHECK(counts(1, 0, 0));
        return 0;
    }
    CHECK(counts(1, 1, 0));
    *reinterpret_cast<uint32_t *>(lock + 16) = 2;
    *reinterpret_cast<uint32_t *>(base + frame_rva) = 1;
    simulate_unlock(lock + 1);
    simulate_unlock(lock);
    CHECK(!ticks && counts(1, 1, 2));
    *reinterpret_cast<uint32_t *>(lock + 16) = 1;
    simulate_unlock(lock);
    simulate_unlock(lock);
    CHECK(ticks == 1 && counts(1, 1, 5));
    *reinterpret_cast<uint32_t *>(base + frame_rva) = 2;
    simulate_unlock(lock);
    CHECK(ticks == 2 && counts(1, 1, 7));
#endif
    CHECK(VirtualFree(p, 0, MEM_RELEASE));
}
