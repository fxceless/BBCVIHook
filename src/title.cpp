#include "title.h"
#include <Windows.h>
#include <cstring>

namespace hook::title {
namespace {
uintptr_t base = 0;

// All addresses belong to the single title image supplied by the BBC loader.
bool accessible(uintptr_t address, size_t size, bool executable = false) {
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<void *>(address), &info, sizeof info) ||
        info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    constexpr DWORD code = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr DWORD data = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY;
    if (!(info.Protect & (executable ? code : code | data))) return false;
    return size <= info.RegionSize - (address - reinterpret_cast<uintptr_t>(info.BaseAddress));
}
}

bool matches(uintptr_t image, const Entry &entry) {
    const auto field = image + entry.rva + entry.id_offset;
    if (!accessible(field, sizeof(entry.id))) return false;
    uint64_t actual;
    std::memcpy(&actual, reinterpret_cast<const void *>(field), sizeof actual);
    return actual == entry.id;
}

const Profile *identify(uintptr_t image, const Profile *profiles, size_t count) {
    if (image < 0x10000 || image > UINTPTR_MAX - UINT32_MAX ||
        !accessible(image, sizeof(IMAGE_DOS_HEADER))) return nullptr;
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(image);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 64 || dos->e_lfanew > 4096 ||
        !accessible(image + dos->e_lfanew, sizeof(IMAGE_NT_HEADERS64))) return nullptr;
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(image + dos->e_lfanew);
    const auto &opt = nt->OptionalHeader;
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        opt.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return nullptr;

    const Profile *found = nullptr;
    for (size_t i = 0; i < count; ++i) {
        const auto &p = profiles[i];
        if (nt->FileHeader.TimeDateStamp != p.stamp || opt.SizeOfImage != p.image_size ||
            !valid_profile(p)) continue;
        // VODKA clears the PE entry RVA. The BBC loader restores the original
        // entry bytes before calling mod init, so we can still verify this build.
        if (opt.AddressOfEntryPoint != p.entry_point) {
            if (opt.AddressOfEntryPoint != 0 || !p.mapped_entry ||
                !accessible(image + p.entry_point, p.mapped_entry->size()) ||
                std::memcmp(reinterpret_cast<const void *>(image + p.entry_point),
                            p.mapped_entry->data(), p.mapped_entry->size())) continue;
        }
        if (!accessible(image + p.script, p.script_entry.size()) ||
            std::memcmp(reinterpret_cast<void *>(image + p.script), p.script_entry.data(), p.script_entry.size()) ||
            !accessible(image + p.unlock, p.unlock_entry.size()) ||
            !accessible(image + p.lock, 0x14) || !accessible(image + p.frame, 4) ||
            !accessible(image + p.ped, 8)) continue;
        // Existing BBC mods may detour timer entries. Their embedded ids remain intact.
        const auto *frame = lookup(p, BBCVI_GET_FRAME_COUNT);
        const auto *player = lookup(p, BBCVI_PLAYER_PED_ID);
        if (!frame || !player || !matches(image, *frame) || !matches(image, *player)) continue;
        if (found) return nullptr; // Ambiguous profiles must fail closed.
        found = &p;
    }
    return found;
}

static const Profile *identify_known(uintptr_t image) {
    size_t count;
    const Profile *rows = known_profiles(count);
    return identify(image, rows, count);
}

bool profile_matches(uintptr_t image) { return identify_known(image) != nullptr; }

bool bind(uintptr_t image) {
    const Profile *p = identify_known(image);
    if (!p || !accessible(image + p->script, p->script_entry.size(), true) ||
        !accessible(image + p->unlock, p->unlock_entry.size(), true)) return false;
    select_profile(*p);
    base = image;
    return true;
}

Handler resolve(const Entry &entry) {
    if (!base) return nullptr;
    const uintptr_t address = base + entry.rva;
    if (!accessible(address, 1, true) || !matches(base, entry)) return nullptr;
    // Always call the public wrapper entry, preserving other mods' detours.
    return reinterpret_cast<Handler>(address);
}

bool eligible() {
    if (*reinterpret_cast<volatile uintptr_t *>(base + active_profile().ped) < 0x10000) return false;
    const auto current = reinterpret_cast<uintptr_t (*)()>(base + active_profile().script);
    return current() >= 0x10000;
}
}
