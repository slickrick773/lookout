// Which nodes a board that manages has had, and whether their scans move (src/manager_roster.h), on the desk:
// the nodes say Hello to the board's own dealing (src/manager_deal.h) and the roster is shown the dealing's list
// about once a second, as the board shows it. A node that goes quiet is missing until the loss is accepted; a
// loss is not accepted with no node left; a scan is starting until its sweeps move, healthy while they do, and
// stalled when they stop. Made-up nodes.
#include "manager_deal.h"
#include "manager_roster.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <memory>
namespace link=skateboard::core::nodelink;
using lookout::NodeDiagnostics;
using lookout::NodeScanState;
using lookout::manager::Deal;
using lookout::manager::Roster;
namespace {
// A board's dealing and its roster, and nodes that say what a node says: the channels of the plan it was last
// dealt, its time up and the sweeps it has made.
struct Bench {
    std::unique_ptr<Deal> deal=std::make_unique<Deal>();Roster roster;uint32_t now=1000;
    std::map<uint32_t,uint8_t> applied;
    link::Plan hello(const uint8_t id[3],uint32_t upSeconds,uint32_t sweeps,uint16_t build=21) {
        link::Status s;s.build=build;s.upSeconds=upSeconds;s.sweeps=sweeps;s.channels=applied[lookout::NodeHealth::identity(id)];
        link::Plan p;
        assert(deal->hello(id,s,now,true,p));
        applied[lookout::NodeHealth::identity(id)]=p.bluetooth?0:p.count;
        return p;
    }
    void forget(const uint8_t id[3]) {applied[lookout::NodeHealth::identity(id)]=0;}      // It started again: it has no plan yet.
    // The page's second: the dealing's list to the roster.
    std::size_t look() {
        NodeDiagnostics list[Deal::most];
        const std::size_t listed=deal->diagnostics(list,Deal::most,now);
        roster.step(list,listed,now);
        return listed;
    }
};
NodeDiagnostics wifi(uint8_t last,uint32_t sweeps,uint32_t up=100,uint16_t build=21) {
    NodeDiagnostics d;d.id[0]=0x02;d.id[1]=0xB0;d.id[2]=last;d.build=build;d.sweeps=sweeps;d.uptimeSeconds=up;
    d.askedChannels=d.appliedChannels=4;d.askedDwellMs=110;d.askedSum=77;d.askedActive=true;
    return d;
}
}
int main() {
    const uint8_t a[3]{0x02,0xB0,0x01},b[3]{0x02,0xB0,0x02},c[3]{0x02,0xB0,0x03};
    {   // Two nodes come. Until one says the channels of a plan nothing is known of its scan; then it is starting,
        // and healthy once its sweeps have moved. Nothing is missing.
        Bench at;
        at.hello(a,10,5);at.hello(b,10,7);
        assert(at.look()==2 && at.roster.live()==2 && at.roster.remembered()==2 && !at.roster.missing() && at.roster.lost()==0);
        assert(at.roster.scan(at.now)==NodeScanState::Unknown);                // Neither has said a plan's channels yet.
        for(int round=0;round<3;++round){at.now+=2000;at.hello(a,12+round*2,5);at.hello(b,12+round*2,7);at.look();}
        assert(at.roster.scan(at.now)==NodeScanState::Starting);               // Dealt and saying so; no sweep since.
        at.now+=2000;at.hello(a,20,6);at.hello(b,20,7);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Starting);               // One has moved: the other has not.
        at.now+=2000;at.hello(a,22,6);at.hello(b,22,8);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Healthy && !at.roster.missing());
        // One goes quiet. While the dealing still counts it nothing is missing; once it does not, it is, and stays
        // so however well the other does.
        uint32_t sweeps=6;
        for(uint32_t waited=0;waited<Deal::goneMs-2000;waited+=2000){at.now+=2000;at.hello(a,24+waited/1000,++sweeps);assert(at.look()==2 && !at.roster.missing());}
        for(int round=0;round<4;++round){at.now+=2000;at.hello(a,60+round*2,++sweeps);at.look();}
        assert(at.roster.live()==1 && at.roster.missing() && at.roster.lost()==1 && at.roster.remembered()==2);
        for(int round=0;round<40;++round){at.now+=2000;at.hello(a,80+round*2,++sweeps);at.look();}
        assert(at.roster.missing() && at.roster.scan(at.now)==NodeScanState::Healthy);   // Its plan grew when the other left; it has swept it since.
        // The loss accepted: the node there is, is the nodes this board has.
        assert(at.roster.accept() && !at.roster.missing() && at.roster.remembered()==1 && at.roster.lost()==0 && at.roster.accepts()==1);
        at.now+=2000;at.hello(a,200,++sweeps);at.look();
        assert(!at.roster.missing());
        // The other comes back and is remembered again; gone again, it is missing again.
        at.now+=2000;at.hello(a,202,++sweeps);at.hello(b,300,40);at.look();
        assert(at.roster.remembered()==2 && !at.roster.missing());
        for(uint32_t waited=0;waited<Deal::goneMs+4000;waited+=2000){at.now+=2000;at.hello(a,204+waited/1000,++sweeps);at.look();}
        assert(at.roster.missing() && at.roster.lost()==1);
        // The last one goes too. With no node left a loss is not accepted, and the warning stays.
        at.now+=Deal::goneMs+1000;
        assert(at.look()==0 && at.roster.live()==0 && at.roster.missing() && at.roster.lost()==2);
        assert(at.roster.scan(at.now)==NodeScanState::Unknown);
        assert(!at.roster.accept() && at.roster.missing() && at.roster.accepts()==1);
        // NODES switched off: nothing remembered, nothing missing.
        at.roster.reset();
        assert(!at.roster.missing() && at.roster.remembered()==0 && at.roster.lost()==0);
        at.look();assert(!at.roster.missing());
    }
    {   // A scan that stops: the node goes on saying Hello and its sweeps stand still. Starting is not stalled
        // until two rounds of its plan and ten seconds have gone; a sweep later it is healthy again.
        Bench at;
        at.hello(a,10,5);at.look();
        at.now+=2000;const link::Plan plan=at.hello(a,12,5);at.look();
        at.now+=2000;at.hello(a,14,6);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Healthy);
        const uint32_t patience=lookout::NodeScanProgress::timeoutMs(plan.count,plan.dwellMs);
        uint32_t stood=0;
        for(;stood+2000<patience;stood+=2000){at.now+=2000;at.hello(a,16+stood/1000,6);at.look();assert(at.roster.scan(at.now)==NodeScanState::Healthy);}
        for(int round=0;round<2;++round){at.now+=2000;at.hello(a,500+round*2,6);at.look();}
        assert(at.roster.scan(at.now)==NodeScanState::Stalled && !at.roster.missing());       // Live, and not scanning.
        at.now+=2000;at.hello(a,600,7);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Healthy);
        // It starts again: its time up is short and its sweeps begin at nought. What it did before is not its
        // scan now: unknown until it says a plan, starting until a sweep, and its restart is counted once.
        at.forget(a);
        at.now+=2000;at.hello(a,1,0);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Unknown && at.roster.restarts()==1 && !at.roster.missing());
        at.now+=2000;at.hello(a,3,0);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Starting);
        at.now+=2000;at.hello(a,5,1);at.look();
        assert(at.roster.scan(at.now)==NodeScanState::Healthy && at.roster.restarts()==1);
    }
    {   // Three nodes: one is asked to listen for Bluetooth and says no channels. Its passes are its sweeps, and
        // it is given the time of three channels of a second each. A stalled one outranks the healthy two.
        Bench at;
        at.hello(a,10,0);at.hello(b,10,0);at.hello(c,10,0);
        uint32_t wa=0,wb=0,wc=0;
        for(int round=0;round<6;++round){at.now+=2000;at.hello(a,12+round*2,++wa);at.hello(b,12+round*2,++wb);at.hello(c,12+round*2,++wc);at.look();}
        NodeDiagnostics list[Deal::most];
        const std::size_t listed=at.deal->diagnostics(list,Deal::most,at.now);
        std::size_t blue=0;const uint8_t* which=nullptr;
        for(std::size_t i=0;i<listed;++i)if(list[i].askedBluetooth){++blue;which=list[i].id;}
        assert(listed==3 && blue==1 && at.roster.scan(at.now)==NodeScanState::Healthy);
        const uint8_t quiet[3]{which[0],which[1],which[2]};
        const uint32_t patience=lookout::NodeScanProgress::timeoutMs(lookout::NodeRoles::healthChannels,lookout::NodeRoles::healthDwellMs);
        const uint32_t held=!std::memcmp(quiet,a,3)?wa:!std::memcmp(quiet,b,3)?wb:wc;
        for(uint32_t stood=0;stood<patience+2000;stood+=2000) {                // The Bluetooth one's passes stand still; the others sweep on.
            at.now+=2000;
            for(const uint8_t* id:{a,b,c})at.hello(id,40+stood/1000,!std::memcmp(id,quiet,3)?held:(id==a?++wa:id==b?++wb:++wc));
            at.look();
        }
        assert(at.roster.scan(at.now)==NodeScanState::Stalled && !at.roster.missing());
    }
    {   // The roster by itself, shown lists a board could show it.
        Roster roster;
        // A handheld's row is nobody's node: not remembered, not judged, and never missing.
        NodeDiagnostics list[4]{wifi(1,5),wifi(2,5),{},{}};
        list[2].id[0]=0x02;list[2].id[1]=0xC5;list[2].id[2]=0x01;list[2].handheld=true;
        roster.step(list,3,1000);
        assert(roster.live()==2 && roster.remembered()==2 && !roster.missing());
        list[0].sweeps=list[1].sweeps=6;roster.step(list,2,2000);              // The handheld gone from the list: nothing lost.
        assert(!roster.missing() && roster.scan(2000)==NodeScanState::Healthy);
        // Asked something else, a node's sweeps count from now.
        list[0].askedSum=91;list[0].sweeps=7;list[1].sweeps=7;roster.step(list,2,3000);
        assert(roster.scan(3000)==NodeScanState::Starting);
        list[0].sweeps=8;roster.step(list,2,4000);
        assert(roster.scan(4000)==NodeScanState::Healthy);
        // Started again and already saying a plan's channels: its sweeps before are not counted for it.
        list[1].uptimeSeconds=2;list[1].sweeps=1;list[0].sweeps=9;roster.step(list,2,4500);
        assert(roster.scan(4500)==NodeScanState::Starting && roster.restarts()==1);
        list[1].uptimeSeconds=4;list[1].sweeps=2;roster.step(list,2,4800);
        assert(roster.scan(4800)==NodeScanState::Healthy && roster.restarts()==1);
        // A node from before sweeps were counted whole says nothing its scan can be judged by: unknown, which a
        // stall outranks and a start does not.
        list[2]=wifi(3,9,100,3);roster.step(list,3,5000);
        assert(roster.scan(5000)==NodeScanState::Unknown && roster.remembered()==3);
        // No list at all is no node live: all three are missing.
        roster.step(nullptr,0,6000);
        assert(roster.live()==0 && roster.missing() && roster.lost()==3 && roster.scan(6000)==NodeScanState::Unknown);
        roster.step(list,3,7000);assert(!roster.missing());
    }
    {   // More nodes than it can remember by name have come and gone: something is missing for certain, and it
        // says so until the nodes there are, are accepted.
        Roster roster;
        for(unsigned i=0;i<Roster::most+3;++i){const NodeDiagnostics one=wifi(uint8_t(i+1),5);roster.step(&one,1,1000+i*1000);}
        const NodeDiagnostics last=wifi(uint8_t(Roster::most+3),6);
        roster.step(&last,1,90000);
        assert(roster.live()==1 && roster.missing());
        assert(roster.accept() && !roster.missing() && roster.remembered()==1);
        roster.step(&last,1,91000);assert(!roster.missing());
    }
    std::puts("manager roster: pass");
}
