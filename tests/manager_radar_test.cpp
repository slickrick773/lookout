// RADAR on a board with many ears (src/manager_radar.h): made-up nodes, networks and devices. Nothing was heard.
#include "lookout_app.h"
#include "manager_radar.h"
#include "network_tracker.h"
#include "radar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
namespace nl=skateboard::core::nodelink;
using lookout::Radar;
using lookout::manager::RadarEars;
namespace {
const uint8_t nodeA[3]{0x02,0xB0,0x01},nodeB[3]{0x02,0xB0,0x02};
void address(uint8_t out[6],uint8_t first,uint8_t middle,uint8_t last) {const uint8_t a[6]={first,0x00,0x5E,middle,0x00,last};std::memcpy(out,a,6);}
std::size_t report(uint8_t* out,const uint8_t node[3],uint8_t which,int8_t signal,const char* name="MADE UP NET",uint8_t channel=6) {
    static uint16_t sequence=0;
    nl::ReportWriter w(out,250);assert(w.begin(0,node,++sequence));
    nl::Network n;address(n.bssid,0x02,0,which);n.channel=channel;n.security=1;n.signal=signal;std::snprintf(n.name,sizeof n.name,"%s",name);assert(w.add(n));
    return w.size();
}
std::size_t bluetooth(uint8_t* out,const uint8_t node[3],uint8_t which,int8_t signal,const char* name,uint16_t company=skateboard::core::noCompany,uint16_t makerData=0xFFFF) {
    nl::BluetoothWriter w(out,250);assert(w.begin(0,node));
    skateboard::core::BleHeard d;address(d.address,0x42,0,which);d.signal=signal;d.company=company;d.makerData=makerData;std::snprintf(d.name,sizeof d.name,"%s",name);assert(w.add(d));
    return w.size();
}
// A beacon as the air has it, without its check bytes: the name, one rate, and the channel it says it is on (0: it does not say).
std::size_t beacon(uint8_t* out,uint8_t kind,uint8_t which,const char* name,uint8_t says) {
    std::memset(out,0,96);out[0]=kind;std::memset(out+4,0xFF,6);address(out+10,0x02,1,which);address(out+16,0x02,1,which);
    std::size_t at=36;const std::size_t n=std::strlen(name);
    out[at++]=0;out[at++]=static_cast<uint8_t>(n);std::memcpy(out+at,name,n);at+=n;
    out[at++]=1;out[at++]=1;out[at++]=0x82;
    if(says){out[at++]=3;out[at++]=1;out[at++]=says;}
    return at;
}
// What RADAR was told, and RADAR itself behind it.
struct Into {
    std::unique_ptr<Radar> radar=std::make_unique<Radar>();
    uint32_t told=0;int8_t last=0;bool ble=false,named=false;uint8_t channel=0;char name[21]{};
    static void tell(void* to,const uint8_t a[6],bool ble,int8_t dbm,uint32_t ms,const char* name,uint8_t channel) {
        auto& i=*static_cast<Into*>(to);
        i.radar->heard(a,ble,dbm,ms,0,name,channel);
        ++i.told;i.last=dbm;i.ble=ble;i.channel=channel;i.named=name!=nullptr;std::snprintf(i.name,sizeof i.name,"%s",name?name:"");
    }
};
}
int main() {
    uint8_t frame[250];
    // One network, two nodes 30 dB apart, each saying it once a second at its own moment for a minute. Given
    // every reading as it comes, its level is neither radio's: it sits between the two and moves with whichever
    // spoke last. By the loudest radio it is that radio's.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        auto plain=std::make_unique<Radar>();
        uint8_t a[6];address(a,0x02,0,1);
        int low=0,high=-200,plainLow=0,plainHigh=-200;
        for(uint32_t ms=0;ms<60000;ms+=500) {
            const bool first=ms%1000==0;const int8_t signal=static_cast<int8_t>((first?-45:-75)+static_cast<int>(ms/500%5)-2);
            const std::size_t n=report(frame,first?nodeA:nodeB,1,signal);
            assert(ears->take(frame,n,0,ms));
            plain->heard(a,false,signal,ms,0,"MADE UP NET",6);
            if(ms<5000)continue;                                // Once both have settled.
            const int level=into.radar->contact(a)->level(),bare=plain->contact(a)->level();
            low=std::min(low,level);high=std::max(high,level);plainLow=std::min(plainLow,bare);plainHigh=std::max(plainHigh,bare);
        }
        std::printf("radar ears: one network, nodes hearing it at -45 and -75: given every reading its level was %d to %d dBm, by the loudest radio %d to %d\n",
                    plainLow,plainHigh,low,high);
        assert(low>=-48 && high<=-43 && plainHigh<=-55 && plainLow>=-70);
        const auto& c=ears->counts();
        assert(c.reports==120 && c.networks==120 && c.told==120 && into.told==120 && c.quieter==60 && c.tookOver==0 && c.noRoom==0 && c.bad==0);
        assert(ears->followed(60000)==1 && ears->byOwn(60000)==0 && into.radar->count()==1);
        assert(!into.ble && into.channel==6 && !std::strcmp(into.radar->contact(a)->name,"MADE UP NET"));
    }
    // A thing carried from one node to the other, a decibel a second: the radio that has it is followed down, and
    // the other takes it over at its first reading that is louder. No reading is told more than that one step
    // under the louder of the two radios' last.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        int lastA=-200,lastB=-200;
        for(int step=0;step<=40;++step) {
            const uint32_t ms=static_cast<uint32_t>(step)*1000;
            lastA=-45-step;assert(ears->take(frame,report(frame,nodeA,2,static_cast<int8_t>(lastA)),0,ms));
            assert(into.last<=std::max(lastA,lastB) && into.last>=std::max(lastA,lastB)-1);
            lastB=-85+step;assert(ears->take(frame,report(frame,nodeB,2,static_cast<int8_t>(lastB)),0,ms+500));
            assert(into.last==std::max(lastA,lastB));
        }
        assert(ears->counts().tookOver==1 && ears->counts().told==82);
    }
    // The loud node goes silent on it: its last level stands for half a minute, then the node still hearing it has it.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        uint8_t a[6];address(a,0x02,0,3);
        assert(ears->take(frame,report(frame,nodeA,3,-45),0,1000));
        for(uint32_t ms=2000;ms<1000+RadarEars::holdMs;ms+=1000){assert(ears->take(frame,report(frame,nodeB,3,-75),0,ms));assert(into.last==-45);}
        assert(ears->counts().tookOver==0 && ears->counts().quieter==29);
        for(uint32_t ms=1000+RadarEars::holdMs;ms<90000;ms+=1000){assert(ears->take(frame,report(frame,nodeB,3,-75),0,ms));assert(into.last==-75);}
        assert(ears->counts().tookOver==1);
        const Radar::Contact* c=into.radar->contact(a);
        assert(c && c->level()<=-74 && c->lastMs==89000);
        // And back the moment the loud one says it again.
        assert(ears->take(frame,report(frame,nodeA,3,-47),0,90000) && into.last==-47 && ears->counts().tookOver==2);
    }
    // Bluetooth: this board's own radio and a node. The board hears it loud and unnamed; the node quieter, with
    // its name: the mark lies by the board's radio and has the name.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        skateboard::core::BleHeard own;address(own.address,0x42,0,4);own.signal=-50;
        ears->heard(own,1000);
        assert(into.told==1 && into.ble && into.last==-50 && !into.named && ears->byOwn(1000)==1);
        assert(ears->take(frame,bluetooth(frame,nodeA,4,-80,"MADE UP TAG"),0,1500));
        assert(into.last==-50 && into.named && ears->byOwn(1500)==1);
        const Radar::Contact* c=into.radar->contact(own.address);
        assert(c && c->ble && c->level()==-50 && !std::strcmp(c->name,"MADE UP TAG"));
        // The node louder than the board: the node's.
        assert(ears->take(frame,bluetooth(frame,nodeA,4,-40,"MADE UP TAG"),0,2000) && into.last==-40 && ears->byOwn(2000)==0);
        assert(ears->counts().ownBluetooth==1 && ears->counts().bluetooth==2 && ears->counts().devices==2);
        // One with no name is called as the handheld's RADAR calls it: by which of Apple's messages it sends,
        // else by its maker where the kit knows the maker's name, else not at all.
        assert(ears->take(frame,bluetooth(frame,nodeA,5,-60,"",0x004C,skateboard::core::bleFindMy(skateboard::core::FindMy::AirTag)),0,2100) && !std::strcmp(into.name,"AIRTAG"));
        assert(ears->take(frame,bluetooth(frame,nodeA,6,-60,"",0x0075),0,2200) && !std::strcmp(into.name,"SAMSUNG"));
        assert(ears->take(frame,bluetooth(frame,nodeA,7,-60,"",0x7FF0),0,2300) && !into.named);
        // A reading with no level is not one.
        const uint32_t before=into.told;
        own.signal=skateboard::core::unavailableBleSignal;ears->heard(own,2400);
        assert(into.told==before && ears->counts().told==before);
    }
    // Names: one with a byte that cannot be printed is let go; a long one is cut to what RADAR keeps.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        assert(ears->take(frame,report(frame,nodeA,8,-60,"MADE\x01UP"),0,1000) && !into.named);
        assert(ears->take(frame,report(frame,nodeA,9,-60,"A MADE UP NAME THIRTY-TWO LONG.."),0,1100) && !std::strcmp(into.name,"A MADE UP NAME THIRT"));
        assert(ears->take(frame,report(frame,nodeA,10,-60,""),0,1200) && !into.named);       // It hides its name.
    }
    // Frames: a Hello is not taken, nor another network's; one cut short is taken and counted as not reading.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        nl::Status said;said.build=22;
        std::size_t n=nl::writeHello(frame,sizeof frame,0,nodeA,said);assert(n && !ears->take(frame,n,0,1000));
        n=report(frame,nodeA,11,-60);assert(!ears->take(frame,n,7,1000));
        assert(ears->take(frame,n-3,0,1000) && ears->counts().bad==1 && into.told==0);
        n=bluetooth(frame,nodeA,11,-60,"MADE UP TAG");assert(ears->take(frame,n-3,0,1000) && ears->counts().bad==2 && into.told==0);
        assert(!ears->take(nullptr,0,0,1000));
    }
    // The board's own Wi-Fi, on the one channel it is on: a beacon or an answer to a probe sent on that channel
    // is a reading; one heard from the channel beside its own is not, nor any other kind of frame.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        uint8_t air[96];RadarEars::Beacon b;
        std::size_t n=beacon(air,0x80,1,"MADE UP ONE",1);
        assert(RadarEars::beacon(air,n,-52,1,b) && b.dbm==-52 && b.channel==1 && !std::strcmp(b.name,"MADE UP ONE") && b.address[0]==0x02 && b.address[3]==1 && b.address[5]==1);
        ears->heard(b,1000);
        assert(into.told==1 && !into.ble && into.last==-52 && into.channel==1 && !std::strcmp(into.name,"MADE UP ONE") && ears->counts().ownWifi==1 && ears->byOwn(1000)==1);
        n=beacon(air,0x80,2,"MADE UP THREE",3);assert(!RadarEars::beacon(air,n,-70,1,b));         // On channel 3, heard on 1.
        n=beacon(air,0x50,3,"MADE UP ANSWER",0);assert(RadarEars::beacon(air,n,-61,1,b) && b.channel==1);   // It does not say: the radio's.
        n=beacon(air,0x80,4,"",1);assert(RadarEars::beacon(air,n,-66,1,b) && !b.name[0]);          // It hides its name.
        ears->heard(b,1100);assert(!into.named);
        n=beacon(air,0x08,5,"MADE UP DATA",1);assert(!RadarEars::beacon(air,n,-50,1,b));           // Not a beacon.
        n=beacon(air,0x80,6,"MADE UP SHORT",1);assert(!RadarEars::beacon(air,30,-50,1,b) && !RadarEars::beacon(nullptr,n,-50,1,b));
        // A node hears the first one louder than the board does: the node's.
        nl::ReportWriter w(frame,250);assert(w.begin(0,nodeA,900));
        nl::Network net;address(net.bssid,0x02,1,1);net.channel=1;net.signal=-40;std::snprintf(net.name,sizeof net.name,"MADE UP ONE");assert(w.add(net));
        assert(ears->take(frame,w.size(),0,1200) && into.last==-40 && ears->byOwn(1200)==1);        // The hidden one is still the board's.
    }
    // More things than there are places: each reading is told all the same, as it came, and counted. A place is
    // free again two minutes after its radio last heard its thing; opening the page again empties them all.
    {
        Into into;auto ears=std::make_unique<RadarEars>();ears->to(Into::tell,&into);
        const std::size_t over=10;
        for(std::size_t i=0;i<RadarEars::most+over;++i) {
            nl::ReportWriter w(frame,250);assert(w.begin(0,nodeA,static_cast<uint16_t>(i)));
            nl::Network net;address(net.bssid,0x02,static_cast<uint8_t>(2+i/250),static_cast<uint8_t>(i%250));net.channel=11;net.signal=-70;assert(w.add(net));
            assert(ears->take(frame,w.size(),0,1000));
        }
        assert(ears->counts().noRoom==over && ears->counts().told==RadarEars::most+over && into.told==RadarEars::most+over);
        assert(ears->followed(1000)==RadarEars::most && ears->followed(1000+RadarEars::goneMs)==0);
        assert(ears->take(frame,report(frame,nodeB,12,-60),0,1000+RadarEars::goneMs));
        assert(ears->counts().noRoom==over && ears->followed(1000+RadarEars::goneMs)==1);
        ears->clear();assert(ears->followed(1000+RadarEars::goneMs)==0);
    }
    // The page at the board's size: it says whose level a mark lies by, where a handheld's says RANGE ONLY, and
    // the words fit beside the scope at the page's own size of letter with three figures in the count.
    for(const bool many:{false,true}) {
        using K=lookout::LookoutApp;namespace recon=lookout::recon;using S=lookout::NetworkTracker::Sighting;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"}};
        static const recon::Watchlist list{entries,1};
        const S heard[]={{{0x02,0,0x5E,0,0,1},"MADE UP NET",6,20,1,-41}};
        auto tracker=std::make_unique<lookout::NetworkTracker>();tracker->watch(&list);
        assert(tracker->pass(heard,1,0));
        const skateboard::Size size{800,480};
        skateboard::Input input;auto made=std::make_unique<K>(input,size,lookout::LookoutFeeds{&tracker->store(),&tracker->pins(),nullptr,nullptr,&list});K& app=*made;assert(app.valid());
        app.power({64,false,false,1});app.tick(2000);
        auto room=std::make_unique<Radar>();app.radarRoom(room.get());app.radarManyRadios(many);
        app.perform(K::OpenMenu);
        assert(!std::strcmp(app.sectionMenuModel().tiles[0].label,"RADAR"));
        app.perform(K::MenuBase+5);assert(app.radarOpen());
        auto ears=std::make_unique<RadarEars>();
        ears->to([](void* to,const uint8_t a[6],bool ble,int8_t dbm,uint32_t ms,const char* name,uint8_t channel){static_cast<K*>(to)->radarHeard(a,ble,dbm,ms,name,channel);},&app);
        for(uint32_t ms=3000;ms<9000;ms+=50) {
            if(ms%1000==0)assert(ears->take(frame,report(frame,nodeA,1,-45),0,ms));
            if(ms%1000==500)assert(ears->take(frame,report(frame,nodeB,1,-75),0,ms));
            if(ms%1000==250)assert(ears->take(frame,bluetooth(frame,nodeB,2,-66,"MADE UP TAG"),0,ms));
            app.tick(ms);
        }
        const auto& v=app.radarView();
        assert(v.count==2 && v.placed==0 && v.wifi==1 && v.ble==1);
        assert(!std::strcmp(v.state,many?"2 BY LOUDEST RADIO":"RANGE ONLY: 2"));
        assert(!std::strcmp(v.dots[0].label,"MADE UP NET") && v.dots[0].dbm==-45);            // The loud node's, not between the two.
        if(many) {
            const auto l=lookout::RadarPage::layout(size,app.theme().textScale);
            // The scope is in the middle there, the one picked in a card at its right; what the picture means is said
            // in the smaller letters, on two lines, broken at a space: the longer of the two has to fit the card.
            const int wide=static_cast<int>(std::strlen("LOUDEST RADIO"))*6*(app.theme().textScale-1),room=l.info.w-20;
            std::printf("radar ears: at 800 by 480 the card beside the scope has %d pixels for words, the longest line %d\n",room,wide);
            assert(l.wide && l.big && wide<=room && l.left.w==l.right.w && l.middle.x==size.width/2);
        }
    }
    std::puts("manager radar: passed");
    return 0;
}
