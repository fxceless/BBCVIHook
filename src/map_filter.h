#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>
namespace screen {
// Only markers created by scripts using a custom style participate. Validate
// the full handle plus style/category on every transition, including restore.
class Filter {
    struct Marker {uint32_t style,group;float scale{};bool hidden{};};
    std::map<uint32_t,Marker> markers;
    bool dirty{};
public:
    uint32_t selection{};
    void remember(uint32_t id,uint32_t style,uint32_t group){
        if(!id || !group || (!markers.count(id) && markers.size()>=4096))return;
        auto &m=markers[id];
        if(m.style!=style || m.group!=group)m={style,group};
        if(selection)dirty=true;
    }
    void choose(uint32_t group){
        if(group!=selection){selection=group;dirty=true;}
    }
    void reset(){
        if(selection){selection=0;dirty=true;}
    }
    void move(const std::vector<uint32_t>& order,int delta){
        if(order.empty()){reset();return;}
        auto pos=std::find(order.begin(),order.end(),selection);
        if(pos==order.end()){reset();pos=order.begin();}
        if(!delta)return;
        auto n=int(order.size());
        selection=order[(int(pos-order.begin())+n+delta)%n];
        dirty=true;
    }
    bool pending()const{return dirty;}
    template<class Groups,class Inspect,class Set>
    void update(const Groups& groups,Inspect inspect,Set set){
        if(!dirty)return;
        dirty=false;
        for(auto it=markers.begin();it!=markers.end();){
            auto current=it++;
            auto &[id,m]=*current;
            auto group=groups.find(m.group);
            bool hide=selection && group!=groups.end() && m.group!=selection && group->second.parent!=selection;
            float scale{};
            if(!inspect(id,m.style,m.group,scale) || !std::isfinite(scale)){
                markers.erase(current);continue;
            }
            if(hide && scale>0){
                if(set(id,0.f)){m.hidden=true;m.scale=scale;}
            }else if(!hide && m.hidden){
                // A newer scale set by the script takes precedence over our saved value.
                if(scale==0 && !set(id,m.scale)){dirty=true;continue;}
                m.hidden=false;
            }
            if(group==groups.end())markers.erase(current);
        }
    }
};
}
