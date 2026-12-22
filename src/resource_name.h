#pragma once
#include <string>
#include <cstring>
#include <algorithm>
namespace resource {
inline uint64_t rotate64(uint64_t x,unsigned shift) {return (x<<shift)|(x>>(64-shift));}
inline uint64_t finalize64(uint64_t h) {
    h=(h^(h>>33))*0xff51afd7ed558ccdULL;
    h=(h^(h>>33))*0xc4ceb9fe1a85ec53ULL;
    return h^(h>>33);
}
// The game's case-folded, non-cryptographic 64-bit resource identifier.
inline uint64_t model_key(std::string text) {
    for (auto &c:text) if (c>='A' && c<='Z') c+=32;
    uint64_t a=0,b=0;
    constexpr uint64_t x=0x87c37b91114253d5ULL,y=0x4cf5ad432745937fULL;
    for (size_t pos=0;pos<text.size();pos+=16) {
        uint64_t block[2]{};
        size_t n=std::min(size_t(16),text.size()-pos);
        std::memcpy(block,text.data()+pos,n);
        a^=rotate64(block[0]*x,31)*y;
        if (n==16) a=(rotate64(a,27)+b)*5+0x52dce729;
        b^=rotate64(block[1]*y,33)*x;
        if (n==16) b=(rotate64(b,31)+a)*5+0x38495ab5;
    }
    a^=text.size();b^=text.size();a+=b;b+=a;
    return finalize64(a)+finalize64(b);
}
}
