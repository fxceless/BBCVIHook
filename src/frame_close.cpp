// The BBC loader initializes DLLs alphabetically before title startup. This
// last registration step lets legacy BBC plugins keep their release callbacks
// while the game retains both original synchronization functions.
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace {
using Release=void(*)(uintptr_t);
using Register=bool(*)(Release);
using Write=void(*)(const uint8_t *,size_t);
constexpr std::array<uint8_t,8> acquire{0x41,0x57,0x41,0x56,0x56,0x57,0x55,0x53};
constexpr std::array<uint8_t,6> release{0x48,0x8b,0x01,0xff,0x49,0x10};
constexpr std::array<uint8_t,10> tail{0x75,0x2a,0x49,0xb8,0,0,0,0,0xff,0xff};
constexpr std::array<uint8_t,6> indirect{0xff,0x25,0,0,0,0};
enum class State { original,legacy,other };
State classify(const uint8_t *enter,const uint8_t *leave) {
    if (std::memcmp(enter,acquire.data(),acquire.size()) ||
        std::memcmp(leave+release.size(),tail.data(),tail.size())) return State::other;
    if (!std::memcmp(leave,release.data(),release.size())) return State::original;
    return (leave[0]==0xe9 && (leave[5]==0x90 || leave[5]==0xcc)) ? State::legacy : State::other;
}
bool adopt(uint8_t *entry,Release chain,Register subscribe) {
    if (!chain || !subscribe) return false;
    std::array<uint8_t,6> save{};
    std::memcpy(save.data(),entry,save.size());
    DWORD old{};
    if (!VirtualProtect(entry,save.size(),PAGE_EXECUTE_READWRITE,&old)) return false;
    std::memcpy(entry,release.data(),release.size());
    const bool ok=FlushInstructionCache(GetCurrentProcess(),entry,release.size()) && subscribe(chain);
    if (!ok) {
        std::memcpy(entry,save.data(),save.size());
        FlushInstructionCache(GetCurrentProcess(),entry,save.size());
    }
    DWORD ignored{};
    VirtualProtect(entry,save.size(),old,&ignored);
    return ok;
}
#ifndef BBC_CLOSE_TEST
std::atomic_flag ran=ATOMIC_FLAG_INIT;
bool executable(uintptr_t p,size_t n) {
    MEMORY_BASIC_INFORMATION page{};
    return VirtualQuery(reinterpret_cast<void*>(p),&page,sizeof page) && page.State==MEM_COMMIT &&
        !(page.Protect&PAGE_GUARD) && (page.Protect&(PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)) &&
        n<=page.RegionSize-(p-reinterpret_cast<uintptr_t>(page.BaseAddress));
}
Release registered_chain(const uint8_t *entry) {
    int32_t distance{};
    std::memcpy(&distance,entry+1,sizeof distance);
    const uintptr_t relay=reinterpret_cast<uintptr_t>(entry)+5+static_cast<intptr_t>(distance);
    if (!executable(relay,14) || std::memcmp(reinterpret_cast<void *>(relay),indirect.data(),indirect.size())) return nullptr;
    uintptr_t callback{};
    std::memcpy(&callback,reinterpret_cast<void *>(relay+6),sizeof callback);
    HMODULE member{};
    if (!executable(callback,1) || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(callback),&member)
        || !GetProcAddress(member,"bbc_mod_init")) return nullptr;
    return reinterpret_cast<Release>(relay);
}
#endif
}
#ifndef BBC_CLOSE_TEST
extern "C" __declspec(dllexport) void bbc_mod_init(uintptr_t image,uint32_t) {
    auto bbc=GetModuleHandleW(L"bbc_mods.dll"),hook=GetModuleHandleW(L"BBCVIHook.dll");
    if (!image || !bbc || !hook || ran.test_and_set()) return;
    auto claim=reinterpret_cast<bool(*)(uintptr_t)>(GetProcAddress(hook,"bbc_frame_close_v1"));
    auto bind=reinterpret_cast<Register>(GetProcAddress(bbc,"bbc_sdk_frame_release_v1"));
    auto out=reinterpret_cast<Write>(GetProcAddress(bbc,"bbc_sdk_log"));
    if (!claim || !bind || !out || !claim(image)) return;
    const auto log=[&](std::string_view s){out(reinterpret_cast<const uint8_t*>(s.data()),s.size());};
    auto *enter=reinterpret_cast<const uint8_t*>(image+0x4b40);
    auto *leave=reinterpret_cast<uint8_t*>(image+0x4d9dab0);
    if (!executable(image+0x4b40,8) || !executable(image+0x4d9dab0,16)) return;
    const auto status=classify(enter,leave);
    if (status==State::original) {log("[BBCVIHook] Both native mutex entries verified at startup");return;}
    if (status==State::legacy && adopt(leave,registered_chain(leave),bind) &&
        classify(enter,leave)==State::original) {
        log("[BBCVIHook] Legacy BBC release callbacks moved to script frames, both native mutex entries verified");
        return;
    }
    log("[BBCVIHook] Unrecognized mutex conflict, legacy callbacks left in place");
}
#else
namespace {
Release adopted;
int called;
void client(uintptr_t n){called+=static_cast<int>(n);}
bool accept(Release fn){adopted=fn;return true;}
bool deny(Release){return false;}
}
int main() {
    auto *memory=static_cast<uint8_t*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    if (!memory) return 1;
    std::memcpy(memory,release.data(),6);
    std::memcpy(memory+6,tail.data(),10);
    auto enter=acquire;
    if (classify(enter.data(),memory)!=State::original) return 2;
    memory[0]=0xe9;memory[5]=0x90;
    if (classify(enter.data(),memory)!=State::legacy) return 3;
    enter[0]=0;
    if (classify(enter.data(),memory)!=State::other) return 4;
    if (adopt(memory,client,deny) || memory[0]!=0xe9 || memory[5]!=0x90) return 5;
    if (!adopt(memory,client,accept) || !adopted || classify(acquire.data(),memory)!=State::original) return 6;
    for (int n=0;n<100000;++n) adopted(1);
    if (!VirtualFree(memory,0,MEM_RELEASE) || called!=100000) return 7;
}
#endif
