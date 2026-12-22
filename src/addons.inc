std::string lower_string(std::string s) {
    for (auto &c:s) if (c>='A' && c<='Z') c+='a'-'A';
    return s;
}
std::string model_hex(uint64_t key) {
    char digits[17]{};
    std::snprintf(digits,sizeof digits,"%016llx",key);
    return digits;
}
Json addon_index() {
    auto result=Json::array();
    try {
        std::vector<fs::path> search{root/"stream",root.parent_path()/"stream"};
        wchar_t local[32768];
        DWORD len=GetEnvironmentVariableW(L"LOCALAPPDATA",local,32768);
        if (len && len<32768 && vice::host.image) search.emplace_back(local);
        for (auto &dir:search) {
            if (redirected(dir)) continue;
            for (auto sub:{"VehicleForge","VehicleSDKStudio"}) {
                auto path=dir/sub/"addons.tsv";
                if (redirected(path.parent_path()) || redirected(path)) return result;
                if (!fs::exists(path)) continue;
                if (!fs::is_regular_file(path) || fs::file_size(path)>1024*1024) return result;
                std::ifstream file(path,std::ios::binary);
                std::map<std::string,std::string> names;
                for (std::string line;std::getline(file,line);) {
                    if (!line.empty() && line.back()=='\r') line.pop_back();
                    if (line.empty() || line.find('\0')!=line.npos) continue;
                    const auto cut=line.find('\t');
                    if (!cut || cut>48 || line.size()<=cut+18 || line[cut+17]!='\t') continue;
                    auto model=line.substr(0,cut),name=line.substr(cut+18);
                    if (name.size()>400 || model.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=model.npos ||
                        model_hex(model_key(model))!=line.substr(cut+1,16)) continue;
                    if (names.size()<256 || names.count(model)) names[model]=name;
                }
                if (file.bad()) return result;
                for (auto &[id,name]:names) result.push_back({{"id",id},{"model",id},{"name",name},
                    {"hash",model_hex(model_key(id))},{"maker",""},{"category",""},{"path",path.generic_u8string()}});
                std::stable_sort(result.begin(),result.end(),[](const Json &a,const Json &b) {
                    return lower_string(a.at("name").get<std::string>())<lower_string(b.at("name").get<std::string>());
                });
                return result;
            }
        }
    } catch (...) {log("Unable to read VehicleForge index");}
    return result;
}
void addons_api(lua_State *L) {
    lua_newtable(L);
    bind(L,"list",[](lua_State *l){push_json(l,addon_index());return 1;});
    bind(L,"has",[](lua_State *l){
        std::string key;
        if (lua_type(l,1)==LUA_TNUMBER) {
            const auto x=lua_tonumber(l,1);
            if (x>=0 && x<=9007199254740991. && x==std::floor(x)) key=model_hex(uint64_t(x));
        } else key=lower_string(string_arg(l,1));
        bool found=false;
        if (!key.empty()) for (auto &entry:addon_index()) {
            if (entry["id"]==key || lower_string(entry["name"].get<std::string>())==key ||
                entry["hash"]==key || (key.size()==18 && key.substr(0,2)=="0x" && entry["hash"]==key.substr(2))) {
                found=true;break;
            }
        }
        lua_pushboolean(l,found);return 1;
    });
    lua_setfield(L,-2,"vehicle_addons");
}
