// Input is optional local text data. Keep a private snapshot for queries on
// other threads. Never write to, launch or load code from a catalog folder.
using Path=std::filesystem::path;
namespace {
struct Swatch {uint32_t part,color;};
struct Directory {
    std::map<std::string,std::string> json;
    std::map<std::pair<uint32_t,uint32_t>,float> fields;
    std::array<std::vector<Swatch>,5> paint;
    std::set<uint32_t> known;
};
Directory stock_data;
std::mutex catalog_mutex;
thread_local const char *catalog_message="";
const char *const groups[]{"vehicle","ped","kit","part","weapon","paint","shopitem","clothing"};
bool plain(const Path &file) {
    DWORD flags=GetFileAttributesW(file.c_str());
    return flags!=INVALID_FILE_ATTRIBUTES && !(flags&FILE_ATTRIBUTE_REPARSE_POINT);
}
template<class Consumer>
void read_rows(const Path &file,char sep,Consumer visit) {
    std::error_code ec;
    if (!plain(file.parent_path()) || !plain(file) || !std::filesystem::is_regular_file(file,ec) ||
        std::filesystem::file_size(file,ec)>16*1024*1024) return;
    std::ifstream in(file,std::ios::binary);
    std::string line;
    for (unsigned n=0;n<80000 && std::getline(in,line);++n) {
        if (line.size()>4096 || line.empty() || line[0]=='#' || line.find('\0')!=line.npos) continue;
        if (line.back()=='\r') line.pop_back();
        std::array<std::string,7> fields{};
        size_t start=0;
        for (auto &s:fields) {
            auto next=line.find(sep,start);
            s=line.substr(start,next-start);
            if (next==line.npos) break;
            start=next+1;
        }
        visit(fields);
    }
}
bool parse_hex(std::string_view s,uint64_t &id,size_t width=8) {
    if (s.substr(0,2)=="0x" || s.substr(0,2)=="0X") s.remove_prefix(2);
    if (s.empty() || s.size()>width) return false;
    const auto end=s.data()+s.size();
    auto result=std::from_chars(s.data(),end,id,16);
    return result.ec==std::errc{} && result.ptr==end;
}
std::string hex_name(uint64_t value,bool wide) {
    char digits[17]{};
    std::snprintf(digits,sizeof digits,wide?"%016llx":"%08llx",static_cast<unsigned long long>(value));
    return digits;
}
void build_index(Directory &data,const Path &extra,const Path &legacy,const std::string &kind) {
    using Json=nlohmann::json;
    const bool model=kind=="vehicle" || kind=="ped";
    Json list=Json::array();
    std::set<uint64_t> seen;
    auto append=[&](uint64_t key,const std::string &id,const std::string &label,const std::string &title,
                    const std::string &slot=std::string{}) {
        if (!key || !seen.insert(key).second) return false;
        Json row={{"kind",kind},{"key",hex_name(key,model)},{"id",id},{"label",label},{"name",title}};
        if (!slot.empty()) row["slot"]=slot;
        if (kind=="part" || kind=="paint") data.known.insert(uint32_t(key));
        list.push_back(std::move(row));
        return true;
    };
    read_rows(extra/(kind+".tsv"),'\t',[&](auto &c){
        uint64_t key{},color{};
        if (!parse_hex(c[0],key,model?16:8)) return;
        if (kind=="paint") {
            if (c[4].size()!=1 || c[4][0]<'1' || c[4][0]>'5' || !parse_hex(c[5],color,6)) return;
            if (append(key,c[1],c[2],c[3],c[4]))
                data.paint[c[4][0]-'1'].push_back({uint32_t(key),uint32_t(color)});
        } else append(key,c[1],c[2],c[3],c[4]);
    });
    if (!legacy.empty()) {
        if (model) read_rows(legacy/(kind+"s.txt"),'|',[&](auto &c) {
            auto id=c[1];
            if (id.empty() || id.size()>128) return;
            for (char &ch:id) if (ch>='A' && ch<='Z') ch+=32;
            auto key=model_id(id);
            if (!c[2].empty() && !parse_hex(c[2],key,16)) return;
            auto title=c[1];
            for (std::string_view tag:{"title=","name="}) {
                const auto start=c[3].find(tag);
                if (start==std::string::npos) continue;
                const auto pos=start+tag.size();
                title=c[3].substr(pos,c[3].find(';',pos)-pos);
            }
            append(key,id,"",title);
        });
        if (kind=="kit" || kind=="part") read_rows(legacy/"vehicle_parts.txt",'|',[&](auto &c){
            uint64_t key{};
            if (kind=="kit" && c[0]=="K" && parse_hex(c[2],key)) append(key,c[1],"",c[3]);
            if (kind=="part" && c[0]=="P" && parse_hex(c[1],key)) append(key,"","",c[2]);
        });
        if (kind=="weapon") read_rows(legacy/"weapons.txt",'|',[&](auto &c){
            uint64_t key{};
            if (parse_hex(c[0],key)) append(key,"","",c[1]);
        });
    }
    if (!list.empty()) data.json[kind]=list.dump(-1,' ',false,Json::error_handler_t::replace);
}
void refresh_catalog(const Path &extra,const Path &legacy) {
    Directory fresh;
    for (auto kind:groups) build_index(fresh,extra,legacy,kind);
    read_rows(extra/"part-fields.tsv",'\t',[&](auto &c){
        uint64_t key{},field{};
        if (!parse_hex(c[0],key) || !parse_hex(c[1],field) || !key || !field) return;
        float number{};
        auto end=c[2].data()+c[2].size();
        auto r=std::from_chars(c[2].data(),end,number);
        if (r.ec==std::errc{} && r.ptr==end && std::isfinite(number))
            fresh.fields[{uint32_t(key),uint32_t(field)}]=number;
    });
    std::lock_guard lock(catalog_mutex);
    stock_data=std::move(fresh);
}
// D65, sRGB to CIE L*a*b*. The API reports the Euclidean distance (CIE76).
std::array<double,3> lab(uint32_t rgb) {
    auto component=[](uint32_t x) {
        const double s=(x&255)/255.;
        return s<=.04045?s/12.92:std::pow((s+.055)/1.055,2.4);
    };
    auto f=[](double x){return x>216./24389?std::cbrt(x):(24389.*x/27+16)/116;};
    auto r=component(rgb>>16),g=component(rgb>>8),b=component(rgb);
    auto x=f((.4124564*r+.3575761*g+.1804375*b)/.95047);
    auto y=f(.2126729*r+.7151522*g+.072175*b);
    auto z=f((.0193339*r+.119192*g+.9503041*b)/1.08883);
    return {116*y-16,500*(x-y),200*(y-z)};
}
}
bool scripts::catalog_feature(const char *name) {
    std::lock_guard lock(catalog_mutex);
    if (!std::strcmp(name,"vehiclePartValue")) return !stock_data.fields.empty();
    if (!std::strcmp(name,"catalogGet")) return !stock_data.json.empty();
    return std::any_of(stock_data.paint.begin(),stock_data.paint.end(),[](auto &v){return !v.empty();});
}
EXPORT int catalogGet(const char *kind,char *out,int cap) {
    catalog_message="";
    if (!kind || cap<0 || std::none_of(std::begin(groups),std::end(groups),[&](const char *g){return !std::strcmp(g,kind);})) {
        catalog_message="Unknown catalog or invalid capacity";return -1;
    }
    std::lock_guard lock(catalog_mutex);
    auto i=stock_data.json.find(kind);
    if (i==stock_data.json.end()) {catalog_message="No local records for this catalog";return -1;}
    const auto &s=i->second;
    if (out && size_t(cap)>s.size()) std::memcpy(out,s.c_str(),s.size()+1);
    return int(s.size());
}
EXPORT int catalogGetError(char *out,int cap) {
    const int len=int(std::strlen(catalog_message));
    if (out && cap>0) {
        auto n=std::min(len,cap-1);std::memcpy(out,catalog_message,n);out[n]=0;
    }
    return len;
}
EXPORT BOOL vehiclePartValue(uint32_t key,uint32_t field,float *result) {
    if (!result) return FALSE;
    std::lock_guard lock(catalog_mutex);
    auto it=stock_data.fields.find({key,field});
    if (it==stock_data.fields.end()) return FALSE;
    *result=it->second;return TRUE;
}
EXPORT BOOL paintNearest(int slot,uint32_t rgb,uint32_t *id,uint32_t *color,float *distance) {
    if (slot<1 || slot>5) return FALSE;
    std::lock_guard lock(catalog_mutex);
    const auto &options=stock_data.paint[slot-1];
    if (options.empty()) return FALSE;
    auto goal=lab(rgb);
    Swatch best{};
    double error=DBL_MAX;
    for (auto &choice:options) {
        const auto sample=lab(choice.color);
        double delta=0;
        for (int i=0;i<3;i++) delta+=(sample[i]-goal[i])*(sample[i]-goal[i]);
        if (delta<error) {error=delta;best=choice;}
    }
    if (id) *id=best.part;
    if (color) *color=best.color;
    if (distance) *distance=float(std::sqrt(error));
    return TRUE;
}
EXPORT BOOL vehiclePaintNearest(Entity car,int slot,uint32_t rgb,uint32_t *id,uint32_t *color,float *distance) {
    uint32_t part{};
    if (!paintNearest(slot,rgb,&part,color,distance)) return FALSE;
    if (id) *id=part;
    return change(car,part,true);
}
