#include "animation_jobs.h"
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace scripts;
namespace jobs=scripts::animation_jobs;
namespace {
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"Failure at %d\n",__LINE__);std::exit(1);}}while(0)
struct Frame {size_t stage;uint8_t status;unsigned hits{},calls{};};
jobs::Job delegates[jobs::count]{};
jobs::Job workers[jobs::count]{};
unsigned connections[jobs::count]{};
template<size_t I> uint8_t original(void *p){
    auto &f=*static_cast<Frame*>(p);
    CHECK(f.stage==I);
    ++f.calls;
    return f.status;
}
template<size_t I> uint8_t client(void *p){
    auto &f=*static_cast<Frame*>(p);
    CHECK(f.stage==I);
    ++f.hits;
    return delegates[I](p);
}
constexpr jobs::Job originals[]={original<0>,original<1>,original<2>};
constexpr jobs::Job clients[]={client<0>,client<1>,client<2>};
jobs::Job connect(size_t i,jobs::Job worker){
    CHECK(i<jobs::count && !connections[i]);
    ++connections[i];
    workers[i]=worker;
    return originals[i];
}
jobs::Job unavailable_service(size_t,jobs::Job){return nullptr;}
void exercise(size_t i,bool delivered,uint8_t status){
    Frame f{i,status};
    CHECK(workers[i](&f)==status);
    CHECK(f.hits==unsigned(delivered) && f.calls==1);
}
}
int main(){
    int a{},b{};
    Handle handles[jobs::count]{};
    Handle scratch{};
    CHECK(jobs::find(pose_pass::titlePass)==jobs::count);
    CHECK(jobs::find(0x100000000ULL+jobs::stages[1].rva)==jobs::count);
    CHECK(!jobs::owns(pose_pass::eventId) && !jobs::owns(jobs::firstId+uint32_t(jobs::count)));
    CHECK(jobs::subscribe(jobs::count,&a,clients[0],nullptr,nullptr,0,&scratch,connect)==unsupported);
    for(size_t i=0;i<jobs::count;++i){
        const auto &stage=jobs::stages[i];
        CHECK(jobs::find(stage.rva)==i);
        auto subscribe=[&](const uint8_t *bytes,uint32_t length,jobs::Connect service){
            return jobs::subscribe(i,&a,clients[i],&delegates[i],bytes,length,&handles[i],service);
        };
        uint8_t mismatch[12]{};
        CHECK(subscribe(mismatch,sizeof mismatch,connect)==missing);
        CHECK(subscribe(nullptr,1,connect)==bad_request);
        CHECK(subscribe(stage.entry,17,connect)==missing);
        CHECK(subscribe(stage.entry,12,nullptr)==unsupported);
        CHECK(subscribe(stage.entry,12,unavailable_service)==unavailable);
        CHECK(!delegates[i] && !handles[i].id && !connections[i]);
        CHECK(subscribe(stage.entry,12,connect)==success && delegates[i]==originals[i]);
        CHECK(jobs::owns(handles[i].id));
        CHECK(jobs::subscribe(i,&b,clients[i],nullptr,nullptr,0,&scratch,connect)==Status(4));
        CHECK(jobs::remove(&b,handles[i])==missing);
        exercise(i,false,0);
        CHECK(!jobs::slots[i].observed);
    }
    // Rejected owners must leave the original installed for a replacement.
    auto stale=handles[1];
    CHECK(jobs::remove(&a,stale)==success);
    CHECK(jobs::subscribe(1,&b,clients[1],&delegates[1],nullptr,0,&handles[1],connect)==success);
    CHECK(jobs::remove(&b,stale)==missing);
    jobs::start();
    std::thread threads[4];
    for(auto &thread:threads)thread=std::thread([]{
        for(unsigned n=0;n<2048;++n)
            for(size_t i=0;i<jobs::count;++i)exercise(i,true,uint8_t(n&1));
    });
    for(auto &thread:threads)thread.join();
    jobs::forget(&a);
    for(size_t i=0;i<jobs::count;++i){
        CHECK(jobs::slots[i].observed && connections[i]==1);
        exercise(i,i==1,1);
    }
    CHECK(jobs::remove(&b,handles[1])==success);
    jobs::start();
    for(size_t i=0;i<jobs::count;++i)exercise(i,false,1);
    std::puts("Fast pose, cloth and expressions passed 24576 worker calls, completion results and detach");
}
