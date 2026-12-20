#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
// How much Bluetooth a board hears, for setting two boards on one desk beside each other: the
// devices in a pass and how strong each was, and since the start how many different devices
// and the strongest each has been. The same line from every board, so the two can be compared.
//
// Counts only. An address is kept on the board, to tell a new device from one heard before,
// and never leaves it.
namespace lookout {
struct BleHearing {
    // Signal in bands of 5 dB: -45 and stronger, -46 to -50, and so on to -91 to -95, then weaker.
    static constexpr std::size_t bands=12;
    static constexpr std::size_t room=4096;                  // Different devices remembered; a power of two.
    static constexpr int noSignal=127;                       // What the radio gives when it has no reading.
    static constexpr std::size_t band(int dbm) {
        return dbm>=-45?0:dbm<-95?bands-1:static_cast<std::size_t>((-46-dbm)/5+1);
    }
    // `memory`: room entries, all zero, the caller's (external memory on a board).
    void begin(uint64_t* memory) {seen=memory;}
    void startPass() {for(uint16_t& n:now)n=0;unknownNow=0;}
    void note(const uint8_t address[6],int dbm) {
        if(dbm==noSignal)++unknownNow;else ++now[band(dbm)];
        if(!seen)return;
        uint64_t key=0;
        for(int i=0;i<6;++i)key=(key<<8)|address[i];
        std::size_t at=static_cast<std::size_t>((key*0x9E3779B97F4A7C15ull)>>52)&(room-1);
        for(std::size_t tried=0;tried<room;++tried,at=(at+1)&(room-1)) {
            if(!seen[at]) {
                if(distinct+1>=room){++full;return;}          // One slot always stays empty, so a search ends.
                seen[at]=used|(key<<8)|byteOf(dbm);++distinct;return;
            }
            if(((seen[at]>>8)&0xFFFFFFFFFFFFull)==key) {
                const int had=signalOf(seen[at]);
                if(dbm!=noSignal && (had==noSignal || dbm>had))seen[at]=used|(key<<8)|byteOf(dbm);
                return;
            }
        }
    }
    // The strongest reading of each different device, by band; those never given a reading apart.
    void best(uint32_t out[bands],uint32_t& unknown) const {
        for(std::size_t i=0;i<bands;++i)out[i]=0;
        unknown=0;
        if(!seen)return;
        for(std::size_t i=0;i<room;++i)if(seen[i]) {
            const int dbm=signalOf(seen[i]);
            if(dbm==noSignal)++unknown;else ++out[band(dbm)];
        }
    }
    // The line. `board` says which board it is; the rest is the pass as the scan reported it.
    std::size_t line(char* out,std::size_t size,const char* board,unsigned long pass,unsigned devices,unsigned random,unsigned named,
                     unsigned long over,unsigned long reports) const {
        uint32_t strongest[bands];uint32_t unknown=0;
        best(strongest,unknown);
        int n=std::snprintf(out,size,"HEAR,board=%s,pass=%lu,devices=%u,random=%u,named=%u,over=%lu,reports=%lu,distinct=%lu,full=%lu,now=",
                            board,pass,devices,random,named,over,reports,static_cast<unsigned long>(distinct),static_cast<unsigned long>(full));
        auto add=[&](const char* format,unsigned long value) {
            if(n>=0 && static_cast<std::size_t>(n)<size)n+=std::snprintf(out+n,size-static_cast<std::size_t>(n),format,value);
        };
        for(std::size_t i=0;i<bands;++i)add(i?"/%lu":"%lu",now[i]);
        add(",now_unknown=%lu,best=",unknownNow);
        for(std::size_t i=0;i<bands;++i)add(i?"/%lu":"%lu",strongest[i]);
        add(",best_unknown=%lu",unknown);
        return n<0?0:static_cast<std::size_t>(n)<size?static_cast<std::size_t>(n):size-1;
    }
    uint32_t distinct=0,full=0;
    uint16_t now[bands]{};uint16_t unknownNow=0;
private:
    static constexpr uint64_t used=1ull<<63;
    static constexpr uint64_t byteOf(int dbm) {return static_cast<uint8_t>(static_cast<int8_t>(dbm));}
    static constexpr int signalOf(uint64_t entry) {return static_cast<int8_t>(entry&0xFF);}
    uint64_t* seen=nullptr;
};
}
