// EVIL TWIN across channels (src/twin_watch.h) on the desk: what makes a pair, what is told and when, and what never is.
// Made-up names and locally administered addresses. 02 and 06 are two makers here.
#include "lookout_app.h"
#include "twin_room.h"
#include "wifi_dwell.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace lookout::airalert;
namespace {
using W=TwinWatch;
struct Address {uint8_t b[6];};
constexpr Address box(uint8_t maker,uint8_t last,uint8_t more=0) {return {{maker,0,0x5E,0,more,last}};}
constexpr Address opened=box(2,1),opened2=box(2,2),locked=box(6,1),locked2=box(6,2);
Location here;
Location where() {return here;}
// The air with a card and a listener: every pass takes whole networks, and what was told is kept in order.
struct Air {
    WatchedAir f{where};
    struct Told {std::string name;Address at;uint32_t foundAt,toldAt;uint32_t raised;Location place;int8_t signal;uint8_t channel;};
    std::vector<Told> told;
    struct One {const char* name;Address at;bool open;uint8_t channel=1;int8_t signal=-60;};
    void pass(uint32_t ms,const std::vector<One>& heard) {
        std::vector<Net> nets;std::vector<int8_t> signals;std::vector<uint8_t> channels;
        for(const One& o:heard){nets.push_back({o.name,o.at.b,o.open});signals.push_back(o.signal);channels.push_back(o.channel);}
        f.networks(nets.data(),nets.size(),signals.data(),channels.data(),ms);
        f.drainLog([&](const Findings::Event& e) {
            Told t{"",{},e.heardAtMs,ms,e.raised,e.location,e.signal,e.channel};std::memcpy(t.at.b,e.address,6);
            Findings::Event ev[Findings::maxEvents];assert(f.events(ev,Findings::maxEvents,ms)==1);      // Told: it is on the page, by its network's name.
            t.name=ev[0].name;assert(!std::memcmp(ev[0].address,e.address,6) && ev[0].raised==e.raised);
            told.push_back(t);return true;
        });
    }
    bool live(uint32_t ms) {Findings::Event ev[Findings::maxEvents];return f.events(ev,Findings::maxEvents,ms)!=0;}
};
bool same(const Address& a,const Address& b) {return !std::memcmp(a.b,b.b,6);}
const Air::One copy{"HOME",opened,true,6,-55},real{"HOME",locked,false,1,-40};
}
int main() {
    {   // Heard in one pass, in either order in it: held, and told at the first pass half a minute on. On the card as when and
        // where it was found, and by its last signal.
        for(const bool openFirst:{true,false}) {
            Air a;here={100000,200000,true};const auto both=openFirst?std::vector<Air::One>{copy,real}:std::vector<Air::One>{real,copy};
            a.pass(1000,both);assert(a.f.twinsHeld()==1 && a.told.empty() && !a.live(1000) && !a.f.twinsSeen());
            here={300000,400000,true};
            a.pass(1000+W::holdMs-1,both);assert(a.told.empty());
            a.pass(1000+W::holdMs,{{"HOME",opened,true,6,-70},real});
            assert(a.told.size()==1 && a.told[0].name=="HOME" && same(a.told[0].at,opened) && a.told[0].foundAt==1000 && a.told[0].signal==-70 && a.told[0].channel==6);
            assert(a.told[0].place.fixed && a.told[0].place.latitudeE6==100000 && a.told[0].place.longitudeE6==200000);
            here={};
        }
    }
    {   // Never in one pass: open and locked by turns, whichever was first.
        for(const bool openFirst:{true,false}) {
            Air a;
            for(uint32_t i=0;i<20;++i)a.pass(1000+i*5000,{(i%2==0)==openFirst?copy:real});
            assert(a.told.size()==1 && a.told[0].toldAt-a.told[0].foundAt>=W::holdMs && a.told[0].toldAt-a.told[0].foundAt<=W::holdMs+10000);
        }
    }
    {   // Channels 3 and 52 on BALANCE as it runs, which never share a pass; from every pass of its round, and with any one visit missed.
        namespace d=lookout::wifidwell;namespace o=d::order;
        const auto plan=d::plan(d::scanFor(d::Balance));const uint32_t round=o::planRound(plan);
        uint32_t slowest=0,slowestMissed=0;unsigned runs=0;
        for(uint32_t p=0;p<round;++p)assert(!(o::visitsInPlan(plan,3,p) && o::visitsInPlan(plan,52,p)));
        for(uint32_t from=0;from<round;++from)for(const bool openOn3:{true,false})for(int missed=-1;missed<14;++missed) {
            Air a;uint32_t ms=5000;int visit=0;
            for(uint32_t p=from;p<from+40 && a.told.empty();++p) {
                ms+=static_cast<uint32_t>(o::callsInPlan(plan,p))*d::callMs;
                std::vector<Air::One> heard;
                for(const uint8_t channel:{3,52})if(o::visitsInPlan(plan,channel,p) && visit++!=missed)
                    heard.push_back((channel==3)==openOn3?Air::One{"HOME",opened,true,channel}:Air::One{"HOME",locked,false,channel});
                a.pass(ms,heard);
            }
            assert(a.told.size()==1);++runs;
            uint32_t& most=missed<0?slowest:slowestMissed;if(a.told[0].toldAt-5000>most)most=a.told[0].toldAt-5000;
        }
        assert(slowest<=100000 && slowestMissed<=130000);
        std::printf("twin: channels 3 and 52 on BALANCE told within %u s, within %u s with a visit missed (%u runs)\n",slowest/1000,slowestMissed/1000,runs);
    }
    {   // Driven past: the pair found, and the open one not there half a minute on. Never told, whatever else is heard.
        Air a;a.pass(1000,{copy,real});a.pass(20000,{copy,real});a.pass(1000+W::holdMs-1,{copy,real});
        for(uint32_t ms=40000;ms<200000;ms+=5000)a.pass(ms,{real});
        assert(a.told.empty() && a.f.twinsHeld()==1 && a.f.twinsDropped()==1);
        // Past it again two minutes later: found anew, not told at sight, and told if this time it stays.
        a.pass(210000,{copy,real});assert(a.told.empty() && a.f.twinsHeld()==2);
        a.pass(210000+W::holdMs,{copy,real});assert(a.told.size()==1 && a.told[0].foundAt==210000);
        // And the locked one gone: a minute without it is no pair.
        Air b;b.pass(1000,{copy,real});for(uint32_t ms=1000+W::pairMs+1000;ms<200000;ms+=5000)b.pass(ms,{copy});
        assert(b.told.empty() && b.f.twinsHeld()==1 && b.f.twinsDropped()==1);
        // Locked names are not remembered: one heard before the open one, and not since, makes no pair.
        Air c;c.pass(1000,{real});for(uint32_t ms=2000;ms<100000;ms+=5000)c.pass(ms,{copy});assert(!c.f.twinsHeld());
    }
    {   // One maker's two: silent, however long, and though other makers' locked ones wear the name as well, before it or after.
        const Address own=box(2,9);assert(sameMaker(opened.b,own.b) && !sameMaker(opened.b,locked.b));
        const uint8_t prefix[3]={0x00,0x00,0x5E},another[3]={0x04,0x00,0x5E};          // The maker's own part, and what a router makes of it for its second network.
        assert(sameMaker(opened.b,prefix) && sameMaker(another,locked.b) && !sameMaker(another,opened.b) && !sameMaker(prefix,another));
        Address near=own;near.b[2]^=1;assert(!sameMaker(opened.b,near.b));near=own;near.b[1]^=1;assert(!sameMaker(opened.b,near.b));
        {
            Air a;for(uint32_t ms=1000;ms<900000;ms+=5000)a.pass(ms,{copy,{"HOME",own,false}});assert(a.told.empty() && !a.f.twinsHeld());
            Air b;b.pass(1000,{copy,real});b.pass(6000,{copy,real,{"HOME",own,false}});assert(b.f.twinsHeld()==1 && b.f.twinsDropped()==1);
            for(uint32_t ms=11000;ms<300000;ms+=5000)b.pass(ms,{copy,real});assert(b.told.empty());
        }
        // Several locked, none by its maker: an office or a mesh, copied. Told, once.
        Air c;for(uint32_t ms=1000;ms<300000;ms+=5000)c.pass(ms,{copy,real,{"HOME",locked2,false},{"HOME",box(0x0A,1),false}});assert(c.told.size()==1);
    }
    {   // Open from two boxes within ten minutes: a common name, silent. On one ride the second came five seconds after.
        const Air::One second{"HOME",opened2,true,11};
        Air a;a.pass(1000,{copy,real});a.pass(6000,{second});assert(a.f.twinsDropped()==1);
        // Neither box is the first one of the two: the copy, back five seconds after the second, was open from two boxes within ten
        // minutes as much as the second was. So the ten minutes are from there, whichever was heard first.
        const uint32_t until=11000+W::commonMs;
        for(uint32_t ms=11000;ms<until;ms+=5000)a.pass(ms,{copy,real});
        assert(a.told.empty() && a.f.twinsHeld()==1);
        a.pass(until,{copy,real});assert(a.f.twinsHeld()==2);a.pass(until+W::holdMs,{copy,real});assert(a.told.size()==1);   // Ten minutes of the one box.
        // Both in the pass that finds it; and the second nine minutes after the first was last heard.
        Air b;for(uint32_t ms=1000;ms<100000;ms+=5000)b.pass(ms,{copy,second,real});assert(!b.f.twinsHeld() && b.told.empty());
        Air c;c.pass(1000,{copy});for(uint32_t ms=541000;ms<700000;ms+=5000)c.pass(ms,{second,real});assert(!c.f.twinsHeld());
        // A third is held against the second, not against the first: nine minutes after the second it is not the only one, though
        // fourteen after the first. Ten minutes of it alone, and it is.
        const Air::One third{"HOME",box(2,3),true,3};
        Air g;g.pass(1000,{copy});g.pass(300000,{second});uint32_t at=840000;
        for(;at<840000+W::commonMs;at+=5000)g.pass(at,{third,real});assert(!g.f.twinsHeld() && g.told.empty());
        for(;at<=840000+W::commonMs+W::holdMs;at+=5000)g.pass(at,{third,real});assert(g.told.size()==1 && same(g.told[0].at,third.at));
        // More than ten minutes after, it is the only one there: told, as itself.
        Air d;d.pass(1000,{copy});for(uint32_t ms=1000+W::commonMs;ms<700000;ms+=5000)d.pass(ms,{second,real});assert(d.told.size()==1 && same(d.told[0].at,opened2));
        // A second one come after it was told: no more is said, and the page lets go of it.
        Air e;e.pass(1000,{copy,real});e.pass(31000,{copy,real});assert(e.told.size()==1);
        e.pass(36000,{copy,second,real});for(uint32_t ms=41000;ms<800000;ms+=5000)e.pass(ms,{copy,real});assert(e.told.size()==1 && !e.live(800000));
    }
    {   // One network heard both ways, and hidden ones, are nothing.
        Air a;for(uint32_t ms=1000;ms<100000;ms+=5000)a.pass(ms,{copy,{"HOME",opened,false},{"",opened2,true},{"",locked,false},{nullptr,locked2,false},{nullptr,opened2,true}});
        assert(!a.f.twinsHeld() && a.told.empty());
        // Nor does having been locked itself make it its own maker's: a real one there too, and it is told.
        Air c;for(uint32_t ms=1000;ms<100000;ms+=5000)c.pass(ms,{copy,{"HOME",opened,false},real});assert(c.told.size()==1);
        // A name of all 32 letters is told whole, and one letter's difference is another name.
        const char* whole="ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";const char* other="ABCDEFGHIJKLMNOPQRSTUVWXYZ012346";
        Air b;for(uint32_t ms=1000;ms<100000;ms+=5000)b.pass(ms,{{whole,opened,true},{other,locked,false}});assert(!b.f.twinsHeld());
        for(uint32_t ms=100000;ms<200000;ms+=5000)b.pass(ms,{{whole,opened,true},{whole,locked,false}});assert(b.told.size()==1 && b.told[0].name==whole);
    }
    {   // Many at once: each told, ten seconds apart at the least, the first found first, each a time of its own; and one gone for a
        // minute before its turn is let go.
        Air a;const char* names[]={"ALPHA","BETA","GAMMA"};std::vector<Air::One> all;
        for(uint8_t i=0;i<3;++i){all.push_back({names[i],box(2,static_cast<uint8_t>(10+i)),true});all.push_back({names[i],box(6,static_cast<uint8_t>(10+i)),false});}
        a.pass(500,{all[2],all[3]});
        for(uint32_t ms=1000;ms<100000;ms+=1000)a.pass(ms,all);
        assert(a.told.size()==3 && a.told[0].name=="BETA" && a.told[1].name=="ALPHA" && a.told[2].name=="GAMMA");
        for(int i=1;i<3;++i)assert(a.told[i].toldAt-a.told[i-1].toldAt==W::gapMs && a.told[i].raised==a.told[i-1].raised+1);
        // Two in one pass, and the next passes with neither: the second is still told in its turn.
        Air b;const std::vector<Air::One> two(all.begin(),all.begin()+4);
        b.pass(1000,two);b.pass(1000+W::holdMs,two);assert(b.told.size()==1);b.pass(5999+W::holdMs,{});assert(b.told.size()==1);
        b.pass(11000+W::holdMs,{});assert(b.told.size()==2 && b.f.twinsHeld()==2 && !b.f.twinsDropped());
        Air c;c.pass(1000,two);c.pass(1000+W::holdMs,two);c.pass(1000+W::holdMs+W::pairMs+1,{});assert(c.told.size()==1 && c.f.twinsDropped()==1);
    }
    {   // The page has the last told, and an earlier one heard again neither sounds nor takes its place. The last one does come back,
        // as the same time.
        Air a;const Air::One b1{"BETA",box(2,20),true,11,-77},b2{"BETA",box(6,20),false};
        a.pass(1000,{copy,real});a.pass(31000,{copy,real});a.pass(41000,{b1,b2});a.pass(71000,{b1,b2});
        assert(a.told.size()==2 && a.told[1].name=="BETA");
        for(uint32_t ms=76000;ms<300000;ms+=5000)a.pass(ms,{copy,real});
        assert(a.told.size()==2 && !a.live(300000));
        a.pass(301000,{b1});assert(a.live(301000) && a.told.size()==2);
        Findings::Event ev[2];assert(a.f.events(ev,2,301000)==1 && !std::strcmp(ev[0].name,"BETA") && ev[0].raised==a.told[1].raised && ev[0].signal==-77 && ev[0].channel==11);
    }
    {   // An hour's quiet, from when it was last heard: beside it for three hours, once. Another copy of the name in that hour is not told.
        Air a;uint32_t ms=1000;for(;ms<3*W::quietMs;ms+=5000)a.pass(ms,{copy,real});assert(a.told.size()==1);
        const uint32_t last=ms-5000;
        for(;ms<last+W::quietMs-5000;ms+=5000)a.pass(ms,{{"HOME",opened2,true},real});
        assert(a.told.size()==1);
        a.pass(last+W::quietMs-1,{copy,real});assert(a.f.twinsHeld()==1);             // Back within the hour: nothing, and the hour begins again.
        const uint32_t back=last+W::quietMs-1+W::quietMs;
        a.pass(back,{copy,real});assert(a.f.twinsHeld()==2 && a.told.size()==1);a.pass(back+W::holdMs,{copy,real});assert(a.told.size()==2 && a.told[1].raised==2);
    }
    {   // Another open one heard late in the hour of quiet: when the hour ends the name is a common one, whether the one told comes
        // back, a third comes, or the other is still there. Heard more than ten minutes before the end, it is forgotten with the rest.
        const uint32_t end=31000+W::quietMs;const Address third=box(2,3);
        for(const Address& next:{opened,third,opened2}) {
            Air a;a.pass(1000,{copy,real});a.pass(31000,{copy,real});assert(a.told.size()==1);
            for(uint32_t ms=3000000;ms<=3600000;ms+=5000)a.pass(ms,{{"HOME",opened2,true},real});
            uint32_t ms=end;a.pass(ms,{real});assert(a.f.twinsHeld()==1);
            for(ms+=5000;ms<end+5000+W::commonMs;ms+=5000)a.pass(ms,{{"HOME",next,true},real});
            assert(a.told.size()==1 && a.f.twinsHeld()==1 && !a.live(ms));                                // Nor does it come back on the page as the one told.
            for(;ms<=end+5000+W::commonMs+W::holdMs;ms+=5000)a.pass(ms,{{"HOME",next,true},real});
            assert(a.told.size()==2 && same(a.told[1].at,next));
        }
        // A locked one heard since is not another open one.
        for(const bool other:{false,true}) {
            Air a;a.pass(1000,{copy,real});a.pass(31000,{copy,real});if(other)a.pass(end-W::commonMs,{{"HOME",opened2,true}});
            for(uint32_t ms=end-300000;ms<end;ms+=5000)a.pass(ms,{real});
            a.pass(end,{copy,real});a.pass(end+W::holdMs,{copy,real});assert(a.told.size()==2);
        }
    }
    {   // Whatever comes and goes: none is told with another open one of its name heard in the ten minutes before.
        uint32_t seed=1;const auto roll=[&seed](uint32_t most){seed=seed*1664525u+1013904223u;return (seed>>16)%most;};
        unsigned told=0;
        for(int run=0;run<2000;++run) {
            Air a;uint32_t ms=1000,heard[4]={};std::size_t seen=0;
            for(int step=0;step<40;++step) {
                static constexpr uint32_t gaps[]={5000,30000,31000,290000,560000,1500000};
                const uint32_t which=roll(4),stays=roll(3)?1:8;ms+=gaps[roll(6)];
                for(uint32_t k=0;k<stays;++k,ms+=10000) {
                    a.pass(ms,{{"HOME",box(2,static_cast<uint8_t>(1+which)),true},real});heard[which]=ms;
                    if(a.told.size()==seen)continue;
                    seen=a.told.size();++told;const int one=a.told.back().at.b[5]-1;
                    for(int i=0;i<4;++i)assert(i==one || !heard[i] || ms-heard[i]>=W::commonMs);
                }
            }
        }
        assert(told>1000);
    }
    {   // More open names than there is room for. The ones only ever heard open go first, the longest unheard; a common name, one told
        // and a pair in its half minute stay.
        Air a;char names[300][8];for(int i=0;i<300;++i)std::snprintf(names[i],sizeof names[i],"N%d",i);
        a.pass(1000,{{"TOLD",box(2,30),true},{"TOLD",box(6,30),false}});a.pass(31000,{{"TOLD",box(2,30),true},{"TOLD",box(6,30),false}});assert(a.told.size()==1);
        a.pass(32000,{{"TOWN",box(2,31),true},{"TOWN",box(2,32),true}});a.pass(33000,{copy,real});
        for(int i=0;i<300;++i)a.pass(34000+static_cast<uint32_t>(i)*50,{{names[i],box(2,static_cast<uint8_t>(i),static_cast<uint8_t>(1+i/256)),true}});
        assert(a.f.twinsPushedOut()==300+3-W::places && !a.f.twinsDropped());
        a.pass(33000+W::holdMs,{copy,real,{"TOWN",box(6,31),false},{"TOLD",box(2,30),true},{"TOLD",box(6,30),false},{names[0],box(6,40),false},{names[299],box(6,41),false}});
        assert(a.told.size()==2 && a.told[1].name=="HOME");
        assert(a.f.twinsHeld()==3);                                                   // TOLD, HOME and the last name; not the first, forgotten, nor TOWN.
        // And ten minutes after a street of them there is room again with none pushed out.
        const uint32_t pushed=a.f.twinsPushedOut();
        for(int i=0;i<250;++i)a.pass(800000,{{names[i],box(2,static_cast<uint8_t>(i),9),true}});assert(a.f.twinsPushedOut()==pushed);
        // Nothing but pairs: the longest unheard gives way, and is counted as not told.
        Air b;for(int i=0;i<300;++i)b.pass(1000+static_cast<uint32_t>(i)*10,{{names[i],box(2,static_cast<uint8_t>(i),1),true},{names[i],box(6,static_cast<uint8_t>(i),1),false}});
        assert(b.f.twinsHeld()==300 && b.f.twinsDropped()==300-W::places && b.f.twinsPushedOut()==300-W::places);
    }
    {   // The clock coming round in the middle of it, at each step.
        for(const uint32_t before:{5000u,25000u,35000u,3599000u}) {
            Air a;const uint32_t t=0u-before;a.pass(t,{copy,real});a.pass(t+15000,{copy,real});assert(a.told.empty());
            a.pass(t+W::holdMs,{copy,real});assert(a.told.size()==1 && a.told[0].foundAt==t);
            a.pass(t+W::holdMs+W::quietMs-1,{real});a.pass(t+W::holdMs+W::quietMs-1,{copy,real});assert(a.f.twinsHeld()==1);
        }
    }
    {   // Without the memory there is no twin, nothing breaks, and it says so. The rest of the air is told as ever.
        Findings f;assert(!f.twinsWatched());const Net pair[]={{"HOME",opened.b,true},{"HOME",locked.b,false}};
        for(uint32_t ms=1000;ms<100000;ms+=5000)f.networks(pair,2,nullptr,nullptr,ms);
        Findings::Event ev[Findings::maxEvents];assert(!f.events(ev,Findings::maxEvents,100000) && !f.twinsHeld() && !f.twinsSeen());
        uint8_t beacon[36]={0x80};std::memcpy(beacon+10,pwnagotchiSender,6);f.frame(beacon,sizeof beacon,-50,6,100000);assert(f.events(ev,Findings::maxEvents,100000)==1);
        WatchedAir w;assert(w.twinsWatched());
    }
    {   // On the pages: one marked MINE is not told, nor any with RADIOS + TOOLS off; the next one is.
        using K=lookout::LookoutApp;static const lookout::recon::Watchlist none{nullptr,0,nullptr,0,nullptr,0};
        for(const int how:{0,1,2}) {
            skateboard::Input input;WatchedAir air;lookout::LookoutFeeds feeds{};feeds.watchlist=&none;feeds.air=&air;
            auto app=std::make_unique<K>(input,skateboard::Size{480,320},feeds);
            if(how==1)app->alerts().mine().add(opened.b);
            if(how==2){auto v=app->settings().values();v.gear=false;app->loadSettings(v);}
            const Net pair[]={{"HOME",opened.b,true},{"HOME",locked.b,false}};
            app->tick(1000);air.networks(pair,2,nullptr,nullptr,1000);app->tick(1100);air.networks(pair,2,nullptr,nullptr,31000);app->tick(31100);
            assert(air.twinsSeen()==1 && app->warnsTold()==(how?0u:1u));
        }
    }
    std::puts("twin watch: across channels, stayed, one maker's and common names left, one at a time, an hour's quiet");
}
