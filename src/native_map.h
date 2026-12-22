#pragma once
#include "story.h"
#include <array>
#include <atomic>
namespace screen {
struct NativeRows {
    using Key=uint32_t;
    using Ptr=uintptr_t;
    struct Data {Key key,label;uint64_t picture;};
    struct Set {Ptr object{},list{},array{},wrapper{},row{};Key count{},capacity{},version{},bytes{};};
    std::array<std::atomic<Key>,7> mapping{};
    std::atomic<Key> first{UINT32_MAX},pending{UINT32_MAX};
    static bool inspect(Ptr object,Set &out){
        using story::read;
        auto type=[](Ptr p){return read<Key>(story::kind(p),24);};
        auto list=read(object,32),array=read(list,8);
        if(type(object)!=0x057ec478 || type(list)!=0x847b8fc4 || type(array)!=0xe4bf15e8 ||
           read(array,16)!=0x100000008ull)return false;
        auto n=read<Key>(list,16),cap=read<Key>(array,8);
        if(!n || n>128 || n>cap || cap>1024)return false;
        Ptr wrapper{},row{};
        for(Key i=0;i<n;++i){
            wrapper=read(array,40+i*8);
            row=read(wrapper,8);
            if(type(wrapper)!=0x3300f2b0 || type(row)!=0xf8111d1c || read<Key>(row,12,UINT32_MAX)!=i)return false;
        }
        auto bytes=read<uint16_t>(story::kind(row),112);
        if(bytes<29 || bytes>128 || read<uint16_t>(story::kind(wrapper),112)<8)return false;
        out={object,list,array,wrapper,row,n,cap,read<Key>(list,20),bytes};
        return true;
    }
    void clear(){
        first=UINT32_MAX;
        for(auto &k:mapping)k=0;
        pending=UINT32_MAX;
    }
    bool select(Key event,Key index){
        if(event!=0x984750e7 && event!=0xb841988c)return false;
        auto offset=first.load();
        if(offset==UINT32_MAX)return false;
        auto item=index>=offset && index-offset<mapping.size()?mapping[index-offset].load():0;
        pending=item;
        return item!=0;
    }
    static constexpr Key label(Key key){return 0xbbc7a000u+(key-0x4d524f57);}
    template<class Factory>
    bool retire(const Set &s,Factory &vm){
        // Only truncate a suffix we published. If the game rebuilt/reordered
        // this list, leave it alone and return to the keyboard legend.
        Key start=first.load();
        if(start==UINT32_MAX)return true;
        if(!start || start>=s.count || s.count-start>mapping.size())return false;
        for(Key i=start;i<s.count;i++){
            Key key=mapping[i-start].load();
            auto model=story::read(story::read(s.array,40+8*i),8);
            if(!key || story::read<Key>(model,24)!=label(key))return false;
        }
        if(!vm.valid() || story::read(s.object,32)!=s.list || story::read(s.list,8)!=s.array ||
            story::read<Key>(s.list,16)!=s.count || story::read<Key>(s.list,20)!=s.version ||
            !vm.publish(s,start))return false;
        clear();
        for(Key i=start;i<s.count;i++){
            if(!vm.valid() || story::read(s.list,8)!=s.array || story::read<Key>(s.list,16)!=start ||
               story::read<Key>(s.list,20)!=s.version+1 || !vm.assign(s.array,i,0))return false;
        }
        return true;
    }
    template<class Factory>
    bool append(const Set &s,Data row,Factory &vm){
        using story::read;
        auto pos=s.count;
        if(!row.key || !row.label || pos>=s.capacity || read(s.array,40+8*pos) ||
           (first!=UINT32_MAX && (pos<first || pos-first>=mapping.size())))return false;
        auto valid=[&](){
            return read(s.object,32)==s.list && read(s.list,8)==s.array &&
                read<Key>(s.list,16)==pos && read<Key>(s.list,20)==s.version && vm.valid();
        };
        if(!valid())return false;
        const auto wrapper=vm.make(story::kind(s.wrapper));
        if(!wrapper || !valid() || !vm.assign(s.array,pos,wrapper))return false;
        const auto model=vm.make(story::kind(s.row));
        if(!model || !valid() || read(s.array,40+8*pos)!=wrapper ||
           !vm.fill(s,wrapper,model,row)){
            if(valid() && read(s.array,40+8*pos)==wrapper)vm.assign(s.array,pos,0);
            return false;
        }
        auto start=first.load();
        if(start==UINT32_MAX){first=pos;start=pos;}
        const auto offset=pos-start;
        if(offset>=mapping.size()){
            if(valid())vm.assign(s.array,pos,0);
            return false;
        }
        mapping[offset]=row.key;
        if(!vm.publish(s,s.count+1)){
            mapping[offset]=0;
            if(!offset)first=UINT32_MAX;
            if(valid())vm.assign(s.array,pos,0);
            return false;
        }
        return true;
    }
};
}
