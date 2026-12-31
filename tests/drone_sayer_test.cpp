// A drone's own words between the 4.3" board and the handhelds beside it (src/drone_sayer.h): down for a drone the board
// told of and no other, three times and then now and again while it is heard, and up from a handheld and nobody else.
// And how old another board's words are taken to be (src/drone_age.h): on neither page does a drone go back, but for one
// case, nor on a handheld's with nodes of its own, whether one node hears it or two; nor does it matter how many weeks ago it
// was last heard.
// Everything here is made up.
#include "drone_facts.h"
#include "drone_sayer.h"
#include "manager_page.h"
#include "node_coverage_fallback.h"
#include "wifi_dwell.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>
namespace nl=skateboard::core::nodelink;
using lookout::DroneAge;using lookout::DroneSayer;using lookout::DroneFacts;using lookout::DroneInbox;using lookout::DroneRelay;using lookout::DroneFrom;using lookout::DroneWho;using Bytes=std::vector<uint8_t>;
static const uint8_t board[3]={9,9,1},otherBoard[3]={9,9,2},hand[3]={7,7,7};
static const uint8_t one[6]={2,0,0,0,0,1},two[6]={2,0,0,0,0,2};
constexpr uint8_t noWifi=nl::BluetoothLe|nl::BluetoothClassic;              // What a Zero says its radio has.
static void four(uint8_t* at,int32_t v) {for(int i=0;i<4;++i)at[i]=uint8_t(uint32_t(v)>>(8*i));}
static Bytes number(const char* text,uint8_t sort=1) {Bytes m(25,0);m[0]=0x02;m[1]=uint8_t(sort<<4|2);std::memcpy(&m[2],text,strnlen(text,20));return m;}
static Bytes place(int32_t north) {Bytes m(25,0);m[0]=0x12;m[1]=0x22;four(&m[5],north);four(&m[9],5000000);return m;}
static Bytes pilot(int32_t north) {Bytes m(25,0);m[0]=0x42;m[1]=1;four(&m[2],north);four(&m[6],5000000);return m;}
static Bytes words() {Bytes m(25,0);m[0]=0x52;std::memcpy(&m[2],"BENCH-PILOT-1",13);return m;}
static void hear(DroneSayer& s,const uint8_t* who,const Bytes& m,uint32_t now) {s.heard(who,m.data(),m.size(),now);}
// The nodes beside a board, one or two that hear the same drone, each with its own hearings and its own visits; and of each what
// it has not handed over, when it next hears a place and next visits, and how far apart its last two visits were.
enum Rig {OneC5,OneZero,TwoC5,C5AndZero};
struct Node {const uint8_t* id;bool zero;uint32_t hearAt,visitAt;std::unique_ptr<DroneRelay> relay=std::make_unique<DroneRelay>();uint32_t visits=0,helloAt=0,apart=UINT32_MAX;};
static std::vector<Node> nodesOf(Rig rig) {
    static const uint8_t first[3]={5,0,1},second[3]={5,0,2};std::vector<Node> nodes;
    nodes.push_back(Node{first,rig==OneZero,1500,3000});
    if(rig>=TwoC5)nodes.push_back(Node{second,rig==C5AndZero,1900,4700});
    return nodes;
}
static Bytes step(DroneSayer& s,uint32_t now) {uint8_t out[nl::maxFrame];const std::size_t n=s.step(out,sizeof out,0,board,now);return Bytes(out,out+n);}
int main() {
    {   // Told of, or nothing: a drone the board has not told its holder of is not said on, whatever it says.
        auto s=std::make_unique<DroneSayer>();
        hear(*s,one,number("BENCH1"),1000);hear(*s,two,number("BENCH2"),1000);
        assert(step(*s,1100).empty());
        s->told(one);
        const Bytes said=step(*s,1200);nl::DroneSaid what;
        assert(said.size()==nl::droneSize(1) && nl::readDrone(said.data(),said.size(),what) && !std::memcmp(what.address,one,6) && !std::memcmp(&said[5],board,3));
        // Three times, four seconds apart, and then every seven while it is heard again as it was.
        std::vector<uint32_t> at={1200};
        for(uint32_t t=1300;t<60000;t+=100){if(t%3000==0)hear(*s,one,number("BENCH1"),t);if(!step(*s,t).empty())at.push_back(t);}
        assert(at.size()==3+7 && s->frames()==at.size());
        for(std::size_t i=1;i<at.size();++i)assert(at[i]-at[i-1]==(i<DroneSayer::sayings?DroneSayer::againMs:DroneSayer::slowMs));
        // Told of again: three times anew, as at the first. And silent once the drone has been unheard for half a minute.
        s->told(one);hear(*s,one,number("BENCH1"),60000);int anew=0;uint32_t last=0;
        for(uint32_t t=60000;t<72000;t+=100)if(!step(*s,t).empty())++anew;
        assert(anew==3);for(uint32_t t=72000;t<130000;t+=100)if(!step(*s,t).empty())last=t;
        assert(last>=60000+DroneSayer::stillMs-DroneSayer::slowMs && last<60000+DroneSayer::stillMs);
        // The handheld reads it as it reads a node's.
        DroneFacts facts;skateboard::core::RemoteId id;assert(lookout::takeDrone(facts,said.data(),said.size(),1200,DroneFrom::Board) && facts.of(one,id) && !std::strcmp(id.id,"BENCH1"));
    }
    {   // A drone told of, and then a street of what is on the holder's list alone: its words are said on. One of his is a drone too.
        auto s=std::make_unique<DroneSayer>();s->told(one);
        for(uint8_t i=0;i<40;++i){const uint8_t his[6]={2,0,0,0,1,i};s->told(his,true);}
        s->told(two,true);hear(*s,one,number("BENCH1"),1000);assert(!step(*s,1100).empty());
        hear(*s,two,number("BENCH2"),2500);assert(!step(*s,2600).empty());
        s->told(two);for(uint8_t i=0;i<40;++i){const uint8_t his[6]={2,0,0,0,2,i};s->told(his,true);}                 // His first, and then Lookout's: kept as Lookout's.
        hear(*s,two,number("BENCH3"),40000);assert(!step(*s,40100).empty());
    }
    {   // Told before a word of it was heard: said from its first word on. A place that changes goes about every four seconds.
        auto s=std::make_unique<DroneSayer>();s->told(one);
        int times=0;int32_t last=0;
        for(uint32_t t=1000;t<41000;t+=100) {
            if(t%1000==0)hear(*s,one,place(int32_t(5000000+t)),t);
            const Bytes f=step(*s,t);if(f.empty())continue;
            nl::DroneSaid what;assert(nl::readDrone(f.data(),f.size(),what) && what.pack[2]==1);skateboard::core::RemoteId id;assert(id.read(what.pack,what.size) && id.latitude>last && id.latitude>=int32_t(5000000+t-1000));last=id.latitude;++times;
        }
        assert(times==10);
        // The radio away from where the handhelds hear, longer than ten seconds: what waited is not said when it is back.
        auto away=std::make_unique<DroneSayer>();away->told(one);hear(*away,one,place(5000000),1000);assert(step(*away,11000).empty() && !away->frames());
        hear(*away,one,place(5000000),11500);assert(!step(*away,11600).empty());                 // Heard again, though as it was: said now.
        // Gone quiet: what was said of it last is said again only while it is not old.
        for(uint32_t t=41000;t<80000;t+=100)if(!step(*s,t).empty())assert(t<50000);
    }
    {   // A frame the radio did not take has not been said: again at the next turn of a second, and it is owed as many as before.
        auto s=std::make_unique<DroneSayer>();s->told(one);hear(*s,one,number("BENCH1"),1000);
        assert(!step(*s,1000).empty());s->notSent();assert(step(*s,1500).empty() && s->refused()==1);
        int times=0;for(uint32_t t=2000;t<14000;t+=100)if(!step(*s,t).empty())++times;
        assert(times==3);
    }
    {   // Two drones: a frame a second at most, turn about. A serial number is not given up for a session number.
        auto s=std::make_unique<DroneSayer>();s->told(one);s->told(two);
        hear(*s,one,number("BENCH1"),1000);hear(*s,one,number("OTHER",4),1050);hear(*s,two,place(5000000),1000);
        const Bytes a=step(*s,1100);assert(!a.empty() && step(*s,1200).empty());const Bytes b=step(*s,2100);
        assert(!b.empty() && std::memcmp(&a[nl::headerSize],&b[nl::headerSize],6) && step(*s,3100).empty());
        for(const Bytes& f:{a,b})if(f[nl::headerSize+5]==1)assert(f[nl::droneFixed+1]>>4==1);
        // Many other alerts told since: a drone being said goes on being said.
        for(uint8_t i=0;i<40;++i){const uint8_t thing[6]={2,0,0,0,1,i};s->told(thing);}
        assert(!step(*s,5100).empty() && !step(*s,6100).empty());
    }
    {   // A handheld has a drone's number within a minute, whenever it is switched on and whatever its SCAN PLAN: away for
        // the whole of the first three, it hears a later one. Six seconds at home of each pass is taken for all of them.
        for(const uint32_t away:{6500u,11200u,13000u})for(const uint32_t on:{0u,20000u,47300u})for(uint32_t phase=0;phase<away+6000;phase+=250) {
            auto s=std::make_unique<DroneSayer>();s->told(one);uint32_t got=0;
            for(uint32_t t=1000;t<on+61000 && !got;t+=100) {
                if(t%3000==0)hear(*s,one,number("BENCH1"),t);
                if(!step(*s,t).empty() && t>=on && (t+phase)%(away+6000)>=away)got=t;
            }
            assert(got && got<on+61000);
        }
    }
    {   // From another board a place is older than it came: a node's is said twice, in seven seconds, and a handheld's once, in
        // three. Neither goes in the way of what may be newer. A number is no older for it.
        const auto sayings=[](DroneFrom who){auto s=std::make_unique<DroneSayer>();s->told(one);const Bytes m=place(5000000);s->heard(one,m.data(),m.size(),20000,who);int times=0;for(uint32_t t=20000;t<40000;t+=100)times+=!step(*s,t).empty();return times;};
        assert(sayings(DroneFrom::Own)==3 && sayings(DroneFrom::Node)==2 && sayings(DroneFrom::LateNode)==2 && sayings(DroneFrom::Hand)==1);
        auto s=std::make_unique<DroneSayer>();s->told(one);
        const auto from=[&](const Bytes& m,uint32_t now,DroneFrom who=DroneFrom::Hand){s->heard(one,m.data(),m.size(),now,who);};
        const auto north=[](const Bytes& f){nl::DroneSaid what;skateboard::core::RemoteId id;assert(nl::readDrone(f.data(),f.size(),what) && id.read(what.pack,what.size));return id.latitude;};
        from(place(5000000),20000);assert(step(*s,23000).empty());
        from(place(5000000),24000);assert(north(step(*s,26900))==5000000);
        from(place(5000000),34000,DroneFrom::Node);assert(step(*s,41000).empty());from(place(5000000),41100,DroneFrom::Node);assert(north(step(*s,48000))==5000000);
        hear(*s,one,place(5030000),50000);from(place(5020000),51000);from(place(5020000),53900,DroneFrom::Node);assert(north(step(*s,53950))==5030000);
        from(place(5020000),59900,DroneFrom::LateNode);assert(north(step(*s,59950))==5030000);
        from(place(5040000),60000,DroneFrom::LateNode);assert(north(step(*s,63950))==5040000);   // Ten seconds on: no node hands over what is older.
        from(place(5035000),74900);assert(step(*s,74950).empty());                               // Of a handheld's nobody can say until fifteen.
        from(place(5050000),75000);from(place(5045000),75040,DroneFrom::Node);assert(north(step(*s,75050))==5050000);
        from(place(5060000),78000,DroneFrom::Node);                                              // A node's not while a handheld's is said, and from then on.
        assert(step(*s,79000).empty() && north(step(*s,79050))==5060000);
        from(place(5045000),92900);assert(step(*s,92950).empty());
        hear(*s,one,place(5070000),100000);from(place(5080000),104000,DroneFrom::Node);assert(north(step(*s,104050))==5080000);   // Four on: nor does one that has just been.
        // Two nodes: the other's four seconds after the one's came, or ten if it may have been longer about it. The one's own next at once.
        const auto taken=[&](uint32_t now,const DroneWho& who,const DroneWho& was) {
            auto n=std::make_unique<DroneSayer>();n->told(one);const Bytes a=place(5000000),b=place(5020000);
            n->heard(one,a.data(),a.size(),20000,was);n->heard(one,b.data(),b.size(),now,who);
            const Bytes f=step(*n,now);return !f.empty() && north(f)==5020000;
        };
        for(const DroneFrom was:{DroneFrom::Node,DroneFrom::LateNode}) {
            const DroneWho its(was,board);
            assert(!taken(23900,DroneWho(DroneFrom::Node,otherBoard),its) && taken(24000,DroneWho(DroneFrom::Node,otherBoard),its));
            assert(!taken(29900,DroneWho(DroneFrom::LateNode,otherBoard),its) && taken(30000,DroneWho(DroneFrom::LateNode,otherBoard),its));
            assert(taken(20100,DroneWho(DroneFrom::Node,board),its) && taken(20100,DroneWho(DroneFrom::LateNode,board),its));
        }
        for(const DroneFrom who:{DroneFrom::Node,DroneFrom::Hand}){auto n=std::make_unique<DroneSayer>();n->told(one);const Bytes m=number("BENCH1");n->heard(one,m.data(),m.size(),20000,who);assert(!step(*n,29000).empty());}
    }
    {   // A drone flying north, heard by a handheld and by a Bluetooth node of the board it works for, for twenty minutes.
        // What the board says back down never puts the drone on the handheld's page where it had been.
        for(const bool node:{false,true}) {
            auto s=std::make_unique<DroneSayer>();s->told(one);DroneFacts facts;skateboard::core::RemoteId id;
            auto up=std::make_unique<DroneRelay>(DroneRelay::handOldMs),its=std::make_unique<DroneRelay>();
            uint8_t frame[nl::maxFrame];int32_t shown=0;uint32_t down=0;
            const auto toBoard=[&](DroneRelay& r,uint32_t t,DroneFrom who){r.visit(frame,sizeof frame,0,hand,t,[&](const uint8_t* f,std::size_t n){nl::DroneSaid w;assert(nl::readDrone(f,n,w));s->heard(w.address,w.pack,w.size,t,who);return true;});};
            for(uint32_t t=1000;t<1200000;t+=100) {
                const Bytes now=place(int32_t(5000000+t));const bool home=t%12500>=6500;
                if(t%3600==0){facts.heard(one,now.data(),now.size(),t);up->heard(one,now.data(),now.size(),t);}
                if(node && t%3300==1100)its->heard(one,now.data(),now.size(),t);
                if(node && t%3300==0)toBoard(*its,t,DroneFrom::Node);
                if(t%12500==6500)toBoard(*up,t,DroneFrom::Hand);
                const Bytes said=step(*s,t);
                if(home && !said.empty()){assert(lookout::takeDrone(facts,said.data(),said.size(),t,DroneFrom::Board));++down;}
                if(facts.of(one,id)){assert(id.latitude>=shown);shown=id.latitude;}
            }
            assert(down>90);
        }
    }
    {   // The 4.3" board's own page, with one node or two and a handheld on each SCAN PLAN, and a second handheld that hears nothing itself:
        // for twenty minutes a drone flying north never goes back on either, but for one case. A place is heard every three seconds
        // or so, or now and then, by the nodes alone or by the board's own radio too. A node is a C5 in the Bluetooth role, a visit
        // after each three-second pass; or a Zero, whose every third pass is an inquiry and the asking of names, over eleven
        // seconds in a crowd. Two are two C5s, or a C5 and a Zero. The one case is the second handheld's, with a Zero, and the
        // board's own radio hearing nothing: what a Zero hands over soon after a handheld did may be the older, and is said on
        // (src/drone_sayer.h). Seldom, and by seconds.
        namespace dwell=lookout::wifidwell;
        struct Air {uint32_t every,board;};                                                        // How often a node hears a place, and the board's own radio: at least this far apart, at most twice.
        for(const Rig rig:{OneC5,OneZero,TwoC5,C5AndZero})for(const Air air:{Air{2500,0},Air{8000,0},Air{2500,2500},Air{8000,8000},Air{8000,2500}})for(uint8_t choice=0;choice<dwell::Count;++choice) {
            const uint32_t pass=dwell::passMs(dwell::scanFor(choice,0,true))/100*100;std::mt19937 any(choice+1);
            const auto chance=[&](uint32_t most){return static_cast<uint32_t>(any()%most);};
            auto s=std::make_unique<DroneSayer>();s->told(one);DroneFacts page,second;std::vector<Node> nodes=nodesOf(rig);
            auto up=std::make_unique<DroneRelay>(DroneRelay::handOldMs);const bool zero=rig==OneZero || rig==C5AndZero;
            uint32_t boardAt=2000,handAt=0,fromHand=0,down=0,back=0;int32_t shown[2]={};
            const auto toBoard=[&](DroneRelay& r,const uint8_t* id,uint32_t t,DroneFrom from) {     // As manager_drone_run.h takes it: which board it is, by the frame.
                uint8_t frame[nl::maxFrame];
                r.visit(frame,sizeof frame,0,id,t,[&](const uint8_t* f,std::size_t n){
                    nl::DroneSaid w;assert(lookout::takeDrone(page,f,n,t,from) && nl::readDrone(f,n,w));
                    s->heard(w.address,w.pack,w.size,t,DroneWho(from,f+5));fromHand+=from==DroneFrom::Hand;return true;
                });
            };
            for(uint32_t t=1000;t<1200000;t+=100) {
                const Bytes now=place(int32_t(5000000+t));const uint32_t in=t%(pass+6000);
                if(!in)handAt=chance(pass/100)*100;
                if(in==handAt)up->heard(one,now.data(),now.size(),t);
                for(Node& n:nodes)if(t>=n.hearAt){n.relay->heard(one,now.data(),now.size(),t);n.hearAt=t+air.every+chance(air.every);}
                if(air.board && t>=boardAt){page.heard(one,now.data(),now.size(),t);hear(*s,one,now,t);boardAt=t+air.board+chance(air.board);}
                for(Node& n:nodes)if(t>=n.visitAt) {
                    toBoard(*n.relay,n.id,t,DroneAge::fromNode(n.zero?noWifi:nl::radioBefore,n.apart));
                    n.apart=n.zero && ++n.visits%3==0?5500+chance(5800):3300+chance(400);n.visitAt=t+n.apart;
                }
                if(in==pass)toBoard(*up,hand,t,DroneFrom::Hand);
                const Bytes said=step(*s,t);
                if(!said.empty()){assert(lookout::takeDrone(second,said.data(),said.size(),t,DroneFrom::Board));++down;}
                skateboard::core::RemoteId id;std::size_t which=0;
                for(const DroneFacts* facts:{&page,&second}){
                    if(facts->of(one,id)){
                        if(which && zero && !air.board && id.latitude<shown[1]){++back;assert(shown[1]-id.latitude<8000);}
                        else assert(id.latitude>=shown[which]);
                        shown[which]=id.latitude;
                    }
                    ++which;
                }
                if(t>40000)assert(shown[0]>int32_t(5000000+t-35000));                             // And it is not held back for long.
            }
            assert(fromHand>50 && down>60 && shown[1] && back<3);
        }
    }
    {   // A handheld's own page with one node of its own or two, for four hours: a C5 listening for Bluetooth or sweeping Wi-Fi, a Zero,
        // two such C5s, or a C5 and a Zero; one visit in twenty not arriving, and one Hello in ten said twice. In town the handheld
        // stays where its nodes find it. In the country, where they hear no networks, it sweeps the channels itself now and then, and
        // is found by nobody meanwhile. The drone never goes back, however often any of them hears it. And where the handheld hears it seldom and a C5 often, the place is not held up: under four
        // seconds old on average, where ten seconds for every node made it over five with one.
        namespace dwell=lookout::wifidwell;
        struct Air {uint32_t own,node;};                                                            // How often each hears a place: at least this far apart, at most twice.
        for(const bool country:{false,true})for(const bool wifi:{false,true})for(const Rig rig:{OneC5,OneZero,TwoC5,C5AndZero})for(const Air air:{Air{3000,2500},Air{10000,2500},Air{8000,8000}})for(uint8_t choice=0;choice<(country?dwell::Count:1);++choice) {
            const uint32_t pass=dwell::passMs(dwell::scanFor(choice,0,true))/100*100;std::mt19937 any(choice+1);
            const auto chance=[&](uint32_t most){return static_cast<uint32_t>(any()%most);};
            if(wifi && rig==OneZero)continue;                                                       // It has no Wi-Fi.
            DroneFacts page;std::vector<Node> nodes=nodesOf(rig);lookout::NodeCoverageFallback coverage;coverage.start(1000);
            uint32_t ownAt=2000,passEnd=2000,fromNode=0,looks=0;bool away=false;int32_t shown=0;uint64_t ages=0;
            for(uint32_t t=1000;t<14400000;t+=100) {
                const Bytes now=place(int32_t(5000000+t));
                if(t>=passEnd){away=coverage.afterPass(t,!country);passEnd=t+(away?pass:1000);}
                if(t>=ownAt){page.heard(one,now.data(),now.size(),t);ownAt=t+air.own+chance(air.own);}
                for(Node& n:nodes)if(t>=n.hearAt){n.relay->heard(one,now.data(),now.size(),t);n.hearAt=t+air.node+chance(air.node);}
                for(Node& n:nodes)if(t>=n.visitAt) {
                    if(!away && chance(20)) {
                        if(n.helloAt)n.apart=DroneAge::apart(n.apart,t-n.helloAt);
                        if(!chance(10))n.apart=DroneAge::apart(n.apart,20);
                        const DroneFrom who=DroneAge::fromNode(n.zero?noWifi:nl::radioBefore,n.apart);uint8_t frame[nl::maxFrame];n.helloAt=t;
                        n.relay->visit(frame,sizeof frame,0,n.id,t,[&](const uint8_t* f,std::size_t size){assert(lookout::takeDrone(page,f,size,t,who));++fromNode;return true;});
                    }
                    n.visitAt=t+(n.zero && ++n.visits%3==0?5500+chance(5800):wifi && !n.zero?2300+chance(500):3300+chance(400));
                }
                skateboard::core::RemoteId id;
                if(page.of(one,id)){assert(id.latitude>=shown);shown=id.latitude;ages+=5000000+t-uint32_t(shown);++looks;}
            }
            assert(fromNode>200 && looks);
            if(!country && rig!=OneZero && air.own==10000)assert(ages/looks<4000);
        }
    }
    {   // How soon a second handheld has a drone's place that only a node heard, by Bluetooth, one of its four messages every three to
        // five seconds: of five hundred drones for each SCAN PLAN, not one in eight is without it after a minute. Nor when the first
        // handheld hears it too, and hands its place over at the end of every pass.
        namespace dwell=lookout::wifidwell;std::mt19937 any(1);
        const auto chance=[&](uint32_t most){return static_cast<uint32_t>(any()%most);};
        for(const bool beside:{false,true})for(uint8_t choice=0;choice<dwell::Count;++choice) {
            const uint32_t pass=dwell::passMs(dwell::scanFor(choice,0,true));int without=0;
            for(int run=0;run<500;++run) {
                auto s=std::make_unique<DroneSayer>();s->told(one);DroneFacts second;skateboard::core::RemoteId id;bool has=false;
                const uint32_t phase=chance(pass+6000);uint32_t at=1000,first=1000+chance(pass+6000);
                for(uint32_t t=1000;t<61000 && !has;t+=100) {
                    if(t>=at){const Bytes all[]={number("BENCH1"),place(int32_t(5000000+t)),pilot(5000000),words()};const Bytes& m=all[chance(4)];s->heard(one,m.data(),m.size(),t,DroneFrom::Node);at=t+3000+chance(2000);}
                    if(beside && t>=first){const Bytes m=place(int32_t(5000000+t-3000));s->heard(one,m.data(),m.size(),t,DroneFrom::Hand);first=t+pass+6000;}
                    const Bytes said=step(*s,t);
                    if(!said.empty() && (t+phase)%(pass+6000)>=pass)has=lookout::takeDrone(second,said.data(),said.size(),t,DroneFrom::Board) && second.of(one,id) && id.placed();
                }
                without+=!has;
            }
            assert(without*8<500);
        }
    }
    {   // The board's word where the handheld's own radios heard nothing of late, and of what they did not hear: taken.
        DroneFacts facts;skateboard::core::RemoteId id;uint8_t frame[nl::maxFrame];
        const Bytes own=place(5030000),older=place(5020000),its=number("BENCH1");
        Bytes both=older;both.insert(both.end(),its.begin(),its.end());
        const std::size_t n=nl::writeDrone(frame,sizeof frame,0,board,one,both.data(),2);
        facts.heard(one,own.data(),own.size(),1000);assert(lookout::takeDrone(facts,frame,n,10900,DroneFrom::Board) && facts.of(one,id) && id.latitude==5030000 && !std::strcmp(id.id,"BENCH1"));
        assert(lookout::takeDrone(facts,frame,n,11000,DroneFrom::Board) && facts.of(one,id) && id.latitude==5020000);
        // One of its own nodes' four seconds after its own, on either board, or after a handheld's, and ten if the node may have been
        // longer about it; and the same after another node's. That node's own next one at once. A handheld's on the 4.3" board fifteen
        // after any but a handheld's: between two of those, whichever came last. The frame says which board it is from.
        const DroneWho another(DroneFrom::Node,otherBoard),anotherLate(DroneFrom::LateNode,otherBoard);
        const auto taken=[&](uint32_t now,DroneFrom who,const DroneWho& was){DroneFacts f;f.heard(one,own.data(),own.size(),12000,was);assert(lookout::takeDrone(f,frame,n,now,who) && f.of(one,id));return id.latitude==5020000;};
        for(const DroneWho& was:{DroneWho(DroneFrom::Own),DroneWho(DroneFrom::Hand),another,anotherLate}) {
            assert(!taken(15900,DroneFrom::Node,was) && taken(16000,DroneFrom::Node,was));
            assert(!taken(21900,DroneFrom::LateNode,was) && taken(22000,DroneFrom::LateNode,was));
        }
        for(const DroneWho& was:{DroneWho(DroneFrom::Own),another,anotherLate})assert(!taken(26900,DroneFrom::Hand,was) && taken(27000,DroneFrom::Hand,was));
        for(const DroneFrom was:{DroneFrom::Node,DroneFrom::LateNode})for(const DroneFrom who:{DroneFrom::Node,DroneFrom::LateNode})assert(taken(12100,who,DroneWho(was,board)));
        assert(taken(12100,DroneFrom::Hand,DroneWho(DroneFrom::Hand,otherBoard)));
        // Which a node is: the one with Bluetooth Classic, always the longer; any other when it came more than four seconds after its last visit, or for the first time.
        assert(DroneAge::fromNode(nl::radioBefore,3300)==DroneFrom::Node && DroneAge::fromNode(nl::radioBefore,4000)==DroneFrom::Node && DroneAge::fromNode(noWifi,3300)==DroneFrom::LateNode);
        assert(DroneAge::fromNode(nl::radioBefore,4001)==DroneFrom::LateNode && DroneAge::fromNode(nl::radioBefore,UINT32_MAX)==DroneFrom::LateNode);
        assert(!lookout::takeDrone(facts,frame,n-1,30000,DroneFrom::Board));
    }
    {   // A board left on for weeks. What was heard 25 or 40 days ago does not keep out what comes now, whoever heard either, on
        // the page or in what is said on; nor is it said on as if it were now. The clock is told in milliseconds and goes round
        // in 49.7 days: as a signed number, over half of that reads as still to come.
        const DroneFrom all[]={DroneFrom::Own,DroneFrom::Node,DroneFrom::LateNode,DroneFrom::Board,DroneFrom::Hand};
        const Bytes was=place(5000000),is=place(5030000),his=pilot(5000000),isHis=pilot(5040000);
        for(const uint32_t days:{25u,40u}) {
            const uint32_t later=1000+days*86400000u;
            for(const DroneFrom before:all)for(const DroneFrom after:all) {
                const DroneWho kept(before,otherBoard),from(after,board);                          // Two boards, where they are of a kind.
                DroneFacts facts;skateboard::core::RemoteId id;auto s=std::make_unique<DroneSayer>();s->told(one);
                for(const Bytes& m:{was,his}){facts.heard(one,m.data(),m.size(),1000,kept);s->heard(one,m.data(),m.size(),1000,kept);}
                assert(!step(*s,1100).empty() && step(*s,later-100).empty());
                for(const Bytes& m:{is,isHis}){facts.heard(one,m.data(),m.size(),later,from);s->heard(one,m.data(),m.size(),later,from);}
                assert(facts.of(one,id) && id.latitude==5030000 && id.pilotLatitude==5040000);
                const Bytes said=step(*s,later+100);nl::DroneSaid what;skateboard::core::RemoteId on;
                assert(nl::readDrone(said.data(),said.size(),what) && on.read(what.pack,what.size) && on.latitude==5030000 && on.pilotLatitude==5040000);
            }
            // Never said while it was new, as with the radio away: not said now.
            auto s=std::make_unique<DroneSayer>();s->told(one);hear(*s,one,was,1000);hear(*s,one,number("BENCH1"),1000);assert(step(*s,later).empty());
            // The longest unheard gives its place to a new one, and the longest unsaid is said first.
            auto full=std::make_unique<DroneSayer>();
            for(uint8_t i=0;i<DroneSayer::most-1;++i){const uint8_t old[6]={2,0,0,0,2,i};hear(*full,old,number("OLD"),1000);}
            full->told(one);hear(*full,one,number("BENCH1"),later);hear(*full,two,number("BENCH2"),later+100);assert(!step(*full,later+200).empty());
            auto turn=std::make_unique<DroneSayer>();turn->told(one);turn->told(two);
            hear(*turn,one,number("BENCH1"),1000);assert(!step(*turn,1000).empty());hear(*turn,two,number("BENCH2"),later);assert(!step(*turn,later).empty());
            hear(*turn,one,number("BENCH1"),later+4000);const Bytes next=step(*turn,later+4000);assert(!next.empty() && !std::memcmp(&next[nl::headerSize],one,6));
        }
        // Heard a moment after the clock was read, as a radio that went on listening can: that is new, and not weeks old.
        DroneFacts facts;skateboard::core::RemoteId id;
        facts.heard(one,is.data(),is.size(),1040);facts.heard(one,was.data(),was.size(),1000,DroneFrom::Node);assert(facts.of(one,id) && id.latitude==5030000);
    }
    {   // What a handheld heard at the start of its pass is handed up at the end of it, by every SCAN PLAN; a node's limit is shorter.
        namespace dwell=lookout::wifidwell;uint32_t longest=0;
        for(uint8_t c=0;c<dwell::Count;++c)longest=std::max(longest,dwell::passMs(dwell::scanFor(c,0,true)));
        assert(longest>DroneRelay::oldMs && longest+1000<DroneRelay::handOldMs);
        const Bytes m=place(5000000);DroneRelay mine(DroneRelay::handOldMs),nodes;
        for(DroneRelay* r:{&mine,&nodes})r->heard(one,m.data(),m.size(),1000);
        assert(mine.waiting(1000+longest) && !nodes.waiting(1000+longest) && !mine.waiting(1000+DroneRelay::handOldMs));
    }
    {   // Up: the handheld's own, by the class a node uses, and the loop takes it only from a handheld it hears.
        lookout::manager::Heard page;nl::PositionNow now;page.take(hand,now,1000,-50);
        auto relay=std::make_unique<DroneRelay>();const Bytes m=place(5000000);relay->heard(one,m.data(),m.size(),1000);
        DroneInbox inbox;uint8_t frame[nl::maxFrame];
        relay->visit(frame,sizeof frame,0,hand,1500,[&](const uint8_t* f,std::size_t n){return inbox.put(f,n);});
        assert(relay->handed()==1);
        const std::size_t n=nl::writeDrone(frame,sizeof frame,0,otherBoard,two,m.data(),1);assert(inbox.put(frame,n));   // Another board that manages, saying its own on.
        DroneFacts facts;skateboard::core::RemoteId id;DroneInbox::One got;int taken=0,left=0;
        while(inbox.next(got)){if(page.hand(got.from,2000)){assert(lookout::takeDrone(facts,got.frame,got.length,2000,DroneFrom::Hand));++taken;}else ++left;}
        assert(taken==1 && left==1 && facts.of(one,id) && id.placed() && !facts.of(two,id));
        // Full, it lets the newest go; a frame too long for one of these is not kept.
        for(std::size_t i=0;i<DroneInbox::most;++i)assert(inbox.put(frame,n));
        assert(!inbox.put(frame,n) && inbox.refused()==1);while(inbox.next(got))assert(got.length==n && !std::memcmp(got.frame,frame,n));
        assert(!inbox.put(frame,DroneInbox::frameMost+1) && !inbox.next(got));
    }
    static_assert(sizeof(DroneSayer)<=1800,"under two kilobytes of external memory");
    std::puts("drone sayer: a drone told of has its words said on while it is heard, and but for one case never puts it back where it was, with one node or two and a handheld on every SCAN PLAN, nor with one or two of a handheld's own; a handheld's are taken and another board's are not");
}
