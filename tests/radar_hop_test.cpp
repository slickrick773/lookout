// RADAR's quick listening while turning: the channel a beacon says, which channels are gone round, and when
// the holder counts as turning.
#include "radar_hop.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace lookout::radarhop;

// A beacon's bytes: 36 of header and fixed part, a name, the rates, then (if `ds`) the channel it is on.
static std::vector<uint8_t> beacon(const char* name,int ds) {
    std::vector<uint8_t> f(36,0);f[0]=0x80;
    f.push_back(0);f.push_back(static_cast<uint8_t>(std::char_traits<char>::length(name)));
    for(const char* c=name;*c;++c)f.push_back(static_cast<uint8_t>(*c));
    f.push_back(1);f.push_back(4);for(int i=0;i<4;++i)f.push_back(0x82);
    if(ds>=0){f.push_back(3);f.push_back(1);f.push_back(static_cast<uint8_t>(ds));}
    f.push_back(5);f.push_back(4);for(int i=0;i<4;++i)f.push_back(0);
    return f;
}
int main() {
    {   // The channel a beacon says, and a reading taken beside it.
        const auto on6=beacon("HOME",6),silent=beacon("HOME",-1),hidden=beacon("",11);
        assert(saidChannel(on6.data(),on6.size())==6);
        assert(saidChannel(silent.data(),silent.size())==0);
        assert(saidChannel(hidden.data(),hidden.size())==11);
        assert(ownChannel(on6.data(),on6.size(),6)==6);
        assert(ownChannel(on6.data(),on6.size(),5)==0 && ownChannel(on6.data(),on6.size(),7)==0);   // Heard from the side: not used.
        assert(ownChannel(silent.data(),silent.size(),3)==3);                                       // It does not say: where the radio was.
        assert(ownChannel(silent.data(),silent.size(),149)==149 && ownChannel(on6.data(),on6.size(),36)==36);
        // Cut short anywhere, it reads nothing past the end.
        for(std::size_t cut=0;cut<=on6.size();++cut)(void)saidChannel(on6.data(),cut);
        std::vector<uint8_t> lying=beacon("HOME",6);lying[37]=200;                                  // A name longer than the frame.
        assert(saidChannel(lying.data(),lying.size())==0);
    }
    {   // The channels gone round: the busiest, those heard of late, ten at most.
        Channels c;uint8_t out[Channels::most]{};
        assert(c.pick(out,1000)==0);
        for(int i=0;i<30;++i)c.heard(6,1000+i);
        for(int i=0;i<10;++i)c.heard(1,1000+i);
        for(int i=0;i<20;++i)c.heard(149,1000+i);
        c.heard(0,1000);
        assert(c.pick(out,2000)==3 && out[0]==6 && out[1]==149 && out[2]==1);
        assert(c.pick(out,1000+Channels::freshMs+50)==0);               // Not heard for a while: left out.
        Channels stray;
        for(int i=0;i<100;++i)stray.heard(6,1000+i);
        for(int i=0;i<4;++i)stray.heard(4,1000+i);                      // A stray few beside a busy one: not gone round.
        for(int i=0;i<5;++i)stray.heard(3,1000+i);
        assert(stray.pick(out,2000)==2 && out[0]==6 && out[1]==3);
        c.heard(11,200000);
        assert(c.pick(out,200100)==1 && out[0]==11);
        c.fade();c.fade();
        assert(c.pick(out,200100)==1);                                  // Faded to nothing, it is still a channel heard of late.
        Channels many;
        for(uint8_t ch=1;ch<=60;++ch)for(int i=0;i<ch;++i)many.heard(ch,5000+ch);   // More than it keeps: the oldest make room.
        const std::size_t n=many.pick(out,6000);
        assert(n==Channels::most && out[0]==60 && out[9]==51);
    }
    {   // Turning: a real turn, not the gyro's creep; over five seconds after the last of it.
        Moving m;
        for(uint32_t ms=0;ms<60000;ms+=20)m.faced(0.5f*ms/1000.0f,ms);  // Half a degree a second: creep.
        assert(!m.turning(60000));
        m.reset();
        uint32_t ms=0;float d=0;
        for(;ms<3000;ms+=20,d+=7.2f*0.02f)m.faced(d,ms);                // A circle in 50 s.
        assert(m.turning(ms));
        for(;ms<6000;ms+=20)m.faced(d,ms);                              // Stopped for 3 s: still the turn.
        assert(m.turning(ms));
        for(;ms<9500;ms+=20)m.faced(d,ms);
        assert(!m.turning(ms));
        m.reset();
        for(ms=0;ms<60000;ms+=20)m.faced(9.0f*std::sin(ms/1000.0f*6.2832f*0.9f),ms);   // A walk: nine degrees each way, a step a second.
        assert(!m.turning(ms));
        for(d=0;ms<63000;ms+=20,d+=7.2f*0.02f)m.faced(d+9.0f*std::sin(ms/1000.0f*6.2832f*0.9f),ms);   // Then a turn, still swaying.
        assert(m.turning(ms));
        m.reset();ms=0;d=0;
        for(;ms<10000;ms+=20,d-=3.0f*0.02f)m.faced(d,ms);               // A slow circle the other way, two minutes round.
        assert(m.turning(ms));
    }
    {   // A turn on the radio is short enough for the scan's wait and, with nodes, for theirs.
        assert(plan(false).stayMs*plan(false).channels<400 && plan(false).stayMs>=103);
        assert(plan(true).stayMs*plan(true).channels<90 && plan(true).restMs>=2*plan(true).stayMs);
    }
    std::puts("radar hop: a beacon's own channel, the busiest channels of late, a turn is not the gyro's creep");
}
