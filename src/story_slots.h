#pragma once
#include <Windows.h>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace slots {
namespace fs=std::filesystem;
inline int number(std::string_view name){
    if(name.size()!=8 || name.substr(0,6)!="SARC00" || name[6]<'0' || name[6]>'1' ||
       name[7]<'0' || name[7]>'9')return -1;
    int n=(name[6]-'0')*10+name[7]-'0';
    return n<16?n:-1;
}
inline std::string label(int n){
    return n<0 || n>=16?std::string{}:"SARC"+std::to_string(10000+n).substr(1);
}
inline bool ordinary(const fs::path &path,bool dir){
    auto attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_REPARSE_POINT) &&
        bool(attr&FILE_ATTRIBUTE_DIRECTORY)==dir;
}
inline std::string profile(const fs::path &root){
    std::string result;
    if(!ordinary(root,true))return result;
    for(auto &item:fs::directory_iterator(root)){
        auto id=item.path().filename().string();
        if(id.size()!=16 || id.find_first_not_of("0123456789ABCDEFabcdef")!=id.npos ||
           !ordinary(item.path(),true) || !ordinary(item.path()/"00000000-0000-0000-0000-00007952987a",true))continue;
        if(!result.empty())return {}; // Multiple profiles require explicit identification.
        result=id;
    }
    return result;
}
struct Commit{
    uint64_t sequence{},stamp{};
    explicit operator bool()const{return sequence && stamp;}
    bool operator==(const Commit &b)const{return b.sequence==sequence && b.stamp==stamp;}
    std::string file(int slot,const std::string &account)const{
        auto name=label(slot);
        if(!*this || name.empty() || account.size()!=16 ||
           account.find_first_not_of("0123456789ABCDEFabcdef")!=account.npos)return {};
        return "BBCVIHook."+account+"."+name+".v"+std::to_string(sequence)+"."+std::to_string(stamp)+".saves";
    }
};
inline bool complete(const fs::path &dir,const std::string &name,uint64_t &stamp){
    auto path=dir/"manifest";
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if(!ordinary(dir,true) || !ordinary(path,false) || !GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&info)
       || info.nFileSizeHigh || info.nFileSizeLow>65536 || info.nFileSizeLow<12)return false;
    std::ifstream in(path,std::ios::binary);
    size_t remain=info.nFileSizeLow;
    bool data=false;
    for(unsigned i=0;remain;++i){
        uint32_t n{};
        if(i>=130 || remain<4 || !in.read(reinterpret_cast<char*>(&n),4) || n>remain-4)return false;
        std::string word(n,0);
        if(!in.read(word.data(),n) || (!i && word!=name))return false;
        if(i>=2){
            auto part=dir/std::to_string(i-2);
            if(!ordinary(part,false))return false;
            if(word=="Save Game Data")data=fs::file_size(part)>0;
        }
        remain-=4+n;
    }
    stamp=(uint64_t(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime;
    return data && stamp;
}
struct Index {
    fs::path base;
    std::string account;
    std::array<Commit,16> rows{};
    bool open(const fs::path &root){
        account=profile(root);
        if(account.empty())return false;
        base=root/account/"00000000-0000-0000-0000-00007952987a";
        rows=scan();return true;
    }
    std::array<Commit,16> scan()const{
        std::array<Commit,16> found{};
        if(base.empty() || !ordinary(base,true))return found;
        for(auto &folder:fs::directory_iterator(base)){
            auto leaf=folder.path().filename().string();
            int n=number(leaf.substr(0,8));
            if(n<0 || leaf.size()!=25 || leaf[8]!='~' || leaf.find_first_not_of("0123456789abcdef",9)!=leaf.npos ||
               !ordinary(folder.path(),true))continue;
            for(auto &item:fs::directory_iterator(folder.path())){
                auto v=item.path().filename().string();
                if(v.size()<2 || v[0]!='v' || v[1]=='0')continue;
                Commit c{};
                auto end=v.data()+v.size();
                auto parsed=std::from_chars(v.data()+1,end,c.sequence);
                if(parsed.ec!=std::errc{} || parsed.ptr!=end || c.sequence<=found[n].sequence)continue;
                if(complete(item.path(),label(n),c.stamp))found[n]=c;
            }
        }
        return found;
    }
    // Commit identity comes from the selected, complete vN directory. No
    // comparisons of relative timestamps or reads of game payload bytes.
    std::string file(int n)const{
        return n>=0 && n<16?rows[n].file(n,account):std::string{};
    }
    int changed(const std::array<Commit,16>& next,int wanted)const{
        int only=-1;
        for(int i=0;i<16;i++)if(next[i] && !(next[i]==rows[i])){
            if(i==wanted)return i;
            if(only==-1)only=i;else only=-2;
        }
        return wanted>=0?-1:only;
    }
};
}
