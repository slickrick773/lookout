// The board a node works for, kept through a restart: only what was kept whole is believed.
#include "node_kept_handheld.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

using namespace lookout::nodekept;

int main() {
    const uint8_t one[6]{0x02,0xA0,0x11,0x22,0x33,0x44},other[6]{0x02,0xA0,0x11,0x22,0x33,0x45};
    uint8_t out[6]{9,9,9,9,9,9};
    // Memory as power on may leave it: nothing, everything, and noise. None is believed, and `out` is not touched.
    Kept kept;
    std::memset(&kept,0,sizeof kept);assert(!held(kept,out));
    std::memset(&kept,0xFF,sizeof kept);assert(!held(kept,out));
    std::srand(7);
    for(int round=0;round<200000;++round) {
        for(std::size_t i=0;i<sizeof kept;++i)reinterpret_cast<uint8_t*>(&kept)[i]=static_cast<uint8_t>(std::rand());
        kept.mark=round&1?set:kept.mark;                       // Half of them with the mark right by chance.
        if(held(kept,out))assert(kept.sum==sumOf(kept.address) && usable(kept.address));
    }
    for(int i=0;i<6;++i)out[i]=9;
    std::memset(&kept,0,sizeof kept);assert(!held(kept,out) && out[0]==9 && out[5]==9);
    // Kept, it is given back as it was; kept again, the later one.
    keep(kept,one);assert(held(kept,out) && !std::memcmp(out,one,6));
    keep(kept,other);assert(held(kept,out) && !std::memcmp(out,other,6));
    // One byte of it changed and it is not believed.
    for(std::size_t i=0;i<sizeof kept;++i) {
        Kept changed=kept;reinterpret_cast<uint8_t*>(&changed)[i]^=0x10;
        uint8_t got[6];assert(!held(changed,got));
    }
    // Forgotten, there is nothing; and an address no board has is never given back, even marked and summed.
    forget(kept);assert(!held(kept,out));
    const uint8_t none[6]{0,0,0,0,0,0},all[6]{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},many[6]{0x01,0xA0,0x11,0x22,0x33,0x44};
    keep(kept,none);assert(!held(kept,out));
    keep(kept,all);assert(!held(kept,out));
    keep(kept,many);assert(!held(kept,out));
    std::puts("node kept handheld: kept whole and given back, and nothing believed of memory that was not");
    return 0;
}
