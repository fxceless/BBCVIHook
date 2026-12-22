#pragma once
#include "script_api.h"
#include <array>
#include <vector>
namespace shops {
enum Service:uint64_t{
    add=0x5649534553544941ull,info=0x5649534553544946ull,open=0x564953454f50534eull,
    watch=0x56495345524b5754ull,counter=0x56495345434e5452ull
};
inline bool known(uint64_t n){return n==add || n==info || n==open || n==watch || n==counter;}
struct Record {uint32_t item{},mask{},category{};int price=-1;bool unlock=true;};
struct Sample {
    uint32_t slot{},mask{},count{};uint64_t sequence{};
    std::array<unsigned char,48> bytes{};
    std::array<uint32_t,16> items{};
};
struct Rack {uint32_t option{},label{};float x{},y{},z{};};
inline bool accepts(const Record &r,uint32_t mask){return (r.mask&mask)==r.mask;}
void prepare(bool clothing);
void event(uint32_t site,const uint64_t *args,int n,uint64_t *result) noexcept;
bool available();
bool put(void*,Record);
bool erase(void*,uint32_t id=0);
std::vector<Sample> samples();
void reset();
void tick();
scripts::Status service(uint64_t,scripts::Packet&);
}
namespace catalog {int market_price(uint32_t,uint32_t,uint32_t);}
