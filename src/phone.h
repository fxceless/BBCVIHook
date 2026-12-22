#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace scripts {
// Shared by all script VMs. A press belongs to one entry until its owner polls.
struct PhoneMenu {
    struct Entry {
        const void *owner;
        std::string name,label;
        int icon,id;
        bool pending;
        unsigned slot;
        bool locked{};
    };
    std::vector<Entry> apps;
    int serial{};
    int focused{};
    unsigned last_generation{};
    bool visible{},active{},held{};
    int add(const void *owner,std::string name,std::string label,int icon,unsigned reserved=0) {
        for (auto &app:apps) if (app.owner==owner && app.name==name) {
            app.label=label;
            app.icon=icon;
            return app.id;
        }
        if (apps.size()>=9 || serial==INT32_MAX || label.empty() || name.empty()) return 0;
        unsigned slot=1;
        while (slot<=9 && ((reserved&(1u<<(slot-1))) ||
            std::any_of(apps.begin(),apps.end(),[&](auto &e){return e.slot==slot;}))) ++slot;
        if (slot>9) return 0;
        apps.push_back({owner,name,label,icon,++serial,false,slot});
        return serial;
    }
    int poll(const void *owner,int id,bool remove=false) {
        for (auto it=apps.begin();it!=apps.end();++it) if (it->owner==owner && it->id==id) {
            if (remove) {if (focused==id) {focused=0;active=false;}apps.erase(it);return id;}
            if (!it->pending) return 0;
            it->pending=false;
            return id;
        }
        return -1;
    }
    void forget(const void *owner) {
        for (auto &app:apps) if (app.owner==owner && app.id==focused) {focused=0;active=false;}
        apps.erase(std::remove_if(apps.begin(),apps.end(),
                   [owner](auto &e){return e.owner==owner;}),apps.end());
    }
    int advance(bool open,unsigned shortcut,bool back) {
        const bool pressed=shortcut && !held;
        held=shortcut!=0;
        visible=open;
        if (!open) {
            active=false;focused=0;
            for (auto &e:apps) e.pending=false;
        } else if (back || (pressed && active)) {active=false;focused=0;}
        else if (pressed && shortcut<=apps.size()) {
            auto &entry=apps[shortcut-1];
            if (entry.locked) return 0;
            focused=entry.id;
            entry.pending=active=true;
            return entry.id;
        }
        return 0;
    }
};
}
