// The skimmer rule (src/skimmer.h) and its way through: a Classic frame from a node, the feed, the alert, the card's
// line, the word to a handheld beside; and which node is asked to inquire. Every address and name here is made up:
// a published prefix, then noughts.
#include "air_alerts.h"
#include "classic_names.h"
#include "manager_deal.h"
#include "manager_feed.h"
#include "manager_phone.h"
#include "told_alerts.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
using namespace lookout;
namespace link=skateboard::core::nodelink;
using skateboard::core::ClassicHeard;
static ClassicHeard device(uint8_t a,uint8_t b,uint8_t c,uint8_t last=1,uint32_t kind=0x001F00) {
    ClassicHeard d;const uint8_t address[6]={a,b,c,0,0,last};std::memcpy(d.address,address,6);
    d.classKnown=d.signalKnown=true;d.deviceClass=kind;d.signal=-60;return d;
}
static airalert::Findings* findings=nullptr;static uint32_t clockMs=0;
int main() {
    using skimmer::suspect;
    {   // The addresses the study found, and their neighbours.
        for(const auto& d:{device(0x00,0x06,0x66),device(0x98,0xD3,0x31),device(0x98,0xD3,0x35),device(0x20,0x13,0x04),device(0x20,0x17,0x11),device(0x20,0x18,0x01),device(0x20,0x18,0x10)})assert(suspect(d));
        for(const auto& d:{device(0x00,0x06,0x67),device(0x98,0xD3,0x32),device(0x02,0x00,0x00),device(0x20,0x17,0x00),device(0x20,0x17,0x13),device(0x20,0x17,0x0A),device(0x20,0x1A,0x04),
                           device(0x20,0x09,0x04),device(0x20,0x30,0x04),device(0x21,0x17,0x04)})assert(!suspect(d));
        // One that says it is something, or says nothing of what it is, is not one.
        assert(!suspect(device(0x00,0x06,0x66,1,0x240404)) && !suspect(device(0x00,0x06,0x66,1,0x5A020C)) && !suspect(device(0x00,0x06,0x66,1,0)));
        ClassicHeard silent=device(0x00,0x06,0x66);silent.classKnown=false;assert(!suspect(silent));
        // Service bits beside the class do not hide it.
        assert(suspect(device(0x00,0x06,0x66,1,0x201F00)));
    }
    {   // Told once while it stays, again after a minute unheard; its name on the card.
        auto f=std::make_unique<airalert::Findings>();static char names[airalert::Findings::logCapacity*airalert::Findings::nameCap]{};f->logNames(names);
        airalert::Findings::Event ev[airalert::Findings::maxEvents];
        f->classic(device(0x02,0,0),1000);assert(!f->events(ev,airalert::Findings::maxEvents,1000) && !f->skimmersSeen() && f->generation()==0);
        auto one=device(0x00,0x06,0x66);one.named("HC-05",5,false);
        const uint32_t before=f->generation();
        f->classic(one,2000);assert(f->generation()!=before);
        assert(f->events(ev,airalert::Findings::maxEvents,2000)==1 && !std::strcmp(ev[0].label,"SKIMMER?") && ev[0].evidence==2 && ev[0].signal==-60 && !ev[0].channel);
        assert(airalert::keyed(ev[0].key) && airalert::byClassic(ev[0].key) && !airalert::byClassic(0xA1000001u) && !airalert::byClassic(0xA1000006u) && !airalert::byClassic(airalert::pastKeys|1) && !std::memcmp(ev[0].address,one.address,6));
        const uint32_t raised=ev[0].raised,key=ev[0].key;
        for(uint32_t ms=12000;ms<100000;ms+=11000)f->classic(one,ms);
        assert(f->events(ev,airalert::Findings::maxEvents,100000)==1 && ev[0].raised==raised && f->skimmersTold()==1);
        // A second beside it has a place and a telling of its own.
        f->classic(device(0x20,0x17,0x04,2),100000);assert(f->events(ev,airalert::Findings::maxEvents,100000)==2 && ev[0].key!=ev[1].key && f->skimmersTold()==2);
        // The last hearing was at 89 s: gone a minute after it, and new when heard again.
        assert(f->events(ev,airalert::Findings::maxEvents,89000+airalert::Findings::listMs)==1);
        f->classic(one,200000);bool found=false;
        for(std::size_t i=0,n=f->events(ev,airalert::Findings::maxEvents,200000);i<n;++i)if(!std::memcmp(ev[i].address,one.address,6)){found=true;assert(ev[i].raised!=raised);}
        assert(found && f->skimmersTold()==3);(void)key;
        // The card's lines, each address weighed by its bytes and left out of what is compared.
        std::string card;f->drainLog([&](const airalert::Findings::Event& e){
            char row[208],address[18];assert(airalert::matchRow(row,sizeof row,e));
            std::snprintf(address,sizeof address,"%02X:%02X:%02X:%02X:%02X:%02X",e.address[0],e.address[1],e.address[2],e.address[3],e.address[4],e.address[5]);
            std::string line=row;const auto at=line.find(address);assert(at!=std::string::npos);card+=line.erase(at,17);return true;});
        assert(card=="2000,BT CLASSIC,SKIMMER?,ALERT,,HC-05,,-60,,\n100000,BT CLASSIC,SKIMMER?,ALERT,,,,-60,,\n200000,BT CLASSIC,SKIMMER?,ALERT,,HC-05,,-60,,\n");
        // More at once than there are places: those told stay, the rest are counted.
        auto g=std::make_unique<airalert::Findings>();
        for(uint8_t i=0;i<airalert::Findings::skimmerSlots+2;++i)g->classic(device(0x98,0xD3,0x31,i),1000);
        assert(g->events(ev,airalert::Findings::maxEvents,1000)==airalert::Findings::skimmerSlots && g->skimmersNoRoom()==2 && g->skimmersTold()==airalert::Findings::skimmerSlots);
        g->classic(device(0x98,0xD3,0x31,0xEE),1000+airalert::Findings::listMs);assert(g->events(ev,airalert::Findings::maxEvents,1000+airalert::Findings::listMs)==1 && ev[0].address[5]==0xEE);
        // Said on to a handheld beside: Bluetooth, by a number that has a word there.
        const auto said=told::fromAir(ev[0]);
        assert(said.radio==link::AlertBluetooth && said.level==link::AlertHigh && said.entry==told::Skimmer && !std::strcmp(told::airWord(said.entry),"SKIMMER?") && told::airRule("SKIMMER?")==told::Skimmer);
    }
    {   // A serial module by its factory name: whole and to the letter, a medium, and the skimmer's word alone where both hold.
        for(const char* yes:{"HC-05","HC-06","linvor","JDY-31-SPP","RNBT-0A1b","RN42-0000","FireFly-ABCD"})assert(serialmodule::factoryName(yes));
        for(const char* no:{"","HC-0","HC-05 ","hc-05","HC-055","MY HC-05","Linvor","FireFly","FireFly-","FireFly-ABC","FireFly-ABCDE","FireFly-LAMP","RNBT-","JDY-31"})assert(!serialmodule::factoryName(no));
        auto f=std::make_unique<airalert::Findings>();airalert::Findings::Event ev[airalert::Findings::maxEvents];
        auto one=device(0x02,0,0);one.named("HC-05",5,true);f->classic(one,1000);assert(!f->events(ev,airalert::Findings::maxEvents,1000));   // Cut short: not known to be the whole name.
        one.named("HC-05",5,false);const uint32_t before=f->generation();f->classic(one,1000);
        assert(f->generation()!=before && f->events(ev,airalert::Findings::maxEvents,1000)==1 && !std::strcmp(ev[0].label,"BT SERIAL") && ev[0].evidence==1 && airalert::byClassic(ev[0].key));
        f->classic(one,12000);assert(f->modulesTold()==1 && !f->skimmersTold());
        const auto said=told::fromAir(ev[0]);
        assert(said.level==link::AlertWarn && said.radio==link::AlertBluetooth && (said.marks&link::AlertClassic) && said.entry==told::SerialModule && !std::strcmp(told::airWord(said.entry),"BT SERIAL"));
        f->drainLog([](const airalert::Findings::Event& e){char row[208];assert(airalert::matchRow(row,sizeof row,e) && std::strstr(row,"1000,BT CLASSIC,BT SERIAL,WARN,") && !e.channel);return true;});
        // Its name first and its class later: the skimmer's word takes its place, and a later answer without the class leaves it.
        auto both=device(0x00,0x06,0x66);both.named("RNBT-0A1B",9,false);both.classKnown=false;f->classic(both,20000);assert(f->events(ev,airalert::Findings::maxEvents,20000)==2);
        both.classKnown=true;f->classic(both,21000);std::size_t n=f->events(ev,airalert::Findings::maxEvents,21000),high=0;
        for(std::size_t i=0;i<n;++i)high+=ev[i].evidence==2;
        assert(n==2 && high==1);both.classKnown=false;f->classic(both,22000);assert(f->events(ev,airalert::Findings::maxEvents,22000)==2 && f->modulesTold()==2);
        // Modules by name never take a skimmer's place.
        for(uint8_t i=0;i<airalert::Findings::moduleSlots+2;++i){auto m=device(0x02,1,0,i);m.named("HC-06",5,false);f->classic(m,30000);}
        assert(f->modulesNoRoom()>=2);f->classic(device(0x98,0xD3,0x31),30000);assert(f->skimmersTold()==2 && !f->skimmersNoRoom());
    }
    {   // Who a node asks for a name: every device that answered without its whole one, whatever it says it is; three times at the most.
        auto room=std::make_unique<ClassicNames::Entry[]>(ClassicNames::room);ClassicNames names;names.begin(room.get());uint8_t who[6];
        auto module=device(0x02,0,0,1),phone=device(0x02,0,0,2,0x5A020C),named=device(0x02,0,0,3);named.named("MADE UP",7,false);
        names.clear();names.answered(module,1000);names.answered(phone,1000);names.answered(named,1000);
        assert(names.next(who) && who[5]==1 && names.next(who) && who[5]==2 && !names.next(who));      // Each once an inquiry, and not the one that said.
        names.said(module.address,"HC-05",5);assert(names.known(module.address) && !names.known(phone.address));
        names.clear();auto again=device(0x02,0,0,1);names.answered(again,2000);assert(serialmodule::named(again) && !names.next(who));       // Known: put in, and not asked again.
        auto cut=device(0x02,0,0,4);cut.named("LONG",4,true);names.answered(cut,2000);assert(names.next(who) && who[5]==4);
        for(int i=0;i<2;++i){names.clear();names.answered(phone,3000);assert(names.next(who) && who[5]==2);}
        names.clear();names.answered(phone,4000);assert(!names.next(who));                                                             // Three times.
        names.clear();names.answered(phone,4000+ClassicNames::forgetMs);assert(names.next(who));                                      // And afresh when long unheard.
        names.clear();for(unsigned i=0;i<ClassicNames::room+8;++i){auto d=device(0x02,1,uint8_t(i>>8),uint8_t(i));names.answered(d,700000+i);}
        unsigned asked=0;while(names.next(who))++asked;assert(asked==ClassicNames::room);
        assert(!names.known(module.address));
    }
    {   // From a node's frame to the alert.
        auto networks=std::make_unique<NetworkTracker>();auto devices=std::make_unique<DeviceTracker>();
        auto feed=std::make_unique<manager::Feed>(*networks,*devices);auto f=std::make_unique<airalert::Findings>();
        findings=f.get();clockMs=5000;feed->eachClassic([](const ClassicHeard& d){findings->classic(d,clockMs);});
        const uint8_t id[3]={2,0,9};uint8_t frame[link::maxFrame];link::ClassicWriter w(frame,sizeof frame);
        assert(w.begin(0,id) && w.add(device(0x02,0,0)) && w.add(device(0x20,0x13,0x04)));
        manager::Feed::Taken taken;
        assert(feed->take(frame,w.size(),0,&taken) && taken.counted && taken.rows==2 && !std::memcmp(taken.node,id,3));
        assert(feed->counts().classicFrames==1 && feed->counts().classic==2 && feed->counts().devices==0 && !feed->counts().bad && f->skimmersTold()==1);
        {   // And in the Bluetooth list, both of them, marked; neither goes to the phone, whose line cannot say Classic.
            assert(feed->step(6000));const auto t=devices->store().acquire();assert(t && t->count==2 && !feed->counts().classicNoRoom);
            for(std::size_t i=0;i<2;++i)assert(DeviceKind::classicOnly(t->rows[i]) && t->rows[i].signal==-60 && !t->rows[i].watch);
            DeviceTracker::Sighting s{};skateboard::core::ghostlink::Bt b;s.signal=-60;s.company=skateboard::core::noCompany;
            assert(manager::phoneDevice(s,6000,b));s.classic=true;assert(manager::phoneDevice(s,6000,b));s.lowEnergy=false;assert(!manager::phoneDevice(s,6000,b));
        }
        frame[link::headerSize]=3;assert(feed->take(frame,w.size(),0) && feed->counts().bad==1);
    }
    {   // Who is asked to inquire: a node that says it has Classic, on a build that takes the asking, with SKIMMER SEARCH on.
        auto deal=std::make_unique<manager::Deal>();link::Plan plan;link::Status status;status.build=NodeRoles::firstClassic;
        const uint8_t zero[3]={2,0,1},other[3]={2,0,2};
        assert(deal->hello(zero,status,1000,false,plan) && !plan.bluetooth);                     // Before it has said what its radio has.
        deal->radio(zero,link::BluetoothLe|link::BluetoothClassic);
        assert(deal->hello(zero,status,1100,false,plan) && plan.bluetooth && !plan.active && !plan.inquire && !plan.count);   // The switch is off. One node, and it has the role: it has no Wi-Fi.
        deal->inquires(true);assert(deal->hello(zero,status,1200,false,plan) && plan.bluetooth && plan.inquire && !plan.active);
        NodeDiagnostics seen[2];assert(deal->diagnostics(seen,2,1200)==1 && seen[0].askedBluetooth && seen[0].askedClassic);
        status.build=29;assert(deal->hello(other,status,1300,false,plan) && !plan.bluetooth && !plan.inquire && plan.count);
        status.build=NodeRoles::firstClassic-1;assert(deal->hello(zero,status,1400,false,plan) && plan.bluetooth && !plan.inquire);     // It would refuse the asking whole.
        // Beside three that sweep, it counts as the one the rest would have had.
        using One=NodeRoles::One;One four[4]={{true,true},{true,true},{true,true},{true,true,false,true,true}};
        assert(NodeRoles::deal(four,4)==1 && four[3].bluetooth && !four[0].bluetooth);
        One two[3]={{true,true,false,true,true},{true,true,false,true,true},{true,true}};
        assert(NodeRoles::deal(two,3)==2 && two[0].bluetooth && two[1].bluetooth && !two[2].bluetooth);
        two[0].live=false;assert(NodeRoles::deal(two,3)==1 && !two[0].bluetooth);
    }
    std::printf("skimmer: the published addresses and class, told once a time, the card's line, a node's frame to the alert, who is asked to inquire, who is asked for a name\n");
}
