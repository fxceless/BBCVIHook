#include "extension_menu.h"
#include <cstdio>
#define CHECK(x) do{if (!(x)){std::fprintf(stderr,"line %d\n",__LINE__);return 1;}}while(0)
int main() {
    scripts::Extensions m;
    CHECK(!m.parse("{}") && !m.parse(std::string(33000,' ')));
    CHECK(m.parse(R"({"menus":[{"id":"one","title":"Controls","items":[
        {"type":"toggle","label":"Toggle","id":"flag","value":true},
        {"type":"action","label":"Start","id":"run"},
        {"type":"action","label":"Stop","id":"stop"}]}]})"));
    CHECK(!m.parse(R"({"menus":[{"id":"a","title":"A","items":[{"id":"bad","type":"other","label":"X"}]}]})"));
    CHECK(m.groups.size()==2 && m.labels()=="Toggle  [On]\nStart\nNext page\nBack");
    CHECK(m.select(1,10) && m.sequence==1 && m.labels().find("[Off]")!=std::string::npos);
    auto result=nlohmann::json::parse(m.command);
    CHECK(result["type"]=="toggle" && result["value"]==false && result["menu_id"]=="one");
    CHECK(m.select(3,10) && m.index==1 && m.sequence==1);
    CHECK(!m.select(1,10) && m.sequence==2);
    result=nlohmann::json::parse(m.command);
    CHECK(result["item_id"]=="stop" && result["session"]=="10");
    CHECK(!m.select(3,10) && m.sequence==2);
    CHECK(m.parse(R"({"menus":[]})") && m.groups.empty());
}
