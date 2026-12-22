#include "currency.h"
#include <atomic>
namespace currency {
using vice::host;
using stock::Ptr;
namespace {
constexpr uint32_t cash=0x7c407083,add=0xbc9403c8,take=0x3b8f078a;
std::atomic_bool faulted{};
struct Withdrawal {
    uint64_t pad[2]{};
    uint32_t reason=take,flags=0;
    uint64_t instance[2]{};
    int64_t amount{};
    uint32_t item=cash,reserved=0;
};
static_assert(sizeof(Withdrawal)==56);
struct Bag {
    Ptr inventory{},query{};
    uint32_t id{},empty{};
    bool open(){
        uint64_t storage{};
        if(!vice::script_thread()||!host.api||faulted||!supported(host))return false;
        inventory=stock::player_inventory(host);
        using Ready=uint32_t(*)(uint32_t,uint64_t);
        return stock::sample(inventory,12,id) && stock::sample(inventory,16,storage) &&
            stock::sample(inventory,408,query) && query>=65536 &&
            scripts::title_read(host,host.image+0xab3cd80,&empty,4) &&
            reinterpret_cast<Ready>(host.image+0x129270)(id,storage);
    }
    int64_t balance(uint32_t path) const{
        uint64_t args[]{id,cash,path};BbcviResult r{};
        if(host.api->invoke(0xf130826a5222e183ull,args,3,BBCVI_RAW,&r)!=BBCVI_OK || r.words[0]>INT64_MAX)return -1;
        return int64_t(r.words[0]);
    }
};
bool append(Ptr tx,const Slot &slot,bool paying) {
    if(!paying){
        Withdrawal part{};
        part.instance[0]=slot.instance[0];part.instance[1]=slot.instance[1];part.amount=slot.amount;
        return reinterpret_cast<uint8_t(*)(Ptr,Withdrawal*,uint8_t)>(host.image+0x5b66d00)(tx,&part,0)!=0;
    }
    alignas(16) unsigned char scratch[512]{},blank[16]{};
    if(!scripts::title_read(host,host.image+0xabb6900,blank,sizeof blank))return false;
    using Prepare=void(*)(void*,uint32_t,int64_t,const Slot*,uint32_t,uint8_t,uint32_t,void*,uint64_t,uint8_t);
    reinterpret_cast<Prepare>(host.image+0x2eba520)(scratch,cash,slot.amount,&slot,slot.id,0,add,blank,0,1);
    reinterpret_cast<void(*)(Ptr,void*,uint8_t)>(host.image+0x15a4f20)(tx,scratch,0);
    reinterpret_cast<void(*)(void*)>(host.image+0xbfe920)(scratch);
    return true;
}
void discard(Ptr tx){
    Ptr table{},fn{};
    if(stock::sample(tx,0,table) && scripts::title_read(host,table+24,&fn,8) && fn-host.image<host.image_size)
        reinterpret_cast<void(*)(Ptr,unsigned)>(fn)(tx,1);
}
int64_t submit(const Bag &bag,const Offers &offers,int64_t requested,bool paying,bool preview,bool partial){
    auto sum=offers.sum(paying);
    if(sum<0 || sum>requested)return -1;
    if(preview||!sum)return sum;
    if(sum<requested && !partial)return 0;
    using New=Ptr(*)(Ptr,uint32_t,uint8_t,uint32_t);
    auto tx=reinterpret_cast<New>(host.image+0x2ec2410)(bag.query,paying?add:take,0,0);
    if(tx<65536)return -1;
    unsigned added=0;
    for(unsigned i=0;i<offers.count;i++){
        auto &line=offers.data[i];
        if(!line.amount || (paying && (!line.key[0] || !line.key[1] || !line.id)))continue;
        if(!append(tx,line,paying)){discard(tx);return -1;}
        ++added;
    }
    unsigned changes{};
    if(!added || (paying && (!stock::sample(tx,364,changes) || !changes))){
        discard(tx);return -1;
    }
    auto ticket=bag.empty;
    reinterpret_cast<void(*)(Ptr,uint32_t*,Ptr*)>(host.image+0xdaaba0)(bag.query,&ticket,&tx);
    return ticket!=bag.empty?sum:-1;
}
struct Booking {Ptr bag;int64_t target;uint64_t until;};
Booking pending{};
int64_t run(uint32_t path,int64_t amount,bool pay,bool preview,bool partial,bool return_balance){
    if(path!=checking && path!=stash && path!=wallet)return -1;
    Bag bag;
    if(!bag.open())return -1;
    auto before=bag.balance(path);
    if(before<0)return -1;
    if(return_balance){
        auto target=adjust(std::min(before,ceiling),amount);
        if(before==target)return target;
        pay=target>before;
        amount=pay?target-before:before-target;
    }
    if(amount<=0 || amount>ceiling)return -1;
    if(!pay && path==checking && pending.bag==bag.inventory && GetTickCount64()<pending.until && before>pending.target)return -1;
    if(!pay && before<amount)return 0;
    if(path==wallet && pay && !preview){
        using Deposit=void(*)(Ptr,uint32_t*,uint32_t,int64_t,uint32_t,const uint8_t*);
        uint8_t flags=0;
        auto tx=bag.empty;
        reinterpret_cast<Deposit>(host.image+0x11fc930)(bag.query,&tx,cash,amount,add,&flags);
        return tx==bag.empty?-1:return_balance?adjust(before,amount):amount;
    }
    auto def=reinterpret_cast<Ptr(*)(uint32_t)>(host.image+0x3338d40)(path);
    if(!def)return -1;
    Offers offers;
    offers.data=offers.local;
    using Offer=uint8_t(*)(Ptr,uint32_t,int64_t,Offers*,Ptr,void*);
    bool found=reinterpret_cast<Offer>(host.image+(pay?0x8f8c70:0x2ec22c0))(bag.query,cash,amount,&offers,def,nullptr)!=0;
    int64_t result=found?submit(bag,offers,amount,pay,preview,partial):0;
    if(offers.data && offers.data!=offers.local)
        reinterpret_cast<void(*)(Slot*)>(host.image+0x4d9c130)(offers.data);
    if(!pay && path==checking && result>0)pending={bag.inventory,before-result,GetTickCount64()+2000};
    if(return_balance && result>=0)return adjust(before,pay?result:-result);
    return result;
}
int64_t request(uint32_t path,int64_t amount,bool pay,bool preview,bool partial,bool balance){
    __try{return run(path,amount,pay,preview,partial,balance);}
    __except(EXCEPTION_EXECUTE_HANDLER){faulted=true;return -1;}
}
}
scripts::Status service(uint64_t id,scripts::Packet &call){
    if(call.arg_count!=(id==change?2u:id==room?0u:1u))return scripts::bad_request;
    if(id==change && call.args[0]>UINT32_MAX)return scripts::bad_request;
    auto amount=id==room?ceiling:int64_t(call.args[id==change?1:0]);
    auto path=id==change?uint32_t(call.args[0]):checking;
    call.return_count=1;
    call.returns[0]=uint64_t(request(path,amount,id!=debit,id==room,id==credit,id==change));
    return scripts::success;
}
extern "C" __declspec(dllexport) BOOL addStoryCash(){
    return request(wallet,250000,true,false,true,false)>0;
}
extern "C" __declspec(dllexport) BOOL moneyAdd(int which,int64_t amount){
    if(which<0 || which>2 || !amount || amount>ceiling || amount< -ceiling || (which && amount<0) ||
        (which==2 && amount>16777216))return FALSE;
    auto n=amount<0?-amount:amount;
    uint32_t path=which==0?wallet:which==1?stash:checking;
    return request(path,n,amount>0,false,false,false)==n;
}
}
