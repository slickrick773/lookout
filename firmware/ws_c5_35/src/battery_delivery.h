#pragma once
#include <cstdint>
#include <cstring>

namespace batterybench {
enum Status:uint32_t {Empty,Armed,Active,Finished,Interrupted,Unobserved};
constexpr uint32_t duration=300000;
struct Record {
    uint32_t version=1,id=0,status=Empty,masks[2]{},reports=0,firstMs=0,lastMs=0;
    uint8_t scanner[3]{};
};
struct Capture {
    Record r;
    uint32_t startMs=0;
    bool arm(uint32_t id,const uint8_t scanner[3]) {
        if(!id || id<=r.id || r.status==Active)return false;
        r=Record{};r.id=id;r.status=Armed;std::memcpy(r.scanner,scanner,3);return true;
    }
    bool start(uint32_t id,uint32_t now) {
        if(r.status!=Armed || id!=r.id)return false;
        startMs=now;r.status=Active;return true;
    }
    void observe(const uint8_t scanner[3],uint8_t channel,const uint8_t address[6],bool first,uint32_t now) {
        const uint32_t elapsed=now-startMs;
        if(r.status!=Active || elapsed>=duration || std::memcmp(r.scanner,scanner,3))return;
        if(first) {
            if(!r.reports)r.firstMs=elapsed;
            ++r.reports;r.lastMs=elapsed;
        }
        if(channel!=6 && channel!=9)return;
        const unsigned band=channel==9;
        if(address[0]==2 && !address[1] && !address[2] && address[3]==0x41+band &&
           !address[4] && address[5]<20)r.masks[band]|=1u<<address[5];
    }
    bool finish() {
        if(r.status!=Active)return false;
        r.status=r.reports?Finished:Unobserved;return true;
    }
    bool reboot() {
        if(r.status!=Active)return false;
        r.status=Interrupted;return true;
    }
};
}
