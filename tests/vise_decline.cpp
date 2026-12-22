#include "third_party/vise.h"
namespace {
const vise_host_api_v1 *api;
void unexpected(void *,double) {api->log(api->ctx,VISE_LOG_ERROR,{"unexpected callback",19});}
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1 *host,vise_plugin_info_v1 *) {
    api=host;
    vise_handle_t h{};
    host->register_tick(host->ctx,unexpected,nullptr,&h);
    host->emit_event(host->ctx,{"self",4},{},VISE_EVENT_EMIT_DEFERRED);
    return VISE_ERR_NOT_SUPPORTED;
}
