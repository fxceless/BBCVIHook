#include "title.h"
#include <Windows.h>
#include <cstdio>
#include <cstring>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d, error %lu\n", #x, __LINE__, GetLastError()); return 1; } } while (0)

int wmain(int argc, wchar_t **argv) {
    using namespace hook;
    CHECK(!title::bind(0) && !title::bind(UINTPTR_MAX));
    CHECK(!title::bind(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
    CHECK(!lookup(0) && !lookup(UINT64_MAX));
#define BBCVI_NATIVE(name, hash, slots) CHECK(lookup(hash));
#include "natives.def"
#undef BBCVI_NATIVE
    if (argc == 1) return 0;

    // Map the PE as a resource only. No imports, title code or entry point run.
    HMODULE module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    CHECK(module);
    const uintptr_t base = reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3);
    CHECK(title::profile_matches(base));
    CHECK(!title::bind(base)); // Resource pages cannot be executed.
    static constexpr Entry index[] = {
#include "index.inc"
    };
    for (auto &entry : index) {
        const auto *found = lookup(entry.id);
        CHECK(found && found->rva == entry.rva);
        CHECK(title::matches(base, *found));
    }
    auto bad = index[0];
    bad.id ^= 1;
    CHECK(!title::matches(base, bad));
    // Reproduce the VODKA header in private, non-executable memory. Copy the
    // identity fields from the real title, leaving the resource mapping intact.
    const auto &p = active_profile();
    CHECK(p.mapped_entry);
    auto *copy = static_cast<uint8_t *>(VirtualAlloc(nullptr, p.image_size,
        MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    CHECK(copy);
    const auto mapped = reinterpret_cast<uintptr_t>(copy);
    auto copy_region = [&](uint32_t rva, size_t size) {
        std::memcpy(copy + rva, reinterpret_cast<const void *>(base + rva), size);
    };
    copy_region(0, 4096);
    copy_region(p.entry_point, p.mapped_entry->size());
    copy_region(p.script, p.script_entry.size());
    for (auto id : {BBCVI_GET_FRAME_COUNT, BBCVI_PLAYER_PED_ID}) {
        const auto *entry = lookup(id);
        CHECK(entry);
        copy_region(entry->rva + entry->id_offset, sizeof(entry->id));
    }
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(copy);
    auto *nt = reinterpret_cast<IMAGE_NT_HEADERS64 *>(copy + dos->e_lfanew);
    CHECK(nt->OptionalHeader.AddressOfEntryPoint == p.entry_point);
    nt->OptionalHeader.AddressOfEntryPoint = 0;
    CHECK(title::profile_matches(mapped));
    CHECK(!title::bind(mapped));
    copy[p.entry_point + p.mapped_entry->size() - 1] ^= 1;
    CHECK(!title::profile_matches(mapped));
    copy[p.entry_point + p.mapped_entry->size() - 1] ^= 1;
    nt->OptionalHeader.AddressOfEntryPoint = p.entry_point + 1;
    CHECK(!title::profile_matches(mapped));
    CHECK(VirtualFree(copy, 0, MEM_RELEASE));
    CHECK(FreeLibrary(module));
    std::puts("Verified VODKA cleared entry, corrupted signature and wrong entry cases");
    std::puts("All 6829 handlers verified in the local image");
}
