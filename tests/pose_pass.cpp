#include "pose_pass.h"
#include <atomic>
#include <thread>
#include <cstdlib>
#include <cstdio>
using namespace scripts;
namespace pass=scripts::pose_pass;
namespace {
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"Failure at %d\n",__LINE__);std::exit(1);}}while(0)
pass::Event dispatcher;
pass::Evaluate prior;
std::atomic<unsigned> calls{},originals{};
void base(uintptr_t s,uintptr_t f,uintptr_t m){
    CHECK(s && f==s+1 && m==s+2);
    ++originals;
}
pass::Evaluate service(pass::Event cb){
    dispatcher=cb;return base;
}
void listener(uintptr_t s,uintptr_t f,uintptr_t m){
    ++calls;prior(s,f,m);
}
}
int main(){
    int a{},b{};
    Handle first{},second{};
    uint8_t invalid[]{0x00};
    CHECK(pass::subscribe(&a,listener,&prior,nullptr,0,&first,nullptr)==unsupported);
    CHECK(pass::subscribe(&a,listener,&prior,invalid,1,&first,service)==missing);
    CHECK(pass::subscribe(&a,listener,&prior,pass::signature,sizeof(pass::signature),&first,service)==success);
    CHECK(prior==base && dispatcher);
    dispatcher(base,1,2,3);
    CHECK(!calls && originals==1);
    CHECK(pass::subscribe(&b,listener,&prior,nullptr,0,&second,service)==Status(4));
    CHECK(pass::remove(&b,first)==missing);
    pass::start();
    std::thread pool[4];
    for(auto &worker:pool)worker=std::thread([]{for(unsigned i=1;i<=2048;i++)dispatcher(base,i,i+1,i+2);});
    for(auto &worker:pool)worker.join();
    CHECK(calls==8192 && originals==8193 && pass::observed);
    CHECK(pass::remove(&a,first)==success);
    dispatcher(base,4,5,6);
    prior(1,2,3);
    CHECK(calls==8192 && originals==8195);
    CHECK(pass::subscribe(&a,listener,&prior,nullptr,0,&second,service)==success);
    CHECK(pass::remove(&a,first)==missing);
    pass::forget(&a);
    pass::start();
    dispatcher(base,1,2,3);
    CHECK(calls==8192 && originals==8196);
    std::puts("Pose pass ownership, worker dispatch and release passed");
}
