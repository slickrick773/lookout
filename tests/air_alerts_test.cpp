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
        const uint8_t a[6]={2,0,0,0,0,1},b[6]={2,0,0,0,0,2},c[6]={2,0,0,0,0,3},d[6]={2,0,0,0,0,4};
        const Net pass[]={{"HOME",a,false},{"CAFE",b,true},{"HOME",c,true},{"",d,true}};
        assert(openTwin(pass,4)==2 && openTwin(pass,4,3)==4);
        const Net mesh[]={{"HOME",a,false},{"HOME",b,false},{"GUEST",c,true},{"GUEST",d,true}};
        assert(openTwin(mesh,4)==4);                                      // Sets of access points, all locked or all open.
        const Net hidden[]={{"",a,false},{"",b,true},{nullptr,c,true}};
        assert(openTwin(hidden,3)==3);
        const Net same[]={{"HOME",a,false},{"HOME",a,true}};              // One address heard both ways: not two networks.
        assert(openTwin(same,2)==2 && openTwin(same,0)==0);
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
        assert(f.events(ev,3,ms)==1 && !std::strcmp(ev[0].label,twinWord) && ev[0].evidence==twinLevel);
        assert(!std::memcmp(ev[0].address,c,6) && ev[0].signal==-55 && ev[0].channel==6 && f.twinsSeen()==1);
        const Net plain[]={{"HOME",a,false}};f.networks(plain,1,nullptr,nullptr,ms+1000);  // An ordinary pass adds no twin.
        assert(f.events(ev,3,ms+1000)==1);                               // The earlier twin is still recent.
        assert(f.events(ev,3,ms+Findings::listMs+1)==0);
    }
    {   // All three live at once: the high flood is first, and a small room takes only the worst.
        Findings f;Findings::Event ev[3];uint32_t ms=1000;
        const uint8_t net[6]={0x0A,0,0,0,0,1};auto de=frame(0xC0,other,net);
        for(int i=0;i<30;++i)f.frame(de.data(),de.size(),-44,36,ms+=50);
        auto pwn=frame(0x80,pwnagotchiSender);f.frame(pwn.data(),pwn.size(),-61,11,ms);
        const uint8_t a[6]={2,0,0,0,0,1},c[6]={2,0,0,0,0,3};const Net p[]={{"X",a,false},{"X",c,true}};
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
