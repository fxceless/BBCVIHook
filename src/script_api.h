#pragma once
#include "vice.h"
#include "bridge_abi.h"
#include <filesystem>
#include <string>
#include <string_view>

struct lua_State;
namespace scripts {
void account_native_delay(lua_State *,uint64_t started,const char *operation);
void offer_pose(void*);
int pose_change(unsigned op,uintptr_t ped,uint64_t owner,unsigned channel,const PoseRecord* rows=nullptr,unsigned n=0);
uintptr_t ped_pointer(vice::Entity);
bool pose_ready();
bool phone_cue(uint32_t cue,lua_State *vm);
namespace fs = std::filesystem;
extern fs::path root;
uint64_t resolve(std::string_view name);
Status game_service(uint64_t id,Packet &call);
uint64_t resolve_profile_name(std::string_view name);
uint64_t resolve_interface(uint32_t type,uint32_t slot);
void load_interfaces(const fs::path &directory);
void log(const std::string &line);
int listener_count(const std::string &name);
int subscriber_count(const std::string &name);
bool queue_native(const char *,const char *);
int native_subscribers(const std::string &topic);
void native_event(const std::string &topic,const std::string &payload);
void reset_pending_events();
void reload_luau();
void reset_client_tiles();
bool retained_panel(int id);
void bind_pause(Api &a);
void poll_pause();
void forget_pause(void *);
bool page_active(void *owner=nullptr);
bool native_routes_available();
void bind_routes(Api &);
void seal_routes();
void forget_routes(void *);
int emit(std::string name, std::string payload);
void draw_hud(OnDraw callback,void *user,void *owner);
void initialize_luau();
void tick_luau(double dt);
void receive(const std::string &name, const std::string &payload);
void load_parts(const fs::path &directory);
bool catalog_feature(const char *);
void register_hosts(const fs::path &directory);
bool key_down(unsigned key);
bool key_pressed(unsigned key);
bool script_key(unsigned key);
void bind_input(const fs::path &directory);
}
