#include <Windows.h>
#include <filesystem>
#include <cstdio>
#include <thread>
#include <string>
#include "bbcvi_asi.h"

extern "C" void open_test(const wchar_t *);
extern "C" void advance_test(uint32_t, uint64_t);
extern "C" bool check_test(uint32_t, uint32_t, uint32_t);
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d\n", #x, __LINE__); return 1; } } while (0)

int wmain(int argc, wchar_t **argv) {
    namespace fs = std::filesystem;
    CHECK(argc == 3);
    const auto dir = fs::absolute(argv[0]).parent_path() /
        (std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(dir));
    fs::copy_file(argv[1], dir / "ClockASI.asi");
    fs::copy_file(argv[2], dir / "Registered.ASI");
    open_test(dir.c_str());
    CHECK(!bbcviGetApi() && nativeLastError() == BBCVI_OUTSIDE_TICK && !nativeCall());
    CHECK(!IsThreadAFiber());
    advance_test(1, 10);
    advance_test(1, 15);
    CHECK(check_test(2, 0, 0) && !IsThreadAFiber());
    std::thread([] { advance_test(2, 20); }).join();
    CHECK(check_test(4, 0, 0));
    auto *caller = ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    CHECK(caller);
    advance_test(3, 269);
    CHECK(check_test(5, 0, 0) && GetCurrentFiber() == caller);
    advance_test(4, 270);
    CHECK(check_test(7, 1, 0) && GetCurrentFiber() == caller);
    CHECK(ConvertFiberToThread());
    for (uint32_t i = 5; i <= 100010; ++i) {
        advance_test(i, i * 16ULL + 300);
        advance_test(i, i * 16ULL + 301);
    }
    CHECK(!IsThreadAFiber() && check_test(100003, 1, 1));
}
