// Mod-provided animation metadata. Only complete announcements replace a
// previous record. Registering metadata is separate from streaming a file.
std::map<std::pair<std::string,uint32_t>,Json> motion_assets;
void register_motion(Json asset) {
    if (!asset.is_object()) return;
    auto word=[](const Json &n){
        if (!n.is_number()) return false;
        auto x=n.get<double>();
        return x>=0 && x<=4294967295. && std::floor(x)==x;
    };
    if (!asset["kind"].is_string() || !word(asset["hash32"]) || !asset["name"].is_string()) return;
    auto name=asset["name"].get<std::string>(),kind=asset["kind"].get<std::string>();
    if (name.empty() || name.size()>255 || (kind!="network_def" && kind!="clip_dict")) return;
    if (!asset.contains("str_index")) asset["str_index"]=0;
    if (!asset.contains("path")) asset["path"]="";
    if (!asset.contains("addon")) asset["addon"]=true;
    if (!asset.contains("clips")) asset["clips"]=Json::array();
    if (!asset["path"].is_string() || !asset["addon"].is_boolean() || !word(asset["str_index"]) ||
        !asset["clips"].is_array() || asset["clips"].size()>512) return;
    for (auto &clip:asset["clips"]) {
        if (!clip.is_object() || !clip["name"].is_string() || !word(clip["hash32"]) ||
            !clip["duration"].is_number() || clip["duration"]<0) return;
    }
    for (auto key:{"name_hash","state_count","version","signal_count"})
        if (asset.contains(key) && !word(asset[key])) return;
    if (asset.contains("signals")) {
        if (!asset["signals"].is_array() || asset["signals"].size()>1024) return;
        for (auto &signal:asset["signals"]) if (!signal.is_object() || !word(signal["hash"]) ||
            (signal.contains("name") && !signal["name"].is_string()) ||
            (signal.contains("kind") && !signal["kind"].is_string())) return;
    }
    auto key=std::make_pair(kind,asset["hash32"].get<uint32_t>());
    if (motion_assets.size()<512 || motion_assets.count(key)) motion_assets[key]=std::move(asset);
}
int motion_list(lua_State *L) {
    bool graph=lua_toboolean(L,1)!=0;
    int index=0;
    lua_newtable(L);
    for (auto &[key,item]:motion_assets) {
        if (graph && key.first!="network_def") continue;
        push_json(L,item);lua_rawseti(L,-2,++index);
    }
    return 1;
}
