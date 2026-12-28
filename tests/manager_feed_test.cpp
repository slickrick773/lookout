// What nodes hand over, into the lists (src/manager_feed.h): made-up nodes, networks and devices.
#include "manager_feed.h"
#include <cassert>
#include <cstdio>
#include <memory>
namespace link=skateboard::core::nodelink;
using lookout::manager::Feed;
static std::size_t report(uint8_t* out,const uint8_t node[3],uint16_t sequence,int from,int networks,int8_t signal) {
    link::ReportWriter w(out,250);assert(w.begin(0,node,sequence));
    for(int i=from;i<from+networks;++i){link::Network n;n.bssid[0]=0x02;n.bssid[5]=static_cast<uint8_t>(i);n.channel=6;n.security=1;n.cipher=4;n.signal=signal;std::snprintf(n.name,sizeof n.name,"MADE UP %d",i);assert(w.add(n));}
    return w.size();
}
static std::size_t bluetooth(uint8_t* out,const uint8_t node[3],int from,int devices,const char* name) {
    link::BluetoothWriter w(out,250);assert(w.begin(0,node));
    for(int i=from;i<from+devices;++i){skateboard::core::BleHeard d;d.address[0]=0x06;d.address[5]=static_cast<uint8_t>(i);d.signal=-70;d.company=76;std::snprintf(d.name,sizeof d.name,"%s",name);assert(w.add(d));}
    return w.size();
}
int main() {
    auto wifi=std::make_unique<lookout::NetworkTracker>();auto ble=std::make_unique<lookout::DeviceTracker>();
    auto feed=std::make_unique<Feed>(*wifi,*ble);
    const uint8_t a[3]{0x02,0xB0,0x01},b[3]{0x02,0xB0,0x02};
    uint8_t frame[250];
    // Nothing handed over: a pass all the same, so what a list holds grows old. It is no pass of Wi-Fi or of
    // Bluetooth: nothing has said either is listened for.
    assert(feed->step(0) && feed->counts().passes==1 && feed->counts().wifiPasses==0 && feed->counts().blePasses==0);
    assert(!feed->step(1999));
    // Two nodes, some networks heard by both: one row each, the later signal kept.
    std::size_t n=report(frame,a,1,0,5,-70);assert(feed->take(frame,n,0));
    n=report(frame,b,1,3,5,-55);assert(feed->take(frame,n,0));
    assert(feed->counts().reports==2 && feed->counts().networks==8 && feed->counts().networksAgain==2 && feed->waiting()==8);
    n=bluetooth(frame,a,0,4,"");assert(feed->take(frame,n,0));
    n=bluetooth(frame,a,2,4,"MADE UP TAG");assert(feed->take(frame,n,0));
    assert(feed->counts().bluetooth==2 && feed->counts().devices==6 && feed->counts().devicesAgain==2);
    assert(feed->step(2000) && feed->waiting()==0 && feed->counts().notPublished==0);
    assert(feed->counts().passes==2 && feed->counts().wifiPasses==1 && feed->counts().blePasses==1);   // Both had something in them.
    const auto networks=wifi->store().acquire();const auto devices=ble->store().acquire();
    assert(networks && networks->count==8 && devices && devices->count==6);
    bool found=false;
    for(std::size_t i=0;i<networks->count;++i)if(networks->rows[i].bssid[5]==4){found=true;assert(networks->rows[i].signal==-55 && !std::strcmp(networks->rows[i].name,"MADE UP 4"));}
    assert(found);
    // A frame of another kind, another network's, or cut short: not taken, and nothing waits.
    link::Status said;said.build=20;
    n=link::writeHello(frame,sizeof frame,0,a,said);assert(n && !feed->take(frame,n,0));
    n=report(frame,a,2,0,2,-60);assert(!feed->take(frame,n,7));assert(feed->take(frame,n-3,0) || true);
    // More than there is room for in one pass: counted, not lost silently.
    for(int k=0;k<60;++k){uint8_t out[250];link::ReportWriter w(out,250);assert(w.begin(0,a,static_cast<uint16_t>(10+k)));
        for(int i=0;i<10;++i){link::Network x;x.bssid[0]=0x02;x.bssid[3]=1;x.bssid[4]=static_cast<uint8_t>(k);x.bssid[5]=static_cast<uint8_t>(i);x.channel=11;x.signal=-80;assert(w.add(x));}
        assert(feed->take(out,w.size(),0));}
    assert(feed->counts().networksNoRoom>0 && feed->waiting()<=Feed::networksMost+Feed::devicesMost);
    assert(feed->step(4000) && feed->counts().wifiPasses==2 && feed->counts().blePasses==1);          // Wi-Fi only since the pass before.
    // What this board's own radio heard goes into the same pass: a device a node heard too is one row,
    // with the stronger reading and the name either had.
    {
        n=bluetooth(frame,a,40,2,"");assert(feed->take(frame,n,0));
        skateboard::core::BleHeard own;own.address[0]=0x06;own.address[5]=40;own.signal=-50;std::snprintf(own.name,sizeof own.name,"OWN HEARD");
        const uint32_t before=feed->counts().devicesAgain;
        feed->heard(own);
        own.address[5]=77;feed->heard(own);
        assert(feed->counts().own==2 && feed->counts().devicesAgain==before+1);
        assert(feed->step(6000) && feed->counts().wifiPasses==2 && feed->counts().blePasses==2);
        const auto after=ble->store().acquire();
        int both=0,mine=0;
        for(std::size_t i=0;after && i<after->count;++i) {
            if(after->rows[i].address[5]==40){++both;assert(after->rows[i].signal==-50 && !std::strcmp(after->rows[i].name,"OWN HEARD"));}
            if(after->rows[i].address[5]==77)++mine;
        }
        assert(both==1 && mine==1);
    }
    // A node's clients and probes: let go while the board has no list for them; with the lists, a probing
    // device and a client each get a row, one heard twice is one row with the later word.
    {
        auto devicesFrame=[&](uint8_t* out,uint8_t last,const char* asked,uint8_t channel) {
            link::DevicesWriter w(out,250);assert(w.begin(0,a));
            skateboard::core::HeardDevice p;p.probe=true;p.address[0]=0x00;p.address[1]=0x11;p.address[5]=last;p.signal=-66;p.channel=channel;std::snprintf(p.asked,sizeof p.asked,"%s",asked);assert(w.add(p));
            skateboard::core::HeardDevice c;c.address[0]=0x00;c.address[1]=0x22;c.address[5]=last;c.signal=-58;c.channel=channel;c.network[0]=0x02;c.network[5]=9;assert(w.add(c));
            return w.size();
        };
        n=devicesFrame(frame,1,"MADE UP",6);
        assert(feed->take(frame,n,0) && feed->counts().deviceFrames==1 && feed->counts().probes==0 && feed->counts().clients==0);
        auto probers=std::make_unique<lookout::ProbeTracker>();auto clients=std::make_unique<skateboard::core::ClientTracker>();
        feed->wifiDevices(probers.get(),clients.get());
        assert(feed->take(frame,n,0));
        n=devicesFrame(frame,1,"",36);assert(feed->take(frame,n,0));
        n=devicesFrame(frame,2,"OTHER",1);assert(feed->take(frame,n,0));
        assert(feed->counts().probes==2 && feed->counts().probesAgain==1 && feed->counts().clients==2 && feed->counts().clientsAgain==1);
        assert(feed->step(8000) && feed->waiting()==0);
        const auto asked=probers->store().acquire();const auto linked=clients->store().acquire();
        assert(asked && asked->count==2 && linked && linked->count==2);
        bool sawProbe=false,sawClient=false;
        for(std::size_t i=0;i<asked->count;++i)if(asked->rows[i].address[5]==1){sawProbe=true;assert(!std::strcmp(asked->rows[i].name,"MADE UP") && asked->rows[i].signal==-66);}
        for(std::size_t i=0;i<linked->count;++i)if(linked->rows[i].address[5]==1){sawClient=true;assert(!std::strcmp(linked->rows[i].name,"020000000009") && linked->rows[i].service==36);}
        assert(sawProbe && sawClient);
        feed->wifiDevices(nullptr,nullptr);
    }
    // A pass's networks are shown whole to whoever asked, before the list takes them.
    {
        static std::size_t shown=0;static uint32_t at=0;
        feed->beforePass([](const lookout::NetworkTracker::Sighting* nets,std::size_t count,uint32_t now){shown=count;at=now;assert(!count || nets[0].name);});
        n=report(frame,a,3,0,3,-60);assert(feed->take(frame,n,0));
        assert(feed->step(10000) && shown==3 && at==10000);
        feed->beforePass(nullptr);
    }
    // Which passes had something in them. This board's own radio alone is Bluetooth listened for; a node's
    // clients and probes alone are Wi-Fi handed over; a pass with nothing in it is neither's, however many are made.
    {
        const auto before=feed->counts();
        skateboard::core::BleHeard own;own.address[0]=0x06;own.address[5]=78;own.signal=-60;
        feed->heard(own);
        assert(feed->step(20000) && feed->counts().wifiPasses==before.wifiPasses && feed->counts().blePasses==before.blePasses+1);
        link::DevicesWriter w(frame,250);assert(w.begin(0,a));
        skateboard::core::HeardDevice p;p.probe=true;p.address[1]=0x11;p.address[5]=9;p.signal=-66;p.channel=6;assert(w.add(p));
        assert(feed->take(frame,w.size(),0));
        assert(feed->step(22000) && feed->counts().wifiPasses==before.wifiPasses+1 && feed->counts().blePasses==before.blePasses+1);
        for(uint32_t at=24000;at<=60000;at+=2000)assert(feed->step(at));
        assert(feed->counts().passes==before.passes+21 && feed->counts().wifiPasses==before.wifiPasses+1 && feed->counts().blePasses==before.blePasses+1);
        // A sweep that heard nothing sends no frame: a node's own word that it finished one is a pass all the
        // same, of Wi-Fi from a node on Wi-Fi and of Bluetooth from one listening for it. The same totals again are no word.
        assert(!feed->due(61999) && feed->due(62000));
        feed->sweeps(1,0);
        assert(feed->step(62000) && feed->counts().wifiPasses==before.wifiPasses+2 && feed->counts().blePasses==before.blePasses+1);
        feed->sweeps(1,0);
        assert(feed->step(64000) && feed->counts().wifiPasses==before.wifiPasses+2 && feed->counts().blePasses==before.blePasses+1);
        feed->sweeps(1,4);
        assert(feed->step(66000) && feed->counts().wifiPasses==before.wifiPasses+2 && feed->counts().blePasses==before.blePasses+2);
        // This board's own radio listening is Bluetooth being scanned at every pass, heard anything or not, until it stops.
        feed->listening(true);
        assert(feed->step(68000) && feed->step(70000) && feed->counts().blePasses==before.blePasses+4 && feed->counts().wifiPasses==before.wifiPasses+2);
        feed->listening(false);
        assert(feed->step(72000) && feed->counts().blePasses==before.blePasses+4);
    }
    // A board nobody hands anything to: passes are made, and neither scan has one. Bluetooth is told as
    // starting for a minute, the handheld's time for a scan to begin, and as failed after it until a pass
    // comes. Wi-Fi is the nodes' alone: holding none it is told as none, never as failed, however long.
    {
        auto w=std::make_unique<lookout::NetworkTracker>();auto d=std::make_unique<lookout::DeviceTracker>();
        auto quiet=std::make_unique<Feed>(*w,*d);
        assert(!quiet->scans(500).wifiFailed && !quiet->scans(500).bleFailed && quiet->scans(500).wifiNone);   // Before its first pass: nothing to time from.
        for(uint32_t at=1000;at<=1000+Feed::startTimeoutMs;at+=2000)assert(quiet->step(at));
        auto told=quiet->scans(1000+Feed::startTimeoutMs);
        assert(quiet->counts().passes==31 && !told.wifiPasses && !told.blePasses && !told.wifiFailed && !told.bleFailed);
        told=quiet->scans(1001+Feed::startTimeoutMs);
        assert(!told.wifiFailed && told.wifiNone && told.bleFailed);
        quiet->holding(false,61500);
        told=quiet->scans(1000+10*Feed::startTimeoutMs);
        assert(!told.wifiFailed && told.wifiNone);
        // This board's own radio begins to listen: Bluetooth has a pass and is failed no longer; Wi-Fi is still none.
        quiet->listening(true);
        assert(quiet->step(63000));
        told=quiet->scans(63000);
        assert(told.blePasses==1 && !told.bleFailed && !told.wifiPasses && !told.wifiFailed && told.wifiNone);
        // A node is held and says nothing: starting for a minute from when it was first held, not from the
        // start, and failed after it. Told again that it is held, the minute does not begin again.
        quiet->holding(true,64000);
        told=quiet->scans(64000);
        assert(!told.wifiNone && !told.wifiFailed);
        quiet->holding(true,90000);
        assert(!quiet->scans(64000+Feed::startTimeoutMs).wifiFailed && quiet->scans(64001+Feed::startTimeoutMs).wifiFailed);
        // Its nodes taken by another board: none again, and no fault.
        quiet->holding(false,130000);
        told=quiet->scans(130000);
        assert(told.wifiNone && !told.wifiFailed);
        // Held again, the minute is counted from then.
        quiet->holding(true,200000);
        assert(!quiet->scans(200000+Feed::startTimeoutMs).wifiFailed && quiet->scans(200001+Feed::startTimeoutMs).wifiFailed);
        // The node hands over: Wi-Fi has a pass too.
        n=report(frame,a,1,0,2,-60);assert(quiet->take(frame,n,0));
        assert(quiet->step(265000));
        told=quiet->scans(265000);
        assert(told.wifiPasses==1 && !told.wifiFailed && !told.wifiNone && told.blePasses==2 && !told.bleFailed);
        // And a scan that has had a pass is never told as failed afterwards, however long since: a stall is the pages' to tell.
        told=quiet->scans(265000+10*Feed::startTimeoutMs);
        assert(!told.wifiFailed && !told.bleFailed);
    }
    // A node that comes and goes faster than the minute does not begin the minute again each time: held and
    // silent, on and off, it is told as failed a minute after it was first held.
    {
        auto w=std::make_unique<lookout::NetworkTracker>();auto d=std::make_unique<lookout::DeviceTracker>();
        auto flap=std::make_unique<Feed>(*w,*d);
        assert(flap->step(1000));
        flap->holding(true,10000);
        for(uint32_t at=20000;at<10000+Feed::startTimeoutMs;at+=20000) {
            flap->holding(false,at);assert(flap->scans(at+5000).wifiNone && !flap->scans(at+5000).wifiFailed);
            flap->holding(true,at+10000);assert(!flap->scans(at+10000).wifiNone && !flap->scans(at+10000).wifiFailed);
        }
        assert(!flap->scans(10000+Feed::startTimeoutMs).wifiFailed && flap->scans(10001+Feed::startTimeoutMs).wifiFailed);
        // And it goes on flapping, failed whenever it is held.
        flap->holding(false,80000);assert(!flap->scans(85000).wifiFailed && flap->scans(85000).wifiNone);
        flap->holding(true,90000);assert(flap->scans(90000).wifiFailed);
        // None for longer than the minute, then held: the minute begins again.
        flap->holding(false,100000);flap->holding(true,100001+Feed::startTimeoutMs);
        assert(!flap->scans(100001+2*Feed::startTimeoutMs).wifiFailed && flap->scans(100002+2*Feed::startTimeoutMs).wifiFailed);
        // None for exactly the minute is not longer than it.
        flap->holding(false,300000);flap->holding(true,300000+Feed::startTimeoutMs);
        assert(flap->scans(300000+Feed::startTimeoutMs).wifiFailed);
    }
    std::puts("manager feed: pass");
}
