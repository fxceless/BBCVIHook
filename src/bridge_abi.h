#pragma once
#include <cstddef>
#include <cstdint>

// Windows x64 wire records. The SDK is only a test client of these tables.
namespace scripts {
constexpr uint16_t protocol_major=1, protocol_minor=10;
constexpr unsigned input_words=32, output_words=4;
constexpr unsigned log_capacity=512, line_capacity=2048, topic_limit=128, payload_limit=32768;
constexpr uint32_t defer_event=1, skip_sender=2;
using Level=int32_t;
constexpr Level info_level=2;
enum Status : int32_t { success=0, bad_request=1, unsupported=3, capacity=5, missing=6, unavailable=7, failure=8 };
struct View { const char *data; size_t len; };
struct Handle { uint32_t id,generation; };
struct PoseRecord {
    uint32_t size,bone,flags;
    float weight,rotation[4],position[3];
    int64_t ms;
    float scale[3];
};
struct PoseApi {
    uint32_t size,reserved;
    void* ctx;
    Status (*set_override)(void*,uint64_t,uint64_t,const PoseRecord*);
    Status (*clear_ped)(void*,uint64_t);
    Status (*clear_owner)(void*,uint64_t);
    int32_t (*is_hook_active)(void*);
};
static_assert(sizeof(PoseRecord)==72 && offsetof(PoseRecord,scale)==56 && sizeof(PoseApi)==48);
struct Packet {
    uint32_t size,arg_count,return_count,flags;
    uint64_t args[input_words],returns[output_words];
};
struct Target { uint32_t size,timestamp; uint64_t start,span; View build; };
struct Description { uint32_t size; uint16_t abi_major,abi_minor; View metadata[3]; };

using Shape=void(*)(void*,float,float,float,float,float,float,float,float,float);
struct Canvas {
    uint32_t size;
    void *ctx;
    float viewport_width,viewport_height;
    Shape draw_rect;
    void (*draw_rect_outline)(void*,float,float,float,float,float,float,float,float,float,float);
    Shape draw_line;
    void (*draw_text)(void*,float,float,View,float,float,float,float,float,int32_t);
    void (*measure_text)(void*,View,float,float*,float*);
    void (*draw_text_px)(void*,float,float,View,float,int32_t,float,float,float,float,int32_t);
    void (*measure_text_px)(void*,View,float,int32_t,float*,float*);
    void (*gradient)(void*,float,float,float,float,float,float,float,float,float,float,float,float,int32_t);
    void (*push)(void*,float,float,float,float);
    void (*pop)(void*);
    uint32_t (*create)(void*,uint32_t,uint32_t);
    int32_t (*update)(void*,uint32_t,const uint8_t*,size_t,uint32_t);
    int32_t (*draw)(void*,uint32_t,float,float,float,float,float,float,float,float);
    void (*destroy)(void*,uint32_t);
};
using OnUpdate=void(*)(void*,double);
using OnEvent=void(*)(void*,View,View);
using OnScript=void(*)(void*);
using OnDraw=void(*)(void*,const Canvas*);
using OnKey=void(*)(void*,uint32_t,int32_t,uint32_t);
using OnLog=void(*)(void*,uint64_t,Level,View);
using OnPanel=void(*)(void*);
template<class Fn> using Subscribe=Status(*)(void*,Fn,void*,Handle*);
using Cancel=Status(*)(void*,Handle);
using Attach=Status(*)(void*,const void*,Handle*);
struct Api {
    uint32_t size;
    uint16_t abi_major,abi_minor;
    void *ctx;
    void (*log)(void*,Level,View);
    Subscribe<OnUpdate> register_tick;
    Cancel unregister_tick;
    Status (*query_capability)(void*,View,int32_t*);
    Status (*register_ui)(void*,View,OnPanel,void*,Handle*);
    Cancel unregister_ui;
    Status (*invoke_native)(void*,uint64_t,Packet*);
    Status (*invoke_interface)(void*,uint32_t,uint32_t,Packet*);
    Status (*resolve_native_name)(void*,View,uint64_t*);
    Status (*is_menu_open)(void*,int32_t*);
    Status (*target_image)(void*,Target*);
    Status (*subscribe_event)(void*,View,OnEvent,void*,Handle*);
    Cancel unsubscribe_event;
    Status (*emit_event)(void*,View,View,uint32_t);
    Subscribe<OnScript> register_script;
    Cancel unregister_script;
    Status (*script_wait)(void*,double);
    Subscribe<OnDraw> register_hud;
    Cancel unregister_hud;
    Subscribe<OnKey> register_key;
    Cancel unregister_key;
    Attach register_pause_entry;
    Cancel unregister_pause_entry;
    Status (*set_pause_page_active)(void*,Handle,int32_t);
    Cancel return_to_pause_entry;
    Attach register_hook;
    Cancel unregister_hook;
    Status (*read_log)(void*,uint64_t,OnLog,void*,uint64_t*);
};
using Start=Status(*)(const Api*,Description*);
static_assert(sizeof(Api)==240 && sizeof(Canvas)==136 && sizeof(Description)==56);
static_assert(sizeof(Packet)==304 && sizeof(Target)==40 && sizeof(Handle)==8);
}
