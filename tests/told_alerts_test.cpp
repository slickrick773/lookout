// A manager's alerts said on to the handhelds beside it (src/told_alerts.h): the sender's queue and its
// repeats, the listener telling each once, with half the frames lost at random and with a listener that is
// away for seconds at a time. Made-up names and locally administered addresses throughout.
#include "told_alerts.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
using lookout::told::Heard;
using lookout::told::Teller;
namespace link=skateboard::core::nodelink;
namespace {
const uint8_t manager[3]{0x02,0xA1,0x0E},other[3]{0x02,0xA1,0x0F};
// The same numbers every run: xorshift, from a fixed seed.
struct Dice {
    uint32_t state;
    uint32_t next() {state^=state<<13;state^=state>>17;state^=state<<5;return state;}
    bool half() {return next()>>31;}
};
link::Alert made(unsigned i,uint8_t level=link::AlertHigh,const char* name="DESK CAM") {
    link::Alert a;a.level=level;a.radio=i%3==0?link::AlertBluetooth:link::AlertWifi;a.entry=static_cast<uint16_t>(100+i);
    const uint8_t address[6]{0x02,0x00,0x5E,0x00,static_cast<uint8_t>(i>>8),static_cast<uint8_t>(i)};
    std::memcpy(a.address,address,6);a.signal=static_cast<int8_t>(-40-static_cast<int>(i%50));a.channel=static_cast<uint8_t>(1+i%11);
    std::snprintf(a.name,sizeof a.name,"%s %u",name,i);
    return a;
}
// One run: alerts told at the times given, a frame asked for every 50 ms, each frame heard or not as
// `hears(ms)` says. What the listener handed on, by number, with how often.
struct Run {
    Teller teller;Heard heard;
    std::map<uint16_t,unsigned> handed;std::set<uint16_t> told;
    uint32_t sent=0,lost=0,longest=0;
    explicit Run(uint16_t first):teller(first) {}
    template<class Hears> void go(const std::multimap<uint32_t,link::Alert>& when,uint32_t untilMs,Hears hears) {
        auto at=when.begin();
        for(uint32_t ms=0;ms<=untilMs;ms+=50) {
            for(;at!=when.end() && at->first<=ms;++at)told.insert(teller.tell(at->second,ms));
            uint8_t frame[link::maxFrame];
            const std::size_t size=teller.step(frame,sizeof frame,0,manager,0x1234,ms);
            if(size) {
                assert(size<=link::maxFrame);
                ++sent;if(size>longest)longest=static_cast<uint32_t>(size);
                if(hears(ms))assert(heard.take(frame,size,manager,ms));else ++lost;
            }
            Heard::One one;
            while(heard.next(one)){++handed[one.alert.number];assert(one.list==0x1234 && !std::memcmp(one.from,manager,3));}
        }
    }
    void eachOnce() const {
        assert(handed.size()==told.size());
        for(const auto& h:handed)assert(h.second==1 && told.count(h.first));
    }
};
struct List {                                   // As much of a watch list as the sum reads.
    std::size_t count=2,bleCount=1,nameCount=1;
    const char* labels[4]{"MADE UP CAM","MADE UP DRONE","MADE UP TAG","MADE UP NET"};
    uint8_t tiers[4]{2,2,2,1};uint8_t stay[4]{0,0,10,0};
    const char* label(uint16_t w) const {return labels[w-1];}
    uint8_t tier(uint16_t w) const {return tiers[w-1];}
    uint8_t alertAfterMinutes(uint16_t w) const {return stay[w-1];}
};
}
int main() {
    {   // Half the frames lost at random: forty alerts, some at once and some apart, each handed on once.
        Dice dice{0x2026C0DEu};
        std::multimap<uint32_t,link::Alert> when;
        for(unsigned i=0;i<40;++i)when.emplace(i<6?1000u:i<12?20000u+i*10:30000u+i*4000u+dice.next()%3000,made(i,i%4?link::AlertHigh:link::AlertWarn));
        Run run(0xFFF0);                        // The numbers go round inside the run.
        run.go(when,300000,[&](uint32_t){return dice.half();});
        run.eachOnce();
        assert(run.told.size()==40 && run.teller.told()==40 && run.teller.gaveWay()==0 && run.teller.unfinished()==0);
        assert(run.teller.said()==40u*Teller::sayings && run.teller.frames()==run.sent);
        assert(run.lost>run.sent/3 && run.lost<run.sent*2/3);                    // About half were lost.
        assert(run.heard.taken()==40 && run.heard.repeats()>0 && run.heard.missed()>0 && run.heard.bad()==0 && run.heard.noRoom()==0);
        assert(run.heard.repeats()+run.heard.taken()+0u<run.teller.said());
        std::printf("told alerts: half lost at random, %lu frames sent, %lu lost, 40 alerts each handed on once, %lu repeats let go\n",
                    (unsigned long)run.sent,(unsigned long)run.lost,(unsigned long)run.heard.repeats());
    }
    {   // A listener away as a handheld is in its own pass: deaf 6.5 seconds of every 12.5, wherever the alert falls.
        for(uint32_t phase=0;phase<12500;phase+=500) {
            std::multimap<uint32_t,link::Alert> when;
            for(unsigned i=0;i<10;++i)when.emplace(5000+i*1300,made(i));
            Run run(7);
            run.go(when,80000,[&](uint32_t ms){return (ms+phase)%12500>=6500;});
            run.eachOnce();
            assert(run.told.size()==10 && run.lost>0);
        }
        // And both at once: away for those seconds, and half of what is left lost.
        Dice dice{0x00C0FFEEu};
        std::multimap<uint32_t,link::Alert> when;
        for(unsigned i=0;i<30;++i)when.emplace(2000+i*2500,made(i));
        Run run(900);
        run.go(when,200000,[&](uint32_t ms){return ms%12500>=6500 && dice.half();});
        run.eachOnce();
        assert(run.told.size()==30 && run.lost>run.sent/2);
    }
    {   // Twelve at once, names of twelve letters: eight to a frame, the rest in the next, every one said out.
        std::multimap<uint32_t,link::Alert> when;
        for(unsigned i=0;i<12;++i)when.emplace(0,made(i,link::AlertHigh,"TWELVE LE"));
        Run run(0);
        run.go(when,60000,[](uint32_t){return true;});
        run.eachOnce();
        assert(run.longest<=link::maxFrame && run.teller.frames()==12u*Teller::sayings/8 && run.teller.said()==12u*Teller::sayings);
        assert(run.heard.repeats()==12u*(Teller::sayings-1) && run.heard.missed()==0);
    }
    {   // More at once than there are places: the first told give way, counted, and what is said is said out.
        std::multimap<uint32_t,link::Alert> when;
        for(unsigned i=0;i<20;++i)when.emplace(0,made(i));
        Run run(0);
        run.go(when,90000,[](uint32_t){return true;});
        assert(run.teller.gaveWay()==4 && run.handed.size()==Teller::most && run.teller.unfinished()==0);
        for(const auto& h:run.handed)assert(h.second==1 && h.first>=4);
    }
    {   // The order in a frame: the least said first, then the higher level. A frame a second, and none when idle.
        Teller t(10);uint8_t frame[link::maxFrame];
        assert(!t.step(frame,sizeof frame,0,manager,0,0) && t.unfinished()==0);
        t.tell(made(1,link::AlertWarn),100);t.tell(made(2,link::AlertHigh),100);
        std::size_t n=t.step(frame,sizeof frame,3,manager,0xABCD,100);assert(n);
        link::Header h;assert(link::read(frame,n,3,h) && h.kind==link::Alerts && !std::memcmp(h.node,manager,3));
        link::AlertsReader r;link::Alert a;
        assert(r.begin(frame,n) && r.list()==0xABCD && r.sequence()==0 && r.remaining()==2);
        assert(r.next(a) && a.number==11 && a.level==link::AlertHigh && a.ageSeconds==0);      // The higher level first.
        assert(r.next(a) && a.number==10 && a.level==link::AlertWarn);
        assert(!t.step(frame,sizeof frame,3,manager,0,600) && !t.step(frame,sizeof frame,3,manager,0,1099));   // Not yet.
        t.tell(made(3,link::AlertWarn),1050);
        n=t.step(frame,sizeof frame,3,manager,0,1100);assert(n && r.begin(frame,n) && r.sequence()==1 && r.remaining()==3);
        assert(r.next(a) && a.number==12 && a.ageSeconds==0);                                   // The new one has been said least.
        assert(r.next(a) && a.number==11 && a.ageSeconds==1 && r.next(a) && a.number==10);
        // The radio does not take a frame: its sayings do not count, its number is used again, and nothing is lost.
        const uint32_t said=t.said();
        n=t.step(frame,sizeof frame,3,manager,0,2100);assert(n && t.said()==said+3 && t.frames()==3);
        t.notSent();assert(t.said()==said && t.frames()==2 && t.refused()==1);
        t.notSent();assert(t.refused()==1);                                                       // Asked twice: once.
        n=t.step(frame,sizeof frame,3,manager,0,2150);assert(!n);                                 // Still a second from the last one taken.
        n=t.step(frame,sizeof frame,3,manager,0,3100);assert(n && r.begin(frame,n) && r.sequence()==2 && r.remaining()==3);
        uint32_t ms=3100;unsigned frames=0;
        while(t.unfinished() && frames<100){ms+=1000;if(t.step(frame,sizeof frame,3,manager,0,ms))++frames;}
        assert(!t.unfinished() && t.said()==3u*Teller::sayings && !t.step(frame,sizeof frame,3,manager,0,ms+5000));
        // An old alert's age is held at what a byte holds.
        Teller old;old.tell(made(1),0);
        n=old.step(frame,sizeof frame,0,manager,0,400000);assert(n && r.begin(frame,n) && r.next(a) && a.ageSeconds==255);
        // No room for a frame at all: nothing made and nothing counted.
        Teller cramped;cramped.tell(made(1),0);
        assert(!cramped.step(frame,link::alertsFixed-1,0,manager,0,0) && cramped.said()==0 && cramped.unfinished()==1);
        assert(!cramped.step(frame,link::alertsFixed+4,0,manager,0,0) && cramped.said()==0);     // Room for the frame and for no alert.
    }
    {   // The listener. The same number from another sender is another alert; a frame that lies is refused whole.
        Teller a(500),b(500);Heard heard;Heard::One one;uint8_t frame[link::maxFrame];
        a.tell(made(1),0);b.tell(made(2),0);
        std::size_t n=a.step(frame,sizeof frame,0,manager,11,0);assert(heard.take(frame,n,manager,1000));
        n=b.step(frame,sizeof frame,0,other,22,0);assert(heard.take(frame,n,other,1000));
        assert(heard.take(frame,n,other,1500) && heard.taken()==2 && heard.repeats()==1);
        assert(heard.next(one) && one.alert.number==500 && one.list==11 && !std::memcmp(one.from,manager,3) && one.alert.address[5]==1);
        assert(heard.next(one) && one.alert.number==500 && one.list==22 && !std::memcmp(one.from,other,3) && one.alert.address[5]==2 && !heard.next(one));
        assert(!heard.take(frame,n-1,other,1600) && !heard.take(frame,3,other,1600) && heard.bad()==2 && heard.frames()==3);
        frame[3]=link::Position;assert(!heard.take(frame,n,other,1600) && heard.bad()==3);
        // When it was told, by the listener's clock: the frame says how long ago.
        Teller late;late.tell(made(3),0);
        for(uint32_t ms=0;ms<=9000;ms+=1000)n=late.step(frame,sizeof frame,0,manager,0,ms);
        Heard fresh;assert(fresh.take(frame,n,manager,50000) && fresh.next(one) && one.toldMs==41000);
        // Its number is forgotten after five minutes, so a sender started again with the same numbers is heard.
        assert(fresh.take(frame,n,manager,50000+Heard::forgetMs-1) && fresh.repeats()==1 && !fresh.next(one));
        assert(fresh.take(frame,n,manager,50000+Heard::forgetMs) && fresh.taken()==2 && fresh.next(one));
    }
    {   // The loop behind: what has no place waiting is not remembered, and is taken at a later saying.
        Teller t;Heard heard;Heard::One one;uint8_t frame[link::maxFrame];
        for(unsigned i=0;i<10;++i)t.tell(made(i,link::AlertHigh,"A NAME"),0);
        std::size_t n=t.step(frame,sizeof frame,0,manager,0,0);assert(heard.take(frame,n,manager,0));
        n=t.step(frame,sizeof frame,0,manager,0,1000);assert(heard.take(frame,n,manager,1000));
        assert(heard.taken()==Heard::waitingMost && heard.noRoom()>0);
        std::set<uint16_t> got;
        while(heard.next(one))got.insert(one.alert.number);
        for(uint32_t ms=2000;t.unfinished();ms+=1000){n=t.step(frame,sizeof frame,0,manager,0,ms);if(n)heard.take(frame,n,manager,ms);while(heard.next(one))assert(got.insert(one.alert.number).second);}
        assert(got.size()==10 && heard.taken()==10);
    }
    {   // More alerts than are remembered, one after another: none is handed on twice.
        Dice dice{0x51DE0A7u};
        std::multimap<uint32_t,link::Alert> when;
        for(unsigned i=0;i<100;++i)when.emplace(i*4000,made(i));
        Run run(65500);
        run.go(when,460000,[&](uint32_t){return dice.half();});
        run.eachOnce();
        assert(run.told.size()==100 && run.teller.gaveWay()==0);
    }
    {   // What it can keep up with: eight sayings a second, so a new alert every three seconds. One every two
        // for minutes and some give way, each after it has been said many times; none is handed on twice.
        std::multimap<uint32_t,link::Alert> when;
        for(unsigned i=0;i<100;++i)when.emplace(i*2000,made(i));
        Run run(1);
        run.go(when,300000,[](uint32_t){return true;});
        assert(run.teller.gaveWay()>0 && run.handed.size()==100);
        for(const auto& h:run.handed)assert(h.second==1);
    }
    {   // What the air tells has numbers of its own, there and back; a number with no word is left unnamed.
        using namespace lookout::told;
        for(const char* word:{lookout::airalert::pwnagotchiWord,lookout::airalert::twinWord,lookout::airalert::floodWord})assert(airRule(word) && !std::strcmp(airWord(airRule(word)),word));
        assert(!airRule("NO SUCH") && !airRule(nullptr) && !airWord(0) && !airWord(9));
        lookout::airalert::Findings::Event e{};e.label=lookout::airalert::twinWord;e.evidence=1;e.signal=-55;e.channel=6;
        const uint8_t twin[6]{0x02,0x00,0x5E,0x00,0x01,0x77};std::memcpy(e.address,twin,6);std::snprintf(e.name,sizeof e.name,"A MADE UP NETWORK NAME OF 32 LET");
        link::Alert a=fromAir(e);
        assert(a.level==link::AlertWarn && a.radio==link::AlertWifi && a.marks==link::AlertOffList && a.entry==EvilTwin && !std::strcmp(a.name,e.name) && !std::memcmp(a.address,twin,6));
        e.label=lookout::airalert::floodWord;e.evidence=2;e.name[0]=0;a=fromAir(e);assert(a.level==link::AlertHigh && a.entry==DeauthFlood && !a.name[0]);
        assert(!std::strcmp(radioWord(link::AlertWifi),"WIFI") && !std::strcmp(radioWord(link::AlertBluetooth),"BLE") && !std::strcmp(radioWord(link::AlertWifiClient),"WIFI CLIENT") && !radioWord(0) && !radioWord(9));
        static_assert(keyed(keySpace) && keyed(keySpace|0xFFFF) && !keyed(0xA1000001u) && !keyed(0x80000001u) && !keyed(0x40000001u) && !keyed(1),"worked out when built");
    }
    {   // The list's sum: the same list the same sum, any entry changed another, never nought.
        using lookout::told::listSum;
        List one,same,label,tier,stay,longer;
        label.labels[1]="MADE UP DRONF";tier.tiers[3]=2;stay.stay[2]=11;longer.nameCount=0;longer.bleCount=2;
        const uint16_t sum=listSum(one);
        assert(sum && sum==listSum(same) && sum!=listSum(label) && sum!=listSum(tier) && sum!=listSum(stay) && sum!=listSum(longer));
        List none;none.count=none.bleCount=none.nameCount=0;assert(listSum(none));
    }
    {   // The card's line: the file's own columns, the radio saying whose hearing it was.
        using lookout::told::matchRow;
        char text[208];
        link::Alert a=made(5,link::AlertHigh,"DESK,CAM\"");a.radio=link::AlertWifi;a.channel=149;a.signal=-61;
        std::size_t n=matchRow(text,sizeof text,123456,a,"MADE UP CAM","0.500000,0.250000");
        assert(n==std::strlen(text) && !std::strcmp(text,"123456,MGR WIFI,MADE UP CAM,ALERT,02:00:5E:00:00:05,DESK_CAM_ 5,149,-61,0.500000,0.250000\n"));
        a.radio=link::AlertBluetooth;a.level=link::AlertWarn;std::snprintf(a.name,sizeof a.name,"TAG");
        a.marks=link::AlertClassic;assert(matchRow(text,sizeof text,7,a,"MADE UP CAM",nullptr) && !std::strncmp(text,"7,MGR BT CLASSIC,MADE UP CAM,WARN,",34));a.marks=0;
        n=matchRow(text,sizeof text,7,a,nullptr,nullptr);
        assert(n && !std::strcmp(text,"7,MGR BLE,MANAGER ALERT,WARN,02:00:5E:00:00:05,TAG,,-61,,\n"));             // No maker number is said; no place; no name for it here.
        {link::Alert s=a;s.marks=link::AlertOffList|link::AlertClassic;s.entry=lookout::told::Skimmer;                                    // One known from the air says Classic.
         assert(matchRow(text,sizeof text,7,s,"SKIMMER?","") && !std::strncmp(text,"7,MGR BT CLASSIC,SKIMMER?,",26));}
        a.radio=link::AlertWifiClient;a.channel=0;n=matchRow(text,sizeof text,7,a,"","");
        assert(n && !std::strncmp(text,"7,MGR WIFI CLIENT,MANAGER ALERT,WARN,",37));
        std::snprintf(a.name,sizeof a.name,"A MADE UP NETWORK NAME OF 32 LET");
        assert(matchRow(text,sizeof text,7,a,"EVIL TWIN",",") && std::strstr(text,",A MADE UP NETWORK NAME OF 32 LET,"));   // A twin's name, whole.
        assert(!matchRow(text,40,7,a,"EVIL TWIN",","));                                                          // No room: nothing.
    }
    {   // What is on the holder's list alone gives way: to the board that hears of it, on the way there, and at the listener's end.
        const auto his=[](unsigned i){auto a=made(i,lookout::told::HisLevel,"UNIT");a.entry=skateboard::core::OwnWatch::onLink;return a;};
        const auto away=[](uint32_t ms){return ms%12500>=6500;};
        std::multimap<uint32_t,link::Alert> when{{0,made(1)}};for(unsigned i=0;i<40;++i)when.insert({i*100,his(100+i)});
        Run street(1);street.go(when,120000,away);assert(street.handed.count(1) && street.handed[1]==1);
        for(const auto& h:street.handed)assert(h.second==1);
        // Every place Lookout's: his is not said on and costs none of them; and one of Lookout's own takes the place of his.
        when.clear();for(unsigned i=0;i<Teller::most;++i)when.insert({0,made(i)});
        when.insert({10,his(200)});Run full(1);full.go(when,120000,away);
        assert(full.handed.size()==Teller::most && !full.handed.count(Teller::most+1));
        when.clear();for(unsigned i=0;i<Teller::most;++i)when.insert({0,his(i)});
        when.insert({10,made(200)});Run takes(1);takes.go(when,120000,away);assert(takes.handed.count(Teller::most+1));
        // A camera first in the frame, before those of his told earlier; and said as often, and as soon, as with none of them.
        Teller plain(1),both(1);both.tell(his(1),0);both.tell(his(2),0);
        for(uint32_t ms=0;ms<60000;ms+=50) {
            if(ms==3000){plain.tell(made(7),ms);both.tell(made(7),ms);}
            if(ms>=3000 && ms<9000 && ms%300==0)both.tell(his(ms/300),ms);
            const auto says=[&](Teller& t){uint8_t f[link::maxFrame];const std::size_t n=t.step(f,sizeof f,0,manager,1,ms);link::AlertsReader r;link::Alert a;return n && r.begin(f,n) && r.next(a) && a.entry==107;};
            const bool alone=says(plain),beside=says(both);assert(alone==beside);
        }
        // The listener: a street of numbers does not make it forget the camera's, and with its places full the camera has one.
        Heard heard;uint8_t frame[link::maxFrame];
        const auto take=[&](const link::Alert& a,uint32_t ms){link::AlertsWriter w(frame,sizeof frame);assert(w.begin(0,manager,1,0) && w.add(a));assert(heard.take(frame,w.size(),manager,ms));};
        auto cam=made(1);cam.number=1;take(cam,0);Heard::One one;assert(heard.next(one));
        for(uint16_t i=0;i<40;++i){auto a=his(i);a.number=static_cast<uint16_t>(100+i);take(a,100);while(heard.next(one)){}}
        take(cam,200);assert(!heard.next(one));
        for(uint16_t i=0;i<Heard::waitingMost;++i){auto a=his(i);a.number=static_cast<uint16_t>(200+i);take(a,300);}
        cam.number=2;take(cam,400);unsigned cams=0,his8=0;while(heard.next(one))++(lookout::told::hisAlone(one.alert)?his8:cams);
        assert(cams==1 && his8==Heard::waitingMost-1);
        auto last=his(7);last.number=207;take(last,500);assert(heard.next(one) && one.alert.number==207);                 // The one that gave way, at its next saying.
    }
    std::printf("told alerts: a listener away 6.5 s in 12.5, a full frame, places running out, a refused send, two senders, the list's sum and the card's line hold\n");
}
