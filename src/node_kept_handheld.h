#pragma once
// The board a node works for, kept through a restart that is not a loss of power.
//
// A node works for whoever last sent it an Assign and, until now, kept nothing of that across a restart: it
// started as anyone's, and the first board to answer its Hello had it. An update ends in a restart, so with two
// boards in reach that manage, a node updated by one could come up as the other's and never tell the first
// that it kept its new image (seen on the bench, 2026-12-24). Kept here, in memory the chip holds through a
// restart, the node says its first Hellos to the board it had. Nothing else changes: fifteen visits unanswered
// and it lets go, as it always has, and power really going leaves nothing here to find.
//
// The memory is not cleared at power on, so what is there is believed only with its mark and its sum right.
#include <cstdint>
#include <cstring>

namespace lookout::nodekept {
constexpr uint32_t set=0x4B48444Cu;

struct Kept {
    uint32_t mark;
    uint8_t address[6];
    uint16_t sum;
};

inline uint16_t sumOf(const uint8_t address[6]) {
    uint16_t s=0x5A17;
    for(int i=0;i<6;++i)s=static_cast<uint16_t>(static_cast<uint16_t>((s<<3)|(s>>13))^address[i]^static_cast<uint16_t>(0x1D*(i+1)));
    return s;
}
// An address no board has: all zeros, all ones, or one meant for many.
inline bool usable(const uint8_t address[6]) {
    bool zeros=true,ones=true;
    for(int i=0;i<6;++i){zeros=zeros && address[i]==0;ones=ones && address[i]==0xFF;}
    return !zeros && !ones && !(address[0]&1);
}
inline void keep(Kept& kept,const uint8_t address[6]) {
    std::memcpy(kept.address,address,6);kept.sum=sumOf(address);kept.mark=set;
}
inline void forget(Kept& kept) {kept.mark=0;}
// True, with the address in `out`, only when one was kept whole. `out` is left alone otherwise.
inline bool held(const Kept& kept,uint8_t out[6]) {
    if(kept.mark!=set || kept.sum!=sumOf(kept.address) || !usable(kept.address))return false;
    std::memcpy(out,kept.address,6);
    return true;
}
}
