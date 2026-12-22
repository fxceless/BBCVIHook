// ABI fixture, written independently of any game plugin.
#include <cstdint>
#include <cstring>
struct Text {const char *data; size_t length;};
struct Header {uint32_t size; uint16_t major,minor;};
struct Module {Header header; Text name,version,author;};
struct Api {
    Header header;
    void *ctx;
    void (*log)(void *,uint32_t,Text);
    int (*tick)(void *,void (*)(void *),void *,uint64_t *);
    void *other[9];
    int (*subscribe)(void *,Text,void (*)(void *,Text,Text),void *,uint64_t *);
    void *unsubscribe;
    int (*emit)(void *,Text,Text,uint32_t);
};
static_assert(sizeof(Api)==128 && sizeof(Module)==56);
namespace {
const Api *host;
void frame(void *) {
    static bool once=false;
    if (!once) {
        once=true;
        host->emit(host->ctx,{"bbc_abi",7},{"\"hello\"",7},0);
    }
}
void event(void *,Text,Text json) {
    if (json.length==12 && !std::memcmp(json.data,"{\"count\":23}",12))
        host->log(host->ctx,2,{"C event received",16});
}
}
extern "C" __declspec(dllexport) int vise_plugin_init(const Api *api,Module *info) {
    if (!api || !info || api->header.major!=1 || api->header.minor<3 || api->header.size<sizeof(Api)) return 2;
    host=api;
    info->header={sizeof(Module),1,3};
    info->name={"bbc_abi",7};
    uint64_t a{},b{};
    return api->tick(api->ctx,frame,nullptr,&a) ||
        api->subscribe(api->ctx,{"bbc_probe",9},event,nullptr,&b);
}
