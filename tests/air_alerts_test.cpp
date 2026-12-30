// Pwnagotchi, a run of frames that throw clients off one network, and an open twin (src/air_alerts.h), on the
// desk. Frames here are made up, with made-up addresses. The three are the detector's own alerts, not names.
#include "air_alerts.h"
#include "alert_card.h"
#include "alert_family.h"
#include "name_watchlist.h"
#include "told_alerts.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace lookout::airalert;
namespace {
std::vector<uint8_t> frame(uint8_t kind,const uint8_t sender[6],const uint8_t net[6]=nullptr) {
    std::vector<uint8_t> f(36,0);f[0]=kind;
    static const uint8_t def[6]={0x02,0x03,0x04,0x05,0x06,0x07};
    const uint8_t* a3=net?net:def;
    for(int i=0;i<6;++i){f[4+i]=0xFF;f[10+i]=sender[i];f[16+i]=a3[i];}
    return f;
}
}
int main() {
    const uint8_t other[6]={0x02,0x11,0x22,0x33,0x44,0x55},near[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAE};
    {   // Pwnagotchi: a beacon from its one sender, and nothing else.
        auto pwn=frame(0x80,pwnagotchiSender);
        assert(pwnagotchi(pwn.data(),pwn.size()));
        assert(!pwnagotchi(pwn.data(),23));                               // Too short to hold a sender.
        auto beacon=frame(0x80,other),close=frame(0x80,near),probe=frame(0x40,pwnagotchiSender),data=frame(0x08,pwnagotchiSender);
        assert(!pwnagotchi(beacon.data(),beacon.size()) && !pwnagotchi(close.data(),close.size()));
        assert(!pwnagotchi(probe.data(),probe.size()) && !pwnagotchi(data.data(),data.size()));
        auto swapped=frame(0x80,other);for(int i=0;i<6;++i)swapped[16+i]=pwnagotchiSender[i];
        assert(!pwnagotchi(swapped.data(),swapped.size()));               // The sender's bytes in the network field are not it.
    }
    {   // Frames that throw a client off.
        auto de=frame(0xC0,other),dis=frame(0xA0,other),beacon=frame(0x80,other),auth=frame(0xB0,other);
        assert(throwsOff(de.data(),de.size()) && throwsOff(dis.data(),dis.size()));
        assert(!throwsOff(beacon.data(),beacon.size()) && !throwsOff(auth.data(),auth.size()) && !throwsOff(de.data(),10));
    }
    {   // An open twin: an open network with a locked one's name, from another address.
        const uint8_t a[6]={2,0,0,0,0,1},b[6]={2,0,0,0,0,2},c[6]={2,0,0,0,0,3},d[6]={2,0,0,0,0,4},e[6]={2,0,0,0,0,5};
        const Net pass[]={{"HOME",a,false},{"CAFE",b,true},{"HOME",c,true},{"",d,true}};
        assert(openTwin(pass,4)==2 && openTwin(pass,4,3)==4);
        const Net mesh[]={{"HOME",a,false},{"HOME",b,false},{"GUEST",c,true},{"GUEST",d,true}};
        assert(openTwin(mesh,4)==4);                                      // Sets of access points, all locked or all open.
        const Net hidden[]={{"",a,false},{"",b,true},{nullptr,c,true}};
        assert(openTwin(hidden,3)==3);
        const Net same[]={{"HOME",a,false},{"HOME",a,true}};              // One address heard both ways: not two networks.
        assert(openTwin(same,2)==2 && openTwin(same,0)==0);
        // A provider's hotspots or a chain's guest network: the name open from two or more addresses beside a
        // locked one. Not a copy, wherever the locked one stands in the pass.
        const Net provider[]={{"TOWN-WIFI",a,true},{"TOWN-WIFI",b,false},{"TOWN-WIFI",c,true},{"TOWN-WIFI",d,true}};
        assert(openTwin(provider,4)==4 && openTwin(provider,3)==3);
        const Net lockedLast[]={{"TOWN-WIFI",a,true},{"TOWN-WIFI",b,true},{"TOWN-WIFI",c,false}};
        assert(openTwin(lockedLast,3)==3);
        // One open copy of a network with several locked access points is still told: an office, a mesh.
        const Net office[]={{"OFFICE",a,false},{"OFFICE",b,false},{"OFFICE",c,true},{"OFFICE",d,false}};
        assert(openTwin(office,4)==2);
        // The same open address heard twice in a pass is one network, not two: still a copy.
        const Net twice[]={{"HOME",a,false},{"HOME",c,true},{"HOME",c,true}};
        assert(openTwin(twice,3)==1);
        // A provider's name beside a true copy of another network: the copy is the one found.
        const Net mixed[]={{"TOWN-WIFI",a,true},{"TOWN-WIFI",b,true},{"TOWN-WIFI",c,false},{"HOME",d,false},{"HOME",e,true}};
        assert(openTwin(mixed,5)==4);
    }
    {   // The hold. A copy is told holdMs after it is first found, and never if another open network turns up
        // with its name before then: the name is then a common one and left alone for commonMs.
        const uint8_t a[6]={2,0,0,0,0,1},b[6]={2,0,0,0,0,2},c[6]={2,0,0,0,0,3},d[6]={2,0,0,0,0,4};
        const Net pair[]={{"TOWN-WIFI",a,true},{"TOWN-WIFI",b,false}};
        const Net other[]={{"TOWN-WIFI",c,true},{"ELSE",d,false}};           // The name open from another address, alone.
        const Net none[]={{"ELSE",d,false}};
        Findings::Event ev[3];
        {   // As on the ride: one open and one locked, then a second open one five seconds on.
            Findings f;
            f.networks(pair,2,nullptr,nullptr,1000);assert(f.twinsHeld()==1);
            f.networks(other,2,nullptr,nullptr,6000);assert(f.twinsDropped()==1);
            f.networks(pair,2,nullptr,nullptr,1000+Findings::holdMs);
            f.networks(pair,2,nullptr,nullptr,1000+2*Findings::holdMs);
            assert(f.events(ev,3,1000+2*Findings::holdMs)==0 && f.twinsSeen()==0 && f.twinsHeld()==1);   // Not held again, never told.
            Findings::Event out;assert(!f.nextToLog(out));                   // And no line for the card.
            // Left alone for commonMs from when it was last seen open from two addresses, then a copy again.
            const uint32_t later=6000+Findings::commonMs;
            f.networks(pair,2,nullptr,nullptr,later-1);assert(f.twinsHeld()==1);
            f.networks(pair,2,nullptr,nullptr,later);assert(f.twinsHeld()==2);
            f.networks(pair,2,nullptr,nullptr,later+Findings::holdMs);assert(f.events(ev,3,later+Findings::holdMs)==1);
        }
        {   // Told though it is heard no more: the handheld drove past it.
            Findings f;
            f.networks(pair,2,nullptr,nullptr,1000);
            f.networks(none,1,nullptr,nullptr,8000);f.networks(none,1,nullptr,nullptr,1000+Findings::holdMs);
            assert(f.events(ev,3,1000+Findings::holdMs)==1 && !std::memcmp(ev[0].address,a,6) && !std::strcmp(ev[0].name,"TOWN-WIFI"));
            Findings::Event out;assert(f.nextToLog(out) && out.heardAtMs==1000);    // On the card as when it was first found.
        }
        {   // A second open one a moment after the hold ran out is too late for this time, and keeps it from the next.
            Findings f;
            f.networks(pair,2,nullptr,nullptr,1000);f.networks(pair,2,nullptr,nullptr,1000+Findings::holdMs);
            assert(f.events(ev,3,1000+Findings::holdMs)==1);
            const uint32_t after=1000+Findings::holdMs+1000;
            f.networks(other,2,nullptr,nullptr,after);
            const uint32_t again=after+Findings::listMs+1;
            f.networks(pair,2,nullptr,nullptr,again);f.networks(pair,2,nullptr,nullptr,again+Findings::holdMs);
            assert(f.events(ev,3,again+Findings::holdMs)==0 && f.twinsHeld()==1);
        }
        {   // A name the same pass shows open twice beside a locked one is a common one from then on.
            Findings f;
            const Net shared[]={{"TOWN-WIFI",a,true},{"TOWN-WIFI",b,false},{"TOWN-WIFI",c,true}};
            f.networks(shared,3,nullptr,nullptr,1000);f.networks(pair,2,nullptr,nullptr,7000);
            assert(f.twinsHeld()==0);
        }
        {   // More common names than there is room for: the one longest unseen gives up its place.
            Findings f;char names[Findings::commonSlots+1][8];
            for(std::size_t i=0;i<=Findings::commonSlots;++i) {
                std::snprintf(names[i],sizeof names[i],"N%u",static_cast<unsigned>(i));
                const Net shared[]={{names[i],a,true},{names[i],b,false},{names[i],c,true}};
                f.networks(shared,3,nullptr,nullptr,1000+1000*static_cast<uint32_t>(i));
            }
            const Net first[]={{names[0],a,true},{names[0],b,false}},last[]={{names[Findings::commonSlots],a,true},{names[Findings::commonSlots],b,false}};
            f.networks(last,2,nullptr,nullptr,20000);assert(f.twinsHeld()==0);   // The newest is remembered,
            f.networks(first,2,nullptr,nullptr,21000);assert(f.twinsHeld()==1);  // the oldest forgotten.
        }
    }
    {   // A Pwnagotchi event: a medium, from the fixed sender; listed while recent, gone after.
        Findings f;Findings::Event ev[3];uint32_t ms=1000;
        assert(f.events(ev,3,ms)==0);
        auto beacon=frame(0x80,other);f.frame(beacon.data(),beacon.size(),-50,6,ms);
        assert(f.events(ev,3,ms)==0);                                     // An ordinary beacon is not one.
        auto pwn=frame(0x80,pwnagotchiSender);f.frame(pwn.data(),pwn.size(),-61,11,ms+=1000);
        assert(f.events(ev,3,ms)==1 && !std::strcmp(ev[0].label,pwnagotchiWord) && ev[0].evidence==pwnagotchiLevel);
        assert(!std::memcmp(ev[0].address,pwnagotchiSender,6) && ev[0].signal==-61 && ev[0].channel==11 && f.pwnBeacons()==1);
        assert(f.events(ev,3,ms+Findings::listMs-1)==1);                  // Still recent.
        assert(f.events(ev,3,ms+Findings::listMs+1)==0);                  // Gone, with nothing newer.
    }
    {   // A flood: a run of one network's frames, told at the thirtieth, over after quiet; attributed to that network.
        Findings f;Findings::Event ev[3];uint32_t ms=1000;
        const uint8_t net[6]={0x0A,0x00,0x00,0x00,0x00,0x01};auto de=frame(0xC0,other,net);
        for(int i=0;i<29;++i)f.frame(de.data(),de.size(),-70,1,ms+=100);
        assert(f.events(ev,3,ms)==0 && f.floods()==0 && f.thrownOff()==29);
        f.frame(de.data(),de.size(),-44,36,ms+=100);                      // The thirtieth of the run.
        assert(f.events(ev,3,ms)==1 && !std::strcmp(ev[0].label,floodWord) && ev[0].evidence==floodLevel && f.floods()==1);
        assert(!std::memcmp(ev[0].address,net,6) && ev[0].channel==36 && ev[0].signal==-44);
        assert(f.events(ev,3,ms+Findings::quietMs+1)==0);      // Over once quiet.
    }
    {   // A router's own retries are not a run: as heard on 2026-12-27, seven frames to one device in ten seconds, each
        // sent some seven times over, 57 in all. The same number of frames each sent once is one.
        Findings f,g;Findings::Event ev[3];uint32_t ms=1000;
        const uint8_t net[6]={0x0A,0,0,0,0,7};auto once=frame(0xC0,other,net),more=once;more[1]|=0x08;
        for(int i=0;i<7;++i){f.frame(once.data(),once.size(),-70,1,ms+=1460);for(int k=0;k<(i?7:8);++k)f.frame(more.data(),more.size(),-70,1,ms);}
        assert(f.thrownOff()==57 && f.floods()==0 && f.events(ev,3,ms)==0);
        // Closer together still, all in one breath: seven are seven.
        for(int i=0;i<7;++i){g.frame(once.data(),once.size(),-70,1,ms);for(int k=0;k<7;++k)g.frame(more.data(),more.size(),-70,1,ms);}
        assert(g.thrownOff()==56 && g.floods()==0);
        // A tool's run is told though its frames are retried too, at its thirtieth of its own.
        for(int i=0;i<23;++i){g.frame(once.data(),once.size(),-70,1,ms+=20);g.frame(more.data(),more.size(),-70,1,ms);}
        assert(g.floods()==1 && g.events(ev,3,ms)==1);
    }
    {   // The reviewer's case: thirty frames from thirty networks are not one flood.
        Findings f;Findings::Event ev[3];uint32_t ms=1000;
        for(int i=0;i<30;++i){uint8_t net[6]={0x0B,0,0,0,0,static_cast<uint8_t>(i)};auto de=frame(0xC0,other,net);f.frame(de.data(),de.size(),-50,1,ms+=50);}
        assert(f.events(ev,3,ms)==0 && f.floods()==0 && f.thrownOff()==30);
        // A gap longer than quiet also breaks a run, so a slow trickle at one network is not a flood.
        Findings g;Findings::Event gev[3];uint32_t gms=1000;const uint8_t net[6]={0x0C,0,0,0,0,1};auto de=frame(0xC0,other,net);
        for(int i=0;i<40;++i)g.frame(de.data(),de.size(),-50,1,gms+=Findings::quietMs+1);
        assert(g.events(gev,3,gms)==0 && g.floods()==0);
    }
    // A node on its round. `every`: a tool's frames on channel 6, one each so many milliseconds, from second 10 on; the node
    // stays 110 ms on each of `round` channels. Returns when it had a run to tell, in seconds since the first frame, or 0.
    const uint8_t hit[6]={0x0A,0,0,0,0,9};const auto kick=frame(0xC0,other,hit);
    const auto ride=[&](unsigned round,double every,double lasts,bool resent=false)->double {
        Passing p;auto one=kick;if(resent)one[1]|=0x08;
        double next=10000;Passing::Run out[Passing::slots];
        for(uint32_t t=0,k=0;t<200000;t+=110,++k) {
            const uint32_t at=k%round;const uint8_t channel=static_cast<uint8_t>(!at?6:at<6?at:at<13?at+1:36+4*(at-13));
            p.stay(channel,t);
            for(;next<t+110 && next<10000+lasts*1000;next+=every)if(channel==6 && next>=t)p.frame(one.data(),one.size(),-60,static_cast<uint32_t>(next));
            p.left(t+110);
            if(k%8==0 && p.take(out,Passing::slots,t+110)){assert(out[0].channel==6 && !std::memcmp(out[0].address,hit,6));return (t+110-10000)/1000.0;}
        }
        assert(!p.runs());return 0;
    };
    {   // Its share of the channels small or large, a tool at full speed is told within a few rounds; the sender's own repeats never.
        assert(ride(3,5,60)>0 && ride(3,5,60)<3 && ride(13,5,60)<6 && ride(38,5,60)>0 && ride(38,5,60)<15);
        assert(!ride(3,5,60,true) && !ride(38,5,60,true));
        // A few a second is what this cannot tell, and does not claim.
        assert(!ride(38,1000,120) && !ride(3,250,120));
        std::printf("air alerts: a node tells of 200 frames a second in %.1f s with 3 channels, %.1f s with 13, %.1f s with 38; of 25 a second in %.1f, %.1f and %.1f s (0: not told)\n",
                    ride(3,5,60),ride(13,5,60),ride(38,5,60),ride(3,40,120),ride(13,40,120),ride(38,40,120));
    }
    {   // Thirty are needed in five seconds of listening and half a minute by the clock: ordinary frames, a few at each stay, are no run.
        Passing p;Passing::Run out[Passing::slots];uint32_t t=1000;
        for(int stay=0;stay<200;++stay,t+=6000){p.stay(11,t);for(int i=0;i<5;++i)p.frame(kick.data(),kick.size(),-60,t+i*10);p.left(t+110);}
        assert(!p.runs() && !p.take(out,Passing::slots,t) && p.frames()==1000);
        // The same three heard by twelve nodes are three to each: no node has a run to tell.
        for(int node=0;node<12;++node){Passing n;n.stay(1,t);for(int i=0;i<3;++i)n.frame(kick.data(),kick.size(),-60,t+i);n.left(t+110);assert(!n.take(out,Passing::slots,t+110));}
        // Nothing between stays, and nothing on a channel that is none.
        for(int i=0;i<60;++i)p.frame(kick.data(),kick.size(),-60,t+i);
        p.stay(20,t);for(int i=0;i<60;++i)p.frame(kick.data(),kick.size(),-60,t+i);p.left(t+110);
        assert(p.frames()==1000 && !p.runs());
    }
    {   // One run is one, though it is heard beside its own channel too: given where it is loudest, under one number; again only when
        // more of it is heard; again when the frame that carried it did not arrive; and over after a minute without.
        Passing p;p.first(0xFFFF);Passing::Run out[Passing::slots];uint32_t t=1000;
        const auto burst=[&](uint8_t channel,int8_t dbm,int count){p.stay(channel,t);for(int i=0;i<count;++i)p.frame(kick.data(),kick.size(),dbm,t+i);p.left(t+=110);};
        burst(5,-75,40);burst(6,-50,40);burst(7,-72,40);
        assert(p.take(out,Passing::slots,t)==1 && out[0].channel==6 && out[0].signal==-50 && out[0].number==1 && p.runs()==1);
        assert(!p.take(out,Passing::slots,t));burst(6,-55,1);assert(p.take(out,Passing::slots,t)==1 && out[0].signal==-55 && out[0].number==1);
        p.notSaid();assert(p.take(out,Passing::slots,t)==1 && !p.take(out,Passing::slots,t));
        // The odd frame that comes after a run is not the run going on, however long it is kept up; the next run is a new one.
        for(int i=0;i<72;++i){t+=50000;burst(6,-55,1);assert(!p.take(out,Passing::slots,t));}
        burst(6,-55,40);assert(p.take(out,Passing::slots,t)==1 && out[0].number==2 && p.runs()==2);
        t+=Passing::goneMs;assert(!p.take(out,Passing::slots,t));burst(6,-55,29);assert(!p.take(out,Passing::slots,t));burst(6,-55,1);
        assert(p.take(out,Passing::slots,t)==1 && out[0].number==3 && p.runs()==3);
    }
    {   // A run nobody was there to be told of is not told once it is over, though odd frames go on; one told late says when it last ran.
        Passing p;Passing::Run out[Passing::slots];uint32_t t=1000;
        const auto burst=[&](int count){p.stay(6,t);for(int i=0;i<count;++i)p.frame(kick.data(),kick.size(),-60,t+i);p.left(t+110);};
        burst(40);for(int i=0;i<20;++i){t+=40000;burst(1);}
        assert(!p.take(out,Passing::slots,t+110));
        burst(40);const uint32_t ran=t+39;t+=40000;burst(1);assert(p.take(out,Passing::slots,t+110)==1 && out[0].heardAtMs==ran);
    }
    {   // The odd frame of many a network does not keep a flood from being counted.
        Passing p;Passing::Run out[Passing::slots];uint32_t t=1000;
        for(int stay=0;stay<6;++stay,t+=2000) {
            p.stay(11,t);
            for(int i=0;i<40;++i) {
                const uint8_t odd[6]={0x0E,0,0,0,static_cast<uint8_t>(stay),static_cast<uint8_t>(i)};const auto f=frame(0xA0,other,odd);
                p.frame(f.data(),f.size(),-80,t+i*2);if(i%4<2)p.frame(kick.data(),kick.size(),-60,t+i*2);
            }
            p.left(t+110);
        }
        assert(p.runs()==1 && p.take(out,Passing::slots,t)==1 && !std::memcmp(out[0].address,hit,6));
    }
    {   // By the link to its board: two nodes that heard the one flood, and the board that hears it too, are one alert, which lasts as
        // long as they go on telling of it, and a new one after that.
        namespace link=skateboard::core::nodelink;
        Findings f;Findings::Event ev[Findings::maxEvents];uint32_t t=100000;const uint8_t node[3]={0xAB,0,1};
        const auto tell=[&](int8_t dbm,uint8_t channel,uint32_t now,uint32_t heard) {
            uint8_t out[link::maxFrame];link::AlertsWriter w(out,sizeof out);assert(w.begin(0,node,0,1));
            Passing::Run r{};std::memcpy(r.address,hit,6);r.signal=dbm;r.channel=channel;r.number=7;r.heardAtMs=heard;assert(w.add(lookout::told::fromRun(r,now)));
            link::Alert other;other.level=link::AlertHigh;other.radio=link::AlertWifi;other.entry=lookout::told::DeauthFlood;assert(w.add(other));   // By the list's numbers: not from the air, and left.
            unsigned taken=0;assert(lookout::told::nodeRuns(out,w.size(),[&](const link::Alert& a){++taken;f.handed(a.address,a.signal,a.channel,now-a.ageSeconds*1000u,now);}) && taken==1);
            assert(!lookout::told::nodeRuns(out,w.size()-1,[](const link::Alert&){assert(false);}));
        };
        tell(-70,6,t,t-2500);assert(f.events(ev,Findings::maxEvents,t)==1 && f.floods()==1 && ev[0].evidence==floodLevel && ev[0].channel==6 && ev[0].signal==-70 && ev[0].heardAtMs==t-2000 && !std::memcmp(ev[0].address,hit,6));
        const uint32_t raised=ev[0].raised;
        tell(-50,6,t+500,t+500);for(int i=0;i<60;++i)f.frame(kick.data(),kick.size(),-44,6,t+600+i*20);
        assert(f.floods()==1 && f.events(ev,Findings::maxEvents,t+2000)==1 && ev[0].raised==raised && f.floodsHanded()==2);
        // A node is back on the channel after half a minute: the same one still. An older hearing does not turn its clock back.
        t+=30000;assert(f.events(ev,Findings::maxEvents,t)==1);tell(-60,6,t,t);tell(-61,6,t+10,t-20000);assert(f.floods()==1 && f.events(ev,Findings::maxEvents,t+10)==1 && ev[0].heardAtMs==t);
        assert(f.events(ev,Findings::maxEvents,t+Findings::handedQuietMs-1)==1 && !f.events(ev,Findings::maxEvents,t+Findings::handedQuietMs));
        t+=Findings::handedQuietMs+5000;tell(-60,6,t,t);assert(f.floods()==2 && f.events(ev,Findings::maxEvents,t)==1 && ev[0].raised!=raised);
        unsigned lines=0;f.drainLog([&](const Findings::Event& e){++lines;assert(!std::strcmp(e.label,floodWord) && e.channel==6);return true;});assert(lines==2);
        // Five networks at once: four are told, as of this board's own hearing.
        for(uint8_t i=0;i<5;++i){const uint8_t many[6]={0x0F,0,0,0,0,i};f.handed(many,-60,6,t,t);}
        assert(f.events(ev,Findings::maxEvents,t)==4);
        // The reviewers' four. One odd frame a minute after a node's word does not keep the alert up, and the next flood is told.
        {Findings k;uint32_t at=1000;k.handed(hit,-60,6,at,at);
         for(int i=0;i<72;++i)k.frame(kick.data(),kick.size(),-60,6,at+=50000);
         assert(!k.events(ev,Findings::maxEvents,at) && k.floods()==1);
         for(int i=0;i<60;++i)k.frame(kick.data(),kick.size(),-60,6,at+=20);
         assert(k.events(ev,Findings::maxEvents,at)==1 && k.floods()==2);
         // That one was this board's alone, on a place a node's had been in: over after its own ten seconds.
         assert(!k.events(ev,Findings::maxEvents,at+Findings::quietMs));}
        // Four networks with one odd frame each do not keep a run a node has judged from being told.
        {Findings k;for(uint8_t i=0;i<4;++i){const uint8_t odd[6]={0x0F,0,0,0,2,i};const auto one=frame(0xC0,other,odd);k.frame(one.data(),one.size(),-60,1,1000+i);}
         k.handed(hit,-60,6,4000,4000);assert(k.events(ev,Findings::maxEvents,4000)==1 && k.floods()==1 && !std::memcmp(ev[0].address,hit,6));}
        // The same when an odd frame came between, or four other networks' did and took its place: no second notice, no second card line.
        for(int others=0;others<2;++others) {
            Findings k;AirEpisodes said;uint32_t at=1000;unsigned notices=0,lines=0;
            const auto look=[&](uint32_t now){const std::size_t n=k.events(ev,Findings::maxEvents,now);for(std::size_t i=0;i<n;++i)if(said.fresh(ev[i].key,ev[i].raised))++notices;return n;};
            for(int i=0;i<60;++i)k.frame(kick.data(),kick.size(),-60,6,at+=50);
            assert(look(at)==1);
            if(!others)k.frame(kick.data(),kick.size(),-60,6,at+11000);
            else for(uint8_t i=0;i<4;++i){const uint8_t odd[6]={0x0F,0,0,0,3,i};const auto one=frame(0xC0,other,odd);k.frame(one.data(),one.size(),-60,1,at+11000+i);}
            assert(!look(at+11500));
            k.handed(hit,-60,6,at+12000,at+12000);assert(look(at+12000)==1 && notices==1 && k.floods()==1);
            k.drainLog([&](const Findings::Event&){++lines;return true;});assert(lines==1);
            k.handed(hit,-60,6,at+200000,at+200000);assert(look(at+200000)==1 && notices==2 && k.floods()==2);   // Minutes later: another.
        }
        // Heard by the node while this board heard it, said when this board's ten seconds were over: the one flood.
        {Findings k;uint32_t at=1000;for(int i=0;i<60;++i)k.frame(kick.data(),kick.size(),-60,6,at+=50);
         k.handed(hit,-60,6,at-500,at+10500);assert(k.floods()==1 && k.events(ev,Findings::maxEvents,at+10500)==1 && ev[0].heardAtMs==at);}
        // This board's own flood on a place a node's was in ends after the board's own ten seconds.
        Findings g;g.handed(hit,-60,6,1000,1000);uint32_t at=1000+Findings::handedQuietMs+1;const uint8_t mine[6]={0x0D,0,0,0,0,1};const auto own=frame(0xC0,other,mine);
        for(uint8_t i=0;i<4;++i){const uint8_t many[6]={0x0F,0,0,0,1,i};const auto one=frame(0xC0,other,many);g.frame(one.data(),one.size(),-60,1,at-Findings::quietMs-1);}
        for(int i=0;i<30;++i)g.frame(own.data(),own.size(),-44,1,at+=20);
        assert(g.events(ev,Findings::maxEvents,at)==1 && !std::memcmp(ev[0].address,mine,6) && !g.events(ev,Findings::maxEvents,at+Findings::quietMs));
    }
    {   // A Pwnagotchi's beacon as a node hears it: one is enough. Told at the visit after, loudest hearing first, again only when
        // heard again or when the telling did not arrive, and not when nobody was there to tell for a minute.
        Beacons b;Passing::Run r{};uint32_t t=5000;
        assert(!b.take(r,t));b.first(0xFFFF);
        b.frame(-70,11,t);b.frame(-50,6,t+10);b.frame(-80,1,t+20);
        assert(b.take(r,t+100) && !std::memcmp(r.address,pwnagotchiSender,6) && r.signal==-50 && r.channel==6 && r.number==1 && r.heardAtMs==t+20);
        assert(!b.take(r,t+200));b.notSaid();assert(!b.take(r,t+200));        // Nothing was given, so nothing comes back.
        b.frame(-60,1,t+300);assert(b.take(r,t+400) && r.signal==-60 && r.number==1);b.notSaid();assert(b.take(r,t+500) && r.signal==-60 && b.heard()==4);
        b.frame(-60,1,t+=70000);assert(!b.take(r,t+Beacons::goneMs));
        b.frame(-60,1,t+=70000);assert(b.take(r,t) && r.number==3);           // A minute's quiet each time: other times.
    }
    {   // By the link: many nodes and the board's own radio are one alert for as long as it goes on being heard, one card line; a
        // minute with none, and it is another. The frame carries a flood beside it, and each goes where it belongs.
        namespace link=skateboard::core::nodelink;namespace told=lookout::told;
        Findings f;AirEpisodes said;Findings::Event ev[Findings::maxEvents];uint32_t t=100000;const uint8_t node[3]={0xAB,0,1};unsigned notices=0,lines=0;
        const auto look=[&](uint32_t now){const std::size_t n=f.events(ev,Findings::maxEvents,now);for(std::size_t i=0;i<n;++i)if(said.fresh(ev[i].key,ev[i].raised))++notices;return n;};
        const auto tell=[&](int8_t dbm,uint8_t channel,uint32_t now,uint32_t heard,bool flood=false) {
            uint8_t out[link::maxFrame];link::AlertsWriter w(out,sizeof out);assert(w.begin(0,node,0,1));
            Passing::Run r{};std::memcpy(r.address,pwnagotchiSender,6);r.signal=dbm;r.channel=channel;r.number=7;r.heardAtMs=heard;assert(w.add(told::fromRun(r,now,told::Pwnagotchi)));
            if(flood){std::memcpy(r.address,hit,6);assert(w.add(told::fromRun(r,now)));}
            assert(told::nodeRunsTo(f,out,w.size(),now));assert(!told::nodeRunsTo(f,out,w.size()-1,now));
        };
        assert(!f.events(ev,Findings::maxEvents,t));
        tell(-70,11,t,t-2500);assert(look(t)==1 && !std::strcmp(ev[0].label,pwnagotchiWord) && ev[0].evidence==pwnagotchiLevel && ev[0].key==0xA1000001u && ev[0].signal==-70 && ev[0].channel==11 && ev[0].heardAtMs==t-2000);
        auto pwn=frame(0x80,pwnagotchiSender);f.frame(pwn.data(),pwn.size(),-44,1,t+100);
        tell(-60,6,t+200,t-4000);assert(look(t+200)==1 && ev[0].signal==-44 && ev[0].heardAtMs==t+100);        // An older hearing changes nothing.
        for(int i=0;i<40;++i){t+=30000;tell(-60,6,t,t);assert(look(t)==1);}
        assert(notices==1 && f.pwnHanded()==42 && f.pwnBeacons()==1 && !f.floodsHanded());
        assert(look(t+Findings::listMs-1)==1 && !look(t+Findings::listMs));
        t+=Findings::listMs+1000;tell(-60,6,t,t,true);assert(look(t)==2 && notices==3 && f.floods()==1 && f.floodsHanded()==1);
        f.drainLog([&](const Findings::Event&){++lines;return true;});assert(lines==3);
        // At a board's very start, and one long after the last.
        Findings g;g.handedBeacon(-60,6,uint32_t(200-5000),200);assert(g.events(ev,Findings::maxEvents,200)==1);
        g.handedBeacon(-60,6,0x90000000u,0x90000000u);assert(g.events(ev,Findings::maxEvents,0x90000000u)==1 && ev[0].raised==2);
    }
    {   // An open twin event: a medium, under its own address.
        Findings f;Findings::Event ev[3];uint32_t ms=1000;
        const uint8_t a[6]={2,0,0,0,0,1},c[6]={2,0,0,0,0,3};
        const Net pass[]={{"HOME",a,false},{"HOME",c,true}};const int8_t sg[]={-40,-55};const uint8_t ch[]={1,6};
        f.networks(pass,2,sg,ch,ms);
        assert(f.events(ev,3,ms)==0 && f.twinsHeld()==1 && f.twinsSeen()==0);   // Held first, not told.
        f.networks(pass,2,sg,ch,ms+Findings::holdMs-1);assert(f.events(ev,3,ms+Findings::holdMs-1)==0);
        ms+=Findings::holdMs;f.networks(pass,2,sg,ch,ms);                       // Its time held and nothing against it: told.
        assert(f.events(ev,3,ms)==1 && !std::strcmp(ev[0].label,twinWord) && ev[0].evidence==twinLevel);
        assert(!std::memcmp(ev[0].address,c,6) && ev[0].signal==-55 && ev[0].channel==6 && f.twinsSeen()==1);
        const Net plain[]={{"HOME",a,false}};f.networks(plain,1,nullptr,nullptr,ms+1000);  // An ordinary pass adds no twin.
        assert(f.events(ev,3,ms+1000)==1);                               // The earlier twin is still recent.
        assert(f.events(ev,3,ms+Findings::listMs+1)==0);
    }
    {   // All three live at once: the high flood is first, and a small room takes only the worst.
        Findings f;Findings::Event ev[3];uint32_t ms=1000;
        const uint8_t a[6]={2,0,0,0,0,1},c[6]={2,0,0,0,0,3};const Net p[]={{"X",a,false},{"X",c,true}};
        f.networks(p,2,nullptr,nullptr,ms);ms+=Findings::holdMs-1500;         // The twin held while the others arrive.
        const uint8_t net[6]={0x0A,0,0,0,0,1};auto de=frame(0xC0,other,net);
        for(int i=0;i<30;++i)f.frame(de.data(),de.size(),-44,36,ms+=50);
        auto pwn=frame(0x80,pwnagotchiSender);f.frame(pwn.data(),pwn.size(),-61,11,ms);
        f.networks(p,2,nullptr,nullptr,ms);
        assert(f.events(ev,3,ms)==3 && !std::strcmp(ev[0].label,floodWord) && ev[0].evidence==floodLevel);
        assert(f.events(ev,1,ms)==1 && !std::strcmp(ev[0].label,floodWord));
        for(const auto& e:{ev[0]})assert(e.key==0xA1000003u);
    }
    {   // Each word has a card and is in the radios-and-tools family, and NONE is on the name list.
        for(const char* word:{pwnagotchiWord,floodWord,twinWord}) {
            assert(std::strlen(word)<=12);
            assert(lookout::family::ofLabel(word)==lookout::family::Gear && *lookout::thingFor("",word).word);
            for(std::size_t i=0;i<lookout::nameWatchShipped;++i)
                assert(std::strcmp(lookout::nameWatchShippedEntries[i].nameStarts,word)!=0);
        }
    }
    std::puts("air alerts: pwnagotchi by its sender, a per-network flood, an open twin, none a name");
}
