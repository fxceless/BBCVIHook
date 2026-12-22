#include "runtime.h"
#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <thread>
namespace fs = std::filesystem;

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed %s at %d\n", #x, __LINE__); std::exit(1); } } while (0)

namespace {
std::vector<std::string> lines;
uint32_t timers;
bool eligible;
void (*toggle)(bool);
void write_log(const uint8_t *line, size_t len) {
    lines.emplace_back(reinterpret_cast<const char *>(line), len);
    std::puts(lines.back().c_str());
}
size_t count(const char *part) {
    return static_cast<size_t>(std::count_if(lines.begin(), lines.end(), [part](const auto &line) {
        return line.find(part) != std::string::npos;
    }));
}
void add_switch(const char *, const char *key, const char *, const char *,
                bool (*get)(), void (*set)(bool)) {
    CHECK(std::string(key) == "example.frameclock.enabled" && get());
    toggle = set;
}
void timer(hook::Context *ctx) {
    CHECK(!ctx->count && ctx->args && !ctx->args[0]);
    CHECK(ctx->result && !ctx->result[0] && !ctx->reserved[0]);
    ++timers;
    hook::pump(77, 999); // nested release must not re-enter the scheduler
    ctx->result[0] = 4321;
}
void group(hook::Context *ctx) {
    CHECK(ctx->count == 2 && ctx->args[0] == 123 && ctx->args[1] == 456);
    ctx->result[0] = ctx->args[1];
    ctx->result[1] = ctx->args[0];
}
void raw(hook::Context *ctx) {
    CHECK(ctx->count == 1 && ctx->args[1] == 0);
    ctx->result[0] = ctx->args[0];
}
void restore(hook::Context *ctx) {
    CHECK(ctx->count==2 && ctx->args[0] && ctx->args[1]);
    *reinterpret_cast<uint32_t*>(ctx->args[0])=17;
    *reinterpret_cast<uint32_t*>(ctx->args[1])=23;
    ctx->result[0]=1;
}
hook::Handler resolve(const hook::Entry &entry) {
    switch (entry.id) {
        case BBCVI_GET_GAME_TIMER: return timer;
        case 0x32F9620FEFF5CD24ULL: return restore;
        case BBCVI_GET_PED_GROUP_INDEX: return group;
        case 0x73E518F7444ED924ULL: return raw;
        default: return nullptr;
    }
}
}

int wmain(int argc, wchar_t **argv) {
    const auto dir = fs::absolute(argv[0]).parent_path() /
        (std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    CHECK(fs::create_directory(dir));
    for (int i = 1; i < argc; ++i) fs::copy_file(argv[i], dir / fs::path(argv[i]).filename());
    if (argc > 2) fs::copy_file(argv[1], dir / "ZDuplicate.dll");
    hook::connect({write_log, add_switch, nullptr, nullptr, resolve, [] { return eligible; }});
    hook::load(dir);
    hook::pump(1, 90);
    eligible = true;
    hook::pump(0, 95);
    CHECK(!timers);
    hook::pump(1, 100);
    hook::pump(1, 150);
    CHECK(timers == 1);
    if (argc == 2) {
        CHECK(count("RustClock using the game timer directly") == 1);
        CHECK(count("RustClock got 4321 ms") == 1);
        hook::pump(2, 200);
        CHECK(timers == 1);
        return 0;
    }
    CHECK(count("Duplicate id") == 1 && count("Incompatible plugin descriptor") == 1);
    CHECK(count("Probe passed") == 1 && count("Probe failed") == 0);
    if (argc == 5) {
        CHECK(count("RustClock read FrameClock ABI 1") == 1 && count("RustClock got 4321 ms") == 1);
    }
    const auto outside = reinterpret_cast<int32_t (*)()>(GetProcAddress(GetModuleHandleW(L"Probe.dll"), "outside"));
    CHECK(outside && outside() == BBCVI_OUTSIDE_TICK);
    std::thread([outside] { CHECK(outside() == BBCVI_OUTSIDE_TICK); }).join();
    hook::pump(2, 199);
    CHECK(timers == 2 && count("Probe passed") == 1 && toggle);
    toggle(false);
    hook::pump(3, 200);
    CHECK(timers == 2 && count("Probe passed") == 2 && count("Stopped test.probe") == 1);
    toggle(true);
    hook::pump(4, 449);
    CHECK(timers == 2);
    hook::pump(5, 450);
    CHECK(timers == 3 && count("Probe passed") == 2 && count("FrameClock active") == 2);
}
