#pragma once
#include "skateboard/core/channel_activity.h"
#include <cstdint>

namespace lookout {
// How busy each Wi-Fi channel has been lately, from what the radio nodes and this board's own
// listener counted while they were on it. A figure is frames a second over about the last
// twenty seconds of reports; a channel nobody has reported on for half a minute has none.
//
// This counts frames a radio handed over while it visited. It is not a measure of the air:
// weak or broken frames are not in it, a node that asks on a channel is answered there and
// those answers are in it, and two nodes on one channel each add their own.
//
// One caller at a time: the firmware guards it.
class ChannelActivity {
public:
    static constexpr uint32_t windowMs=10000,staleMs=30000;
    struct Busy {bool known=false;uint16_t framesPerSecond=0;int8_t strongest=-128;};
    void add(const skateboard::core::ChannelCount& c,uint32_t nowMs) {
        if(!c.channel || c.channel>highest || !c.listenedMs)return;
        Slot& s=slots_[c.channel];
        if(!s.used || nowMs-s.at>staleMs){s={};s.used=true;s.turnedAt=nowMs;s.now=s.before=-128;}
        else if(nowMs-s.turnedAt>=windowMs) {                    // The window turns: half of what was counted stays.
            s.frames/=2;s.listenedMs/=2;s.before=s.now;s.now=-128;s.turnedAt=nowMs;
        }
        s.frames+=c.frames;s.listenedMs+=c.listenedMs;s.at=nowMs;
        if(c.frames && c.strongest>s.now)s.now=c.strongest;
    }
    Busy at(uint8_t channel,uint32_t nowMs) const {
        Busy out;
        if(!channel || channel>highest)return out;
        const Slot& s=slots_[channel];
        if(!s.used || !s.listenedMs || nowMs-s.at>staleMs)return out;
        out.known=true;
        const uint64_t rate=(uint64_t(s.frames)*1000+s.listenedMs/2)/s.listenedMs;
        out.framesPerSecond=static_cast<uint16_t>(rate>0xFFFF?0xFFFF:rate);
        out.strongest=s.now>s.before?s.now:s.before;
        return out;
    }
    uint32_t reports() const {return reports_;}
    void counted() {++reports_;}                                 // One report taken in, of however many channels.
private:
    static constexpr unsigned highest=skateboard::core::ChannelTally::highest;
    struct Slot {uint32_t frames=0,listenedMs=0,at=0,turnedAt=0;int8_t now=-128,before=-128;bool used=false;};
    Slot slots_[highest+1]{};uint32_t reports_=0;
};
}
