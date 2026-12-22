#include "third_party/vise.h"
#include <cmath>
#include <string_view>

namespace {
using View=vise_str_view_t;
const vise_host_api_v1 *api;
template<size_t N> View text(const char (&s)[N]) {return {s,N-1};}
void say(View line) {api->log(api->ctx,VISE_LOG_INFO,line);}
void event(void *,View,View) {say(text("unexpected callback"));}
void line(void *user,uint64_t,vise_log_level_t,View v) {
    if (std::string_view(v.data,v.len)=="history probe") *static_cast<bool *>(user)=true;
}
void fiber(void *) {
    if (api->script_wait(api->ctx,-1)!=VISE_ERR_INVALID_ARG) return;
    if (api->script_wait(api->ctx,0)==VISE_OK) say(text("fiber resumed"));
}
void tick(void *,double dt) {
    static bool first=true;
    if (!first) return;
    first=false;
    vise_native_ctx_v1 packet{};
    packet.size=sizeof(packet);
    uint64_t id{};
    if (api->resolve_native_name(api->ctx,text("MISC::GET_FRAME_COUNT"),&id) ||
        api->invoke_native(api->ctx,id,&packet) || packet.return_count!=1 || packet.returns[0]!=1) return;
    if (api->invoke_interface(api->ctx,0x1234,0,&packet)!=VISE_OK || packet.returns[0]!=1 ||
        api->invoke_interface(api->ctx,0x1234,7,&packet)!=VISE_ERR_NOT_FOUND || packet.return_count ||
        api->invoke_interface(api->ctx,0,0,&packet)!=VISE_ERR_INVALID_ARG) return;
    if (std::isfinite(dt) && dt>=0 && dt<60 &&
        api->emit_event(api->ctx,text("self"),{},VISE_EVENT_EMIT_EXCLUDE_SELF)==VISE_OK)
        say(text("timed tick passed"));
}
void hud(void *,const vise_draw_api_v1 *draw) {
    static bool first=true;
    if (!first || draw->size<offsetof(vise_draw_api_v1,draw_rect_gradient)) return;
    first=false;
    float height{};
    draw->measure_text_px(draw->ctx,text("probe"),18,0,nullptr,&height);
    if (draw->size<sizeof(*draw)) return;
    auto c=draw->ctx;
    uint8_t src[4]{1,2,3,255};
    auto img=draw->create_canvas(c,1,1);
    if (!img || !draw->update_canvas(c,img,src,4,4)) return;
    draw->push_clip_rect(c,0,0,12,12);
    draw->draw_rect_gradient(c,0,0,20,20,1,0,0,1,0,0,1,1,VISE_GRADIENT_VERTICAL);
    if (!draw->draw_canvas(c,img,2,2,10,10,1,1,1,1)) return;
    draw->pop_clip_rect(c);
    draw->destroy_canvas(c,img);
    if (draw->viewport_width>0 && height==18) say(text("hud passed"));
}
void panel(void *) {
    int32_t open=0;
    if (api->is_menu_open(api->ctx,&open)==VISE_OK && open) say(text("owner panel drew"));
}
void key(void *,uint32_t,int32_t,uint32_t) {}
int32_t choose(void*,vise_handle_t entry) {
    return api->set_pause_page_active(api->ctx,entry,1)==VISE_OK;
}
int32_t command(void*,vise_handle_t h,const vise_pause_command_v1 *cmd) {
    if (cmd->kind==VISE_PAUSE_CMD_ACCEPT && api->return_to_pause_entry(api->ctx,h)==VISE_OK)
        say(text("pause page accepted"));
    return 1;
}
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1 *host,vise_plugin_info_v1 *info) {
    if (!vise_host_compatible(host)) return VISE_ERR_ABI_MISMATCH;
    api=host;
    *info={sizeof(*info),VISE_ABI_MAJOR,VISE_ABI_MINOR,text("current"),{},{}};
    auto c=api->ctx;
    vise_handle_t h{};
    if (api->subscribe_event(c,text("self"),event,nullptr,&h)) return VISE_ERR_INTERNAL;
    if (api->register_tick(c,tick,nullptr,&h) || api->register_hud(c,hud,nullptr,&h) ||
        api->register_key(c,key,nullptr,&h) || api->unregister_key(c,h) ||
        api->unregister_key(c,h)!=VISE_ERR_NOT_FOUND || api->register_script(c,fiber,nullptr,&h))
        return VISE_ERR_INTERNAL;
    if (api->script_wait(c,0)!=VISE_ERR_UNAVAILABLE) return VISE_ERR_INTERNAL;
    int32_t enabled=0;
    if (api->query_capability(c,text("fibers"),&enabled) || !enabled ||
        api->query_capability(c,text("hooks"),&enabled) || enabled) return VISE_ERR_INTERNAL;
    vise_pause_entry_desc_v1 desc{sizeof(desc),0,text("Phone settings"),choose,command};
    if (api->register_pause_entry(c,&desc,&h) || api->unregister_pause_entry(c,h) ||
        api->return_to_pause_entry(c,h)!=VISE_ERR_NOT_FOUND) return VISE_ERR_INTERNAL;
    if (api->register_ui(c,text("Fixture"),panel,nullptr,&h)) return VISE_ERR_INTERNAL;
    desc.label=text("Direct entry");
    if (api->register_pause_entry(c,&desc,&h)) return VISE_ERR_INTERNAL;
    say(text("history probe"));
    uint64_t last{};
    bool found=false;
    if (api->read_log(c,0,line,&found,&last) || !found || !last) return VISE_ERR_INTERNAL;
    say(text("SDK 1.10 init passed"));
    return VISE_OK;
}
extern "C" __declspec(dllexport) vise_status_t vise_luau_set_anim_pose_bridge(const vise_anim_pose_api_v1 *p){
    if (!p || p->size!=sizeof(*p) || !p->ctx || p->reserved || p->is_hook_active(p->ctx) ||
        p->set_override(p->ctx,0,0,nullptr)!=VISE_ERR_INVALID_ARG ||
        p->clear_owner(nullptr,9)!=VISE_ERR_INVALID_ARG ||
        p->clear_ped(p->ctx,0)!=VISE_ERR_INVALID_ARG) return VISE_ERR_INTERNAL;
    say(text("pose table passed"));
    return VISE_OK;
}
