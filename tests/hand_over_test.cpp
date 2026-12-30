// A handheld's sweep handed to the 4.3" board, through that board's own lists. Made-up names, locally administered addresses.
#include "hand_over.h"
#include "manager_feed.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
using namespace lookout;
namespace link=skateboard::core::nodelink;
int main() {
    using Row=NetworkTracker::Sighting;
    std::vector<Row> rows(120);std::vector<std::string> names(120);
    unsigned high=0;
    for(std::size_t i=0;i<rows.size();++i) {
        Row& r=rows[i];r=Row{};const uint8_t a[6]={2,0,0,0,1,uint8_t(i)};std::memcpy(r.bssid,a,6);
        names[i]=i%7==0?"":"MADE-UP NETWORK "+std::to_string(i);if(i==5)names[i]=std::string(32,'x');r.name=i%14==0?nullptr:names[i].c_str();
        r.channel=i%2?uint8_t(36+4*(i%4)):uint8_t(1+i%11);r.widthMhz=i%2?80:20;r.security=3;r.signal=int8_t(-40-int(i%50));high+=r.channel>14;
    }
    assert(handover::swept(rows.data(),rows.size()));
    {Row one[2]{};one[0].channel=one[1].channel=1;assert(!handover::swept(one,2) && !handover::swept(one,0));}
    // Every network of both bands comes out of the other board's list as it went in.
    const uint8_t self[3]={1,2,3};uint16_t sequence=0;uint8_t frame[link::maxFrame];
    auto wifi=std::make_unique<NetworkTracker>();auto ble=std::make_unique<DeviceTracker>();auto feed=std::make_unique<manager::Feed>(*wifi,*ble);
    unsigned seen=0,highSeen=0;
    const auto sent=handover::give(rows.data(),rows.size(),0,self,sequence,frame,[&](const uint8_t* f,std::size_t n) {
        assert(n<=link::maxFrame);manager::Feed::Taken taken;assert(feed->take(f,n,0,&taken) && taken.counted && !std::memcmp(taken.node,self,3));
        link::ReportReader reader;assert(reader.begin(f,n));link::Network one;
        while(reader.next(one)){const Row& r=rows[seen++];assert(!std::memcmp(one.bssid,r.bssid,6) && one.channel==r.channel && one.widthMhz==r.widthMhz && one.signal==r.signal && !std::strcmp(one.name,r.name?r.name:""));highSeen+=one.channel>14;}
        assert(!reader.bad());return true;
    });
    assert(seen==120 && sent.networks==120 && !sent.refused && sequence==sent.frames && high && highSeen==high);
    assert(feed->counts().networks==120 && !feed->counts().networksNoRoom && !feed->counts().bad);
    assert(feed->step(5000) && feed->counts().wifiPasses==1);
    // The radio refuses one: the rest still go, and it is counted.
    unsigned calls=0;const auto some=handover::give(rows.data(),rows.size(),0,self,sequence,frame,[&](const uint8_t*,std::size_t){return ++calls!=2;});
    assert(some.refused==1 && some.frames+1==calls && some.networks<120);
    assert(!handover::give(rows.data(),0,0,self,sequence,frame,[](const uint8_t*,std::size_t){assert(false);return true;}).frames);
    // The board's side: helped from the first frame, through one sweep missed at the slowest round, and not after; the clock's wrap too.
    handover::Helped h;assert(!h.on(0) && !h.on(90000));
    h.heard(100000);assert(h.on(100000) && h.on(120000) && h.on(129999) && !h.on(130000) && !h.on(130001));
    h.heard(0xFFFFFF00u);assert(h.on(1000) && !h.on(40000));
    // The handheld's side: a node from the board's first word, through two sweeps with none, and at once not when the board
    // says it manages nothing; a word stamped a moment ahead of the loop's clock is not an old one.
    handover::Role r;assert(!r.on(0) && !r.on(50000));
    r.told(link::StandingOn,100000);assert(r.on(99999) && r.on(100000) && r.on(129999) && !r.on(130000));
    r.told(link::StandingTakeAll,200000);assert(r.on(200001));r.told(link::StandingOff,200500);assert(!r.on(200501));
    // The board's: said every two seconds to each, a word of off three times and then nothing, on again at once; and to one
    // it never told, nothing of being off.
    handover::Word w;const uint8_t a[3]={1,2,3},b[3]={1,2,4};unsigned said=0;
    assert(!w.due(a,link::StandingOff,0));
    for(uint32_t t=1000;t<=21000;t+=1000)said+=w.due(a,link::StandingOn,t);
    assert(said==11 && w.due(b,link::StandingOn,21000) && !w.due(b,link::StandingOn,22000));
    said=0;for(uint32_t t=22000;t<40000;t+=1000)said+=w.due(a,link::StandingOff,t);
    assert(said==handover::Word::offTimes && w.due(a,link::StandingOn,40000) && !w.due(a,link::StandingOn,41000));
    // Its Wi-Fi devices: those of the pass just over, and no earlier one's, each into the other board's list of its kind.
    {
        std::vector<skateboard::core::DeviceRow> on(60),asking(40);unsigned clients=0,probes=0,frames=0;
        for(unsigned i=0;i<on.size();++i){auto& r=on[i];r=skateboard::core::DeviceRow{};const uint8_t a[6]={2,0,0,0,3,uint8_t(i)},n[6]={2,0,0,0,1,uint8_t(i%7)};std::memcpy(r.address,a,6);skateboard::core::clientNetworkName(r.name,n);r.service=i%2?149:6;r.signal=-60;r.lastSeconds=i%10==9?4:0;}
        for(unsigned i=0;i<asking.size();++i){auto& r=asking[i];r=skateboard::core::DeviceRow{};const uint8_t a[6]={2,0,0,0,4,uint8_t(i)};std::memcpy(r.address,a,6);if(i%3)std::snprintf(r.name,sizeof r.name,"MADE-UP-%02u",i%100);r.signal=-70;}
        const auto take=[&](const uint8_t* f,std::size_t n) {
            ++frames;assert(n<=link::maxFrame && feed->take(f,n,0));link::DevicesReader reader;assert(reader.begin(f,n));skateboard::core::HeardDevice one;
            while(reader.next(one)) {
                if(one.probe){assert(one.address[4]==4 && !std::strcmp(one.asked,asking[one.address[5]].name));++probes;}
                else {assert(one.address[4]==3 && one.address[5]%10!=9 && one.channel==(one.address[5]%2?149:6) && one.network[5]==one.address[5]%7);++clients;}
            }
            assert(!reader.bad());return true;
        };
        const auto a=handover::giveClients(on.data(),on.size(),false,0,self,frame,take),b=handover::giveClients(asking.data(),asking.size(),true,0,self,frame,take);
        assert(clients==54 && probes==40 && a.networks==54 && b.networks==40 && a.frames+b.frames==frames && !a.refused && !feed->counts().bad);
        assert(!handover::giveClients(on.data(),0,false,0,self,frame,take).frames);
        std::printf("hand over: 54 clients and 40 probes in %u frames\n",frames);
    }
    // Its Bluetooth: every device out of the other board's list, each once however many passes it waited, its name kept and
    // its strongest level; one too many is turned away and counted.
    {
        using D=DeviceTracker::Sighting;auto wait=std::make_unique<handover::Waiting>();uint8_t devices=0;
        assert(!wait->write(frame,sizeof frame,0,self,devices));
        for(int pass=0;pass<2;++pass)for(unsigned i=0;i<100;++i) {
            D d{};const uint8_t a[6]={0xC2,0,0,0,2,uint8_t(i)};std::memcpy(d.address,a,6);d.randomAddress=true;d.company=skateboard::core::noCompany;
            if(i%3==0)d.company=uint16_t(0x4000+i);if(i%5==0)d.service=0xFEAA;if(i%15==5){d.company=skateboard::core::noCompany;d.makerData=0x4000;}
            const std::string name="MADE-UP "+std::to_string(i);if(i%4==0 && !pass)d.name=name.c_str();
            d.signal=int8_t(pass?-80:-50);d.connectable=i%2;
            assert(wait->put(skateboard::core::BleHeard::from(d,d.company==skateboard::core::noCompany && d.makerData!=0xFFFF)));
        }
        assert(wait->count()==100);
        unsigned given=0,named=0,frames=0;
        while(const std::size_t n=wait->write(frame,sizeof frame,0,self,devices)) {
            ++frames;manager::Feed::Taken taken;assert(n<=link::maxFrame && feed->take(frame,n,0,&taken));
            link::BluetoothReader reader;assert(reader.begin(frame,n) && reader.remaining()==devices);skateboard::core::BleHeard one;
            while(reader.next(one)){++given;named+=one.name[0]!=0;assert(one.signal==-50 && one.randomAddress && one.connectable==(one.address[5]%2==1));if(one.address[5]%15==5)assert(one.serviceFromData && one.makerData==0x4000);}
            assert(!reader.bad());
        }
        assert(given==100 && named==25 && !wait->count() && feed->counts().devices==100 && !feed->counts().bad);
        {   // Heard twice before it is given: a service alone the first time, a name alone the second. Both go.
            D one{};const uint8_t a[6]={0xC2,0,0,0,3,1};std::memcpy(one.address,a,6);one.company=0x0123;one.makerData=0x0102;one.service=0xFEAA;one.signal=-70;
            assert(wait->put(skateboard::core::BleHeard::from(one,true)));
            one.company=skateboard::core::noCompany;one.makerData=0xFFFF;one.service=0;one.name="MADE UP";one.signal=-75;
            assert(wait->put(skateboard::core::BleHeard::from(one,false)) && wait->count()==1);
            const std::size_t n=wait->write(frame,sizeof frame,0,self,devices);link::BluetoothReader reader;skateboard::core::BleHeard got;
            assert(n && reader.begin(frame,n) && reader.next(got) && got.company==0x0123 && got.makerData==0x0102 && got.services[0]==0xFEAA && !std::strcmp(got.name,"MADE UP") && got.signal==-70);
        }
        D d{};d.company=skateboard::core::noCompany;d.signal=-60;
        for(unsigned i=0;i<=handover::Waiting::most;++i){const uint8_t a[6]={0xC2,0,0,1,uint8_t(i>>8),uint8_t(i)};std::memcpy(d.address,a,6);assert(wait->put(skateboard::core::BleHeard::from(d,false))==(i<handover::Waiting::most));}
        assert(wait->noRoom()==1);wait->clear();assert(!wait->write(frame,sizeof frame,0,self,devices));
        std::printf("hand over: 100 Bluetooth devices in %u frames\n",frames);
    }
    std::printf("hand over: %u networks, %u on 5 GHz, in %u frames\n",unsigned(sent.networks),highSeen,unsigned(sent.frames));
}
