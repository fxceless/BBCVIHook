#include "../src/map_filter.h"
#include <cstdio>
#define CHECK(x) do{if(!(x))return __LINE__;}while(false)
int main(){
    struct Row {unsigned parent;};
    std::map<unsigned,Row> groups={{1,{0}},{2,{1}},{3,{0}}};
    std::vector<unsigned> order={0,1,2,3};
    screen::Filter filter;
    std::map<unsigned,float> scales={{11,1.f},{12,1.25f},{13,.75f},{14,1.f}};
    unsigned stale=0;
    auto apply=[&](){
        filter.update(groups,[&](unsigned id,unsigned style,unsigned group,float &val){
            val=scales.at(id);return id!=stale && style==10+group;
        },[&](unsigned id,float val){scales.at(id)=val;return true;});
    };
    for(unsigned i=1;i<4;i++)filter.remember(i+10,i+10,i);
    filter.move(order,1);apply();
    CHECK(scales[11]==1 && scales[12]==1.25f && scales[13]==0);
    filter.move(order,1);apply();
    CHECK(scales[11]==0 && scales[12]==1.25f);
    filter.remember(14,13,3);apply();CHECK(scales[14]==0);
    scales[11]=1.5f;stale=14;
    filter.reset();apply();
    CHECK(scales[11]==1.5f && scales[13]==.75f && scales[14]==0);
    filter.move(order,-1);apply();CHECK(scales[12]==0);
    groups.erase(2);filter.reset();apply();CHECK(scales[12]==1.25f);
    std::puts("Map category selection, restore and stale handles passed");
}
