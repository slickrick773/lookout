#pragma once
#include "skateboard/core/node_link.h"
#include <algorithm>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace lookout {
// What one radio node did on each channel it was asked to cover, between two lines of the
// file `lookout_channels_NNN.csv`: how long it says it listened there, how many frames it
// counted, the strongest of them, and how many networks it handed over that it heard there.
// A line is written for every channel of the node's plan every ten seconds, so a channel a
// node was asked for and never listened on shows as a line of noughts, and one it listened on
// and heard nothing on shows the time with no frames. Numbers and the node's address tail only.
class NodeChannels {
public:
    static constexpr std::size_t most=40;                // More than the channels there are to ask for.
    struct Slot {uint8_t channel=0;int8_t strongest=-128;uint32_t frames=0,listenedMs=0,networks=0;
        skateboard::core::nodelink::ScanCounts scans{};bool sampled=false,seen=false;};
    // The plan just sent: its channels are kept, with what they have gathered; others go.
    void asked(const uint8_t* channels,std::size_t count) {
        uint8_t wanted[most];std::size_t n=0;
        for(std::size_t i=0;i<count && n<most;++i)
            if(channels[i] && std::find(wanted,wanted+n,channels[i])==wanted+n)wanted[n++]=channels[i];
        // Preserve pending observations on retained channels without a second
        // forty-slot table on the radio task's stack.
        for(std::size_t i=0;i<count_;)
            if(std::find(wanted,wanted+n,slots_[i].channel)==wanted+n)slots_[i]=slots_[--count_];
            else ++i;
        for(std::size_t i=0;i<n;++i) {
            Slot* s=slot(wanted[i]);
            std::swap(slots_[i],*s);
        }
    }
    void reset(){count_=0;}
    void restarted(){for(std::size_t i=0;i<count_;++i)slots_[i].sampled=slots_[i].seen=false;}
    void scanTotals(uint8_t channel,const skateboard::core::nodelink::ScanCounts& counts) {
        if(Slot* s=slot(channel)){s->scans=counts;s->sampled=s->seen=true;}
    }
    // From the node's Activity frame. A channel outside the plan is counted too, if there is room.
    void activity(const skateboard::core::ChannelCount& c) {
        Slot* s=slot(c.channel);if(!s)return;
        s->frames+=c.frames;s->listenedMs+=c.listenedMs;
        if(c.frames && c.strongest>s->strongest)s->strongest=c.strongest;
    }
    // One network the node handed over, heard on `channel`.
    void network(uint8_t channel) {if(Slot* s=slot(channel))++s->networks;}
    std::size_t count() const {return count_;}
    const Slot& at(std::size_t i) const {return slots_[i];}
    // After the lines are written: the counts start again, the channels stay.
    void written() {for(std::size_t i=0;i<count_;++i){auto& s=slots_[i];s.frames=s.listenedMs=s.networks=0;s.strongest=-128;s.sampled=false;}}
    static constexpr char header[]="uptime_ms,node,live_nodes,channel,listened_ms,frames,strongest_dbm,networks,scan_attempts_total,zero_ap_scans_total,aps_returned_total\n";
    // `strongest_dbm` is empty when no frame was counted.
    static std::size_t format(char* out,std::size_t room,uint32_t atMs,const uint8_t id[3],unsigned liveNodes,const Slot& s) {
        char strongest[6]="";
        if(s.frames && s.strongest!=-128)std::snprintf(strongest,sizeof strongest,"%d",int(s.strongest));
        // Blank means no snapshot received in this interval (including older firmware).
        char scans[36]=",,";
        if(s.sampled)std::snprintf(scans,sizeof scans,"%" PRIu32 ",%" PRIu32 ",%" PRIu32,s.scans.attempts,s.scans.zeroApScans,s.scans.apsReturned);
        const int n=std::snprintf(out,room,"%" PRIu32 ",%02X%02X%02X,%u,%u,%" PRIu32 ",%" PRIu32 ",%s,%" PRIu32 ",%s\n",
                                  atMs,id[0],id[1],id[2],liveNodes,unsigned(s.channel),s.listenedMs,s.frames,strongest,s.networks,scans);
        return n>0 && std::size_t(n)<room?std::size_t(n):0;
    }
private:
    Slot* slot(uint8_t channel) {
        if(!channel)return nullptr;
        for(std::size_t i=0;i<count_;++i)if(slots_[i].channel==channel)return &slots_[i];
        if(count_==most)return nullptr;
        slots_[count_]=Slot{};slots_[count_].channel=channel;
        return &slots_[count_++];
    }
    Slot slots_[most]{};std::size_t count_=0;
};
}
