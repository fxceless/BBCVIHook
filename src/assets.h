#pragma once
#include <cstdint>
namespace packages {
void release_assets();
void connect_reader();
bool readerAvailable();
using Source=int(*)(const char*,uint64_t,uint32_t,void*,uint32_t);
}
