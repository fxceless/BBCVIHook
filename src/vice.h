#pragma once
#include "bbcvi.h"

// Private, versioned handoff to the optional compatibility DLL. No imports
// from any other mod loader. Lifetime is the same as the BBC host.
namespace vice {
using Entry = void (*)();
struct Host {
    uint32_t size;
    const BbcviApi *api;
    void (*schedule)(void *, Entry);
    void (*wait)(uint32_t);
    void (*begin)(uint64_t);
    void (*push)(uint64_t);
    const uint64_t *(*call)();
    const BbcviApi *(*current)();
    uintptr_t image;
    uint32_t image_size, stamp, tls_index, native_count;
    bool (*plugin_native)();
};
using Bind = bool (*)(const Host *, const wchar_t *);
using Frame = void (*)();
extern Host host;
void collect_spawns();
void refresh_wheel(bool reset);
bool wheel_feature();
void poll_input();
void plugin_frame_costs();
void charge_callback(const void *,int64_t);
void init_settings(const wchar_t *);
void clear_clients();
void begin_lifecycle();
void end_lifecycle();
bool script_thread();
bool menu_open();
bool hook_input(int,bool);
void forget_input(void *);
void forget_registry(void *);
bool in_menu_callback();
uint32_t owned_input();
bool suppressed(const void *);
void collect_tags();
void update_audio();
void forget_events(void *);
bool in_event();
void paint_frame();
bool phone_layer(bool open,float x,float y,float w,float h);
void gradient(float,float,float,float,uint32_t,uint32_t,int);
void image_tint(int,float,float,float,float,uint32_t);
void clip(float,float,float,float);
void pop_clip();
uint32_t canvas_new(void*,uint32_t,uint32_t);
int canvas_update(void*,uint32_t,const uint8_t*,size_t,uint32_t);
int canvas_draw(void*,uint32_t,float,float,float,float,uint32_t);
void canvas_delete(void*,uint32_t);
void block_controls();
#pragma pack(push, 1)
struct Position { float x, y, z, w; };
struct Entity { uint64_t low, high; };
#pragma pack(pop)
static_assert(sizeof(Position) == 16 && sizeof(Entity) == 16);
}
