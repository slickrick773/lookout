#pragma once
#include <cstddef>
#include <cstdint>
#include "skateboard/core/ble_heard.h"
#include <cstring>

namespace lookout {
// What a node that listens for Bluetooth hands over to the handheld, and when. A device near
// the rider is heard pass after pass; handing each one over at every visit would fill the link
// with repeats. So a device is due when it is first heard, again once ten seconds have gone,
// sooner if it is heard 6 dB stronger than when last handed over, and at once when more is known
// of it than was: a name where it had none, the whole of one that was cut short, a maker's number,
// other data from the maker, a service. A device sends these in turn, and the list may know it by
// the one that comes last. Design intent, not measured.
//
// An address is kept on the node, to tell a repeat from a new device, and never printed. When
// the memory is three quarters full it is emptied, and everything heard is due again.
struct BleRelay {
    static constexpr std::size_t room=4096;                  // Devices remembered; a power of two.
    static constexpr uint32_t againMs=10000;
    static constexpr int strongerDb=6,noSignal=127;          // noSignal: what the radio gives when it has no reading.
    struct Entry {uint64_t key,known;uint32_t at;int8_t signal;};   // key 0: empty.
    // What is known of a device, as marks: its name, that the name is whole, a maker's number, one of 28 for each
    // service and one of 32 for each start of the maker's data. Two may share a mark: the second then waits for the ten
    // seconds. A device whose data is never the same twice runs out of marks, and is then as it was before.
    static uint64_t evidence(const skateboard::core::DeviceKind::Sighting& h) {
        uint64_t k=0;
        if(h.name && h.name[0])k|=h.shortenedName?1u:3u;
        const auto mix=[](uint32_t v){v*=0x9E3779B1u;return v>>16;};
        const auto service=[&](uint16_t uuid){if(uuid)k|=uint64_t(1)<<(4+mix(uuid)%28);};
        if(h.company!=skateboard::core::noCompany)k|=4;
        if(h.makerData!=0xFFFF)k|=uint64_t(1)<<(32+mix(uint32_t(h.company)<<16|h.makerData)%32);
        service(h.service);for(const uint16_t other:h.moreServices)service(other);
        return k;
    }
    // `memory`: room entries, all zero, the caller's (external memory on a board).
    void begin(Entry* memory) {seen=memory;used=0;}
    bool due(const uint8_t address[6],int signal,uint64_t known,uint32_t now) {
        if(!seen)return true;
        uint64_t key=uint64_t(1)<<48;                        // Never zero, whatever the address.
        for(int i=0;i<6;++i)key|=uint64_t(address[i])<<(8*(5-i));
        std::size_t at=static_cast<std::size_t>((key*0x9E3779B97F4A7C15ull)>>52)&(room-1);
        for(std::size_t tried=0;tried<room;++tried,at=(at+1)&(room-1)) {
            Entry& e=seen[at];
            if(e.key==key) {
                const bool stronger=signal!=noSignal && (e.signal==noSignal || signal>=e.signal+strongerDb);
                if(!(now-e.at>=againMs || stronger || (known&~e.known)))return false;
                e.at=now;if(signal!=noSignal)e.signal=static_cast<int8_t>(signal);
                e.known|=known;
                return true;
            }
            if(!e.key)break;
        }
        if(used*4>=room*3){std::memset(seen,0,room*sizeof *seen);used=0;++emptied;at=static_cast<std::size_t>((key*0x9E3779B97F4A7C15ull)>>52)&(room-1);}
        while(seen[at].key)at=(at+1)&(room-1);
        seen[at]={key,known,now,static_cast<int8_t>(signal)};++used;
        return true;
    }
    uint32_t used=0,emptied=0;
private:
    Entry* seen=nullptr;
};
}
