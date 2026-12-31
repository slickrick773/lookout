// What a node hears a drone say of itself, kept for the board and handed on (src/drone_relay.h), and what the board
// makes of the frame (src/drone_facts.h). Every address, number and place here is made up.
#include "drone_facts.h"
#include "drone_relay.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
namespace nl=skateboard::core::nodelink;
using lookout::DroneRelay;using lookout::DroneFacts;using Bytes=std::vector<uint8_t>;
static const uint8_t self[3]={1,2,3};
static void four(uint8_t* at,int32_t v) {for(int i=0;i<4;++i)at[i]=uint8_t(uint32_t(v)>>(8*i));}
static Bytes number(const char* text,uint8_t sort=1) {Bytes m(25,0);m[0]=0x02;m[1]=uint8_t(sort<<4|2);std::memcpy(&m[2],text,strnlen(text,20));return m;}
static Bytes place(int32_t north,int32_t east) {Bytes m(25,0);m[0]=0x12;m[1]=0x22;four(&m[5],north);four(&m[9],east);return m;}
static Bytes pilot(int32_t north,int32_t east) {Bytes m(25,0);m[0]=0x42;m[1]=1;four(&m[2],north);four(&m[6],east);return m;}
static Bytes operatorId(const char* text) {Bytes m(25,0);m[0]=0x52;std::memcpy(&m[2],text,strnlen(text,20));return m;}
static Bytes packOf(const std::vector<Bytes>& all) {Bytes p={0xF2,25,uint8_t(all.size())};for(const auto& m:all)p.insert(p.end(),m.begin(),m.end());return p;}
struct Drone {uint8_t address[6]={2,0,0,0,0,0};explicit Drone(uint8_t last){address[5]=last;}};
static void hear(DroneRelay& r,const Drone& d,const Bytes& m,uint32_t now) {r.heard(d.address,m.data(),m.size(),now);}
// A visit whose frames arrive until `arrive` of them have: what the board was handed.
static std::vector<Bytes> visit(DroneRelay& r,uint32_t now,int arrive=99) {
    std::vector<Bytes> out;uint8_t frame[nl::maxFrame];
    r.visit(frame,sizeof frame,0,self,now,[&](const uint8_t* f,std::size_t n){if(arrive--<=0)return false;out.emplace_back(f,f+n);return true;});
    return out;
}
static std::size_t messagesIn(const Bytes& frame) {nl::DroneSaid said;assert(nl::readDrone(frame.data(),frame.size(),said));return said.pack[2];}
static bool fromNode(DroneFacts& facts,const uint8_t* frame,std::size_t length) {return lookout::takeDrone(facts,frame,length,5000,lookout::DroneFrom::Node);}
int main() {
    const Drone one(1),two(2);
    {   // By Bluetooth, a message at a time and another at each pass: the board's page fills as they come.
        auto relay=std::make_unique<DroneRelay>();DroneFacts facts;skateboard::core::RemoteId said;
        assert(visit(*relay,0).empty() && !relay->waiting(0));
        hear(*relay,one,number("BENCHSERIAL000000001"),1000);assert(relay->waiting(3000) && !relay->waiting(11000));
        auto frames=visit(*relay,3000);assert(!relay->waiting(3000));assert(frames.size()==1 && messagesIn(frames[0])==1);
        nl::Header h;assert(nl::read(frames[0].data(),frames[0].size(),0,h) && h.kind==nl::Drone && !std::memcmp(h.node,self,3));
        assert(fromNode(facts,frames[0].data(),frames[0].size()) && facts.of(one.address,said) && !std::strcmp(said.id,"BENCHSERIAL000000001") && !said.placed());
        assert(visit(*relay,3500).empty());                                                   // Said once, and not again until it is heard again.
        hear(*relay,one,place(5000000,5000000),4000);hear(*relay,one,place(5010000,5000000),5000);hear(*relay,one,pilot(5000000,5005000),5500);hear(*relay,one,operatorId("BENCH-PILOT-1"),5600);
        frames=visit(*relay,6000);assert(frames.size()==1 && messagesIn(frames[0])==3);
        assert(fromNode(facts,frames[0].data(),frames[0].size()) && facts.of(one.address,said));
        assert(said.latitude==5010000 && said.pilotLongitude==5005000 && !std::strcmp(said.pilotId,"BENCH-PILOT-1") && !std::strcmp(said.id,"BENCHSERIAL000000001"));   // The newest of each, the number kept.
        assert(relay->messages()==5 && relay->handed()==2 && !relay->lost() && !relay->old() && !relay->missed());
        // A frame that is not whole, or another kind, is not taken and changes nothing.
        const uint32_t before=facts.count();auto bad=frames[0];
        assert(!fromNode(facts,bad.data(),bad.size()-1));bad[3]=nl::Chip;assert(!fromNode(facts,bad.data(),bad.size()) && facts.count()==before);
    }
    {   // By Wi-Fi, all of it together, with messages the page has no use for among them: one frame of the four.
        auto relay=std::make_unique<DroneRelay>();
        Bytes words(25,0),nobody(25,0);words[0]=0x32;nobody[0]=0x02;                            // Free text, and a number of no sort.
        hear(*relay,one,packOf({nobody,number("BENCHSERIAL000000001"),place(5000000,5000000),words,pilot(5000000,5005000),operatorId("BENCH-PILOT-1")}),1000);
        auto frames=visit(*relay,2000);assert(frames.size()==1 && messagesIn(frames[0])==4 && frames[0].size()==nl::droneSize(4));
        DroneFacts facts;skateboard::core::RemoteId said;
        assert(fromNode(facts,frames[0].data(),frames[0].size()) && facts.of(one.address,said) && said.placed() && said.pilotPlaced() && said.id[0] && said.pilotId[0]);
        // A pack that says it holds more than came, cut anywhere, is read as far as it goes and never past it.
        const Bytes whole=packOf({number("BENCHSERIAL000000002"),place(1,1)});
        for(std::size_t cut=0;cut<=whole.size();++cut){auto r=std::make_unique<DroneRelay>();const Bytes part(whole.begin(),whole.begin()+cut);r->heard(two.address,part.data(),part.size(),1);assert(r->messages()==(cut>=53?2u:cut>=28?1u:0u));}
    }
    {   // Not acknowledged: the visit ends there, and it waits for the next. What is heard anew while a frame is out waits too.
        auto relay=std::make_unique<DroneRelay>();
        hear(*relay,one,place(5000000,5000000),1000);hear(*relay,two,place(5000000,5000000),1100);
        int tries=0;uint8_t frame[nl::maxFrame];
        relay->visit(frame,sizeof frame,0,self,2000,[&](const uint8_t*,std::size_t){++tries;return false;});
        assert(tries==1 && relay->lost()==1 && !relay->handed());
        assert(visit(*relay,3000,1).size()==1);                                               // One arrives, the other does not.
        const auto left=visit(*relay,4000);nl::DroneSaid said;assert(left.size()==1 && nl::readDrone(left[0].data(),left[0].size(),said) && !std::memcmp(said.address,two.address,6));   // The first waited longest and went first.
        hear(*relay,one,place(5000000,5000000),5000);
        DroneRelay::Frame out;assert(relay->write(frame,sizeof frame,0,self,5500,out));
        hear(*relay,one,place(5020000,5000000),5600);relay->sent(out);
        const auto newer=visit(*relay,6000);assert(newer.size()==1 && nl::readDrone(newer[0].data(),newer[0].size(),said) && said.pack[3+5]==uint8_t(5020000));
        assert(visit(*relay,6100).empty());
    }
    {   // Old words are not said after a gap: ten seconds, message by message. A hearing later than the visit began is not old.
        auto relay=std::make_unique<DroneRelay>();
        hear(*relay,one,number("BENCHSERIAL000000001"),1000);hear(*relay,one,place(5000000,5000000),9000);
        assert(visit(*relay,10999,0).empty());
        auto frames=visit(*relay,11000);assert(frames.size()==1 && messagesIn(frames[0])==1 && frames[0][nl::droneFixed]>>4==1 && relay->old()==1);
        hear(*relay,one,place(5000000,5000000),12000);assert(visit(*relay,22000).empty() && relay->old()==2);
        hear(*relay,one,place(5000000,5000000),30050);assert(visit(*relay,30000).size()==1);
        // And across the clock's turning over.
        hear(*relay,one,place(5000000,5000000),0xFFFFFF00u);assert(visit(*relay,100).size()==1);
        hear(*relay,one,place(5000000,5000000),0xFFFFFF00u);assert(visit(*relay,20000).empty());
        // With no board there is nothing kept for the next one.
        hear(*relay,one,place(5000000,5000000),40000);relay->clear();assert(visit(*relay,40100).empty());
    }
    {   // A serial number is not given up for a session number sent beside it, either way round.
        auto relay=std::make_unique<DroneRelay>();
        const auto handed=[&](uint32_t now){const auto frames=visit(*relay,now);assert(frames.size()==1 && messagesIn(frames[0])==1);return std::string(reinterpret_cast<const char*>(&frames[0][nl::droneFixed+2]),5);};
        hear(*relay,one,number("SERIAL",1),1000);hear(*relay,one,number("OTHER",4),1100);assert(handed(2000)=="SERIA");
        hear(*relay,one,number("OTHER",4),2100);assert(visit(*relay,2200).empty());
        hear(*relay,two,number("OTHER",4),3000);hear(*relay,two,number("SERIAL",1),3100);assert(handed(3200)=="SERIA");
        hear(*relay,one,number("OTHER",4),20000);assert(handed(20100)=="OTHER");                 // Its serial number long unheard: what it says now.
        // Unheard for weeks too, on a board left on: the clock goes round in 49.7 days, and as a signed number over half of that reads as still to come.
        for(const uint32_t days:{20u,25u,40u,49u}) {
            auto weeks=std::make_unique<DroneRelay>();
            hear(*weeks,one,number("SERIAL",1),1000);assert(visit(*weeks,1100).size()==1);
            const uint32_t later=1000+days*86400000u;hear(*weeks,one,number("OTHER",4),later);assert(weeks->waiting(later+100) && visit(*weeks,later+100).size()==1);
        }
    }
    {   // Eight drones, a frame each, and the longest unheard gives way to a ninth.
        auto relay=std::make_unique<DroneRelay>();
        for(uint8_t i=1;i<=8;++i)hear(*relay,Drone(i),place(5000000,5000000),1000u+i);
        hear(*relay,one,pilot(5000000,5000000),1500);hear(*relay,Drone(9),place(5000000,5000000),1600);
        const auto frames=visit(*relay,2000);assert(frames.size()==8);
        bool second=false,first=false;for(const auto& f:frames){second|=f[nl::headerSize+5]==2;first|=f[nl::headerSize+5]==1;}
        assert(first && !second && visit(*relay,2100).empty());
    }
    static_assert(sizeof(DroneRelay)<=1400,"about a kilobyte of external memory");
    std::puts("drone relay: what a drone says reaches the board that did not hear it, newest first and never old");
}
