#include "screen.h"
#include <cstdio>
#include <cstddef>
namespace {
bool available{};
unsigned notifications{};
void changed(uintptr_t signal){if(signal)++notifications;}
struct Kind{uint32_t reserved[6]{},hash=0x910d6a0f;};
struct Home{Kind *kind;uint64_t reserved[10]{},wallpaper=33;};
struct Row{uint16_t flags{},pad[3]{};uint32_t label=123;};
static_assert(offsetof(Home,wallpaper)==88 && offsetof(Row,label)==8);
}
namespace scripts {bool prepare_store_site(uint32_t,size_t){return true;}}
namespace screen {
Signal fieldSignal(){return available?changed:nullptr;}
void cleanup(void*){}
void mapObject(uintptr_t,bool){}
}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"failed %s line %d\n",#x,__LINE__);return 1;}}while(false)
int main(){
    using namespace screen;
    Kind kind;Home h{&kind};Row row;
    int one=1,two=2;
    preparePhone();CHECK(!watch(&one,123,true));
    available=true;preparePhone();
    CHECK(watch(&one,123,true) && watch(&two,123,true));
    CHECK(!show(&one,123,555));
    uint64_t reg[]={0x5af9e133,uintptr_t(&h)},field=uintptr_t(&row.label);
    fields(0x44ccee0,reg,2);
    fields(0x44cc9a0,&field,1);
    CHECK(show(&one,123,555) && !show(&two,123,777) && row.label==555);
    CHECK(rows(&one,123,true,true) && row.flags==257 && !rows(&two,123,false,false));
    CHECK(wallpaper(&one,42) && !wallpaper(&two,43));
    frame();CHECK(h.wallpaper==42 && notifications==3);
    row.label=123;h.wallpaper=55;frame();
    CHECK(h.wallpaper==42 && row.label==555);
    release(&one);frame();
    CHECK(row.label==123 && row.flags==0 && h.wallpaper==55);
    CHECK(show(&two,123,777));
    row.label=999;release(&two);CHECK(row.label==999);
    CHECK(watch(&two,123,true));row.label=123;
    fields(0x44cc9a0,&field,1);fields(0x44ce460,reg+1,1);
    CHECK(!show(&two,123,777) && row.label==123);
    release(&two);
    std::puts("Phone labels, ownership, wallpaper and stale rows passed");
}
