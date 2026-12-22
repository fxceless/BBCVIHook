#pragma once
#include <Windows.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <string>
#include <string_view>
namespace releases {
constexpr uint64_t reminder_id=0x5649534555504453ull;
struct Version {
    char name[64],current[24],latest[24];
    int newer,answered;
    char file[128],digest[65],url[200];
};
static_assert(sizeof(Version)==516);
inline bool repository(std::string_view value){
    auto sep=value.find('/');
    if(sep==value.npos || !sep || sep>=value.size()-1 || value.size()>160 || value.find('/',sep+1)!=value.npos ||
        value.find("..")!=value.npos || value[0]=='.' || value[sep+1]=='.')return false;
    return value.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ./_-")==value.npos;
}
inline bool newer(std::string_view tag,std::string_view installed){
    auto parse=[](std::string_view v,std::array<unsigned,4>& n){
        if(!v.empty() && (v[0]=='v'||v[0]=='V'))v.remove_prefix(1);
        for(auto &num:n){
            auto res=std::from_chars(v.data(),v.data()+v.size(),num);
            if(res.ec!=std::errc{})return false;
            if(res.ptr==v.data()+v.size() || *res.ptr=='+' || *res.ptr=='-')return true;
            if(*res.ptr!='.')return false;
            v.remove_prefix(res.ptr-v.data()+1);
        }
        return false;
    };
    std::array<unsigned,4> a{},b{};
    return parse(tag,a)&&parse(installed,b)&&a>b;
}
void start(const wchar_t*);
void tick();
bool reminder(int);
void manifest(const wchar_t*);
}
