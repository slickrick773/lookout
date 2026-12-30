// The managing board's own Wi-Fi scan (src/manager_solo.h). Made-up networks and a made-up radio.
#include "manager_feed.h"
#include "manager_record.h"
#include "manager_solo.h"
#include "own_radio.h"
#include "skateboard/core/remote_id.h"
#if __has_include("esp32-c5/wifi_remote_id.h")
#include "esp32-c5/wifi_remote_id.h"
#else
#include "../kit/platform/esp32-c5/wifi_remote_id.h"
#endif
#include <cassert>
#include <cstdio>
#include <memory>
#include <set>
#include <vector>
using namespace lookout::manager;
namespace own=lookout::ownradio;
namespace core=skateboard::core;
namespace link=skateboard::core::nodelink;
namespace {
core::BeaconNetwork net(uint8_t last,uint8_t channel,int8_t dbm=-60,const char* name="MADE UP") {
    core::BeaconNetwork n;n.bssid[0]=0x02;n.bssid[4]=channel;n.bssid[5]=last;n.channel=channel;n.signal=dbm;n.security=1;n.cipher=4;
    std::snprintf(n.name,sizeof n.name,"%s",name);return n;
}
}
int main() {
    // Not before ten seconds without a node; then every channel but the meeting one, round and round.
    {
        Solo s;
        for(uint32_t t=500;t<500+Solo::aloneMs;t+=100)assert(!s.step(0,true,t) && !s.on());
        assert(s.step(0,true,500+Solo::aloneMs)==2 && s.on());
        std::set<uint8_t> seen;int stays=0;
        for(;;){seen.insert(s.step(0,true,20000));++stays;if(s.stayed())break;}
        assert(stays==12 && seen.size()==12 && !seen.count(1) && seen.count(13) && s.counts().rounds==1 && s.step(0,true,20000)==2);
        // Something else needs the radio: nothing is asked, and the scan is still this board's.
        assert(!s.step(0,false,21000) && s.on() && s.step(0,true,21100)==2);
        // A node: over at once, and ten seconds without one before it begins again.
        assert(!s.step(1,true,22000) && !s.on() && !s.step(0,true,22000+Solo::aloneMs-1) && s.step(0,true,22000+Solo::aloneMs)==2);
        assert(s.counts().begun==2);
    }
    // A channel the radio will not go to is left out of the rounds after.
    {
        Solo s;s.step(0,true,0);s.step(0,true,Solo::aloneMs);
        for(int i=2;i<12;++i)assert(!s.stayed());
        assert(s.step(0,true,20000)==12 && !s.refused() && s.step(0,true,20000)==13 && s.refused());
        std::set<uint8_t> seen;do seen.insert(s.step(0,true,20000));while(!s.stayed());
        assert(seen.size()==10 && !seen.count(12) && !seen.count(13));
        for(int i=0;i<40;++i)s.refused();                   // None left: it ends, and does not go round for ever.
    }
    // The clock's wrap.
    {Solo s;s.step(0,true,0xFFFFF000u);assert(!s.step(0,true,0x100u) && s.step(0,true,0xFFFFF000u+Solo::aloneMs)==2);}
    // With the arbiter: a round of twelve in about five and a half seconds, and home three quarters of it.
    {
        Solo s;own::Arbiter a(1);uint8_t where=1,was=0;uint32_t t=0,home=0,from=0;
        for(;t<60000;++t) {
            if(was && where!=was)s.stayed();
            was=where==1?0:where;
            own::Ask ask;ask.listen=s.step(0,true,t,where!=1);
            where=a.step(ask,t,where).channel;
            if(s.on() && !from)from=t;
            if(from)home+=where==1;
        }
        const double round=double(t-from)/s.counts().rounds;
        assert(round>4800 && round<6000 && home*100/(t-from)>=72 && home*100/(t-from)<=80);   // No handheld heard: the rests are uneven.
    }
    // Beside a handheld that says its place once a second, but is itself off the meeting channel for half of every
    // twelve seconds: whatever moment it starts at, and with a clock and a loop of its own that are never quite even,
    // its first word is heard soon and next to none that could be heard is missed after. Longest without one: under
    // the ten seconds a carried place is good for. The round is no longer for it.
    {
        for(unsigned phase=0;phase<1000;phase+=37)for(unsigned lag:{0u,1u,4u,20u}) {
            Solo s;own::Arbiter a(1);uint8_t where=1,was=0;uint32_t t=0,said=phase,last=0,gap=0,first=0;unsigned could=0,got=0;uint32_t dice=phase+lag;uint16_t sequence=uint16_t(65500+phase);
            for(;t<130000;++t) {
                if(t>=said) {
                    ++sequence;
                    dice=dice*1103515245u+12345u;said=t+1000+(lag?(dice>>16)%(2*lag+1):0);
                    if(t%12600<6200) {                       // It is on the meeting channel too.
                        const bool heard=where==1;
                        if(t>Solo::aloneMs) {if(first){++could;got+=heard;}if(heard){if(first)gap=std::max(gap,t-last);else first=t;}}
                        if(heard && t>Solo::aloneMs){last=t;s.word(t,sequence);}
                    }
                }
                if(was && where!=was)s.stayed();
                was=where==1?0:where;
                own::Ask ask;ask.listen=s.step(0,true,t,where!=1);
                where=a.step(ask,t,where).channel;
            }
            assert(first && first<Solo::aloneMs+16000 && could>40);
            assert(got*100>=could*(lag>4?90:97) && gap<9500);
            const double round=double(t-Solo::aloneMs)/s.counts().rounds;assert(round>3500 && round<6000);
        }
    }
    // A node put on, or back on, while the board scans for itself, a handheld heard or not: it calls once a visit, every
    // 1.1 to 2.4 s, a call that meets the board away is lost, and the first that meets it home is a node held. In the
    // same turn the scan is over and the radio is asked home for good; gone ten seconds, it begins again.
    {
        uint32_t longest=0;
        for(unsigned hand=0;hand<2;++hand)for(uint32_t every=1100;every<=2400;every+=50)for(uint32_t phase=0;phase<every;phase+=130) {
            Solo s;own::Arbiter a(1);uint8_t where=1,was=0;const uint32_t on=30000+phase;uint32_t call=on,held=0;unsigned nodes=0;uint16_t sequence=0;
            for(uint32_t t=0;t<90000;++t) {
                if(hand && t%1000==0 && where==1)s.word(t,uint16_t(sequence+t/1000));
                if(t==call){call+=every;if(where==1 && !held){held=t;nodes=1;}}
                if(was && where!=was)s.stayed();
                was=where==1?0:where;
                own::Ask ask;ask.listen=s.step(nodes,true,t,where!=1);
                if(held){assert(!s.on() && !ask.listen);if(t>held+200)assert(where==1);}
                else if(t>Solo::aloneMs)assert(s.on());
                where=a.step(ask,t,where).channel;
            }
            assert(held);longest=std::max(longest,held-on);
            assert(!s.step(0,true,90000) && !s.step(0,true,99000));s.step(0,true,100100);assert(s.on());
        }
        std::printf("a node put on is held within %u ms\n",unsigned(longest));
        assert(longest<20000);
    }
    // What a stay heard goes on as a node's frames do: each network once, at its strongest, into the pages' lists
    // and the card's rows.
    {
        static core::BeaconNetwork rows[SoloList::most];static uint16_t places[SoloList::slots];
        SoloList list;assert(!list.ready());list.heard(net(1,6));list.attach(rows,places);
        for(uint8_t i=0;i<40;++i)for(int again=0;again<3;++again)list.heard(net(i,6,int8_t(-80+again)));
        assert(list.count()==40);
        const uint8_t self[3]={2,3,4};std::vector<std::vector<uint8_t>> frames;
        assert(list.give(7,self,[&](const uint8_t* f,std::size_t n){frames.emplace_back(f,f+n);})==40 && !list.count());
        assert(frames.size()>=3);
        auto wifi=std::make_unique<lookout::NetworkTracker>();auto ble=std::make_unique<lookout::DeviceTracker>();
        auto feed=std::make_unique<Feed>(*wifi,*ble);
        std::vector<core::RecordGate::Entry> room(1024);Record record(room.data(),room.size());
        link::PositionNow p;p.marks=link::HasFix|link::HasTime|link::Recording;p.latitudeE7=1000000;p.longitudeE7=1000000;p.utc=1800000000;
        const uint8_t hand[3]={9,9,9};record.place(hand,p,1000);
        unsigned written=0;
        for(const auto& f:frames) {
            assert(f.size()<=link::maxFrame && feed->take(f.data(),f.size(),7));
            record.take(f.data(),f.size(),7,2000,[&](const char* text,std::size_t){assert(std::strstr(text,"MADE UP") && std::strstr(text,"WPA2"));++written;return true;});
        }
        assert(written==40 && record.counts().wifiRows==40);
        feed->step(3000);
        assert(feed->counts().networks==40 && feed->counts().wifiPasses==1);
        const auto lease=wifi->store().acquire();assert(lease && lease->count==40 && lease->rows[0].signal==-78);
    }
    // More than there is room for is counted, and the list is good again after.
    {
        static core::BeaconNetwork rows[SoloList::most];static uint16_t places[SoloList::slots];
        SoloList list;list.attach(rows,places);
        for(unsigned i=0;i<SoloList::most+5;++i){auto n=net(uint8_t(i),6);n.bssid[3]=uint8_t(i>>8);list.heard(n);}
        const uint8_t self[3]={};std::size_t networks=list.give(7,self,[](const uint8_t*,std::size_t){});
        assert(networks==SoloList::most && list.over()==5);
        list.heard(net(1,6));assert(list.count()==1 && list.over()==5);
    }
    // A drone this board's own radio hears is on its list, marked, whether it scans or not: from its beacon, whole, and
    // from a broadcast that is no network at all, by its address.
    {
        const uint8_t sender[6]={0x02,0,0x5E,0,0,0x77},other[6]={0x02,0,0x5E,0,0,0x78};
        const auto drone=[](const std::vector<uint8_t>& f){return skateboard::platform::esp32c5::remoteid::advertised(f.data(),f.size());};
        std::vector<uint8_t> plain(36,0);plain[0]=0x80;for(int i=0;i<6;++i){plain[4+i]=0xFF;plain[10+i]=plain[16+i]=sender[i];}
        const char* name="MADE UP UAS";plain.push_back(0);plain.push_back(11);plain.insert(plain.end(),name,name+11);
        std::vector<uint8_t> says=plain;for(const uint8_t b:{221,5,0xFA,0x0B,0xBC,0x0D,1})says.push_back(static_cast<uint8_t>(b));
        std::vector<uint8_t> aware(24,0);aware[0]=0xD0;for(int i=0;i<6;++i)aware[10+i]=other[i];
        for(const uint8_t b:{0x04,0x09,0x50,0x6F,0x9A,0x13,0x03,9,0,0x88,0x69,0x19,0x9D,0x92,0x09,1,0,0x10})aware.push_back(static_cast<uint8_t>(b));
        assert(!drone(plain) && drone(says) && drone(aware));
        core::BeaconNetwork one;
        assert(!ownRow(plain.data(),plain.size(),1,-60,false,false,one) && ownRow(plain.data(),plain.size(),1,-60,true,false,one) && !one.flags);
        assert(!ownRow(aware.data(),aware.size(),1,-60,true,false,one));          // Not a network, and not said to be a drone.
        auto rows=std::make_unique<core::BeaconNetwork[]>(SoloList::most);auto places=std::make_unique<uint16_t[]>(SoloList::slots);
        SoloList list;list.attach(rows.get(),places.get());
        assert(ownRow(says.data(),says.size(),1,-60,false,true,one) && !std::memcmp(one.bssid,sender,6) && !std::strcmp(one.name,name) && one.channel==1);list.heard(one);
        assert(ownRow(aware.data(),aware.size(),6,-71,false,true,one) && !std::memcmp(one.bssid,other,6) && !one.name[0] && one.channel==6 && one.signal==-71);list.heard(one);
        // As the frames a node would hand over, the mark still on them.
        static unsigned marked;marked=0;
        const uint8_t self[3]={0xAB,0,1};unsigned frames=0;link::Network got;
        assert(list.give(0,self,[&](const uint8_t* f,std::size_t n){++frames;link::ReportReader r;assert(r.begin(f,n));while(r.next(got))marked+=(got.flags&core::networkRemoteId)!=0;})==2 && frames==1 && marked==2);
    }
    std::puts("manager solo: when it scans, its round, the home share, refusals and its networks' way to the lists and the card hold");
}
