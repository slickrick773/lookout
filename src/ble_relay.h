#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout {
// What a node that listens for Bluetooth hands over to the handheld, and when. A device near
// the rider is heard pass after pass; handing each one over at every visit would fill the link
// with repeats. So a device is due when it is first heard, again once ten seconds have gone,
// sooner if it is heard 6 dB stronger than when last handed over, and at once when it has a
// name and had none. Design intent, not measured.
//
// An address is kept on the node, to tell a repeat from a new device, and never printed. When
// the memory is three quarters full it is emptied, and everything heard is due again.
struct BleRelay {
    static constexpr std::size_t room=4096;                  // Devices remembered; a power of two.
    static constexpr uint32_t againMs=10000;
    static constexpr int strongerDb=6,noSignal=127;          // noSignal: what the radio gives when it has no reading.
    struct Entry {uint64_t key;uint32_t at;int8_t signal;bool named;};   // key 0: empty.
    // `memory`: room entries, all zero, the caller's (external memory on a board).
    void begin(Entry* memory) {seen=memory;used=0;}
    bool due(const uint8_t address[6],int signal,bool named,uint32_t now) {
        if(!seen)return true;
        uint64_t key=uint64_t(1)<<48;                        // Never zero, whatever the address.
        for(int i=0;i<6;++i)key|=uint64_t(address[i])<<(8*(5-i));
        std::size_t at=static_cast<std::size_t>((key*0x9E3779B97F4A7C15ull)>>52)&(room-1);
        for(std::size_t tried=0;tried<room;++tried,at=(at+1)&(room-1)) {
            Entry& e=seen[at];
            if(e.key==key) {
                const bool stronger=signal!=noSignal && (e.signal==noSignal || signal>=e.signal+strongerDb);
                if(!(now-e.at>=againMs || stronger || (named && !e.named)))return false;
                e.at=now;if(signal!=noSignal)e.signal=static_cast<int8_t>(signal);
                e.named=e.named || named;
                return true;
            }
            if(!e.key)break;
        }
        if(used*4>=room*3){std::memset(seen,0,room*sizeof *seen);used=0;++emptied;at=static_cast<std::size_t>((key*0x9E3779B97F4A7C15ull)>>52)&(room-1);}
        while(seen[at].key)at=(at+1)&(room-1);
        seen[at]={key,now,static_cast<int8_t>(signal),named};++used;
        return true;
    }
    uint32_t used=0,emptied=0;
private:
    Entry* seen=nullptr;
};
}
