// Pwnagotchi, a run of frames that throw clients off one network, and an open twin (src/air_alerts.h), on the
// desk. Frames here are made up, with made-up addresses. The three are the detector's own alerts, not names.
#include "air_alerts.h"
#include "alert_card.h"
#include "alert_family.h"
#include "name_watchlist.h"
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
