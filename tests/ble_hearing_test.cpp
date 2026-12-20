// The Bluetooth hearing counter: bands, different devices, the strongest each, and the line.
// Made-up, locally administered addresses.
#include "ble_hearing.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
int main() {
    using lookout::BleHearing;
    assert(BleHearing::band(-30)==0 && BleHearing::band(-45)==0 && BleHearing::band(-46)==1 && BleHearing::band(-50)==1);
    assert(BleHearing::band(-51)==2 && BleHearing::band(-90)==9 && BleHearing::band(-91)==10 && BleHearing::band(-95)==10);
    assert(BleHearing::band(-96)==11 && BleHearing::band(-127)==11);
    std::vector<uint64_t> memory(BleHearing::room,0);
    BleHearing h;h.begin(memory.data());
    const uint8_t a[6]={0x02,0,0,0,0,0x01},b[6]={0x02,0,0,0,0,0x02},c[6]={0x02,0,0,0,0,0x03},zero[6]={};
    h.startPass();
    h.note(a,-48);h.note(b,-93);h.note(c,BleHearing::noSignal);h.note(zero,-70);
    assert(h.distinct==4 && h.now[1]==1 && h.now[10]==1 && h.now[5]==1 && h.unknownNow==1);
    h.startPass();
    assert(h.now[1]==0 && h.unknownNow==0 && h.distinct==4);              // A new pass forgets the pass, not the devices.
    h.note(a,-60);h.note(b,-80);h.note(c,-99);                            // a weaker, b stronger, c a first reading.
    uint32_t best[BleHearing::bands];uint32_t unknown=9;
    h.best(best,unknown);
    assert(h.distinct==4 && unknown==0);
    assert(best[1]==1 && best[7]==1 && best[11]==1 && best[5]==1);        // a keeps -48; b is now -80; c -99; the zero address -70.
    uint32_t sum=0;for(uint32_t n:best)sum+=n;
    assert(sum==4);
    h.note(c,BleHearing::noSignal);h.best(best,unknown);
    assert(best[11]==1 && unknown==0);                                    // No reading does not wipe one.
    char line[400];
    const std::size_t n=h.line(line,sizeof line,"node",7,3,2,1,0,55);
    assert(n==std::strlen(line));
    assert(!std::strncmp(line,"HEAR,board=node,pass=7,devices=3,random=2,named=1,over=0,reports=55,distinct=4,full=0,now=0/0/0/1/0/0/0/1/0/0/0/1,now_unknown=1,best=0/1/0/0/0/1/0/1/0/0/0/1,best_unknown=0",n));
    assert(!std::strstr(line,"02:") && !std::strstr(line,"0200"));        // No address in the line.
    char tiny[20];
    assert(h.line(tiny,sizeof tiny,"node",7,3,2,1,0,55)==sizeof tiny-1 && std::strlen(tiny)==sizeof tiny-1);
    // More different devices than there is room for: counted, not kept, and the search still ends.
    std::vector<uint64_t> second(BleHearing::room,0);
    BleHearing many;many.begin(second.data());
    for(uint32_t i=0;i<BleHearing::room+100;++i) {
        const uint8_t d[6]={0x02,0,uint8_t(i>>16),uint8_t(i>>8),uint8_t(i),0x55};
        many.note(d,-70);
    }
    assert(many.distinct==BleHearing::room-1 && many.full==101);
    many.best(best,unknown);
    assert(best[5]==BleHearing::room-1);
    // With no memory it still counts the pass.
    BleHearing bare;bare.startPass();bare.note(a,-70);
    assert(bare.now[5]==1 && bare.distinct==0);
    std::printf("ble hearing: bands, different devices, the strongest each, the line\n");
}
