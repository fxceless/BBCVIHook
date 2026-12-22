#include "native_map.h"
#include <cstdio>
using Rows=screen::NativeRows;
using Ptr=Rows::Ptr;
using Key=Rows::Key;
struct alignas(8) Object{
    unsigned char buf[144]{};
    Ptr ptr(){return reinterpret_cast<Ptr>(buf);}
    template<class T>void put(size_t n,T value){std::memcpy(buf+n,&value,sizeof value);}
    void init(Object &def,Key hash){
        def.put(24,hash);def.put(112,uint16_t(32));put(0,def.ptr());
    }
};
struct Vm {
    Object block[6]{};
    int used{};
    bool failFill{},failPublish{};
    bool valid()const{return true;}
    Ptr make(Ptr type){
        if(used>=6)return 0;
        auto &b=block[used++];b.put(0,type);return b.ptr();
    }
    bool assign(Ptr array,Key pos,Ptr p){std::memcpy(reinterpret_cast<void*>(array+40+8*pos),&p,8);return true;}
    bool fill(const Rows::Set &s,Ptr wrapper,Ptr model,Rows::Data value){
        if(failFill)return false;
        std::memcpy(reinterpret_cast<void*>(wrapper+8),&model,8);
        std::memcpy(reinterpret_cast<void*>(model+12),&s.count,4);
        std::memcpy(reinterpret_cast<void*>(model+24),&value.label,4);
        return true;
    }
    bool publish(const Rows::Set &s,Key size){
        if(failPublish)return false;
        Key header[]={size,s.version+1};
        std::memcpy(reinterpret_cast<void*>(s.list+16),header,sizeof header);
        return true;
    }
};
int main(){
    Object types[5],menu,list,arr,root,base;
    menu.init(types[0],0x057ec478);list.init(types[1],0x847b8fc4);
    arr.init(types[2],0xe4bf15e8);root.init(types[3],0x3300f2b0);base.init(types[4],0xf8111d1c);
    menu.put(32,list.ptr());list.put(8,arr.ptr());list.put(16,1u);
    arr.put(16,0x100000008ull);arr.put(40,root.ptr());root.put(8,base.ptr());
    Rows rows;Vm vm;Rows::Set s{};
    if(Rows::inspect(menu.ptr(),s))return 1;
    arr.put(8,1u);
    Rows::Data data{73,Rows::label(73),1};
    if(!Rows::inspect(menu.ptr(),s) || rows.append(s,data,vm))return 2;
    arr.put(8,2u);
    if(!Rows::inspect(menu.ptr(),s))return 3;
    vm.failFill=true;
    if(rows.append(s,data,vm) || story::read(arr.ptr(),48))return 4;
    vm.failFill=false;vm.failPublish=true;
    if(rows.append(s,data,vm) || story::read(arr.ptr(),48) || rows.select(0x984750e7,1))return 5;
    vm.failPublish=false;
    if(!rows.append(s,data,vm) || !Rows::inspect(menu.ptr(),s) || s.count!=2 || s.version!=1 ||
       story::read<Key>(s.row,24)!=data.label || !rows.select(0x984750e7,1) || rows.pending!=73)return 6;
    if(rows.select(0,1) || !rows.select(0xb841988c,1) || rows.select(0xb841988c,0) || rows.pending!=0)return 7;
    Key other=123;
    std::memcpy(reinterpret_cast<void*>(s.row+24),&other,4);
    if(rows.retire(s,vm))return 8;
    std::memcpy(reinterpret_cast<void*>(s.row+24),&data.label,4);
    if(!rows.retire(s,vm) || story::read(arr.ptr(),48) || story::read<Key>(list.ptr(),16)!=1 ||
        rows.select(0xb841988c,1))return 10;
    types[4].put(24,0u);
    if(Rows::inspect(menu.ptr(),s))return 9;
    std::puts("Native category validation, rollback and selection passed");
}
