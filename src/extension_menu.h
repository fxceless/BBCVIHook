#pragma once
#include <json-json.hpp>
#include <algorithm>
#include <string>
#include <set>
#include <vector>
namespace scripts {
struct Extensions {
    struct Button {std::string id,label;bool toggle{},value{};};
    struct Section {std::string id,title;std::vector<Button> buttons;};
    struct Group {size_t section,offset;};
    std::vector<Section> pages;
    std::vector<Group> groups;
    size_t index{};
    std::string command;
    uint32_t sequence{};
    int row{},card{};
    size_t bytes{};
    static bool id_ok(const std::string &id) {
        return id.size() && id.size()<=64 && id.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.-")==id.npos;
    }
    static bool label_ok(const std::string &s) {
        return s.size() && s.size()<=255 && std::none_of(s.begin(),s.end(),[](unsigned char c){return c<32;});
    }
    bool parse(const std::string &input) {
        if (input.empty() || input.size()>32768) return false;
        using Json=nlohmann::json;
        try {
            const auto json=Json::parse(input,nullptr,false);
            if (!json.is_object() || !json.contains("menus") || !json["menus"].is_array()) return false;
            std::set<std::string> ids;
            std::vector<Section> items;
            std::vector<Group> sections;
            for (auto &page:json["menus"]) {
                Section section{page.at("id").get<std::string>(),page.at("title").get<std::string>()};
                if (!id_ok(section.id) || !ids.insert(section.id).second || !label_ok(section.title) ||
                    !page.at("items").is_array()) return false;
                std::set<std::string> keys;
                for (auto &item:page.at("items")) {
                    auto kind=item.at("type").get<std::string>();
                    if (kind!="toggle" && kind!="action") return false;
                    Button b{item.at("id").get<std::string>(),item.at("label").get<std::string>(),
                             kind=="toggle",item.value("value",false)};
                    if (!id_ok(b.id) || !keys.insert(b.id).second || !label_ok(b.label)) return false;
                    if (section.buttons.size()%2==0) sections.push_back({items.size(),section.buttons.size()});
                    section.buttons.push_back(std::move(b));
                }
                items.push_back(std::move(section));
            }
            pages=std::move(items);groups=std::move(sections);index=0;bytes=input.size();return true;
        } catch (const Json::exception &) {return false;}
    }
    static std::string short_label(std::string name,size_t limit) {
        if (name.size()>limit) {
            while (limit && (name[limit]&192)==128) --limit;
            name.resize(limit);
        }
        return name;
    }
    std::string title() const {
        return short_label(pages.at(groups.at(index).section).title,108)+"  "+
            std::to_string(index+1)+"/"+std::to_string(groups.size());
    }
    std::string labels() const {
        auto group=groups.at(index);
        auto &list=pages.at(group.section).buttons;
        std::string value;
        for (size_t i=group.offset;i<list.size() && i<group.offset+2;++i) {
            const auto &b=list[i];
            value+=short_label(b.label,54);
            if (b.toggle) value+=b.value?"  [On]":"  [Off]";
            value+='\n';
        }
        if (groups.size()>1) value+="Next page\n";
        return value+"Back";
    }
    bool select(int answer,uint64_t session) {
        if (answer<=0 || index>=groups.size()) return false;
        auto group=groups.at(index);
        auto &section=pages.at(group.section);
        auto count=std::min(size_t(2),section.buttons.size()-group.offset);
        if (size_t(answer)>count) {
            if (size_t(answer)!=count+1 || groups.size()==1) return false;
            index=(index+1)%groups.size();return true;
        }
        auto &button=section.buttons[group.offset+answer-1];
        if (button.toggle) button.value=!button.value;
        nlohmann::json result={{"session",std::to_string(session)},{"seq",++sequence},
            {"menu_id",section.id},{"item_id",button.id},{"type",button.toggle?"toggle":"action"},
            {"value",button.value}};
        command=result.dump();
        return button.toggle;
    }
};
}
