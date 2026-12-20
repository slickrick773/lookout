#ifndef CREW_VEIL_H
#define CREW_VEIL_H
// Words kept out of the image. A crew code is held as a number made from it, and a crew name scrambled, both
// worked out when the program is compiled, so neither can be read out of a download as text. It is not a lock:
// the codes are a few digits, and someone who takes the program apart can try them all.
#include <array>
#include <cstddef>
#include <cstdint>

namespace veil {
constexpr std::size_t room=12;                       // A name and its end, at most.
constexpr uint64_t number(const char* text) {
    uint64_t h=0xcbf29ce484222325ull;
    for(const char* salt="crew pad, 2026";*salt;++salt){h^=static_cast<uint8_t>(*salt);h*=0x100000001b3ull;}
    for(;*text;++text){h^=static_cast<uint8_t>(*text);h*=0x100000001b3ull;}
    return h;
}
constexpr uint8_t mask(std::size_t i,uint32_t key) {
    uint32_t x=key+static_cast<uint32_t>(i+1)*0x9E3779B9u;
    x^=x>>16;x*=0x7FEB352Du;x^=x>>15;x*=0x846CA68Bu;x^=x>>16;
    return static_cast<uint8_t>(x);
}
using Hidden=std::array<uint8_t,room>;
constexpr Hidden hide(const char* text,uint32_t key) {
    Hidden out{};bool ended=false;
    for(std::size_t i=0;i<room;++i) {
        const char c=ended?0:text[i];
        if(!c)ended=true;
        out[i]=static_cast<uint8_t>(static_cast<uint8_t>(c)^mask(i,key));
    }
    return out;
}
inline void show(const Hidden& hidden,uint32_t key,char* out) {
    for(std::size_t i=0;i<room;++i)out[i]=static_cast<char>(hidden[i]^mask(i,key));
    out[room-1]=0;
}
}
#endif
