#pragma once
#include "runtime.h"

namespace hook::asi {
void discover(const std::filesystem::path &path);
void dispatch(const BbcviApi *api, uint64_t now);
bool running();
bool plugin_native();
void schedule(void *module, void (*entry)());
void load_bridge(const std::filesystem::path &, const BbcviApi *, uintptr_t, uint32_t);
void begin_frame();
void finish_frame();
using Cost=void(*)(const char *,float);
extern Cost record_time;
}
