struct Entry {uint32_t key,tag;uint64_t extra[2];};
using Node=catalog::Record<56>;
struct Collections {
    Ptr manager{};
    catalog::Arena memory;
    std::map<Ptr,catalog::Edition<Entry>> contents;
    std::map<Ptr,catalog::Edition<Ptr>> branches;
    std::vector<Ptr> order;
};
Collections &sets(){static auto *all=new Collections;return *all;}
void clearSets(){
    auto &db=sets();
    if(db.manager==stock::anchor(host,0xabb8e50)){
        for(auto &[_,cells]:db.contents)cells.restore();
        for(auto it=db.order.rbegin();it!=db.order.rend();++it)db.branches[*it].restore();
    }
    db.manager=0;db.contents.clear();db.branches.clear();db.order.clear();
}
int insert(Ptr at,uint32_t item,uint32_t after){
    auto &db=sets();
    auto &edition=db.contents[at];
    if(!edition.connect(at))return -1;
    auto next=edition.rows;
    unsigned pos=unsigned(next.size());
    uint32_t tag=next.empty()?0:next.front().tag;
    bool found=!after;
    for(unsigned i=0;i<next.size();i++){
        if(next[i].key==item)return 0;
        if(after && next[i].key==after){pos=i+1;tag=next[i].tag;found=true;}
    }
    if(!found)return 0;
    next.insert(next.begin()+pos,Entry{item,tag,{}});
    return edition.publish(db.memory,std::move(next))?1:-1;
}
int section(Ptr at,uint32_t key,uint32_t like,uint32_t item){
    auto &db=sets();
    auto &edition=db.branches[at];
    if(!edition.addr)db.order.push_back(at);
    if(!edition.connect(at))return -1;
    Ptr matchNode{};
    for(auto child:edition.rows){
        auto id=read<uint32_t>(child);
        if(id==key)return 0;
        if(id==like)matchNode=child;
    }
    Node copy{};
    if(!matchNode || !sample(matchNode,0,copy))return 0;
    auto node=db.memory.reserve<Node>(1);
    auto entry=db.memory.reserve<Entry>(1);
    if(!node || !entry)return -1;
    uint32_t tag=copy.at<uint16_t>(48)?read<uint32_t>(copy.at<Ptr>(40),4):0;
    *entry={item,tag,{}};
    *node=copy;
    node->key=key;
    node->put(24,Ptr(0));node->put(32,0u);
    node->put(40,Ptr(entry));node->put(48,0x10001u);
    auto next=edition.rows;
    next.push_back(Ptr(node));
    return edition.publish(db.memory,std::move(next))?1:-1;
}
int editSets(uint64_t op,uint32_t first,uint32_t second,uint32_t third,uint32_t last){
    if(!first || !second || (op==item_set_add_section && (!third || !last || third==second)))return -1;
    auto manager=stock::anchor(host,0xabb8e50);
    catalog::List roots{};
    if(!sample(manager,16,roots) || !roots.count || roots.count>16384 || !roots.data)return -1;
    auto &db=sets();
    if(db.manager && db.manager!=manager)clearSets();
    db.manager=manager;
    std::set<Ptr> visited,targets;
    std::vector<Ptr> todo;
    size_t budget=65536;
    auto visit=[&](Ptr list){
        catalog::List children{};
        if(!sample(list,0,children) || children.count>budget || (children.count && !children.data))return false;
        budget-=children.count;
        for(unsigned i=0;i<children.count;i++){
            auto child=read(children.data,8*i);
            if(child && visited.insert(child).second)todo.push_back(child);
        }
        return true;
    };
    auto like=op==item_set_add_like;
    for(unsigned i=0;i<roots.count;i++){
        auto row=roots.data+40*i;
        if(!visit(row+8))return -1;
        if(like && read<uint16_t>(row,32))targets.insert(row+24);
    }
    while(!todo.empty()){
        auto node=todo.back();todo.pop_back();
        if(!visit(node+24))return -1;
        if(like){
            if(read<uint16_t>(node,48))targets.insert(node+40);
        }else if(read<uint32_t>(node)==first)targets.insert(node+(op==item_set_add_section?24:40));
    }
    int total=0;
    for(auto p:targets){
        if(like){
            auto data=read(p);
            auto n=read<uint16_t>(p,8);
            bool matchKey=false;
            for(unsigned i=0;i<n;i++)if(read<uint32_t>(data,24*i)==second){matchKey=true;break;}
            if(!matchKey)continue;
        }
        auto added=op==item_set_add_section?section(p,second,third,last):
            insert(p,like?first:second,like?second:0);
        if(added<0)return -2;
        total+=added;
    }
    return total;
}
int renameItem(uint32_t key,Ptr text){
    std::string name;
    for(size_t i=0;i<256;i++){
        char c{};
        if(!sample(text,i,c))return -1;
        if(!c)break;
        if(uint8_t(c)<32 || c==127)return -1;
        name+=c;
    }
    if(name.empty() || name.size()>255 || !host.api->set_label ||
       !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name.data(),int(name.size()),nullptr,0))return -1;
    char label[40]{};
    std::snprintf(label,sizeof label,"vise_item_%08x",key);
    uint32_t hash=0;
    for(uint8_t c:label){if(!c)break;hash+=c;hash+=hash<<10;hash^=hash>>6;}
    hash+=hash<<3;hash^=hash>>11;hash+=hash<<15;
    if(!hash)hash=1;
    if(!catalog::rename(key,hash,name))return -3;
    host.api->set_label(hash,reinterpret_cast<const uint8_t*>(name.data()),name.size());
    return 1;
}
