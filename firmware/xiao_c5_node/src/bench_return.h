#pragma once
#include <cstdint>
namespace benchreturn {
enum State:uint32_t {Empty,Pending,Running,Frozen,Interrupted};
#ifdef LOOKOUT_NODE_VISIT_BENCH
struct ChannelTiming {uint32_t count=0,last=0,longest=0;};
#endif
struct Record {
    uint32_t state=Empty,run=0,masks[2]{},visits[2]{};
#ifdef LOOKOUT_NODE_VISIT_BENCH
    ChannelTiming timing[166]{};
#endif
};
inline constexpr uint32_t durationMs=300000;
struct Capture {
    Record record;
    uint32_t began=0;
    bool arm(uint32_t id) {
        if(!id || id<=record.run || record.state==Running)return false;
        record=Record{};record.state=Pending;record.run=id;
        return true;
    }
    bool startLive(uint32_t id,uint32_t now) {
        if(!arm(id))return false;
        record.state=Running;began=now;return true;
    }
    bool freeze(uint32_t id) {
        if(id!=record.run || record.state!=Running)return false;
        record.state=Frozen;return true;
    }
    bool boot(uint32_t now) {
        if(record.state==Running){record.state=Interrupted;return true;}
        if(record.state!=Pending)return false;
        began=now;record.state=Running;return true;
    }
    bool finish(uint32_t now) {
        if(record.state!=Running || now-began<durationMs)return false;
        record.state=Frozen;return true;
    }
#ifdef LOOKOUT_NODE_VISIT_BENCH
    void timedVisit(uint8_t channel,uint32_t now) {
        const uint32_t elapsed=now-began;
        if(record.state!=Running || channel>=166 || elapsed<45000 || elapsed>=durationMs)return;
        auto& t=record.timing[channel];
        if(t.count && elapsed-t.last>t.longest)t.longest=elapsed-t.last;
        ++t.count;t.last=elapsed;
    }
#endif
    void returned(uint8_t channel,const uint8_t* bssid) {
        if(record.state!=Running || (channel!=6 && channel!=9))return;
        const unsigned i=channel==9;
        if(bssid[0]==2 && !bssid[1] && !bssid[2] && bssid[3]==0x41+i && !bssid[4] && bssid[5]<20)
            record.masks[i]|=1u<<bssid[5];
    }
    void visit(uint8_t channel) {
        if(record.state==Running && (channel==6 || channel==9))++record.visits[channel==9];
    }
};
}
