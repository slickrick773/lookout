// What a manager tells a node that says Hello (src/manager_deal.h), on the desk: one or two nodes are
// given channels and none listens for Bluetooth; a third brings the role; a node with no 5 GHz takes it and
// is given no 5 GHz channel; a silent node's share goes to the rest. Made-up nodes.
#include "manager_deal.h"
#include "manager_page.h"
#include "channel_activity.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
namespace link=skateboard::core::nodelink;
using lookout::manager::Deal;
int main() {
    const uint8_t a[3]{0xA0,0,1},b[3]{0xB0,0,2},c[3]{0xC0,0,3},d[3]{0xD0,0,4};
    link::Status s;s.build=20;
    link::Plan p;
    {   // One node: every channel a node may be asked for, and no Bluetooth role.
        Deal deal;
        assert(deal.hello(a,s,1000,true,p) && !p.bluetooth && p.count>0 && p.active && p.dwellMs==Deal::dwellMs);
        assert(deal.live(1000)==1 && deal.bluetooth(1000)==0);
        assert(deal.holds(a,1000) && !deal.holds(b,1000) && deal.holds(a,1000+Deal::goneMs-1) && !deal.holds(a,1000+Deal::goneMs));   // Held while it counts as live, and no longer.
        // Two: each has channels and still no role; told to listen only, the plan says so.
        assert(deal.hello(b,s,1100,false,p) && !p.bluetooth && p.count>0 && !p.active);
        // Three: one of them is told Bluetooth, the lowest place first.
        assert(deal.hello(c,s,1200,true,p) && !p.bluetooth);
        assert(deal.bluetooth(1200)==1);
        assert(deal.hello(a,s,1300,true,p) && p.bluetooth && !p.count);
        // The role stays where it is as the others speak.
        assert(deal.hello(b,s,1400,true,p) && !p.bluetooth && deal.hello(a,s,1500,true,p) && p.bluetooth);
        // The one with the role goes silent: once it no longer counts, two are left and none has it.
        assert(deal.hello(b,s,1500+Deal::goneMs,true,p) && deal.hello(c,s,1500+Deal::goneMs,true,p) && !p.bluetooth);
        assert(deal.live(1500+Deal::goneMs)==2 && deal.bluetooth(1500+Deal::goneMs)==0);
    }
    {   // A node that says it has no 5 GHz takes the role from one that has, and on Wi-Fi is given no 5 GHz.
        Deal deal;
        assert(deal.hello(a,s,1000,true,p));deal.radio(a,link::Wifi24Ghz|link::BluetoothLe);
        assert(deal.hello(a,s,1100,true,p) && !p.bluetooth && p.count>0);
        for(unsigned i=0;i<p.count;++i)assert(p.channels[i]<=14);
        assert(deal.hello(b,s,1200,true,p) && deal.hello(c,s,1300,true,p) && deal.hello(d,s,1400,true,p));
        assert(deal.hello(a,s,1500,true,p) && p.bluetooth);
        assert(deal.bluetooth(1500)==1);
        assert(deal.hello(b,s,1600,true,p) && !p.bluetooth);
        bool five=false;for(unsigned i=0;i<p.count;++i)five=five || p.channels[i]>14;
        assert(five);
    }
    {   // How far apart a node's last two visits were, for how old a drone's place from it may be (src/drone_age.h): not known of one that has called once.
        Deal deal;
        assert(deal.hello(a,s,1000,true,p));auto seen=deal.seen(deal.place(a),1500);assert(seen.live && seen.radio==link::radioBefore && seen.apartMs==UINT32_MAX);
        deal.radio(a,link::BluetoothLe|link::BluetoothClassic);
        assert(deal.hello(a,s,4300,true,p));seen=deal.seen(deal.place(a),4400);assert(seen.apartMs==3300 && seen.radio==(link::BluetoothLe|link::BluetoothClassic));
        assert(deal.hello(b,s,5000,true,p) && deal.hello(a,s,14300,true,p) && deal.seen(deal.place(a),14400).apartMs==10000 && deal.seen(deal.place(b),14400).apartMs==UINT32_MAX);
        assert(deal.hello(a,s,14320,true,p) && deal.seen(deal.place(a),14400).apartMs==10000);       // The same visit's Hello, said again.
        // One in the place of another that has gone.
        assert(deal.hello(c,s,14320+Deal::goneMs,true,p) && deal.place(c)==0 && deal.seen(0,14320+Deal::goneMs).apartMs==UINT32_MAX);
    }
    {   // Those that look for networks: not a node with no Wi-Fi to sweep with, which alone leaves the board to its own
        // scan, nor one that listens for Bluetooth, nor one that is lent.
        Deal deal;link::Status zero;zero.build=lookout::NodeRoles::firstClassic;
        assert(!deal.sweeping(1000) && deal.hello(a,zero,1000,true,p));deal.radio(a,link::BluetoothLe|link::BluetoothClassic);
        assert(deal.hello(a,zero,1100,true,p) && p.bluetooth && deal.live(1100)==1 && deal.sweeping(1100)==0);
        // Whether Classic is being inquired for now: once asked, and while that node is live.
        assert(!p.inquire && !deal.classicNow(1100));
        {Deal asks=deal;asks.inquires(true);assert(!asks.classicNow(1100) && asks.hello(a,zero,1150,true,p) && p.inquire && asks.classicNow(1150) && !asks.classicNow(1150+Deal::goneMs));
         asks.inquires(false);assert(asks.hello(a,zero,1160,true,p) && !p.inquire && !asks.classicNow(1160));}
        assert(deal.hello(b,s,1200,true,p) && deal.live(1200)==2 && deal.sweeping(1200)==1);
        assert(deal.hello(b,s,1300,true,p,0,{},b) && deal.sweeping(1300)==0 && deal.hello(b,s,1400,true,p) && deal.sweeping(1400)==1);
        assert(deal.hello(a,zero,1200+Deal::goneMs,true,p) && deal.sweeping(1400+Deal::goneMs)==0);
    }
    {   // Every place live: one more is turned away; a node's build before the role is never given it.
        Deal deal;link::Status old;old.build=8;
        for(unsigned i=0;i<Deal::most;++i){const uint8_t id[3]{0x10,0,static_cast<uint8_t>(i)};assert(deal.hello(id,old,1000,true,p) && !p.bluetooth);}
        assert(!deal.hello(a,s,1000,true,p));
        assert(deal.bluetooth(1000)==0);
    }
    {   // What the NODES pages are told of each: its Hello, what it was asked, its Detail, and a start seen.
        Deal deal;link::Status up;up.build=20;up.channels=4;up.sweeps=9;up.upSeconds=100;up.refused=2;
        const uint8_t one[3]{0x02,0xB0,0x01},other[3]{0x02,0xB0,0x02};
        assert(deal.hello(one,up,1000,true,p,-55));
        lookout::NodeDiagnostics list[4];
        assert(deal.diagnostics(list,4,1400)==1 && !std::memcmp(list[0].id,one,3) && list[0].ageMs==400 && list[0].build==20 && list[0].uptimeSeconds==100);
        assert(list[0].sweeps==9 && list[0].signal==-55 && list[0].restarts==0 && list[0].notDelivered==2 && !list[0].detailed);
        assert(list[0].askedChannels==p.count && list[0].askedDwellMs==Deal::dwellMs && list[0].askedSum==link::planSum(p) && list[0].askedActive && list[0].appliedChannels==4);
        link::Diagnostics said;said.dwellMs=110;said.active=true;said.planSum=link::planSum(p);said.held=7;said.heldMost=512;said.dropped=1;said.delivered=40;said.retries=3;
        deal.detail(one,said);deal.detail(other,said);                   // One it does not know is left.
        assert(deal.diagnostics(list,4,1400)==1 && list[0].detailed && list[0].held==7 && list[0].heldMost==512 && list[0].delivered==40 && list[0].retries==3 && list[0].appliedSum==list[0].askedSum);
        // How warm its chip is: not said until its Chip comes, then kept; one that gives no temperature changes nothing.
        assert(!list[0].chipSaid);
        link::ChipNow warm;warm.marks=link::HasTemperature;warm.celsius=47;
        deal.chip(one,warm);deal.chip(other,warm);                       // One it does not know is left.
        assert(deal.diagnostics(list,4,1400)==1 && list[0].chipSaid && list[0].chipCelsius==47);
        link::ChipNow nothing;nothing.celsius=90;deal.chip(one,nothing);
        assert(deal.diagnostics(list,4,1400)==1 && list[0].chipSaid && list[0].chipCelsius==47);
        warm.celsius=-3;deal.chip(one,warm);assert(deal.diagnostics(list,4,1400)==1 && list[0].chipSaid && list[0].chipCelsius==-3);
        up.upSeconds=101;assert(deal.hello(one,up,1500,true,p,-55) && deal.diagnostics(list,4,1500)==1 && list[0].chipSaid);   // Its next Hello leaves it.
        // Through the link's own bytes, as a board hands them over.
        {uint8_t frame[link::maxFrame];warm.celsius=52;const std::size_t n=link::writeChip(frame,sizeof frame,0,one,warm);
         link::Header h;link::ChipNow back;assert(n && link::read(frame,n,0,h) && h.kind==link::Chip && link::readChip(frame,n,back));
         deal.chip(h.node,back);assert(deal.diagnostics(list,4,1500)==1 && list[0].chipCelsius==52);}
        up.upSeconds=3;assert(deal.hello(one,up,2000,true,p,-60));          // It started again.
        assert(deal.diagnostics(list,4,2000)==1 && list[0].restarts==1 && list[0].signal==-60);
        assert(!list[0].chipSaid);                                          // On what firmware is not known: how warm it was is let go.
        assert(deal.hello(other,up,2000,true,p) && deal.diagnostics(list,4,2000)==2 && deal.diagnostics(list,1,2000)==1 && deal.diagnostics(nullptr,4,2000)==0);
        assert(deal.diagnostics(list,4,2000+Deal::goneMs)==0);              // Gone quiet: not listed.
    }
    {   // A node's channel picture: the channels it was dealt and the meeting channel, each with the scan totals
        // it has said, copied out for the node whose page is open and for no other.
        Deal deal;link::Status up;up.build=20;up.channels=4;up.upSeconds=100;
        const uint8_t one[3]{0x02,0xB0,0x01},other[3]{0x02,0xB0,0x02};
        assert(deal.hello(one,up,1000,true,p));
        const uint8_t first=p.channels[0];const unsigned dealt=p.count;
        link::ScanCounts counts;counts.attempts=12;counts.zeroApScans=3;counts.apsReturned=40;
        deal.scanTotals(one,first,counts);deal.scanTotals(other,first,counts);          // One it does not know is left.
        lookout::NodeDiagnostics list[4];lookout::NodeChannels shot;
        assert(deal.diagnostics(list,4,1200,other,&shot)==1 && shot.count()==0);
        assert(deal.diagnostics(list,4,1200,one,&shot)==1 && shot.count()==dealt+(first==link::reportChannel || [&]{for(unsigned i=0;i<dealt;++i)if(p.channels[i]==link::reportChannel)return true;return false;}()?0u:1u));
        bool found=false,meeting=false;
        for(std::size_t i=0;i<shot.count();++i) {
            const auto& c=shot.at(i);
            if(c.channel==first){found=true;assert(c.seen && c.scans.attempts==12 && c.scans.zeroApScans==3 && c.scans.apsReturned==40);}
            else assert(!c.seen);
            meeting=meeting || c.channel==link::reportChannel;
        }
        assert(found && meeting);
        assert(deal.diagnostics(list,4,1200)==1);                           // Nobody's page open: nothing copied, nothing needed.
        // Dealt again, the totals stay; started again, they are waited for anew.
        assert(deal.hello(one,up,1500,true,p) && deal.diagnostics(list,4,1600,one,&shot)==1);
        for(std::size_t i=0;i<shot.count();++i)if(shot.at(i).channel==first)assert(shot.at(i).seen);
        up.upSeconds=2;assert(deal.hello(one,up,2000,true,p) && deal.diagnostics(list,4,2100,one,&shot)==1);
        for(std::size_t i=0;i<shot.count();++i)assert(!shot.at(i).seen);
    }
    {   // Whether the live nodes are getting through their sweeps, by the count in their Hellos and not by their being heard.
        using lookout::NodeScanState;
        Deal deal;link::Status up;up.build=20;up.channels=4;up.sweeps=3;up.upSeconds=50;
        assert(deal.scanState(1000)==NodeScanState::Unknown);                // None live.
        assert(deal.hello(a,up,1000,true,p) && deal.scanState(1000)==NodeScanState::Starting);   // A first Hello is where the count begins, not a sweep.
        assert(deal.sweeps().wifi==0 && deal.sweeps().bluetooth==0);         // Nor is it word of a sweep finished.
        // The same count again and again: heard, and not sweeping. Stalled once the time allowed for its plan is past.
        const uint32_t allowed=lookout::NodeScanProgress::timeoutMs(std::max<unsigned>(up.channels,p.count),p.dwellMs);
        uint32_t at=1000;
        while(at+5000<1000+allowed){at+=5000;up.upSeconds+=5;assert(deal.hello(a,up,at,true,p) && deal.scanState(at)==NodeScanState::Starting);}
        at=1000+allowed;up.upSeconds+=5;
        assert(deal.hello(a,up,at,true,p) && deal.live(at)==1 && deal.scanState(at)==NodeScanState::Stalled);
        assert(deal.sweeps().wifi==0);                                       // Heard all that while, and no sweep said finished.
        // A sweep finished: healthy. A second node at its first Hello: the two together are still starting.
        up.sweeps=4;up.upSeconds+=5;at+=5000;
        assert(deal.hello(a,up,at,true,p) && deal.scanState(at)==NodeScanState::Healthy);
        assert(deal.sweeps().wifi==1 && deal.sweeps().bluetooth==0);
        link::Status other=up;other.sweeps=90;
        assert(deal.hello(b,other,at,true,p) && deal.scanState(at)==NodeScanState::Starting);
        // Its share of the channels changed when the second came: the first is told a new plan and the wait begins anew for it too.
        up.sweeps=5;up.upSeconds+=5;other.sweeps=91;other.upSeconds+=5;at+=5000;
        assert(deal.hello(a,up,at,true,p) && deal.hello(b,other,at,true,p));
        up.sweeps=6;up.upSeconds+=5;other.sweeps=92;other.upSeconds+=5;at+=5000;
        assert(deal.hello(a,up,at,true,p) && deal.hello(b,other,at,true,p) && deal.scanState(at)==NodeScanState::Healthy);
        // One of them starts again: its count is waited for anew, and the pair is not healthy until it sweeps.
        other.upSeconds=1;other.sweeps=0;at+=5000;up.sweeps=7;up.upSeconds+=5;
        assert(deal.hello(a,up,at,true,p) && deal.hello(b,other,at,true,p) && deal.scanState(at)==NodeScanState::Starting);
        other.upSeconds=6;other.sweeps=1;at+=5000;up.sweeps=8;up.upSeconds+=5;
        assert(deal.hello(a,up,at,true,p) && deal.hello(b,other,at,true,p) && deal.scanState(at)==NodeScanState::Healthy);
        // The one that went silent no longer counts, and what is left is judged by itself.
        at+=Deal::goneMs;up.sweeps=12;up.upSeconds+=15;
        assert(deal.hello(a,up,at,true,p) && deal.live(at)==1);
        up.sweeps=13;up.upSeconds+=5;at+=5000;
        assert(deal.hello(a,up,at,true,p) && deal.scanState(at)==NodeScanState::Healthy);
        assert(deal.sweeps().wifi>=6 && deal.sweeps().bluetooth==0);       // Every Hello with a higher count, the restart's first not among them.
        {   // Three nodes: one listens for Bluetooth, and its count is its scan's passes.
            Deal three;link::Status w=up,l=up;w.sweeps=1;l.sweeps=1;l.channels=0;
            assert(three.hello(a,l,1000,true,p) && three.hello(b,w,1000,true,p) && three.hello(c,w,1000,true,p));
            assert(three.hello(a,l,2000,true,p) && p.bluetooth && three.sweeps().bluetooth==0 && three.sweeps().wifi==0);
            l.sweeps=2;l.upSeconds+=5;w.sweeps=2;w.upSeconds+=5;
            assert(three.hello(a,l,7000,true,p) && three.hello(b,w,7000,true,p));
            assert(three.sweeps().bluetooth==1 && three.sweeps().wifi==1);
        }
        // A node from before the count meant finished sweeps says nothing that can be judged.
        Deal olden;link::Status old;old.build=3;old.channels=4;old.sweeps=1;
        assert(olden.hello(c,old,1000,true,p) && olden.scanState(1000)==NodeScanState::Unknown);
        old.sweeps=2;old.upSeconds=5;
        assert(olden.hello(c,old,6000,true,p) && olden.scanState(6000)==NodeScanState::Unknown && olden.sweeps().wifi==0);
    }
    {   // A node's Activity, as its frame carries it: kept with its channel picture for the channels file, a
        // channel outside its plan too; the same counts give CHANNELS its frames a second (src/channel_activity.h).
        // A node this board has not dealt with is left, and so is a frame that is not one.
        Deal deal;link::Status up;up.build=20;up.channels=4;up.upSeconds=100;
        const uint8_t one[3]{0x02,0xB0,0x01},other[3]{0x02,0xB0,0x02};
        assert(deal.hello(one,up,1000,true,p));
        uint8_t planned=p.channels[0],outside=0;                                     // One it was asked for, and the lowest it was not.
        for(uint8_t c=2;c<=177 && !outside;++c){bool in=false;for(unsigned i=0;i<p.count;++i)in=in || p.channels[i]==c;if(!in)outside=c;}
        assert(outside);
        skateboard::core::ChannelCount said[2]{{planned,300,-41,110},{outside,20,-77,110}};
        if(said[0].channel>said[1].channel)std::swap(said[0],said[1]);                 // A frame's channels rise.
        uint8_t frame[link::maxFrame];std::size_t written=0;
        const std::size_t size=link::writeActivity(frame,sizeof frame,0,one,said,2,&written);
        assert(size && written==2);
        skateboard::core::ChannelCount read[link::activityMost];std::size_t count=0;
        assert(link::readActivity(frame,size,read,link::activityMost,count) && count==2);
        assert(!deal.activity(other,read,count));                                       // Not this board's node.
        assert(deal.activity(one,read,count) && deal.activity(one,read,count));        // Twice: two visits.
        lookout::NodeDiagnostics list[4];lookout::NodeChannels shot;
        assert(deal.diagnostics(list,4,1200,one,&shot)==1);
        bool in=false,out=false;
        for(std::size_t i=0;i<shot.count();++i) {
            const auto& c=shot.at(i);
            if(c.channel==planned){in=true;assert(c.frames==600 && c.listenedMs==220 && c.strongest==-41 && !c.seen);}
            else if(c.channel==outside){out=true;assert(c.frames==40 && c.listenedMs==220 && c.strongest==-77);}
            else assert(!c.frames && !c.listenedMs);
        }
        assert(in && out);
        assert(!link::readActivity(frame,size-1,read,link::activityMost,count));        // Cut short: not a frame.
        lookout::ChannelActivity busy;
        for(std::size_t i=0;i<2;++i)busy.add(said[i],1200);
        busy.counted();
        const auto there=busy.at(planned,1300),beside=busy.at(outside,1300),nowhere=busy.at(176,1300);                 // 176 is no channel anyone is asked for.
        assert(there.known && there.framesPerSecond==2727 && there.strongest==-41);   // 300 frames in 110 ms.
        assert(beside.known && beside.framesPerSecond==182 && beside.strongest==-77 && !nowhere.known);
        assert(!busy.at(planned,1200+lookout::ChannelActivity::staleMs+1).known && busy.reports()==1);   // Nobody has listened there lately.
        // Dealt again, what it gathered on a channel still asked for stays; one no longer asked for goes.
        assert(deal.hello(one,up,1500,true,p) && deal.diagnostics(list,4,1600,one,&shot)==1);
        in=out=false;
        for(std::size_t i=0;i<shot.count();++i){in=in || (shot.at(i).channel==planned && shot.at(i).frames==600);out=out || shot.at(i).channel==outside;}
        assert(in && !out);
    }
    {   // A word that came after the page read its clock is no age at all, and the node that said it is not gone for a pass;
        // and one that starts again says how long it had been up and why.
        lookout::manager::Deal deal;lookout::NodeDiagnostics list[4];link::Plan p;link::Status up;up.build=20;up.upSeconds=100;
        const uint8_t id[3]={2,0,9};
        for(uint32_t at:{5000u,3u}) {
            assert(deal.hello(id,up,at,true,p));
            assert(deal.diagnostics(list,4,at-7)==1 && !list[0].ageMs && deal.seen(deal.place(id),at-7).live);
            assert(deal.diagnostics(list,4,at+14999)==1 && list[0].ageMs==14999 && !deal.diagnostics(list,4,at+15000));
        }
        assert(!deal.restarted().count);up.upSeconds=2;up.reset=9;assert(deal.hello(id,up,2000,true,p));
        const auto began=deal.restarted();assert(began.count==1 && began.upSeconds==100 && began.why==9);
    }
    {   // Room for as many as a handheld takes, each given channels or the Bluetooth role; one more is told no.
        lookout::manager::Deal deal;static lookout::NodeDiagnostics list[lookout::mostNodes+1];link::Plan p;link::Status up;up.build=29;up.upSeconds=100;
        static_assert(lookout::manager::Deal::most==lookout::mostNodes && lookout::manager::Fleet::most==lookout::mostNodes);
        for(int round=0;round<2;++round)for(uint8_t i=0;i<lookout::mostNodes;++i){const uint8_t id[3]={2,1,i};assert(deal.hello(id,up,1000,true,p) && (p.bluetooth || p.count));}
        const uint8_t late[3]={2,2,0};assert(!deal.hello(late,up,1100,true,p));
        assert(deal.diagnostics(list,lookout::mostNodes+1,1100)==lookout::mostNodes);
        assert(deal.hello(late,up,1000+lookout::manager::Deal::goneMs,true,p));      // Once another has gone its place is free.
    }
    std::puts("manager deal: pass");
}
