// The network tracker: ids, counts and ages from scan passes, making room when
// the table is full, pins, and a reader in another thread.
#include "backlight_policy.h"
#include "ble_watchlist.h"
#include "name_watchlist.h"
#include "device_tracker.h"
#include "lookout_app.h"
#include "twin_room.h"
#include "network_tracker.h"
#include "node_health.h"
#include <atomic>
#include <cassert>
#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <set>
#include <thread>
#include <tuple>
#include <utility>
#include <string>
#include <vector>
using lookout::NetworkTracker;using S=NetworkTracker::Sighting;
namespace recon=lookout::recon;
namespace {
struct TinyKind : lookout::NetworkKind {static constexpr std::size_t capacity=4;};   // A table small enough to pin whole.
S heard(unsigned n,const char* name,int signal,uint8_t channel=6) {
    return S{{0x02,0x00,0x5E,static_cast<uint8_t>(n>>16),static_cast<uint8_t>(n>>8),static_cast<uint8_t>(n)},name,channel,20,1,static_cast<int8_t>(signal)};
}
const recon::NetworkRow* find(const recon::NetworkTable& t,unsigned n) {
    const S s=heard(n,"",0);
    for(std::size_t i=0;i<t.count;++i)if(!std::memcmp(t.rows[i].bssid,s.bssid,6))return &t.rows[i];
    return nullptr;
}
}
int main() {
    {   // The channel result reaches Home before the sweep ends. Completing
        // the pass adds the other rows and accounts for the early row once.
        static const recon::NameWatchEntry names[]={{"BENCH HIGH","TEST HIGH"}};
        static const recon::Watchlist list{nullptr,0,nullptr,0,names,1};
        static NetworkTracker networks;networks.watch(&list);networks.alertAgainAfter(1);
        skateboard::Input input;
        lookout::LookoutApp app(input,{480,320},{&networks.store(),&networks.pins(),nullptr,nullptr,&list});
        S rows[]={heard(1,"BENCH HIGH",-50,1),heard(2,"OTHER",-60,165)};
        NetworkTracker::EarlyResult receipts[]={networks.publishDirectHigh(rows[0],1000),networks.publishDirectHigh(rows[1],11000)};
        assert(receipts[0].id && !receipts[1].id && networks.published()==0);
        app.tick(2000);
        assert(app.alertsTold()==1 && !std::strcmp(app.overviewModel().state,"TEST HIGH"));
        rows[0].flags|=recon::networkRemoteId;
        skateboard::core::PassCounts counts{};counts.heard=counts.kept=2;
        assert(networks.finishPass(rows,2,12000,counts,receipts));
        app.tick(12000);
        const auto first=networks.store().acquire();
        const auto* early=find(first.value(),1);
        assert(early && early->id==receipts[0].id && early->timesSeen==1 && early->lastSeconds==11 && early->flags==rows[0].flags);
        assert(find(first.value(),2) && networks.lastPass().balanced() && networks.lastPass().added==2);
        assert(networks.published()==1 && networks.saved()==2 && app.alertsTold()==1);
        assert(!networks.publishDirectHigh(rows[0],13000).id);
        assert(networks.pass(rows,2,14000));
        app.tick(14000);assert(networks.alerted()==1 && app.alertsTold()==1);
        assert(networks.publishDirectHigh(rows[0],75000).id==early->id);
        app.tick(75000);assert(app.alertsTold()==2);
    }

    {   // A busy bank at channel return leaves the full pass responsible for the alert.
        static const recon::NameWatchEntry names[]={{"BENCH","TEST HIGH"}};
        const recon::Watchlist list{nullptr,0,nullptr,0,names,1};
        NetworkTracker networks;networks.watch(&list);
        const auto row=heard(1,"BENCH",-55);
        NetworkTracker::EarlyResult receipt{};
        {
            assert(networks.pass(nullptr,0,0));auto a=networks.store().acquire();
            assert(networks.pass(nullptr,0,1));auto b=networks.store().acquire();
            assert(networks.pass(nullptr,0,2));
            receipt=networks.publishDirectHigh(row,3);
            assert(!receipt.id && networks.alerted()==0 && networks.dropped()==0);
        }
        skateboard::core::PassCounts counts{};counts.heard=counts.kept=1;
        assert(networks.finishPass(&row,1,20,counts,&receipt));
        assert(networks.alerted()==1 && networks.saved()==1 && networks.lastPass().balanced());
    }
    { // SD remains in the header through unknown, absent, ready, error and recovery.
        using K=lookout::LookoutApp;using R=skateboard::Role;
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;K app(input,size,{});
            const auto before=app.frame().layout(skateboard::navBarContent(size),app.theme().textScale).indicators;
            for(int card:{-1,0,1})for(bool error:{false,true}) {
                K::Power p;p.card=card;p.cardError=error;app.power(p);
                const auto& sd=app.frameModel().indicators[4];
                assert(sd.present() && sd.symbol==skateboard::Symbol::Card);
                assert(sd.role==(error?R::Danger:card>0?R::Success:R::Muted));
                const auto after=app.frame().layout(skateboard::navBarContent(size),app.theme().textScale).indicators;
                assert(before.x==after.x && before.w==after.w);
            }
            K::Power recovered;recovered.card=1;app.power(recovered);
            assert(app.frameModel().indicators[4].role==R::Success);
        }
    }

    {   // Ids, counts, ages and names across passes.
        static NetworkTracker tracker;
        assert(!tracker.store().acquire() || tracker.store().acquire()->count==0);
        const S one[]={heard(1,"FIRST",-50),heard(2,"",-60,36)};
        assert(tracker.pass(one,2,1000));
        {
            const auto lease=tracker.store().acquire();assert(lease && lease->count==2);
            const auto* a=find(lease.value(),1);const auto* b=find(lease.value(),2);assert(a && b);
            assert(a->id==1 && b->id==2 && a->timesSeen==1 && a->lastSeconds==0 && a->firstMinutes==0);
            assert(!std::strcmp(a->name,"FIRST") && !b->name[0] && b->channel==36 && a->signal==-50);
            assert(a->vendor==recon::vendorUnknown && !std::strcmp(recon::vendorName(a->vendor),"UNKNOWN"));
            assert(a->check==static_cast<uint16_t>(lease->revision) && b->check==a->check);
        }
        // Later: only the second is heard, now with its name; the first ages. A hidden frame
        // afterwards does not take the name away.
        const S two[]={heard(2,"SECOND",-58,36)};
        assert(tracker.pass(two,1,1000+125000));
        const S three[]={heard(2,"",-57,36)};
        assert(tracker.pass(three,1,1000+126000));
        const auto lease=tracker.store().acquire();
        const auto* a=find(lease.value(),1);const auto* b=find(lease.value(),2);
        assert(a->lastSeconds==126 && a->firstMinutes==2 && a->timesSeen==1 && a->id==1);
        assert(b->lastSeconds==0 && b->timesSeen==3 && !std::strcmp(b->name,"SECOND") && b->signal==-57 && b->id==2);
        assert(tracker.found()==2 && tracker.published()==3 && tracker.replaced()==0);
        // A name too long for the row is cut, not overrun.
        const S longName[]={heard(3,"ABCDEFGHIJKLMNOPQRSTUVWXYZ012345",-40)};
        assert(tracker.pass(longName,1,200000));
        assert(std::strlen(find(tracker.store().acquire().value(),3)->name)==sizeof(recon::NetworkRow::name)-1);
    }
    {   // A full table: the longest unheard goes first, then the weakest; a pinned row stays; ids are never reused.
        static NetworkTracker tracker;
        std::vector<S> all;
        for(unsigned i=0;i<recon::networkCapacity;++i)all.push_back(heard(i,"N",-40-static_cast<int>(i%50)));
        assert(tracker.pass(all.data(),all.size(),0));
        assert(tracker.store().acquire()->count==recon::networkCapacity);
        // Everything but number 7 is heard again two minutes on; then a newcomer arrives.
        std::vector<S> most;for(unsigned i=0;i<recon::networkCapacity;++i)if(i!=7)most.push_back(all[i]);
        assert(tracker.pass(most.data(),most.size(),120000));
        const S fresh[]={heard(9000,"NEW",-45)};
        std::vector<S> again=most;again.push_back(fresh[0]);
        assert(tracker.pass(again.data(),again.size(),121000));
        {
            const auto lease=tracker.store().acquire();
            assert(!find(lease.value(),7) && find(lease.value(),9000) && find(lease.value(),9000)->id==recon::networkCapacity+1);
            assert(lease->count==recon::networkCapacity && tracker.replaced()==1);
        }
        // Nothing is stale now, so the next newcomer takes the weakest row's place, unless that row is pinned.
        std::size_t weakest=0;
        {
            const auto lease=tracker.store().acquire();
            for(std::size_t i=0;i<lease->count;++i)if(lease->rows[i].signal<lease->rows[weakest].signal)weakest=i;
            assert(tracker.pins().pin(lease->rows[weakest].id));
        }
        const uint32_t kept=tracker.store().acquire()->rows[weakest].id;
        again.push_back(heard(9001,"NEWER",-30));
        assert(tracker.pass(again.data(),again.size(),122000));
        {
            const auto lease=tracker.store().acquire();
            assert(lease->rows[weakest].id==kept && find(lease.value(),9001) && tracker.replaced()==2);
            std::set<uint32_t> ids;for(std::size_t i=0;i<lease->count;++i){assert(lease->rows[i].id);ids.insert(lease->rows[i].id);}
            assert(ids.size()==lease->count && find(lease.value(),9001)->id==recon::networkCapacity+2);
        }
        // The dropped network comes back: it is a newcomer again, under a new id.
        const S back[]={all[7]};
        assert(tracker.pass(back,1,123000));
        assert(find(tracker.store().acquire().value(),7)->id==recon::networkCapacity+3);
    }
    {   // No free bank: the pass is refused whole and nothing is counted; the next one goes through.
        static NetworkTracker tracker;
        const S a[]={heard(1,"A",-50)};
        assert(tracker.pass(a,1,0));
        auto first=tracker.store().acquire();
        const S b[]={heard(2,"B",-50)};
        assert(tracker.pass(b,1,1000));
        auto second=tracker.store().acquire();
        const S c[]={heard(3,"C",-50)};
        assert(tracker.pass(c,1,2000));
        auto third=tracker.store().acquire();              // All three banks are now held.
        const S d[]={heard(4,"D",-50)};
        assert(!tracker.pass(d,1,3000) && tracker.dropped()==1 && tracker.found()==3);
        first=std::move(second);second=std::move(third);
        assert(tracker.pass(d,1,3000) && tracker.found()==4);
        assert(find(tracker.store().acquire().value(),4)->id==4);
    }
    {   // A reader in another thread never sees a torn table.
        static NetworkTracker tracker;
        std::atomic<bool> stop{false};std::atomic<uint32_t> reads{0},torn{0};
        std::thread reader([&] {
            while(!stop.load()) {
                if(const auto lease=tracker.store().acquire()) {
                    const uint16_t check=static_cast<uint16_t>(lease->revision);
                    for(std::size_t i=0;i<lease->count;++i)if(lease->rows[i].check!=check || !lease->rows[i].id)torn.fetch_add(1);
                    reads.fetch_add(1);
                }
            }
        });
        std::vector<S> some;
        for(unsigned p=0;p<4000;++p) {
            some.clear();
            for(unsigned i=0;i<40;++i)some.push_back(heard(p*7+i*3,"X",-40-static_cast<int>((p+i)%50)));
            tracker.pass(some.data(),some.size(),p*500);
        }
        stop.store(true);reader.join();
        assert(torn.load()==0 && reads.load()>0);
        {   // The shipped Bluetooth list: every line is found by its own signature and by no earlier line, and its label fits.
        using lookout::bleWatchShippedEntries;using lookout::bleWatchShipped;
        const recon::Watchlist list{nullptr,0,bleWatchShippedEntries,bleWatchShipped};
        for(std::size_t i=0;i<bleWatchShipped;++i) {
            const auto& e=bleWatchShippedEntries[i];
            assert(e.label[0] && std::strlen(e.label)<=14);
            assert(list.matchBle(e.company,e.nameShape==recon::nameDatedSerial?"2091500001":e.nameShape==recon::nameEightMore?(std::string(e.nameStarts)+"TEST0001").c_str():e.nameStarts,e.service,e.makerData)==i+1);
        }
        // What the new lines are for, and what they leave alone.
        auto label=[&](uint16_t company,uint16_t service){return list.label(list.matchBle(company,"",service));};
        lookout::DeviceTracker axon;
        axon.watch(&list);
        for (uint16_t service : {0xFC81, 0xFE6B, 0xFE6C, 0}) {
            const uint16_t company = service ? recon::noCompany : 0x034D;
            assert(!std::strcmp(label(company, service), "AXON GEAR"));
            const auto before = axon.alerted();
            lookout::DeviceTracker::Sighting device{{0x02,0,0,0,0,static_cast<uint8_t>(before+1)},"",true,company,-50};
            device.service = service;
            assert(axon.pass(&device, 1, 1000));
            assert(axon.alerted() == before+1);
        }
        assert(!*label(recon::noCompany, 0xFC80));
        assert(!std::strcmp(label(0x01AB,0xFD5F),"CAM GLASSES") && !*label(0x01AB,0) && !*label(0x058E,0));   // Meta's maker number alone: a headset.
        assert(!std::strcmp(label(0x0D53,0),"SMART GLASSES") && !std::strcmp(label(recon::noCompany,0x3300),"GUNSHOT SENSOR"));
        {   // Camera glasses, made-up addresses.
            // Meta's service alone, or Luxottica's number alone, marks; both at once are HIGH. Meta's number and its service: MED.
            const auto glasses=list.matchBle(0x01AB,"",0xFD5F);assert(list.tier(glasses)==recon::watchWarn && list.tier(list.matchBle(recon::noCompany,"",0xFD5F))==recon::watchCorroborate);
            lookout::DeviceTracker near;near.watch(&list);
            lookout::DeviceTracker::Sighting pair{{0x42,0,0,0,0,7},"",true,0x01AB,-84};pair.service=0xFD5F;
            assert(near.pass(&pair,1,1000) && near.matched()==1 && near.warned()==1 && near.alerted()==0);
            lookout::DeviceTracker::Sighting headset{{0x42,0,0,0,0,8},"",true,0x01AB,-60};
            assert(near.pass(&headset,1,2000) && near.matched()==1 && near.warned()==1);   // The maker alone: nothing.
            for(uint16_t maker:{0x03C2,0x060C})assert(list.tier(list.matchBle(maker,"",0))==recon::watchWarn);
            assert(list.tier(list.matchBle(recon::noCompany,"",0xFE45))==recon::watchWarn);
            lookout::DeviceTracker::Sighting smart{{0x42,0,0,0,0,9},"",true,0x0D53,-70};
            assert(near.pass(&smart,1,3000) && near.matched()==2 && near.warned()==1 && near.alerted()==0);
            smart.address[5]=10;smart.service=0xFD5F;
            assert(near.pass(&smart,1,4000) && near.matched()==3 && near.alerted()==1);
            const auto both=list.matchBle(0x0D53,"",0xFD5F);assert(!std::strcmp(list.label(both),"CAM GLASSES") && list.tier(both)==recon::watchAlert);
            for(const char* name:{"Ray-Ban TEST","Oakley TEST"})assert(list.tier(list.matchBle(recon::noCompany,name))==recon::watchWarn);
            assert(list.tier(list.matchBle(0x10F9,""))==recon::watchCorroborate);
        }
        {   // Apple's away-from-its-owner message by its kind: tags and AirPods told if they stay, a phone or laptop never.
            const struct {recon::FindMy kind;const char* label;uint8_t minutes;} kinds[]={{recon::FindMy::AirTag,"AIRTAG",LOOKOUT_TRACKER_MINUTES},{recon::FindMy::Accessory,"FIND MY TAG",LOOKOUT_TRACKER_MINUTES},
                                                                                   {recon::FindMy::AirPods,"AIRPODS",LOOKOUT_TRACKER_MINUTES},{recon::FindMy::AppleDevice,"APPLE DEVICE",0}};
            lookout::DeviceTracker near;near.watch(&list);lookout::DeviceTracker::Sighting s[4];
            for(int i=0;i<4;++i) {
                const auto w=list.matchBle(0x004C,"",0,recon::bleFindMy(kinds[i].kind));
                assert(w && !std::strcmp(list.label(w),kinds[i].label) && list.alertAfterMinutes(w)==kinds[i].minutes && lookout::family::ofLabel(kinds[i].label)==lookout::family::Trackers);
                s[i]={{0x42,0,0,0,2,static_cast<uint8_t>(i)},"",true,0x004C,-70,0,recon::bleFindMy(kinds[i].kind)};
            }
            assert(near.pass(s,4,0) && near.matched()==4 && near.alerted()==0 && near.pass(s,4,10*60000) && near.alerted()==3 && near.pass(s,4,30*60000));
            const auto old=list.matchBle(0x004C,"",0,0x1219);assert(old && !std::strcmp(list.label(old),"FIND MY TAG") && !list.matchBle(0x004C,"",0,0x1202));
        }
        // Marked only: radios, drone gear, fixed cameras, a recorder; each in a family with a switch.
        for(uint16_t maker:{0x04EC,0x08AA,0x0D5B,0x0FB2}){const auto w=list.matchBle(maker,"");assert(w && list.tier(w)==(maker==0x0D5B?recon::watchCorroborate:recon::watchWarn) && lookout::family::ofLabel(list.label(w))!=lookout::family::Other);}
        for(uint16_t service:{0xFD8E,0xFE04,0xFD3A,0xFD3B,0xFC2C}){const auto w=list.matchBle(recon::noCompany,"",service);assert(w && list.tier(w)==(service==0xFD8E || service==0xFE04?recon::watchWarn:recon::watchCorroborate) && lookout::family::ofLabel(list.label(w))!=lookout::family::Other);}
        {   // Every label has its line and picture on an alert's page.
            for(std::size_t i=0;i<bleWatchShipped;++i)assert(*lookout::thingFor("",bleWatchShippedEntries[i].label).word);
            for(std::size_t i=0;i<lookout::nameWatchShipped;++i)assert(*lookout::thingFor("",lookout::nameWatchShippedEntries[i].label).word);
        }
        {   // Flock's way of asking for Wi-Fi: a block and a question mark, the fields' order beside them warns.
            std::vector<uint8_t> ask(24,0);ask[0]=0x40;ask[10]=0x14;ask[11]=0x5A;ask[12]=0xFC;ask[15]=1;
            const std::vector<uint8_t> start={0,0,1,2,0x82,0x84,12,1,0},mark={221,7,0x50,0x6F,0x9A,0x16,3,1,3},ht={45,2,0,0},vht={191,1,0},last={221,7,0,0x50,0xF2,8,0,0,0};
            auto with=[&](std::initializer_list<const std::vector<uint8_t>*> parts){auto f=ask;for(const auto* p:parts)f.insert(f.end(),p->begin(),p->end());return f;};
            auto word=[](const std::vector<uint8_t>& f){const char* w=lookout::flockProbe(f.data(),f.size());return std::string(w?w:"");};
            auto whole=with({&start,&mark,&ht,&vht,&last});
            assert(word(whole)=="LIKE FLOCK");
            for(const auto& f:{with({&start,&ht,&mark,&vht,&last}),with({&start,&mark,&ht,&vht}),with({&start,&mark,&ht,&vht,&last,&ht}),with({&start})})assert(word(f)=="MAYBE FLOCK");
            auto cut=whole;cut.pop_back();assert(word(cut)=="MAYBE FLOCK");
            auto other=whole;other[10]=0x82;other[11]=0x6B;other[12]=0xF2;assert(word(other)=="LIKE FLOCK");     // A made-up address, seen on one.
            auto noOrder=with({&start});noOrder[10]=0x82;noOrder[11]=0x6B;noOrder[12]=0xF2;assert(word(noOrder).empty());
            other[12]=0xF3;assert(word(other).empty());other=whole;other[0]=0x80;assert(word(other).empty() && !lookout::flockProbe(whole.data(),27));
            for(std::size_t i=1;i<std::size(lookout::flockLiteon);++i)assert(lookout::flockLiteon[i-1]<lookout::flockLiteon[i]);
            for(std::size_t i=1;i<std::size(lookout::flockOther);++i)assert(lookout::flockOther[i-1]<lookout::flockOther[i]);
            const recon::Watchlist names{nullptr,0,nullptr,0,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
            const auto like=names.matchName(lookout::flockAsks),maybe=names.matchName(lookout::flockMaybe);
            assert(names.tier(like)==recon::watchWarn && names.tier(maybe)==recon::watchCorroborate && !std::strcmp(names.label(like),"FLOCK WI-FI") && !std::strcmp(names.label(maybe),"FLOCK WI-FI"));
            // The air events are not names: a real network or probe merely named one does not alert here (src/air_alerts.h).
            for(const char* name:{"PWNAGOTCHI","PWNAGOTCHI_5G","EVIL TWIN","DEAUTH FLOOD","DEAUTH FLOODER"})
                assert(names.matchName(name)==0);
        }
        assert(!*label(0x004C,0) && !*label(recon::noCompany,0x180F));                                        // An ordinary phone; a battery service.
        {   // Find Hub trackers: data for service 0xFEAA beginning 0x40 or 0x41. A beacon under the same service is nothing.
            auto hub=[&](uint16_t service,uint16_t begins){
                const auto w=list.matchBle(recon::noCompany,"",service,begins);
                return w && !std::strcmp(list.label(w),"FIND HUB TAG") && list.tier(w)==recon::watchCorroborate && list.alertAfterMinutes(w)==LOOKOUT_TRACKER_MINUTES;
            };
            assert(hub(0xFEAA,recon::bleDataBegins(0x40)) && hub(0xFEAA,recon::bleDataBegins(0x41)));
            for(uint8_t beacon:{uint8_t(0x00),uint8_t(0x10),uint8_t(0x20),uint8_t(0x30),uint8_t(0x42)})assert(!list.matchBle(recon::noCompany,"",0xFEAA,recon::bleDataBegins(beacon)));
            assert(!list.matchBle(recon::noCompany,"",0xFEAA) && !list.matchBle(recon::noCompany,"",0xFE2C,recon::bleDataBegins(0x40)));   // The service only listed; the byte under another service.
            assert(lookout::family::ofLabel("FIND HUB TAG")==lookout::family::Trackers);
            using D=lookout::DeviceTracker::Sighting;
            lookout::DeviceTracker near;near.watch(&list);
            const D tag{{0x42,0,0,0,1,1},"",true,recon::noCompany,-70,0xFEAA,recon::bleDataBegins(0x40)};
            const D beacon{{0x42,0,0,0,1,2},"",true,recon::noCompany,-70,0xFEAA,recon::bleDataBegins(0x10)};
            D carried{{0x42,0,0,0,1,4},"",true,recon::noCompany,-70,0xFE2C,recon::bleDataBegins(0x40)};carried.moreServices[0]=0xFEAA;   // Data for another service first.
            const D first[]={tag,beacon,carried};
            assert(near.pass(first,3,0) && near.matched()==1 && near.alerted()==0);                 // Marked at once, told no one.
            assert(near.pass(first,3,9*60000) && near.alerted()==0);
            assert(near.pass(first,3,10*60000) && near.alerted()==1 && near.matched()==1);          // Ten minutes listed and still heard.
            {const auto lease=near.store().acquire();assert(lease->rows[0].hit && !lease->rows[1].watch && !lease->rows[2].watch);}
            // Its next address is another row with its own ten minutes: seventeen minutes in, told at twenty-seven.
            D next=tag;next.address[5]=3;
            assert(near.pass(&next,1,17*60000) && near.matched()==2 && near.alerted()==1);
            assert(near.pass(&next,1,26*60000+59000) && near.alerted()==1);
            assert(near.pass(&next,1,27*60000) && near.alerted()==2);
        }
        std::size_t alerts=0;
        for(std::size_t i=0;i<bleWatchShipped;++i) {
            const auto& entry=bleWatchShippedEntries[i];alerts+=entry.tier==recon::watchAlert;
            if(lookout::family::ofLabel(entry.label)==lookout::family::Trackers && std::strcmp(entry.label,"APPLE DEVICE"))
                assert(entry.alertAfterMinutes==LOOKOUT_TRACKER_MINUTES);
            else assert(!entry.alertAfterMinutes);
        }
        assert(alerts==39); // Motive's three, Remote ID, Flock name, Flock's battery pack by its own name, camera glasses, five of Axon's, six Flipper, eight action-camera and thirteen adult-toy signatures.
        {   // Adult toys: by name as the toy gives it, by a registered maker, or by both at once; what sits next to each is nothing.
            auto toy=[&](uint16_t company,const char* name,uint16_t data=0xFFFF){const auto w=list.matchBle(company,name,0,data);return w && !std::strcmp(list.label(w),"ADULT TOY") && list.tier(w)==recon::watchAlert;};
            for(const char* name:{"LVS-Test01","LOVE-Test","OhMiBod Test","The Handy","OHD_hw1_test","HISMITH"})assert(toy(recon::noCompany,name));
            for(const char* name:{"KEON","KEON WIFI","KEON2","Onyx2","Onyx2.1"})assert(toy(recon::noCompany,name));   // Kiiroo by name: from the start, capitals as sent.
            for(const char* name:{"Keon R2","keon","KEO","Onyx","Onyx+","ONYX2","Launc","launch","LAUNCH","Test Launch","Launch","Launchpad"})assert(!list.matchBle(recon::noCompany,name));
            for(const char* name:{"LVS","Love-Test","lvs-test","OhMi","Handy","OHD_","Hismith","SF Test"})assert(!list.matchBle(recon::noCompany,name));
            for(uint16_t maker:{0x05A5,0x0285,0x0B51})assert(toy(maker,""));
            assert(toy(0x026C,"",0xFF21) && !list.matchBle(0x026C,"",0,0xFF20) && !list.matchBle(0x026C,""));   // The borrowed number alone says nothing.
            assert(toy(0x005D,"SF Test") && !list.matchBle(0x005D,"") && !list.matchBle(0x005D,"SFTest") && !list.matchBle(0x005E,"SF Test"));   // Realtek's number is in a great many things.
            assert(lookout::family::ofLabel("ADULT TOY")==lookout::family::Toys && lookout::family::ofLabel("FLIPPER")==lookout::family::Gear);   // Each with a switch of its own.
            lookout::DeviceTracker near;near.watch(&list);
            const lookout::DeviceTracker::Sighting plain{{0x42,0,0,0,1,1},"TESTSPEAKER",true,0x005D,-60};
            assert(near.pass(&plain,1,1000) && near.matched()==0);
            const lookout::DeviceTracker::Sighting one{{0x42,0,0,0,1,2},"LVS-Test01",true,recon::noCompany,-70};
            assert(near.pass(&one,1,2000) && near.matched()==1 && near.alerted()==1);
        }
        // Action cameras: the maker numbers and services alert and are in the cameras family; the number and service next to them are nothing.
        for(uint16_t maker:{0x02F2,0x10D7})assert(!std::strcmp(label(maker,0),"ACTION CAM") && list.tier(list.matchBle(maker,"",0))==recon::watchAlert);
        assert(!std::strcmp(label(0x1A2B,0),"ACTION CAM") && list.tier(list.matchBle(0x1A2B,"",0))==recon::watchCorroborate);   // Registered to no one: marks the row.
        for(uint16_t service:{0xFEA6,0xFEA5})assert(!std::strcmp(label(recon::noCompany,service),"ACTION CAM"));
        assert(!*label(0x02F3,0) && !*label(0x10D6,0) && !*label(0x1A2C,0) && !*label(recon::noCompany,0xFEA4));
        assert(lookout::family::ofLabel("ACTION CAM")==lookout::family::Cameras && lookout::family::ofLabel("DASH CAM")==lookout::family::Cameras);
        lookout::DeviceTracker flock;
        flock.watch(&list);
        const lookout::DeviceTracker::Sighting control{{2,0,0,0,0,1},"FlocX SYNTH",true,recon::noCompany,-50};
        assert(flock.pass(&control,1,1000) && flock.matched()==0 && flock.alerted()==0);
        const lookout::DeviceTracker::Sighting positive{{2,0,0,0,0,2},"Flock SYNTH",true,recon::noCompany,-50};
        assert(flock.pass(&positive,1,2000) && flock.matched()==1 && flock.alerted()==1);
        const auto flockRule=list.matchBle(recon::noCompany,positive.name,0);
        assert(!std::strcmp(list.label(flockRule),"FLOCK NAME") && list.tier(flockRule)==recon::watchAlert);
        const uint16_t named=list.matchBle(recon::noCompany,"Axon Device",0);
        assert(named && !std::strcmp(list.label(named),"AXON GEAR") && list.tier(named)==recon::watchAlert && !list.matchBle(recon::noCompany,"Axon",0));
        // BLE serial modules mark the row only, by the HM-10's "HM" maker data or its default name;
        // the numbers either side, another name and 0xFFE0 alone are nothing.
        for(const auto w:{list.matchBle(0x4D48,"",0),list.matchBle(recon::noCompany,"HMSoft",0),list.matchBle(recon::noCompany,"HMSoft V540",0)})
            assert(w && !std::strcmp(list.label(w),"BLE SERIAL") && list.tier(w)==recon::watchCorroborate && !list.alertAfterMinutes(w));
        assert(!list.matchBle(0x4D47,"",0) && !list.matchBle(0x4D49,"",0) && !list.matchBle(recon::noCompany,"HMsoft",0) && !list.matchBle(recon::noCompany,"",0xFFE0));
        assert(lookout::family::ofLabel("BLE SERIAL")==lookout::family::Gear);
        {
            lookout::DeviceTracker serial;serial.watch(&list);
            const lookout::DeviceTracker::Sighting module{{0x02,0,0,0,3,1},"",true,0x4D48,-60};
            assert(serial.pass(&module,1,1000) && serial.matched()==1 && serial.alerted()==0);
            assert(serial.pass(&module,1,30*60000) && serial.alerted()==0);           // Still only marked half an hour on.
        }
        {   // Both of Samsung's tag services are on the list, as trackers that alert only if they stay.
            unsigned tags=0;
            for(std::size_t i=0;i<bleWatchShipped;++i) {
                const auto& e=bleWatchShippedEntries[i];
                if((e.service==0xFD5A || e.service==0xFD59) && !std::strcmp(e.label,"SMARTTAG") && e.tier==recon::watchCorroborate && e.alertAfterMinutes==LOOKOUT_TRACKER_MINUTES)++tags;
            }
            assert(tags==2);
        }
        {   // KARR's alarm and MeshCore's radios, made-up numbers: the row is marked and nothing is told.
            for(const char* name:{"QT 00000001","DR TEST0001"}){const auto w=list.matchBle(recon::noCompany,name);assert(w && !std::strcmp(list.label(w),"KARR ALARM") && list.tier(w)==recon::watchCorroborate);}
            for(const char* name:{"QT","QT ","QT Speaker","DR Test","DR 0000001","DR 000000011","QT0000001","qt 00000001","XQT 00000001"})assert(!list.matchBle(recon::noCompany,name));
            const auto mesh=list.matchBle(recon::noCompany,"MeshCore-TEST");assert(mesh && !std::strcmp(list.label(mesh),"MESHCORE") && list.tier(mesh)==recon::watchCorroborate && !list.matchBle(recon::noCompany,"MeshCore"));
            assert(lookout::family::ofLabel("KARR ALARM")==lookout::family::Vehicles && lookout::family::ofLabel("MESHCORE")==lookout::family::Gear);
        }
        assert(bleWatchShipped==91); // Motive's three among them. Flock's battery pack, three lines, is in tests/watchlist_test.py.
    }
    std::printf("tracker: %u passes published, %u lost, %u reads, 0 torn, %u replaced\n",tracker.published(),tracker.dropped(),reads.load(),tracker.replaced());
    }
    {   // The watchlist: a match is marked and numbered, once; the handheld raises one notice for it.
        static NetworkTracker tracker;
        static const recon::WatchEntry entries[]={{{0x02,0x00,0x5E},"NEVER"},{{0x0A,0x0B,0x0C},"WATCHED"}};
        static const recon::Watchlist list{entries+1,1};          // Only the second entry is on the list.
        tracker.watch(&list);
        skateboard::Input input;
        static lookout::LookoutApp* app=new lookout::LookoutApp(input,{480,320},{&tracker.store(),&tracker.pins(),nullptr,nullptr,&list});
        assert(app->valid());
        const S plain[]={heard(1,"PLAIN",-50)};
        assert(tracker.pass(plain,1,0));
        app->tick(7000);assert(!app->alertShowing());             // No match, and no mock alert either.
        S match=heard(2,"CAM",-60);match.bssid[0]=0x0A;match.bssid[1]=0x0B;match.bssid[2]=0x0C;
        const S both[]={plain[0],match};
        assert(tracker.pass(both,2,5000));
        {
            const auto lease=tracker.store().acquire();
            assert(lease->rows[0].watch==0 && lease->rows[0].hit==0 && lease->rows[1].watch==1 && lease->rows[1].hit==1 && tracker.matched()==1);
        }
        app->tick(8000);
        assert(app->alertShowing() && !std::strcmp(app->notices().front().title,"WATCHED") && app->notices().size()==1);
        // Heard again: still one match, and no second notice.
        assert(tracker.pass(both,2,10000));app->tick(12000);
        assert(tracker.matched()==1 && app->notices().size()==1);
        // Following a match notice opens the evidence for its source.
        app->perform(app->notices().front().act);
        assert(!app->alertShowing() && app->child()==lookout::LookoutApp::Alerts && app->alerts().focusKey()==tracker.store().acquire()->rows[1].id);
        // A second match is a second notice.
        S other=heard(3,"CAM 2",-70);other.bssid[0]=0x0A;other.bssid[1]=0x0B;other.bssid[2]=0x0C;
        const S three[]={plain[0],match,other};
        assert(tracker.pass(three,3,15000));app->tick(16000);
        assert(tracker.matched()==2 && app->notices().size()==1 && tracker.store().acquire()->rows[2].hit==2);
    }
    {   // Air events reach the alert list as the detector's own alerts, at their own tiers (src/air_alerts.h),
        // not through the name matcher: an actual row and tier, not a rising count.
        using K=lookout::LookoutApp;
        static WatchedAir air;
        skateboard::Input input;
        static const lookout::recon::Watchlist wl{nullptr,0,nullptr,0,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
        lookout::LookoutFeeds feeds{};feeds.watchlist=&wl;feeds.air=&air;
        static K* app=new K(input,{480,320},feeds);
        assert(app->valid());
        app->tick(500);assert(!app->alerts().findMatch(0xA1000001u));           // Nothing from the air yet.
        uint8_t pwn[36]={0};pwn[0]=0x80;
        for(int i=0;i<6;++i){pwn[4+i]=0xFF;pwn[10+i]=lookout::airalert::pwnagotchiSender[i];pwn[16+i]=uint8_t(0x02+i);}
        air.frame(pwn,sizeof pwn,-55,6,1000);app->tick(1000);
        const auto* p=app->alerts().findMatch(0xA1000001u);                     // PWNAGOTCHI: a medium.
        assert(p && p->evidence==1 && !std::strcmp(p->name,"PWNAGOTCHI") && p->channel==6);
        const uint8_t net[6]={0x0A,0,0,0,0,1};uint8_t de[36]={0};de[0]=0xC0;
        for(int i=0;i<6;++i){de[4+i]=0xFF;de[10+i]=0x02;de[16+i]=net[i];}
        for(int i=0;i<30;++i)air.frame(de,sizeof de,-44,36,2000+i*20);app->tick(3000);
        const auto* fl=app->alerts().findMatch(0xA1000003u);                    // DEAUTH FLOOD: a high, at the flooded network.
        assert(fl && fl->evidence==2 && !std::strcmp(fl->name,"DEAUTH FLOOD") && !std::memcmp(fl->address,net,6) && fl->channel==36);
        assert(!*app->alerts().airNameOf(*fl));                                  // On no list of networks yet: its address is all there is.
        const uint8_t open[6]={2,0,0,0,0,1},lock[6]={6,0,0,0,0,3};
        const lookout::airalert::Net pair[]={{"HOME",open,false},{"HOME",lock,true}};const int8_t sg[]={-40,-55};const uint8_t ch[]={1,6};
        air.networks(pair,2,sg,ch,3100);app->tick(3100);
        assert(!app->alerts().findMatch(0xA1000002u));                          // Held first (holdMs), not told.
        const uint32_t told=3100+lookout::airalert::TwinWatch::holdMs;
        air.frame(pwn,sizeof pwn,-55,6,told-100);for(int i=0;i<30;++i)air.frame(de,sizeof de,-44,36,told-900+i*20);   // The other two, still going.
        air.networks(pair,2,sg,ch,told);app->tick(told);
        const auto* tw=app->alerts().findMatch(0xA1000002u);                    // EVIL TWIN: a medium, under the open twin's address.
        assert(tw && tw->evidence==1 && !std::strcmp(tw->name,"EVIL TWIN") && !std::memcmp(tw->address,lock,6));
        assert(app->alerts().findMatch(0xA1000001u) && app->alerts().findMatch(0xA1000003u));  // The other two are still listed.
    }
    {   // Which network a flood is aimed at: its name, and its own channel where the frames were heard beside it, from the
        // list of networks. Said on to the handhelds beside a board that manages with that name and channel too.
        using K=lookout::LookoutApp;
        static lookout::airalert::Findings air;static lookout::NetworkTracker tracker;skateboard::Input input;
        static const lookout::recon::Watchlist wl{nullptr,0,nullptr,0,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
        lookout::LookoutFeeds feeds{};feeds.watchlist=&wl;feeds.air=&air;feeds.networks=&tracker.store();
        static K* app=new K(input,{480,320},feeds);
        static std::vector<skateboard::core::nodelink::Alert> on;app->onTold([](void*,const skateboard::core::nodelink::Alert& a){on.push_back(a);},nullptr);
        lookout::NetworkTracker::Sighting n{};const uint8_t net[6]={0x0A,0,0,0,0,2};std::memcpy(n.bssid,net,6);n.name="MADE UP NETWORK";n.channel=6;n.signal=-50;n.security=1;
        tracker.pass(&n,1,900);app->tick(1000);
        air.handed(net,-61,7,1500,1500);app->tick(1600);
        const auto* fl=app->alerts().findMatch(0xA1000003u);
        assert(fl && fl->channel==6 && !std::strcmp(app->alerts().airNameOf(*fl),"MADE UP NETWORK") && app->alertsTold()==1);
        assert(on.size()==1 && on[0].entry==lookout::told::DeauthFlood && on[0].channel==6 && !std::strcmp(on[0].name,"MADE UP NETWORK"));
        air.handed(net,-58,6,2500,2500);app->tick(2600);assert(app->alertsTold()==1 && on.size()==1);   // Another node, the same flood: told once.
    }
    {   // The BLE list: unnamed Apple rows under random addresses make one row per kind; a tap opens its addresses, Back closes them.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;using R=lookout::ReconApp;namespace h=lookout::handheld;
        static lookout::DeviceTracker tracker;
        skateboard::Input input;
        static K* app=new K(input,{480,320},{nullptr,nullptr,&tracker.store(),&tracker.pins(),nullptr});
        D near1{{0x42,0,0,0,7,1},"",true,0x004C,-50};near1.makerData=0x1005;
        D near2{{0x42,0,0,0,7,2},"",true,0x004C,-60};near2.makerData=0x1007;
        D near3{{0x42,0,0,0,7,3},"",true,0x004C,-70};near3.makerData=0x1005;
        D pods{{0x42,0,0,0,7,4},"",true,0x004C,-55};pods.makerData=0x0719;
        D named{{0x42,0,0,0,7,5},"KEYS",true,0x004C,-65};named.makerData=0x1005;
        const D all[]={near1,near2,near3,pods,named};
        assert(tracker.pass(all,5,0));
        app->perform(skateboard::navigateTo(h::Ble,0));app->perform(K::BleBase+0);app->tick(2000);
        assert(app->recon().page()==R::Devices && app->recon().shown()==3 && app->recon().deviceTotal()==5);
        assert(!std::strcmp(app->recon().listModel().rows[0].label,"APPLE NEARBY (3)"));        // The strongest stands for them.
        app->perform(R::OpenBase+0);
        assert(app->recon().page()==R::Devices && app->recon().shown()==3 && !std::strcmp(app->recon().frameModel().title,"APPLE NEARBY"));
        assert(!std::strcmp(app->recon().listModel().rows[0].label,"APPLE NEARBY"));
        app->perform(R::Navigate);
        assert(app->recon().page()==R::Devices && app->recon().shown()==3 && !std::strcmp(app->recon().frameModel().title,"DEVICES"));
        // A minute and more unheard: off the list, still in the table.
        const D just[]={pods};
        assert(tracker.pass(just,1,61500));app->tick(62000);
        assert(app->recon().shown()==1 && app->recon().deviceTotal()==5);
    }
    {   // BLE devices: the same tracker over device rows, shown by DEVICES in place of the mock table.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;using R=lookout::ReconApp;namespace h=lookout::handheld;
        static lookout::DeviceTracker tracker;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"WATCHED"}};
        static const recon::Watchlist list{entries,1};
        tracker.watch(&list);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{nullptr,nullptr,&tracker.store(),&tracker.pins(),&list});
        assert(app->valid());
        const D first[]={{{0x02,0,0,0,0,1},"BUDS",false,0x004C,-48},{{0x0A,0x0B,0x0C,0,0,2},"",true,recon::noCompany,-70},
                         {{0x02,0,0,0,0,3},"",true,recon::noCompany,-90}};
        assert(tracker.pass(first,3,0));
        app->perform(skateboard::navigateTo(h::Ble,0));app->perform(K::BleBase+0);app->tick(2000);
        assert(app->recon().page()==R::Devices && app->recon().shown()==3 && app->recon().deviceTotal()==3);
        // A random address is never matched, even when its first bytes are on the list.
        assert(tracker.matched()==0 && !app->alertShowing());
        {
            const auto lease=tracker.store().acquire();
            assert(lease->rows[0].company==0x004C && !lease->rows[0].random && lease->rows[1].random && lease->rows[1].company==recon::noCompany);
        }
        // Strongest first; open it, and it is found again by id after the table reorders.
        app->perform(R::OpenBase+0);
        assert(app->recon().page()==R::Device && !std::strcmp(app->recon().frameModel().title,"BUDS"));
        assert(tracker.pins().holds(1));
        const D second[]={{{0x0A,0x0B,0x0C,0,0,9},"CAM",false,recon::noCompany,-40},{{0x02,0,0,0,0,1},"",false,recon::noCompany,-52}};
        assert(tracker.pass(second,2,4000));app->tick(4000);
        assert(!std::strcmp(app->recon().frameModel().title,"BUDS"));          // The name is kept; the company too.
        assert(tracker.store().acquire()->rows[0].company==0x004C && tracker.store().acquire()->rows[0].signal==-52);
        // SIGNAL: one measured level for each table since the page opened, a gap where it was not heard.
        assert(app->recon().historySamples()==2);
        {
            const auto& m=app->recon().historyModel();
            assert(m.samples[0].present && m.samples[0].value==-48 && m.samples[1].present && m.samples[1].value==-52 && !m.samples[2].present);
        }
        const D without[]={{{0x02,0,0,0,0,3},"",true,recon::noCompany,-88}};
        assert(tracker.pass(without,1,6000));app->tick(6000);
        assert(app->recon().historySamples()==3 && !app->recon().historyModel().samples[2].present);
        for(uint32_t i=0;i<40;++i){assert(tracker.pass(second,2,8000+i*2000));app->tick(8000+i*2000);}
        assert(app->recon().historySamples()==R::historyLength && app->recon().historyModel().samples[R::historyLength-1].value==-52);
        // The public address on the list is matched, and the notice opens DEVICES.
        // (The bar has cleared itself by now, eighty seconds on; what it offered is still what is asked for.)
        assert(tracker.matched()==1 && app->notices().posted()==1 && !app->alertShowing());
        app->perform(skateboard::navigateTo(h::Ble,h::target::bleDevices));
        // Of the four in the table, the two not heard for over a minute are left off the list.
        assert(app->recon().page()==R::Devices && app->recon().shown()==2 && app->recon().deviceTotal()==4 && !tracker.pins().holds(1));
        // BLE entries: by maker number, by how the name begins, and by both together. They reach
        // random addresses, and a name that arrives in a later advertisement is tried then.
        static const recon::BleWatchEntry bleEntries[]={{0x0123,"","BY MAKER"},{recon::noCompany,"Tag-","BY NAME"},{0x0456,"Cam","BOTH"},{recon::noCompany,"","NOTHING"}};
        static const recon::Watchlist withBle{entries,1,bleEntries,4};
        static lookout::DeviceTracker second2;second2.watch(&withBle);
        const D mixed[]={{{0x02,0,0,0,1,1},"",true,0x0123,-50},{{0x02,0,0,0,1,2},"",true,recon::noCompany,-51},
                         {{0x02,0,0,0,1,3},"Camera",true,0x0999,-52},{{0x02,0,0,0,1,4},"Camera",true,0x0456,-53},
                         {{0x0A,0x0B,0x0C,0,1,5},"",false,0x0123,-54},{{0x02,0,0,0,1,6},"tag-9",true,recon::noCompany,-55}};
        assert(second2.pass(mixed,6,0));
        {
            const auto lease=second2.store().acquire();const auto& r=lease->rows;
            assert(r[0].watch==2 && !std::strcmp(withBle.label(r[0].watch),"BY MAKER"));
            assert(r[1].watch==0 && r[2].watch==0);                                    // No maker and no name; the wrong maker for BOTH.
            assert(r[3].watch==4 && !std::strcmp(withBle.label(r[3].watch),"BOTH"));
            assert(r[4].watch==1 && !std::strcmp(withBle.label(r[4].watch),"WATCHED")); // A public address: its maker comes first.
            assert(r[5].watch==0 && second2.matched()==3);                             // The name is matched as written, capitals and all.
        }
        const D later[]={{{0x02,0,0,0,1,2},"Tag-77",true,recon::noCompany,-51}};
        assert(second2.pass(later,1,3000));
        assert(second2.store().acquire()->rows[1].watch==3 && second2.matched()==4 && !std::strcmp(withBle.label(3),"BY NAME") && !*withBle.label(9));
        // The filter counts against the live table.
        app->perform(skateboard::exitAction);app->perform(K::BleBase+1);app->tick(6000);
        assert(app->recon().page()==R::BleFilter && app->recon().deviceTotal()==4);
    }
    {   // Longer blocks and tiers: the longest fitting entry wins; a corroborating match marks the row but raises nothing.
        static const recon::WatchEntry entries[]={{{0x70,0xB3,0xD5},"WHOLE",24,recon::watchCorroborate},
                                                  {{0x70,0xB3,0xD5,0x1C,0x50},"PART 36",36,recon::watchAlert},
                                                  {{0x38,0x73,0xEA,0x00},"PART 28",28,recon::watchAlert}};
        static const recon::Watchlist list{entries,3};
        auto at=[](std::initializer_list<uint8_t> a){S s=heard(0,"",-50);std::copy(a.begin(),a.end(),s.bssid);return s;};
        assert(list.match(at({0x70,0xB3,0xD5,0x1C,0x5F,0x01}).bssid)==2);      // Inside the 36-bit part: it wins over the whole block.
        assert(list.match(at({0x70,0xB3,0xD5,0x1C,0x60,0x01}).bssid)==1);      // Just outside it: only the whole block fits.
        assert(list.match(at({0x38,0x73,0xEA,0x0F,0xFF,0xFF}).bssid)==3 && list.match(at({0x38,0x73,0xEA,0x10,0,0}).bssid)==0);
        assert(list.tier(1)==recon::watchCorroborate && list.tier(2)==recon::watchAlert && list.tier(0)==recon::watchCorroborate);
        static NetworkTracker tracker;tracker.watch(&list);
        skateboard::Input input;
        static lookout::LookoutApp* app=new lookout::LookoutApp(input,{480,320},{&tracker.store(),&tracker.pins(),nullptr,nullptr,&list});
        const S dual[]={at({0x70,0xB3,0xD5,0x99,0,1})};
        assert(tracker.pass(dual,1,0));app->tick(2000);
        assert(tracker.matched()==1 && tracker.alerted()==0 && !app->alertShowing());
        assert(tracker.store().acquire()->rows[0].watch==1 && tracker.store().acquire()->rows[0].hit==0);
        const S both[]={dual[0],at({0x70,0xB3,0xD5,0x1C,0x51,2})};
        assert(tracker.pass(both,2,3000));app->tick(4000);
        assert(tracker.matched()==2 && tracker.alerted()==1 && app->alertShowing() && !std::strcmp(app->notices().front().title,"PART 36"));
    }
    {   // Network-name entries: tried when the address names nothing, capitals or not, and again when a hidden name turns up.
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"BY MAKER"}};
        static const recon::NameWatchEntry names[]={{"Cam-","BY NAME",recon::watchCorroborate},{"","NOTHING"}};
        static const recon::Watchlist list{entries,1,nullptr,0,names,2};
        static NetworkTracker tracker;tracker.watch(&list);
        static std::vector<uint32_t> told;                                           // Each row is told of once, as it is marked.
        tracker.onMarked([](void*,const recon::NetworkRow& r,uint16_t which){told.push_back(r.id*10+which);},nullptr);
        S both=heard(1,"cam-1",-50);both.bssid[0]=0x0A;both.bssid[1]=0x0B;both.bssid[2]=0x0C;
        const S pass1[]={heard(2,"CAM-77",-51),heard(3,"Camera",-52),heard(4,"",-53),both};
        assert(tracker.pass(pass1,4,0));
        {
            const auto lease=tracker.store().acquire();const auto& r=lease->rows;
            assert(r[0].watch==2 && !std::strcmp(list.label(2),"BY NAME") && list.tier(2)==recon::watchCorroborate && r[0].hit==0);
            assert(r[1].watch==0 && r[2].watch==0 && r[3].watch==1 && r[3].hit==1);     // The maker comes first.
        }
        const S pass2[]={heard(4,"cam-late",-53)};
        assert(tracker.pass(pass2,1,2000));
        assert(tracker.pass(pass1,4,3000) && (told==std::vector<uint32_t>{12,41,32}));
        assert(tracker.store().acquire()->rows[2].watch==2 && tracker.matched()==3 && tracker.alerted()==1);
    }
    {   // A replacement node cannot stand in for an original node in Home health.
        lookout::NodeHealth health;
        const uint32_t ab[]={1,2},bc[]={2,3},abc[]={1,2,3};
        health.seen(1);health.seen(2);assert(!health.missing(ab,2));
        health.seen(3);assert(health.missing(bc,2));assert(!health.missing(abc,3));
        // Twelve nodes are all held; only past its whole capacity does it say one is missing.
        {
            lookout::NodeHealth many;uint32_t twelve[12];
            for(uint32_t i=0;i<12;++i){twelve[i]=100+i;many.seen(100+i);}
            assert(!many.missing(twelve,12) && many.missing(twelve,11));
        }
        uint32_t all[lookout::NodeHealth::capacity+1];
        for(uint32_t i=0;i<=lookout::NodeHealth::capacity;++i){all[i]=i+1;health.seen(i+1);}
        assert(health.missing(all,lookout::NodeHealth::capacity+1));
        health.accept(bc,2);assert(!health.missing(bc,2));
        const uint32_t onlyC[]={3};assert(health.missing(onlyC,1));
        health.accept(onlyC,1);assert(!health.missing(onlyC,1));
        health.reset();assert(!health.missing(nullptr,0));
    }
    {   // Hello liveness does not attest scanning; only build 4+ sweep progress does.
        using P=lookout::NodeScanProgress;using S=lookout::NodeScanState;
        P progress;assert(progress.state(0)==S::Unknown);
        progress.observe(3,99,37,110,100);progress.observe(3,100,37,110,200);
        assert(progress.state(200)==S::Unknown);
        progress.observe(4,100,37,110,1000);assert(progress.state(1000)==S::Starting);
        const auto timeout=P::timeoutMs(37,110);assert(timeout==92140);
        progress.observe(4,100,37,110,1000+timeout-1); // Heartbeats cannot renew progress.
        assert(progress.state(1000+timeout-1)==S::Starting);
        assert(progress.state(1000+timeout)==S::Stalled);
        progress.observe(4,101,37,110,1000+timeout+1);assert(progress.state(1000+timeout+1)==S::Healthy);
        assert(progress.state(1000+2*timeout+1)==S::Stalled);
        progress.observe(4,102,37,110,200000,true);assert(progress.state(200000)==S::Starting);
        progress.observe(4,103,37,110,200100);assert(progress.state(200100)==S::Healthy);
        progress.observe(4,103,19,110,200200);assert(progress.state(200200)==S::Starting);
        progress.observe(4,104,19,110,200300);assert(progress.state(200300)==S::Healthy);
        progress.observe(4,104,19,110,200400,false,123);assert(progress.state(200400)==S::Starting); // New same-size assignment.
        progress.observe(4,1,19,110,200500,false,123);assert(progress.state(200500)==S::Starting);
        progress.reset();progress.observe(4,UINT32_MAX,19,110,UINT32_MAX-100);
        progress.observe(4,0,19,110,100);assert(progress.state(100)==S::Healthy); // Both clocks wrap.
        assert(progress.state(100+P::timeoutMs(19,110))==S::Stalled);
        progress.observe(4,1,0,110,200);assert(progress.state(200)==S::Unknown);
        assert(P::combine(S::Healthy,S::Unknown)==S::Unknown);
        assert(P::combine(S::Starting,S::Healthy)==S::Starting);
        assert(P::combine(S::Unknown,S::Stalled)==S::Stalled);
    }
    {   // Node scan state is independent of identity loss, in both orientations.
        using K=lookout::LookoutApp;using S=lookout::NodeScanState;using C=lookout::ConnectionsApp;
        const recon::BleWatchEntry entry{recon::noCompany,"","TEST HIGH",recon::watchAlert,0xFFFA};
        const recon::Watchlist watch{nullptr,0,&entry,1};
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            lookout::DeviceTracker tracker;tracker.watch(&watch);
            skateboard::Input input;K app(input,size,{nullptr,nullptr,&tracker.store(),&tracker.pins(),&watch});
            auto rendered=[&](const char* wanted,int expectedScale) {
                struct Ink : skateboard::Painter {
                    const char* wanted;int expectedScale;bool seen=false;
                    Ink(const char* w,int scale):wanted(w),expectedScale(scale){}
                    void fill(skateboard::Rect,uint16_t) override{}
                    void text(skateboard::Rect r,const char* s,uint16_t,int scale=1) override {
                        if(!seen && s && !std::strcmp(s,wanted)){seen=true;assert(scale==expectedScale);assert(int(std::strlen(s))*6*scale<=r.w && 7*scale<=r.h);}
                    }
                } ink(wanted,expectedScale);
                app.paint(ink,size,app.theme());assert(ink.seen);
            };
            K::Power p;p.wifiPasses=p.blePasses=1;p.nodesOn=true;p.nodes=2;
            app.power(p,1000);app.tick(1000);
            assert(!std::strcmp(app.overviewModel().state,"UNKNOWN"));rendered("UNKNOWN",app.theme().textScale+1);
            assert(app.overviewModel().role==skateboard::Role::Muted && app.overviewModel().glyph==skateboard::Glyph::None);
            p.nodeScan=S::Starting;app.power(p,1001);app.tick(1001);
            assert(!std::strcmp(app.overviewModel().state,"STARTING") && app.overviewModel().glyph==skateboard::Glyph::None);rendered("STARTING",app.theme().textScale+1);
            p.nodeScan=S::Healthy;app.power(p,1002);app.tick(1002);
            assert(!std::strcmp(app.overviewModel().state,"CLEAR"));
            p.nodeScan=S::Unknown;app.power(p,1003);assert(app.tick(1003));
            p.nodeScan=S::Stalled;app.power(p,1004);assert(app.tick(1004));
            assert(!std::strcmp(app.overviewModel().state,"CHECK SCAN") && !std::strcmp(app.overviewModel().tiles[0].value,"STALLED"));rendered("STALLED",app.theme().textScale);
            app.perform(K::OpenNodes);app.perform(C::ToggleNodes); // Enable requested setting too.
            assert(app.settings().nodes() && !app.connections().model().accept);
            assert(!std::strcmp(app.connections().model().rows[0].state,"2 LIVE / STALLED"));
            for(const auto state:{S::Unknown,S::Starting,S::Healthy,S::Stalled}) {
                p.nodes=4;p.nodeScan=state;app.power(p,1004);app.tick(1004);
                rendered(app.connections().model().rows[0].state,app.theme().textScale);
            }
            p.nodes=2;
            const auto accepts=app.acceptNodesRequests();app.perform(C::AcceptLoss);assert(app.acceptNodesRequests()==accepts);
            p.nodeScan=S::Unknown;app.power(p,1004);app.tick(1004);
            assert(!std::strcmp(app.connections().model().rows[0].state,"2 LIVE / UNKNOWN") && app.connections().model().rows[0].role==skateboard::Role::Muted);
            p.nodeScan=S::Starting;app.power(p,1005);app.tick(1005);
            assert(!std::strcmp(app.connections().model().rows[0].state,"2 LIVE / STARTING") && app.connections().model().rows[0].role==skateboard::Role::Muted);
            p.nodeScan=S::Stalled;p.nodesMissing=true;p.nodes=1;app.power(p,1006);app.tick(1006);
            assert(app.connections().model().accept==C::AcceptLoss);app.perform(C::AcceptLoss);
            assert(app.acceptNodesRequests()==accepts+1);
            p.nodesMissing=false;app.power(p,1007);app.tick(1007);app.perform(K::BarHome);
            assert(!std::strcmp(app.overviewModel().state,"CHECK SCAN")); // Acceptance never clears scan stall.
            p.nodeScan=S::Healthy;app.power(p,1008);app.tick(1008);
            assert(!std::strcmp(app.overviewModel().state,"CLEAR"));
            p.nodesOn=false;p.nodeScan=S::Stalled;app.power(p,1009);app.tick(1009);
            assert(!std::strcmp(app.overviewModel().state,"CLEAR")); // Disabled nodes are irrelevant.
            const lookout::DeviceTracker::Sighting high{{0x02,0,0,0,12,1},"",true,recon::noCompany,-55,0xFFFA};
            assert(tracker.pass(&high,1,1010));p.nodesOn=true;app.power(p,1010);app.tick(1010);
            assert(!std::strcmp(app.overviewModel().state,"TEST HIGH") && app.overviewModel().role==skateboard::Role::Danger);
            assert(!std::strcmp(app.overviewModel().tiles[0].value,"STALLED")); // Active alerts remain visible.
        }
    }
    {   // Follow a fault on glass-sized targets; an old successful pass must not mask it in Checks.
        using K=lookout::LookoutApp;
        using namespace skateboard;
        const recon::Watchlist watch{};
        for(const Size size:{Size{320,480},Size{480,320}}) {
            Input input;K app(input,size,{nullptr,nullptr,nullptr,nullptr,&watch});
            const auto tap=[&](Action wanted) {
                const auto hits=app.hits(size);
                for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x) {
                    if(hits.at({x,y})!=wanted)continue;
                    const auto gen=input.generation();
                    assert(!app.dispatch({PointerPhase::Down,{x,y},gen},true));
                    const auto action=app.dispatch({PointerPhase::Up,{x,y},gen},true);
                    assert(action==wanted);app.perform(action);return;
                }
                assert(false);
            };
            const auto shows=[&](const char* label) {
                struct Labels : Painter {
                    const char* label;bool found=false;
                    explicit Labels(const char* s):label(s){}
                    void fill(Rect,uint16_t) override{}
                    void text(Rect,const char* s,uint16_t,int) override {if(s && !std::strcmp(label,s))found=true;}
                } ink(label);
                app.paint(ink,size,app.theme());return ink.found;
            };
            K::Power power{};power.wifiPasses=1;app.power(power,1000);app.tick(1000);
            assert(app.overviewModel().action==K::OpenChecks);
            tap(K::OpenChecks);assert(app.status().page()==lookout::StatusApp::Diagnostics);
            assert(shows("STARTING") && shows("1 PASS"));
            power.blePasses=3;power.bleFailed=true;app.power(power,2000);app.tick(2000);
            assert(shows("FAILED"));
            power.bleFailed=false;power.blePasses=4;app.power(power,46001);app.tick(46001);
            assert(shows("STALLED") && shows("4 PASSES"));
            ++power.wifiPasses;app.power(power,47000);app.tick(47000);
            assert(shows("2 PASSES") && !shows("STALLED"));
            tap(exitAction);assert(app.child()==K::None && app.page()==K::Home);
            power.nodesOn=true;app.power(power,47000);app.tick(47000);
            assert(app.overviewModel().action==K::OpenNodes);
            const auto revision=app.settings().revision();
            tap(K::OpenNodes);
            assert(app.child()==K::Connections && shows("NODES") && app.connections().model().rows[0].focused);
            tap(exitAction);assert(app.child()==K::None && app.page()==K::Home);
            assert(app.settings().revision()==revision);
        }
    }
    {   // STATUS says how the Wi-Fi scan runs, how the nodes are and when a pass last ended; NODES
        // on with nobody reporting is warned of once, after a node has had time to arrive.
        using K=lookout::LookoutApp;using S=lookout::NodeScanState;
        static const recon::WatchEntry entries[]={{{0x02,0x00,0x01},"BENCH"}};
        static const recon::Watchlist list{entries,1};
        for(const skateboard::Size size: {skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;
            auto* app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            auto card=[&](const char* label)->std::string {
                const auto& m=app->status().cardsModel();
                for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.cards[i].label,label))return m.cards[i].value;
                return "(no card)";
            };
            auto fits=[&]{                                    // No card is cut short, at the smallest text.
                const auto& m=app->status().cardsModel();
                assert(m.count==8 && app->status().check());
                for(std::size_t i=0;i<m.count;++i) {
                    const auto r=app->status().cards().cardBounds(app->status().contentSize(),i);
                    assert(int(std::strlen(m.cards[i].value))*6<=r.w-6 && int(std::strlen(m.cards[i].label))*6<=r.w-6);
                }
            };
            auto told=[&](const char* title,const char* message) {
                return app->alertShowing() && !std::strcmp(app->notices().front().title,title) && !std::strcmp(app->notices().front().message,message);
            };
            K::Power p{};p.wifiPasses=p.blePasses=1;
            app->power(p,1000);app->tick(1000);
            assert(card("WIFI SCAN")=="SWEEPING" && card("NODES")=="OFF" && card("LAST PASS")=="NONE YET");fits();
            app->wifiPass(1000,0);app->tick(5000);
            assert(card("LAST PASS")=="4 S AGO" && card("WIFI SCAN")=="SWEEPING");
            app->tick(200000);assert(card("LAST PASS")=="3 MIN AGO");fits();
            // NODES on: this board stays on one channel. Nobody reporting is shown at once and told after the wait.
            p.nodesOn=true;app->power(p,200000);app->wifiPass(200000,1);app->tick(200000);
            assert(card("WIFI SCAN")=="FIXED CH 1" && card("NODES")=="NONE LIVE" && card("LAST PASS")=="0 S AGO");fits();
            assert(!std::strcmp(app->status().frameModel().status[0].text,"NO LIVE NODES") && !app->alertShowing());
            app->power(p,200000+K::noNodesWarnMs-1);assert(!app->alertShowing());
            app->power(p,200000+K::noNodesWarnMs);assert(told("NO NODES","WIFI CH 1 ONLY"));
            assert(app->notices().front().role==skateboard::Role::Warning && app->notices().front().act==K::OpenNodes);
            app->perform(app->notices().front().act);assert(app->child()==K::Connections && !app->alertShowing());
            app->perform(skateboard::exitAction);
            app->power(p,400000);assert(!app->alertShowing());                              // Once.
            for(const auto& [state,word]:{std::pair<S,const char*>{S::Healthy,"2 SCANNING"},{S::Starting,"2 STARTING"},{S::Stalled,"2 STALLED"},{S::Unknown,"2 LIVE"}}) {
                p.nodes=2;p.nodeScan=state;app->power(p,400000);
                assert(card("NODES")==word && !std::strcmp(app->status().frameModel().status[0].text?app->status().frameModel().status[0].text:"",""));fits();
            }
            assert(told("NODE","JOINED"));
            p.nodes=3;app->power(p,400000); // The fleet is arriving in a burst.
            const auto route=app->route();
            const auto r=skateboard::bannerBounds(size);
            const skateboard::Point tap{r.x+r.w/2,r.y+r.h/2};
            assert(app->priority(tap));
            const auto generation=input.generation();
            std::vector<uint16_t> strip(size.width*32);
            skateboard::Runtime runtime(*app,size,strip.data(),strip.size(),32);
            assert(runtime.start() && !runtime.inputReady());
            runtime.pointer({skateboard::PointerPhase::Down,tap,generation});
            assert(runtime.lastApplied()==K::DismissNodeJoins && !app->bannerShown() && app->route()==route);
            // A new notice during the same press survives a move, hold and late cancel.
            p.bridge=2;app->power(p,400100);assert(told("PHONE","CONNECTED"));
            runtime.pointer({skateboard::PointerPhase::Move,tap,input.generation()});
            assert(!app->held(2000,tap));
            runtime.pointer({skateboard::PointerPhase::Cancel,tap,input.generation()});
            assert(runtime.appliedCount()==1 && told("PHONE","CONNECTED") && app->route()==route);
            app->perform(K::DismissAlert);
            p.nodes=1;p.nodesMissing=true;app->power(p,400000);assert(card("NODES")=="1 LIVE, LOST");fits();
            app->perform(K::DismissAlert);
            // All gone: the loss is told as before, and the standing warning again after the wait.
            p.nodes=0;app->power(p,400000);assert(told("NODE","ALL LOST") && app->notices().front().act==K::OpenNodes);app->perform(K::DismissAlert);
            app->power(p,400000+K::noNodesWarnMs);assert(told("NO NODES","WIFI CH 1 ONLY"));app->perform(K::DismissAlert);
            // The switch on but the scan still sweeping (the node link did not come up): no claim of one channel.
            p.nodesOn=false;app->power(p,500000);app->wifiPass(500000,0);
            p.nodesOn=true;app->power(p,500000);app->power(p,500000+K::noNodesWarnMs);
            assert(told("NO NODES","NONE REPORTING") && card("WIFI SCAN")=="SWEEPING");
            p.nodesOn=false;app->power(p,600000);assert(card("NODES")=="OFF" && app->status().cardsModel().count==8);
            delete app;
        }
    }
    {   // A board with no Wi-Fi scan of its own and no node held (Power::wifiNone, which no handheld sets): that is
        // told as NO NODES, on STATUS and on Home's tile, and is no fault. Failed and stalled are for a board that
        // holds nodes whose word has stopped.
        using K=lookout::LookoutApp;using R=skateboard::Role;
        static const recon::WatchEntry entries[]={{{0x02,0x00,0x01},"BENCH"}};
        static const recon::Watchlist list{entries,1};
        for(const skateboard::Size size: {skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}}) {
            skateboard::Input input;
            auto* app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            const auto shows=[&](const char* label) {
                struct Labels : skateboard::Painter {
                    const char* label;bool found=false;
                    explicit Labels(const char* s):label(s){}
                    void fill(skateboard::Rect,uint16_t) override{}
                    void text(skateboard::Rect,const char* s,uint16_t,int) override {if(s && !std::strcmp(label,s))found=true;}
                } ink(label);
                app->paint(ink,size,app->theme());return ink.found;
            };
            const auto home=[&](const char* state,const char* label,const char* value) {
                const auto& m=app->overviewModel();
                // The tile's words fit it at the scale Home is painted at, which on 800x480 is larger than the theme's.
                if(!std::strcmp(m.tiles[0].value,"NO NODES"))assert(int(std::strlen(m.tiles[0].value))*6*app->homeScale()<=skateboard::OverviewScreen(m).layout(skateboard::navBarContent(size),app->homeScale()).tile[0].w-skateboard::chrome(skateboard::navBarContent(size)).gap);
                return !std::strcmp(m.state,state) && !std::strcmp(m.tiles[0].label,label) && !std::strcmp(m.tiles[0].value,value);
            };
            // NODES off, Bluetooth heard by its own radio: clear, and the tile says why there is no Wi-Fi, long after the minute.
            K::Power p{};p.wifiNone=true;p.blePasses=1;app->power(p,1000);app->tick(1000);
            assert(home("CLEAR","WIFI","NO NODES") && app->overviewModel().tiles[0].role==R::Muted && app->overviewModel().tiles[0].action==K::OpenNodes);
            for(uint32_t at=20000;at<=300000;at+=20000){++p.blePasses;app->power(p,at);app->tick(at);assert(home("CLEAR","WIFI","NO NODES"));}
            // NODES on and none held: the nodes' own word for it, as on a handheld, and not Wi-Fi's.
            p.nodesOn=true;app->power(p,300000);app->tick(300000);
            assert(home("CHECK SCAN","NODES","WAIT") && !std::strcmp(app->overviewModel().detail,"NODES"));
            assert(app->overviewModel().role==R::Warning && app->overviewModel().tiles[0].role==R::Warning && app->overviewModel().tiles[0].action==K::OpenNodes);
            // The same with a handheld heard, which the board counts among those reporting: still no radio node,
            // and still the nodes' wait as a warning, not a muted UNKNOWN.
            p.nodes=1;++p.blePasses;app->power(p,300500);app->tick(300500);
            assert(home("CHECK SCAN","NODES","WAIT") && !std::strcmp(app->overviewModel().detail,"NODES"));
            assert(app->overviewModel().role==R::Warning && app->overviewModel().tiles[0].role==R::Warning && app->overviewModel().tiles[0].action==K::OpenNodes);
            p.nodeScan=lookout::NodeScanState::Starting;app->power(p,300600);app->tick(300600);     // Whatever is judged of sweeps nobody makes.
            assert(home("CHECK SCAN","NODES","WAIT") && app->overviewModel().role==R::Warning);
            // Nodes held and silent: starting, then failed by the feed's word, a fault of Wi-Fi's again.
            p.wifiNone=false;p.nodes=2;p.nodeScan=lookout::NodeScanState::Healthy;app->power(p,301000);app->tick(301000);
            assert(home("STARTING","WIFI","WAIT"));
            p.wifiFailed=true;++p.blePasses;app->power(p,362000);app->tick(362000);
            assert(home("CHECK SCAN","WIFI","LOST"));
            // They speak, and it is healthy; their word stops and it is stalled after the handheld's 45 s.
            p.wifiFailed=false;p.wifiPasses=1;++p.blePasses;app->power(p,363000);app->tick(363000);
            assert(home("CLEAR","NODES","2"));
            ++p.blePasses;app->power(p,400000);app->tick(408001);
            assert(home("CHECK SCAN","WIFI","LOST"));
            // Taken by another board: none held, no fault of Wi-Fi's, though its last word is long past.
            p.nodes=0;p.wifiNone=true;p.nodesOn=false;++p.blePasses;app->power(p,409000);app->tick(409000);
            assert(home("CLEAR","WIFI","NO NODES"));
            // Held again after a long while: the stall's time to speak before anything is called stalled.
            p.nodesOn=true;p.nodes=1;p.wifiNone=false;++p.blePasses;app->power(p,900000);app->tick(900000);
            assert(home("CLEAR","NODES","1"));
            ++p.blePasses;app->power(p,940000);app->tick(945000);assert(home("CLEAR","NODES","1"));
            ++p.blePasses;app->power(p,945000);app->tick(945001);assert(home("CHECK SCAN","WIFI","LOST"));
            // Word of a scan still arriving with no node counted (a handheld's, say) is a scan: its passes are shown.
            p.nodes=0;p.nodesOn=false;p.wifiNone=true;++p.wifiPasses;++p.blePasses;app->power(p,946000);app->tick(946000);
            assert(home("CLEAR","SCAN","OK"));
            // Its own scan, while it holds no node: not a fault with NODES on or off, a handheld beside it or none,
            // and the tile says the one band it has. A node it had and lost is still a fault.
            p={};p.wifiOwn=true;p.nodesOn=true;p.wifiPasses=50;p.blePasses=50;app->power(p,950000);app->tick(950000);
            assert(home("CLEAR","WIFI","2.4 ONLY") && app->overviewModel().tiles[0].role==R::Success && app->overviewModel().tiles[0].action==K::OpenNodes);
            p.nodes=1;++p.wifiPasses;++p.blePasses;app->power(p,951000);app->tick(951000);assert(home("CLEAR","WIFI","2.4 ONLY"));
            p.nodesOn=false;app->power(p,952000);app->tick(952000);assert(home("CLEAR","WIFI","2.4 ONLY"));
            // A node that listens for Bluetooth alone is held beside the board's own scan: that it has stopped is said.
            p.nodesOn=true;p.nodeScan=lookout::NodeScanState::Stalled;app->power(p,952500);app->tick(952500);assert(home("CHECK SCAN","NODES","STALLED"));
            p.nodeScan=lookout::NodeScanState::Healthy;p.nodesMissing=true;app->power(p,953000);app->tick(953000);assert(home("CHECK SCAN","NODES","LOST"));
            p.nodesMissing=false;app->power(p,954000);app->tick(954000);assert(home("CLEAR","WIFI","2.4 ONLY"));
            p.wifiOwn=false;p.nodes=2;p.nodeScan=lookout::NodeScanState::Healthy;app->power(p,955000);app->tick(955000);assert(home("CLEAR","NODES","2"));
            delete app;
            // STATUS, the same cases.
            app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            p={};p.wifiNone=true;app->power(p,1000);app->tick(1000);
            app->perform(K::OpenChecks);assert(app->status().page()==lookout::StatusApp::Diagnostics);
            assert(shows("NO NODES") && shows("STARTING") && !shows("FAILED"));
            p.blePasses=1;app->power(p,200000);app->tick(200000);
            assert(shows("NO NODES") && shows("1 PASS") && !shows("FAILED") && !shows("STALLED") && !shows("STARTING"));
            p.wifiNone=false;p.nodesOn=true;p.nodes=1;++p.blePasses;app->power(p,201000);app->tick(201000);
            assert(shows("STARTING") && !shows("NO NODES"));
            p.wifiFailed=true;app->power(p,262000);app->tick(262000);assert(shows("FAILED"));
            p.wifiFailed=false;p.wifiPasses=1;++p.blePasses;app->power(p,263000);app->tick(263000);assert(shows("1 PASS") && !shows("FAILED"));
            ++p.blePasses;app->power(p,309000);app->tick(309000);assert(shows("STALLED"));
            p.wifiNone=true;p.nodes=0;++p.blePasses;app->power(p,310000);app->tick(310000);assert(shows("NO NODES") && !shows("STALLED"));
            delete app;
            // A node that comes and goes faster than the stall's 45 s, its word stopped: the clock is not begun
            // again each time it is held, and it is told as stalled 45 s after its last word.
            app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            p={};p.nodesOn=true;p.nodes=1;p.nodeScan=lookout::NodeScanState::Healthy;p.wifiPasses=1;p.blePasses=1;app->power(p,1000);app->tick(1000);
            assert(home("CLEAR","NODES","1"));
            for(uint32_t at=11000;at<46000;at+=20000) {
                p.nodes=0;p.wifiNone=true;++p.blePasses;app->power(p,at);app->tick(at);
                p.nodes=1;p.wifiNone=false;++p.blePasses;app->power(p,at+10000);app->tick(at+10000);
                assert(home("CLEAR","NODES","1"));
            }
            ++p.blePasses;app->power(p,46000);app->tick(46000);assert(home("CLEAR","NODES","1"));
            ++p.blePasses;app->power(p,46001);app->tick(46001);assert(home("CHECK SCAN","WIFI","LOST"));
            app->perform(K::OpenChecks);assert(shows("STALLED"));
            delete app;
            // A handheld with NODES on, one node reporting and its sweeps not yet judged: muted UNKNOWN, as before.
            app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            p={};p.nodesOn=true;p.nodes=1;p.wifiPasses=1;p.blePasses=1;app->power(p,1000);app->tick(1000);
            assert(home("UNKNOWN","NODES","UNKNOWN") && app->overviewModel().role==R::Muted);
            delete app;
            // A handheld, which never sets it: as before, failed is failed and a scan with no pass is starting.
            app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            p={};p.blePasses=1;app->power(p,1000);app->tick(1000);
            assert(home("STARTING","WIFI","WAIT"));
            p.wifiFailed=true;++p.blePasses;app->power(p,62000);app->tick(62000);assert(home("CHECK SCAN","WIFI","LOST"));
            app->perform(K::OpenChecks);assert(shows("FAILED") && !shows("NO NODES"));
            delete app;
        }
    }
    {   // CLEAR needs independent live radios, and all observed nodes while enabled.
        using K=lookout::LookoutApp;
        static const recon::WatchEntry entries[]={{{0x02,0x00,0x01},"BENCH"}};
        static const recon::Watchlist list{entries,1};
        for(const skateboard::Size size: {skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;
            auto* app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            K::Power p{};
            auto clear=[&]{return !std::strcmp(app->overviewModel().state,"CLEAR");};
            auto fit=[&]{
                const auto& m=app->overviewModel();
                skateboard::OverviewScreen screen(m);
                const auto area=skateboard::navBarContent(size);
                const int scale=app->theme().textScale;
                const auto l=screen.layout(area,scale);
                assert(int(std::strlen(m.state))*6*(scale+1)<=l.state.w);
                assert(int(std::strlen(m.detail))*6*scale<=l.detail.w);
                assert(int(std::strlen(m.tiles[0].value))*6*scale<=l.tile[0].w-skateboard::chrome(area).gap);
            };
            app->tick(2000);assert(!clear());fit();
            assert(!std::strcmp(app->overviewModel().state,"STARTING") && app->overviewModel().role==skateboard::Role::Muted);
            p.wifiFailed=true;app->power(p,2000);app->tick(2000);
            assert(!std::strcmp(app->overviewModel().state,"CHECK SCAN") && app->overviewModel().role==skateboard::Role::Warning);
            p.wifiFailed=false;app->power(p,2000);app->tick(2000);
            p.wifiPasses=1;app->power(p);assert(app->tick(2001) && !clear());
            assert(!std::strcmp(app->overviewModel().detail,"BLE"));fit();
            assert(!std::strcmp(app->overviewModel().state,"STARTING") && app->overviewModel().role==skateboard::Role::Muted);
            p.blePasses=1;app->power(p);assert(app->tick(2002) && clear());
            // Exactly the existing 45-second boundary remains healthy.
            app->tick(47000);assert(clear());
            p.wifiPasses=2;app->power(p);app->tick(47002);assert(!clear());
            assert(!std::strcmp(app->overviewModel().detail,"BLE"));fit();
            p.blePasses=2;app->power(p);assert(app->tick(47003) && clear());
            app->tick(92004);assert(!clear());
            p.blePasses=3;app->power(p);app->tick(92005);assert(!clear());
            assert(!std::strcmp(app->overviewModel().detail,"WIFI"));fit();
            p.wifiPasses=3;app->power(p);app->tick(92006);assert(clear());
            p.nodesOn=true;app->power(p);app->tick(92007);assert(!clear());fit();
            p.nodes=2;p.nodeScan=lookout::NodeScanState::Healthy;app->power(p);app->tick(92008);assert(clear());fit();
            p.nodes=1;p.nodesMissing=true;app->power(p);app->tick(92009);assert(!clear());
            assert(!std::strcmp(app->overviewModel().tiles[0].value,"LOST"));fit();
            // The NODES tile (below the header) opens its settings without toggling the fleet.
            assert(app->overviewModel().tiles[0].action==K::OpenNodes);
            const auto hits=app->hits(size);
            bool tapped=false;
            for(int y=size.height/4;y<size.height && !tapped;++y) {
                const skateboard::Point point{size.width/4,y};
                if(hits.at(point)!=K::OpenNodes)continue;
                const auto generation=input.generation();
                assert(!app->dispatch({skateboard::PointerPhase::Down,point,generation},true));
                const auto action=app->dispatch({skateboard::PointerPhase::Up,point,generation},true);
                assert(action==K::OpenNodes);app->perform(action);tapped=true;
            }
            assert(tapped && app->child()==K::Connections && app->connections().model().rows[0].focused);
            app->perform(skateboard::exitAction);assert(app->page()==K::Home);
            app->perform(K::OpenStatus);
            assert(app->child()==K::Status);
            assert(!std::strcmp(app->status().frameModel().primary.label,"ACCEPT"));
            const auto& statusModel=app->status().frameModel();
            const auto footer=skateboard::frameLayout(skateboard::navBarContent(size),statusModel,app->theme().textScale);
            assert(int(std::strlen(statusModel.primary.label))*6*app->theme().textScale <= footer.primary.w-4);
            assert(int(std::strlen(statusModel.status[0].text))*6*app->theme().textScale <= footer.status.w);
            const skateboard::Point acceptPoint{footer.primary.x+footer.primary.w/2,footer.primary.y+footer.primary.h/2};
            assert(app->hits(size).at(acceptPoint)==lookout::SectionApp::Primary);
            app->perform(lookout::SectionApp::Primary);
            assert(app->acceptNodesRequests()==1);
            app->perform(K::BarHome);assert(!clear()); // No optimistic clearance before the board replies.
            p.nodesMissing=false;app->power(p,92009);app->tick(92009);assert(clear());
            app->perform(K::MenuBase);app->perform(lookout::SectionApp::Primary);
            assert(app->acceptNodesRequests()==1); // No action offered once accepted.
            app->perform(K::BarHome);
            p.nodes=2;p.nodesMissing=true;app->power(p);app->tick(92010);assert(!clear());
            p.nodesMissing=false;app->power(p);app->tick(92010);assert(clear());
            p.nodes=0;p.nodesMissing=true;app->power(p);app->tick(92011);assert(!clear());
            app->perform(K::MenuBase);app->perform(lookout::SectionApp::Primary);
            assert(app->acceptNodesRequests()==1);app->perform(K::BarHome);assert(!clear());
            p.nodesOn=false;app->power(p);app->tick(92012);assert(clear());
            // A new enable interval starts without a remembered node quota.
            p.nodesOn=true;p.nodes=1;p.nodesMissing=false;app->power(p);app->tick(92013);assert(clear());
            app->tick(140000);assert(!clear());fit();
            p.nodesOn=false;app->power(p);p.nodesOn=true;p.nodes=0;app->power(p);
            app->tick(140001);
            assert(!std::strcmp(app->overviewModel().tiles[0].value,"LOST"));
            fit();
            delete app;
            // Board reports continue while UI ticks wait for a held touch or redraw.
            app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            app->tick(2000);p={};p.wifiPasses=1;p.blePasses=1;app->power(p,2000);
            p.wifiPasses=2;p.blePasses=2;app->power(p,30000);
            p.wifiPasses=3;p.blePasses=3;app->power(p,60000);
            app->tick(62000);assert(clear());
            p.wifiFailed=true;app->power(p,62001);app->tick(62002);assert(!clear());
            p.wifiFailed=false;p.bleFailed=true;app->power(p,62003);app->tick(62004);assert(!clear());
            p.bleFailed=false;app->power(p,62005);app->tick(62006);assert(clear());
            delete app;
            // Millisecond wrap does not make a recent pass stale.
            app=new K(input,size,{nullptr,nullptr,nullptr,nullptr,&list});
            app->tick(UINT32_MAX-10000);p={};p.wifiPasses=1;p.blePasses=1;app->power(p);
            app->tick(10000);assert(clear());app->tick(36000);assert(!clear());
            delete app;
        }
    }
    {   // ALERTS from real matches, and the header from what the board reports.
        using K=lookout::LookoutApp;using A=lookout::AlertsApp;namespace h=lookout::handheld;using D=lookout::DeviceTracker::Sighting;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"},{{0x0D,0x0E,0x0F},"MAKER B",24,recon::watchCorroborate}};
        static const recon::Watchlist list{entries,2};
        static NetworkTracker networks;static lookout::DeviceTracker devices;networks.watch(&list);devices.watch(&list);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
        app->tick(2000);
        assert(app->alerts().isLive() && app->alerts().count()==0 && app->alerts().unseen()==0);   // No mock alert is left.
        // Nor any section that is only mock data: WIFI, BLE, ALERTS, SETTINGS, STATUS remain.
        assert(app->theme().textScale==2);                       // The bar takes a strip; the text is still sized for the whole 480x320.
        assert(app->navModel().count==4 && app->child()==K::None && app->page()==K::Home);
        assert(!std::strcmp(app->overviewModel().state,"STARTING") && app->overviewModel().rowCount==0);
        const char* destinations[]={"HOME","ALERTS","NEARBY","DRIVE"};
        for(std::size_t i=0;i<K::places;++i)assert(!std::strcmp(app->navModel().items[i].label,destinations[i]));
        assert(app->recon().measured());
        auto at=[](std::initializer_list<uint8_t> a,const char* name,int signal){S s=heard(0,name,signal);std::copy(a.begin(),a.end(),s.bssid);return s;};
        const S nets[]={at({0x0D,0x0E,0x0F,0,0,1},"ROUTER",-40),heard(7,"PLAIN",-30),at({0x0A,0x0B,0x0C,0,0,2},"",-70)};
        const D devs[]={{{0x0A,0x0B,0x0C,0,0,3},"BODY",false,recon::noCompany,-55}};
        assert(networks.pass(nets,3,0) && devices.pass(devs,1,0));
        // New totals and the persistent secondary age request Home repaints.
        assert(app->tick(4000) && app->overviewModel().tileCount==2 && app->overviewModel().countCount==4);
        // It names the worst thing near, fills the band for an alert, and lists the worst few.
        assert(!std::strcmp(app->overviewModel().state,"MAKER A") && !std::strncmp(app->overviewModel().detail,"HIGH BLE",8) && app->overviewModel().filled && app->overviewModel().rowCount==0);
        // Under the band, the alerts not acknowledged: two high and one low heard in the last minute, none medium or older.
        assert(!std::strcmp(app->overviewModel().counts[0].label,"HIGH") && !std::strcmp(app->overviewModel().counts[0].figure,"2") &&
               !std::strcmp(app->overviewModel().counts[1].figure,"0") && !std::strcmp(app->overviewModel().counts[2].figure,"1") &&
               !std::strcmp(app->overviewModel().counts[3].label,"OLD HIGH") && !std::strcmp(app->overviewModel().counts[3].figure,"0") &&
               !std::strcmp(app->overviewModel().countsCaption,"ALERTS"));
        // And what is heard now: three networks and one Bluetooth device. This one keeps no clients and no askers.
        {
            const auto& m=app->overviewModel();
            assert(m.moreCount==4 && !std::strcmp(m.more[0].label,"WI-FI") && !std::strcmp(m.more[0].figure,"3") && !std::strcmp(m.more[1].label,"BLE") && !std::strcmp(m.more[1].figure,"1"));
            assert(!std::strcmp(m.more[2].figure,"-") && !m.more[2].action && !std::strcmp(m.more[3].figure,"-") && !m.more[3].action);
            // The same numbers for whoever is told of them by radio (SHARE POSITION): the alerts as one.
            assert(app->wifiNow()==3 && app->bluetoothNow()==1 && app->alertsNow()==3);
        }
        assert(app->tick(6000)); // Secondary last-heard age advances without a new table.
        app->tick(4000);
        assert(app->alerts().count()==3 && app->alerts().unseen()==3);
        assert(app->navModel().items[1].role==skateboard::Role::Count);
        // Worst first: the two alert entries by level, then the corroborating one.
        app->perform(skateboard::navigateTo(h::Alerts,0));
        app->perform(A::RowBase+0);
        assert(app->alerts().page()==A::Alert && !std::strcmp(app->alerts().frameModel().title,"MAKER A"));   // The row and the title say why; the page names it.
        app->perform(A::ButtonB);assert(app->alerts().unseen()==2);                    // Acknowledged, and it stays so when the list is rebuilt.
        const S more[]={at({0x0A,0x0B,0x0C,0,0,9},"NEW CAM",-35)};
        assert(networks.pass(more,1,6000));app->tick(6000);
        assert(app->alerts().count()==4 && app->alerts().unseen()==3 && !std::strcmp(app->alerts().frameModel().title,"MAKER A"));
        {   // The holder's own devices read late from storage (the board loads the kept list): the list is made
            // again at once, so the page that is open says whose the device is now, both ways.
            const auto* open=app->alerts().findMatch(app->alerts().focusKey());assert(open && !open->mine);
            lookout::MineList kept,none;kept.add(open->address);
            app->alerts().mine().load(&kept.saved(),sizeof kept.saved());app->tick(6000);
            open=app->alerts().findMatch(app->alerts().focusKey());assert(open && open->mine);
            app->alerts().mine().load(&none.saved(),sizeof none.saved());app->tick(6000);
            open=app->alerts().findMatch(app->alerts().focusKey());assert(open && !open->mine);
            assert(app->alerts().count()==4 && app->alerts().unseen()==3);
        }
        // The header: nothing reported, an empty grey battery and a fixed grey card symbol; then what the board says.
        assert(app->frameModel().indicators[5].level==0 && app->frameModel().indicators[5].role==skateboard::Role::Muted &&
               app->frameModel().indicators[4].symbol==skateboard::Symbol::Card && app->frameModel().indicators[4].role==skateboard::Role::Muted);
        app->power({80,true,true,1});assert(app->frameModel().indicators[5].role==skateboard::Role::Success);    // Charging does not change its colour: the level does.
        assert(app->frameModel().indicators[5].symbol==skateboard::Symbol::BatteryCharging);                       // It puts a bolt through it.
        app->power({-1,true,true,1});assert(app->frameModel().indicators[5].symbol==skateboard::Symbol::Battery);  // No reading, no bolt.
        app->power({64,false,true,1});assert(app->frameModel().indicators[5].symbol==skateboard::Symbol::Battery); // Cable in, not charging.
        app->power({64,false,false,1});
        assert(app->frameModel().indicators[5].level==64 && !app->frameModel().indicators[5].text &&             // Filled by level, no figure.
               app->frameModel().indicators[3].symbol==skateboard::Symbol::Position && app->frameModel().indicators[3].role==skateboard::Role::Muted &&
               app->frameModel().indicators[4].role==skateboard::Role::Success);
        app->power({64,false,false,1,1});assert(app->frameModel().indicators[3].role==skateboard::Role::Success);
        // Node health stays visible. Phone bridge state lives in Connections.
        assert(app->frameModel().indicators[1].role==skateboard::Role::Muted);
        {auto p=app->powerNow();p.nodesOn=true;p.bridge=1;app->power(p);
         assert(app->frameModel().indicators[1].symbol==skateboard::Symbol::Nodes &&
                app->frameModel().indicators[1].role==skateboard::Role::Warning);
         p.nodes=2;p.nodeScan=lookout::NodeScanState::Healthy;p.bridge=3;app->power(p);
         assert(app->frameModel().indicators[1].role==skateboard::Role::Success);
         assert(!std::strcmp(app->frameModel().indicators[1].under,"2"));
         assert(!app->frameModel().indicators[2].present());
         p.nodesOn=false;p.nodes=0;p.bridge=0;app->power(p);}   // A fix turns the pin green.
        app->tick(8000);                                                               // The open section shows the same symbols when it next redraws.
        assert(app->alerts().frameModel().indicators[5].level==64);
        // CHECKS carries the saved/dropped line, and names the worst source once something is dropped.
        {
            K::Power p{64,false,false,1,0};p.saved=1200;p.dropped=0;app->power(p);
            p.dropped=7;p.worstSource="BLE";app->power(p);
            p.unbalanced=1;app->power(p);
        }
        const std::size_t before=app->notices().size();
        app->power({12,false,false,0});app->tick(10000);app->tick(12000);
        assert(app->notices().size()==before+1 && app->frameModel().indicators[5].role==skateboard::Role::Danger &&
               app->frameModel().indicators[4].role==skateboard::Role::Muted);
    }
    {   // Alerts of three levels on the landing page and the bar: low is quiet, medium is amber and told, high is red.
        using K=lookout::LookoutApp;using D=lookout::DeviceTracker::Sighting;
        static const recon::BleWatchEntry ble[]={{recon::noCompany,"","LOUD",recon::watchAlert,0xFC81},{recon::noCompany,"","MIDDLE",recon::watchWarn,0xFD5F},
                                                 {recon::noCompany,"","QUIET",recon::watchCorroborate,0xFE45}};
        static const recon::Watchlist list{nullptr,0,ble,3};
        static NetworkTracker networks;static lookout::DeviceTracker devices;devices.watch(&list);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
        D quiet{{0x02,0,0,0,3,1},"",true,recon::noCompany,-50};quiet.service=0xFE45;
        D middle{{0x02,0,0,0,3,2},"",true,recon::noCompany,-60};middle.service=0xFD5F;
        D loud{{0x02,0,0,0,3,3},"",true,recon::noCompany,-70};loud.service=0xFC81;
        assert(devices.pass(&quiet,1,0));app->tick(2000);
        assert(!std::strcmp(app->overviewModel().state,"QUIET") && !std::strncmp(app->overviewModel().detail,"LOW BLE",7) && !app->overviewModel().filled && !app->alertShowing() &&
               app->alertsTold()==0 && app->warnsTold()==0);
        const D two[]={quiet,middle};
        assert(devices.pass(two,2,2000));app->tick(4000);
        assert(!std::strcmp(app->overviewModel().state,"MIDDLE") && !std::strncmp(app->overviewModel().detail,"MEDIUM BLE",10) && app->overviewModel().filled && app->overviewModel().role==skateboard::Role::Warning);
        assert(app->warnsTold()==1 && app->alertsTold()==0 && app->alertShowing() && app->notices().front().role==skateboard::Role::Warning &&
               !std::strcmp(app->notices().front().message,"MED ALERT"));
        // On the landing page the band says it, so the bar under the header does not: one bar, not two.
        assert(!app->bannerShown());app->perform(K::BarNearby);assert(app->bannerShown());app->perform(K::BarHome);
        const D three[]={quiet,middle,loud};
        assert(devices.pass(three,3,4000));app->tick(6000);
        assert(!std::strcmp(app->overviewModel().state,"LOUD") && app->overviewModel().role==skateboard::Role::Danger && app->alertsTold()==1 && app->warnsTold()==1);
        // One of each level, all heard in the last minute.
        assert(!std::strcmp(app->overviewModel().counts[0].figure,"1") && !std::strcmp(app->overviewModel().counts[1].figure,"1") && !std::strcmp(app->overviewModel().counts[2].figure,"1") && app->alerts().count()==3);
        // The working tiles say what the board reports, and a scan that stops finishing passes is called out.
        {
            K::Power p{};p.card=1;p.gps=true;p.fix=1;p.satellites=9;p.wifiPasses=3;p.blePasses=9;app->power(p);app->tick(8000);
            lookout::DriveReport drive;drive.stage=lookout::DriveReport::Ready;drive.card=1;app->driveReport(drive);
            const auto& m=app->overviewModel();
            assert(!std::strcmp(m.tiles[0].value,"OK") && !std::strcmp(m.tiles[1].label,"DRIVE") && !std::strcmp(m.tiles[1].value,"READY"));
            app->tick(8000+46000);assert(!std::strcmp(app->overviewModel().tiles[0].value,"LOST") && app->overviewModel().tiles[0].role==skateboard::Role::Warning);
            p.blePasses=10;app->power(p);app->tick(8000+48000);assert(!std::strcmp(app->overviewModel().tiles[0].label,"WIFI") && !std::strcmp(app->overviewModel().tiles[0].value,"LOST"));
            assert(!std::strcmp(app->overviewModel().state,"LOUD") && app->overviewModel().role==skateboard::Role::Danger && app->overviewModel().action==K::HomeMatch);
            p.gps=false;p.card=0;app->power(p);app->tick(8000+50000);
            drive.card=0;app->driveReport(drive);
            assert(!std::strcmp(app->overviewModel().tiles[1].value,"NO CARD") && app->overviewModel().tiles[1].role==skateboard::Role::Warning);
            // With a radio at fault the line over the live counts says so; and a list nobody renews runs down to none.
            assert(!std::strcmp(app->overviewModel().moreCaption,"NOW  WIFI LOST") && app->overviewModel().moreRole==skateboard::Role::Warning);
            assert(!std::strcmp(app->overviewModel().more[1].figure,"3"));
            app->tick(125000);assert(!std::strcmp(app->overviewModel().more[1].figure,"0") && !std::strcmp(app->overviewModel().counts[0].figure,"0") && !std::strcmp(app->overviewModel().counts[3].figure,"1"));
        }
    }
    {   // Both recent HIGHs survive notice expiry and RSSI crossover on Home.
        using K=lookout::LookoutApp;using D=lookout::DeviceTracker::Sighting;
        const recon::BleWatchEntry entries[]={
            {recon::noCompany,"","HIGH A",recon::watchAlert,0xFC81},
            {recon::noCompany,"","HIGH B",recon::watchAlert,0xFC82},
            {recon::noCompany,"","HIGH C",recon::watchAlert,0xFC83}};
        const recon::Watchlist list{nullptr,0,entries,3};
        for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            for(const bool stronger:{false,true}) {
                lookout::DeviceTracker devices;devices.watch(&list);skateboard::Input input;
                K app(input,size,{nullptr,nullptr,&devices.store(),&devices.pins(),&list});
                D heard[3]{};
                for(unsigned i=0;i<3;++i){heard[i].address[0]=0x02;heard[i].address[5]=i+1;
                    heard[i].company=recon::noCompany;heard[i].service=entries[i].service;}
                heard[0].signal=-64;heard[1].signal=stronger?-40:-80;heard[2].signal=-99;
                assert(devices.pass(heard,1,0));app.tick(2000);
                assert(!app.overviewModel().secondaryVisible);
                app.tick(12000);assert(app.notices().empty());
                assert(devices.pass(heard,2,30000));assert(app.tick(30000));
                assert(!std::strcmp(app.overviewModel().state,stronger?"HIGH B":"HIGH A"));
                assert(app.overviewModel().secondaryVisible);
                assert(!std::strcmp(app.overviewModel().secondary.name,stronger?"HIGH A":"HIGH B"));
                assert(!std::strcmp(app.overviewModel().secondary.note,"HIGH BLE 0 s"));
                assert(!app.bannerShown()); // Both identities already have persistent space.
                assert(app.tick(32000)); // Age repaints without a new radio table.
                assert(!std::strcmp(app.overviewModel().secondary.note,"HIGH BLE 2 s"));
                const auto posted=app.notices().posted(),sounds=app.alertsTold();
                app.tick(40000);assert(app.notices().empty() && app.overviewModel().secondaryVisible);
                heard[0].signal=-30;heard[1].signal=-90;
                assert(devices.pass(heard,2,41000));assert(app.tick(41000));
                assert(!std::strcmp(app.overviewModel().state,"HIGH A"));
                assert(!std::strcmp(app.overviewModel().secondary.name,"HIGH B"));
                const auto band=skateboard::OverviewScreen(app.overviewModel()).layout(skateboard::navBarContent(size),app.theme().textScale).band;
                const skateboard::Point at{band.x+band.w/2,band.y+band.h/2};
                const auto gen=input.generation();
                assert(!app.dispatch({skateboard::PointerPhase::Down,at,gen},true));
                heard[0].signal=-90;heard[1].signal=-30;
                assert(devices.pass(heard,2,42000));assert(app.tick(42000));
                assert(!std::strcmp(app.overviewModel().state,"HIGH B"));
                assert(!std::strcmp(app.overviewModel().secondary.name,"HIGH A"));
                assert(app.notices().posted()==posted && app.alertsTold()==sounds);
                const auto exact=app.dispatch({skateboard::PointerPhase::Up,at,gen},true);
                assert(exact==K::HomeMatch);app.perform(exact);
                assert(!std::strcmp(app.alerts().frameModel().title,"HIGH A"));
                app.perform(K::BarHome);
                // A third, unrepresented HIGH still gets its transient notification.
                assert(devices.pass(heard,3,43000));assert(app.tick(43000));
                assert(app.bannerShown() && !std::strcmp(app.notices().front().title,"HIGH C"));
                assert(app.overviewModel().secondaryVisible);
                const auto content=skateboard::navBarContent(size);
                skateboard::OverviewScreen page(app.overviewModel());
                const auto layout=page.layout(content,app.theme().textScale);
                assert(layout.secondary.y+layout.secondary.h<=layout.count[0].y);
                assert(layout.more[2].y+layout.more[2].h<=content.height);             // Both rows of counts, under the bar and both bands.
                assert((layout.tile[0].h>0)==(size.height>size.width));                // SCAN and DRIVE only where there is room.
                app.perform(app.overviewModel().secondary.action);
                assert(app.child()==K::Alerts && app.alerts().page()==lookout::AlertsApp::Alert);
                assert(!std::strcmp(app.alerts().frameModel().title,"HIGH A"));
                app.perform(K::BarHome);
                app.perform(app.overviewModel().action);
                assert(!std::strcmp(app.alerts().frameModel().title,"HIGH B"));
                app.perform(K::BarHome);
                const auto banner=skateboard::bannerBounds(size);
                const skateboard::Point touch{banner.x+banner.w/2,banner.y+banner.h/2};
                const auto generation=input.generation();
                assert(!app.dispatch({skateboard::PointerPhase::Down,touch,generation},true));
                const auto open=app.dispatch({skateboard::PointerPhase::Up,touch,generation},true);
                assert(open==K::OpenNoticeMatch);
                app.perform(open);
                assert(app.alerts().page()==lookout::AlertsApp::Alert && !std::strcmp(app.alerts().frameModel().title,"HIGH C"));
                app.perform(lookout::SectionApp::Navigate);
                assert(app.child()==K::None && app.page()==K::Home);
                // No new table: the same approved 60-second cutoff removes both areas.
                app.tick(102999);assert(app.overviewModel().secondaryVisible);
                assert(app.tick(103000));assert(!app.overviewModel().secondaryVisible);
                // Recovery recreates both persistent areas without replaying detection sounds.
                const auto recoverySounds=app.alertsTold();
                assert(devices.pass(heard,2,104000));app.tick(104000);
                assert(app.overviewModel().secondaryVisible && app.alertsTold()==recoverySounds);
                assert(devices.pass(heard+1,1,164000));app.tick(164000);
                assert(!app.overviewModel().secondaryVisible);
                assert(!std::strcmp(app.overviewModel().state,"HIGH B"));
            }
        }
    }
    {   // Notice selection applies the floor first, then severity, then newest within that level.
        using K=lookout::LookoutApp;
        using D=lookout::DeviceTracker::Sighting;
        const recon::BleWatchEntry entries[]={
            {recon::noCompany,"","HIGH A",recon::watchAlert,0xFC81},
            {recon::noCompany,"","HIGH B",recon::watchAlert,0xFC82},
            {recon::noCompany,"","MEDIUM A",recon::watchWarn,0xFD51},
            {recon::noCompany,"","MEDIUM B",recon::watchWarn,0xFD52}};
        const recon::Watchlist list{nullptr,0,entries,4};
        for(uint8_t minimum=0;minimum<3;++minimum)for(bool highLast:{false,true}) {
            NetworkTracker networks;lookout::DeviceTracker devices;devices.watch(&list);
            skateboard::Input input;
            K app(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
            lookout::SettingsApp::Values settings{};settings.alertMinimum=minimum;app.loadSettings(settings);
            D heard[4]{};
            for(unsigned i=0;i<4;++i) {
                heard[i].address[0]=0x02;heard[i].address[5]=static_cast<uint8_t>(i+1);
                heard[i].company=recon::noCompany;heard[i].signal=-60;
                const unsigned entry=highLast?(i+2)%4:i;
                heard[i].service=entries[entry].service;
            }
            assert(devices.pass(heard,4,0));app.tick(2000);
            assert(app.overviewModel().secondaryVisible); // TELL ME controls notices/sound, not either persistent HIGH.
            assert(app.alertsTold()==(minimum<2?1u:0u) && app.warnsTold()==0);
            assert(app.notices().size()==(minimum<2?1u:0u));
            if(minimum<2)assert(!std::strcmp(app.notices().front().title,"HIGH B"));
            assert(!std::strcmp(app.overviewModel().counts[0].figure,"2"));
            assert(!std::strcmp(app.overviewModel().counts[1].figure,"2"));
            // Lowering the floor and publishing the same sightings must not replay old hits.
            if(app.alertShowing())app.perform(K::DismissAlert);
            settings.alertMinimum=0;app.loadSettings(settings);
            assert(devices.pass(heard,4,3000));app.tick(4000);
            assert(!app.alertShowing());
            // A later medium-only pass still chooses the newest medium.
            D medium[2]={heard[0],heard[1]};
            for(unsigned i=0;i<2;++i) {
                medium[i].address[5]=static_cast<uint8_t>(i+5);
                medium[i].service=entries[i+2].service;
            }
            assert(devices.pass(medium,2,5000));app.tick(6000);
            assert(app.warnsTold()==1 && !std::strcmp(app.notices().front().title,"MEDIUM B"));
        }
    }
    {   // SD vendor enrichment can label an open alert without changing its evidence.
        using A=lookout::AlertsApp;
        for(skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;A page(input,skateboard::navBarContent(size));
            A::LiveAlert alert{};alert.key=1;alert.kind="WIFI";alert.evidence=2;
            alert.address[0]=4;alert.address[5]=1;
            std::strcpy(alert.why,"TEST HIGH");
            page.live(&alert,1);page.perform(lookout::SectionApp::RowBase);
            assert(page.vendorKey()==lookout::vendor::key(alert.address));
            auto field=[&](const char* label)->std::string {
                const auto& d=page.detailModel();
                for(size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
                return {};
            };
            const auto evidence=field("EVIDENCE"),reason=field("REASON");
            assert(evidence=="HIGH" && field("VENDOR")=="UNKNOWN");
            page.vendorResult({page.vendorKey(),"DeskVendor"});
            assert(field("VENDOR")=="DeskVendor" && field("EVIDENCE")==evidence && field("REASON")==reason);
        }
    }
    {   // FIND with a gyro: once the holder has turned, the page says which way to turn. The dial stands still: the needle goes right as the holder does, and the mark stays where the thing is.
        using A=lookout::AlertsApp;
        skateboard::Input input;A app(input,{320,480});
        A::LiveAlert a{};a.key=7;a.kind="WIFI";a.signal=-70;a.address[0]=0x02;a.address[5]=7;a.heardAtMs=1000;std::strcpy(a.why,"FLOCK");
        app.huntClock(1000);app.live(&a,1);app.hunt(0);
        assert(app.wantsTurn() && !app.finderModel().dial.around);          // No gyro: no dial.
        app.turnThere(true);assert(app.finderModel().dial.count==24 && app.finderModel().dial.mark==-1 && app.finderModel().dial.around[0]==255);
        uint32_t ms=2000;
        const auto turnTo=[&](int from,int to){for(int way=from;way<=to;way+=3,ms+=100) {
            app.turned(float(way),ms);const int off=std::abs((way%360)-90)%360,apart=off>180?360-off:off;
            app.huntSignal(int8_t(-60-(apart>70?std::min(12,(apart-70)/5):0)),ms,true);app.huntSignal(-30,ms,false);      // Aimed frames do not count.
            app.huntClock(ms);}};
        turnTo(0,120);assert(app.finderModel().dial.you==120 && app.finderModel().dial.top==0 && app.finderModel().dial.mark==-1 && !std::strncmp(app.finderModel().best,"TURN SLOWLY",11));
        turnTo(123,360);assert(app.direction().result().known && std::abs(app.direction().result().toward-90)<15);
        assert(!std::strcmp(app.finderModel().trend,"TURN RIGHT") && app.finderModel().dial.you==0 && std::abs(app.finderModel().dial.mark-90)<15 && validateFinder(app.finderModel()));
        for(int way=363;way<=450;way+=3,ms+=100){app.turned(float(way),ms);app.huntClock(ms);}
        ms+=300;app.huntClock(ms);assert(!std::strcmp(app.finderModel().trend,"AHEAD") && app.finderModel().dial.you==90 && std::abs(app.finderModel().dial.mark-90)<20);
        for(int way=453;way<=510;way+=3,ms+=100){app.turned(float(way),ms);app.huntClock(ms);}      // Past it: back to the left.
        ms+=300;app.huntClock(ms);assert(!std::strcmp(app.finderModel().trend,"TURN LEFT"));
        {   // A smoothed figure is late. Given the reading itself beside it, the direction goes by the reading:
            // here the smoothed one never moves, and the mark is still found.
            A own(input,{320,480});own.huntClock(1000);own.live(&a,1);own.hunt(0);own.turnThere(true);
            uint32_t at=2000;
            for(int way=0;way<=360;way+=3,at+=100) {
                own.turned(float(way),at);const int off=std::abs((way%360)-90)%360,apart=off>180?360-off:off;
                own.huntSignal(-66,at,true,int8_t(-60-(apart>70?std::min(12,(apart-70)/5):0)));own.huntClock(at);
            }
            assert(own.direction().result().known && std::abs(own.direction().result().toward-90)<15 && own.huntLevel()==58);
        }
        // Another target starts again; away from the page no turn is wanted.
        app.huntDevice("OTHER",a.address,-60,ms);assert(app.direction().result().covered==0 || !app.direction().result().known);
        app.huntClock(ms+300);assert(app.finderModel().dial.mark==-1 && std::strncmp(app.finderModel().trend,"TURN",4));
        app.open(A::Alerts);assert(!app.wantsTurn());
    }
    {   // ALERTS rests after a scroll: its rows on screen stay where they are, whatever comes, and then it asks for its order again.
        using A=lookout::AlertsApp;
        skateboard::Input input;A app(input,{480,274});
        static A::LiveAlert list[12];
        for(int i=0;i<12;++i){auto& a=list[i];a=A::LiveAlert{};a.key=100+i;a.kind="BLE";a.ble=true;a.signal=-50;a.address[0]=0x02;a.address[5]=uint8_t(i);a.heardAtMs=1000;std::snprintf(a.why,sizeof a.why,"ROW %d",i);}
        app.open(A::Alerts);app.huntClock(1000);app.live(list,12);
        const auto send=[&](skateboard::PointerPhase phase,skateboard::Point at){if(const auto action=app.dispatch({phase,at,input.generation()},true))app.perform(action);};
        const auto v=app.scrollViewport();const skateboard::Point low{v.x+v.w/2,v.y+v.h-6},high{low.x,v.y+6};
        send(skateboard::PointerPhase::Down,low);send(skateboard::PointerPhase::Move,high);send(skateboard::PointerPhase::Up,high);
        const auto from=app.listModel().windowFirst;const auto key=app.listed(from)->key,next=app.listed(from+1)->key;
        std::reverse(list,list+12);app.huntClock(2000);app.live(list,12);
        assert(app.listed(from)->key==key && app.listed(from+1)->key==next && app.count()==12 && !app.rested());
        for(int i=0;i<12;++i)assert(app.findMatch(100+i));                    // None is lost or twice there.
        app.huntClock(2600);assert(app.rested() && !app.rested());
        app.live(list,12);for(int i=0;i<12;++i)assert(app.listed(i)->key==list[i].key);
    }
    {   // The FIND tab beside ALERTS asks which one and never picks; with none, it says so.
        using A=lookout::AlertsApp;
        skateboard::Input input;A app(input,{480,320});
        app.live(nullptr,0);app.huntClock(1000);
        app.perform(A::TabBase+1);assert(app.page()==A::Pick && app.listModel().count==1 && !app.listModel().rows[0].action && !std::strcmp(app.listModel().rows[0].label,"NO ALERTS TO FIND"));
        app.perform(A::TabBase);
        A::LiveAlert a{};a.key=7;a.kind="BLE";a.ble=true;a.signal=-80;a.address[0]=0x02;a.address[5]=7;a.heardAtMs=1000;std::strcpy(a.why,"FIND MY TAG");
        A::LiveAlert two[2]={a,a};two[1].key=8;two[1].address[5]=8;two[1].signal=-60;std::strcpy(two[1].why,"SECOND");
        uint8_t target[6];
        app.live(two,2);app.perform(A::TabBase+1);
        assert(app.page()==A::Pick && app.listModel().count==2 && !app.huntTarget(target) && !app.wantsTurn());
        app.perform(A::RowBase+1);
        assert(app.page()==A::Hunt && !std::strcmp(app.finderModel().subject,"SECOND") && !std::strcmp(app.finderModel().reading,"NOTHING YET") && !std::strcmp(app.finderModel().trend,"LISTENING"));
        assert(app.huntTarget(target) && target[5]==8);                       // The product follows the one picked.
        app.huntSignal(-62,1000);assert(!std::strcmp(app.finderModel().reading,"-62 dBm"));
        app.perform(A::Navigate);assert(app.page()==A::Pick && !app.huntTarget(target));      // The arrow: back to the list.
        app.perform(A::RowBase);assert(app.page()==A::Hunt && app.huntTarget(target) && target[5]==7);
        app.perform(A::TabBase+1);assert(app.page()==A::Pick);                // So does the tab, to pick another.
    }
    {   // Hunt freshness, including expiry without a new scan and recovery at identical RSSI.
        using A=lookout::AlertsApp;
        struct HuntText final : skateboard::Painter {
            bool lost=false;
            void fill(skateboard::Rect,uint16_t) override {}
            void text(skateboard::Rect,const char* text,uint16_t,int) override {
                lost=lost || !std::strcmp(text,"SIGNAL LOST");
            }
        };
        for(skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;A app(input,size);
            A::LiveAlert a{};a.key=1;a.kind="BLE";a.ble=true;a.signal=-60;
            a.address[0]=0x02;a.address[5]=1;a.heardAtMs=1000;
            std::strcpy(a.why,"TEST TAG");
            app.huntClock(1000);app.live(&a,1);app.hunt(0);
            assert(app.huntLevel()==-1 && app.huntSignal(-60,1000) && app.huntLevel()==70);
            app.huntClock(3999);assert(app.huntLevel()==70);
            assert(app.huntClock(4000) && app.huntLevel()==-1);
            assert(app.huntTableAgeMs()==3000);
            HuntText lost;app.paint(lost,size,app.theme());assert(lost.lost);
            uint8_t address[6];assert(app.huntTarget(address)); // Continue following for recovery.
            app.live(&a,1);assert(app.huntLevel()==-1);         // Republishing old data cannot revive it.
            {auto late=a;late.heardAtMs=4000;late.signal=-45;app.live(&late,1);assert(app.huntLevel()==-1 && app.huntTableAgeMs()==0);app.live(&a,1);}   // Nor can new: a list's reading may be a node's.
            assert(app.huntSignal(-60,4000) && app.huntLevel()==70);
            assert(app.huntTableAgeMs()==3000); // Fresh follow must not falsify table age.
            HuntText recovered;app.paint(recovered,size,app.theme());assert(!recovered.lost);
            app.huntClock(6999);app.huntSignal(-60,6999);
            app.huntClock(7000);assert(app.huntLevel()==70);    // Same signal renews freshness.
            app.huntClock(9999);assert(app.huntLevel()==-1);
            // A new free hunt gets its own age and cannot inherit the previous signal.
            app.huntDevice("TEST FREE",a.address,-60,9999);assert(app.huntLevel()==-1);
            assert(app.huntSignal(-60,9999) && app.huntLevel()==70);
            app.huntClock(12999);assert(app.huntLevel()==-1);
            assert(app.huntSignal(-60,12999) && app.huntLevel()==70);
            {   // One heard by Classic alone: no radio here follows it, its list gives a reading now and then, and each is beeped for a moment.
                app.huntDevice("TEST CLASSIC",a.address,-70,13000,true);app.huntClock(13000);
                uint8_t at[6];assert(!app.huntTarget(at) && app.findsClassic() && app.findClassicTarget(at) && at[5]==1 && app.huntLevel()==50);
                app.huntClock(16000);assert(app.huntLevel()==-1 && !app.huntLost());
                app.classicHeard(-50,14000);assert(app.finder().readings()==1);             // The same one, read again.
                app.huntClock(25000);app.classicHeard(-50,25000);assert(app.finder().readings()==2 && app.huntLevel()==90);
                app.huntClock(69999);assert(!app.huntLost());app.huntClock(70000);assert(app.huntLost());
                // An alert of that kind, the same, from the alert list.
                app.open(A::Alerts);auto c=a;c.classic=true;c.heardAtMs=70000;c.signal=-60;app.live(&c,1);app.hunt(0);
                assert(app.findsClassic() && !app.huntTarget(at) && !app.findClassicTarget(at) && app.huntLevel()==70);
                c.heardAtMs=70900;app.live(&c,1);assert(app.finder().readings()==1);
                c.heardAtMs=82000;app.huntClock(82000);app.live(&c,1);assert(app.finder().readings()==2);
                app.huntClock(127000);assert(app.huntLost());app.huntClock(13000);
            }
            // Wi-Fi follows the existing sixty-second stale-row threshold.
            app.open(A::Alerts);a.ble=false;a.heardAtMs=13000;
            app.huntClock(13000);app.live(&a,1);app.hunt(0);
            app.huntClock(72999);assert(app.huntLevel()==70);
            app.huntClock(73000);assert(app.huntLevel()==-1);
            a.heardAtMs=73000;app.live(&a,1);assert(app.huntLevel()==70);
            // Millisecond wrap uses elapsed unsigned time.
            app.open(A::Alerts);a.ble=true;a.heardAtMs=0xFFFFFF00u;
            app.huntClock(a.heardAtMs);app.live(&a,1);app.hunt(0);app.huntSignal(-60,a.heardAtMs);
            app.huntClock(a.heardAtMs+2999u);assert(app.huntLevel()==70);
            app.huntClock(a.heardAtMs+3000u);assert(app.huntLevel()==-1);
            app.open(A::Alerts);assert(app.huntLevel()==-1 && !app.huntTarget(address));
            // Unavailable RSSI cannot seed or renew audible/visible Hunt strength.
            a.signal=skateboard::core::unavailableBleSignal;a.heardAtMs=20000;
            app.huntClock(20000);app.live(&a,1);app.hunt(0);
            assert(app.huntLost() && app.huntLevel()==-1);
            assert(!app.huntSignal(skateboard::core::unavailableBleSignal,20000));
            app.huntClock(20010);assert(app.huntSignal(-70,20010) && app.huntLevel()==50);
            app.huntClock(23009);assert(!app.huntSignal(skateboard::core::unavailableBleSignal,23009));
            assert(app.huntLevel()==50);
            app.huntClock(23010);assert(app.huntLost() && app.huntLevel()==-1);
            app.huntClock(30000);app.huntDevice("TEST FREE",a.address,skateboard::core::unavailableBleSignal,30000);
            assert(app.huntLost() && app.huntLevel()==-1);
            assert(!app.huntSignal(skateboard::core::unavailableBleSignal,30000));
            app.huntClock(30010);assert(app.huntSignal(-70,30010) && app.huntLevel()==50);
            app.huntClock(33009);assert(!app.huntSignal(skateboard::core::unavailableBleSignal,33009));
            assert(app.huntLevel()==50);
            app.huntClock(33010);assert(app.huntLost() && app.huntLevel()==-1);

        }
    }
    {   // Entering free Hunt after publication stops must keep the cached snapshot's age.
        using K=lookout::LookoutApp;using R=lookout::ReconApp;
        NetworkTracker networks;lookout::DeviceTracker devices;
        skateboard::Input input;
        K app(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins()});
        const lookout::DeviceTracker::Sighting tag{{0x02,0,0,0,8,1},"TEST TAG",true,recon::noCompany,-60};
        assert(devices.pass(&tag,1,2000));app.tick(2000);
        app.perform(K::BarNearby);app.perform(R::ChooseList);app.perform(K::BleBase);
        app.tick(10000);app.perform(R::OpenBase);app.perform(R::TabBase+2);
        assert(app.child()==K::Alerts && app.alerts().huntingDevice());
        assert(app.alerts().huntLost() && app.huntLevel()==-1);
        assert(app.huntTableAgeMs()==8000);
        app.huntSignal(-60,10000);assert(app.huntLevel()==70);
        assert(app.huntTableAgeMs()==8000);
    }
    {   // Another radio or settings rebuild must not renew a stopped Wi-Fi source.
        using K=lookout::LookoutApp;using A=lookout::AlertsApp;
        const recon::WatchEntry entries[]={{{0x02,0x00,0x5E},"TEST AP"}};
        const recon::Watchlist list{entries,1};
        NetworkTracker networks;lookout::DeviceTracker devices;networks.watch(&list);
        skateboard::Input input;
        K app(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
        const S ap=heard(1,"TEST AP",-60);assert(networks.pass(&ap,1,0));app.tick(2000);
        app.perform(K::BarAlerts);app.perform(A::RowBase);app.perform(A::ButtonA);
        assert(app.huntLevel()==70);
        app.huntClock(62000);assert(app.huntLevel()==-1); // Works without a UI tick or new table.
        assert(devices.pass(nullptr,0,64000));app.tick(64000);assert(app.huntLevel()==-1);
        app.loadSettings(lookout::SettingsApp::Values{});app.tick(66000);assert(app.huntLevel()==-1);
        assert(networks.pass(&ap,1,68000));app.tick(68000);assert(app.huntLevel()==70);
        const S nearer=heard(1,"TEST AP",-50);assert(networks.pass(&nearer,1,70000));app.tick(70000);assert(app.huntLevel()==90);     // A Wi-Fi target's table moves the meter, whoever heard it.
    }
    {   // The hunt's level: only on the HUNT page, only for a thing still heard, and it follows the signal.
        using K=lookout::LookoutApp;using A=lookout::AlertsApp;using D=lookout::DeviceTracker::Sighting;
        static const recon::BleWatchEntry ble[]={{recon::noCompany,"","BODY CAM",recon::watchAlert,0xFC81}};
        static const recon::Watchlist list{nullptr,0,ble,1};
        static NetworkTracker networks;static lookout::DeviceTracker devices;devices.watch(&list);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
        D cam{{0x02,0,0,0,6,1},"",true,recon::noCompany,-70};cam.service=0xFC81;
        assert(devices.pass(&cam,1,0));app->tick(2000);
        assert(app->huntLevel()==-1);                                   // Not on the page.
        app->perform(K::BarAlerts);assert(app->huntLevel()==-1);
        app->perform(A::RowBase+0);app->perform(A::ButtonA);            // Open the alert, then HUNT.
        assert(app->alerts().page()==A::Hunt && app->huntLevel()==-1);  // The table's reading, which may be a node's, is not the meter's.
        cam.signal=-50;assert(devices.pass(&cam,1,3000));app->tick(4000);assert(app->huntLevel()==-1);
        app->huntSignal(-70);assert(app->huntLevel()==50);              // -70 dBm is half way from -95 to -45.
        cam.signal=-30;assert(devices.pass(&cam,1,6000));app->tick(6000);assert(app->huntLevel()==50);
        // A firmware following the device gives the signal; it is what the meter and
        // the beep use, the page asks to be drawn, and a new table does not put its own figure there.
        uint8_t target[6]{};assert(app->huntTarget(target) && target[4]==6 && target[5]==1);
        app->huntSignal(-60);assert(app->huntLevel()==70 && app->tick(6100));
        app->huntSignal(-60);assert(!app->tick(6150));                  // No change: nothing to draw.
        cam.signal=-90;assert(devices.pass(&cam,1,8000));app->tick(8000);assert(app->huntLevel()==70);
        app->huntSignal(-58);assert(app->huntLevel()==74);
        app->perform(K::BarHome);assert(app->huntLevel()==-1);          // Left the page: the beeping stops.
        assert(!app->huntTarget(target));
    }
    {   // FIND on a Bluetooth device with a node beside it, on either board: the node hands the device over loud every two seconds, and
        // only what the board's own radio hears is on the page and in the beep. What else the page says of it stays.
        using K=lookout::LookoutApp;using A=lookout::AlertsApp;using D=lookout::DeviceTracker::Sighting;
        static const recon::BleWatchEntry ble[]={{recon::noCompany,"","BODY CAM",recon::watchAlert,0xFC81}};
        static const recon::Watchlist list{nullptr,0,ble,1};
        for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}})for(const bool own:{false,true}) {
            NetworkTracker networks;lookout::DeviceTracker devices;devices.watch(&list);
            skateboard::Input input;
            const auto app=std::make_unique<K>(input,size,lookout::LookoutFeeds{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
            D cam{{0x02,0,0,0,6,1},"MADE UP",true,recon::noCompany,-45};cam.service=0xFC81;
            assert(devices.pass(&cam,1,0));app->tick(2000);
            app->perform(K::BarAlerts);app->perform(A::RowBase);app->perform(A::ButtonA);
            const auto& model=app->alerts().finderModel();
            assert(app->alerts().page()==A::Hunt && app->huntLevel()==-1 && !std::strcmp(model.reading,"NOTHING YET") && !std::strcmp(model.trend,"LISTENING"));
            for(uint32_t ms=2100;ms<=40000;ms+=100) {
                app->huntClock(ms);
                if(own && ms%1000==500)app->huntSignal(-85,ms,true,-85);
                if(ms%2000==0){assert(devices.pass(&cam,1,ms));app->tick(ms);}
                assert(!std::strcmp(model.subject,"BODY CAM") && app->huntTableAgeMs()<=2000);
                if(ms<6000)continue;
                if(own)assert(app->huntLevel()==20 && model.level==20 && !std::strcmp(model.reading,"-85 dBm") && !std::strcmp(model.trend,"STEADY") && !std::strncmp(model.best,"BEST -85 dBm",12));
                else assert(app->huntLevel()==-1 && model.level==0 && !std::strcmp(model.reading,"SIGNAL LOST") && !std::strcmp(model.trend,"NOT HEARD") && !model.best[0]);
                for(std::size_t i=0;i<model.traceCount;++i)assert(!model.trace[i] || (own && model.trace[i]==-85));
            }
            // Back on its own page, the list's hearing is all there: what it is, by which radio, how strong and how long ago.
            app->perform(A::Navigate);assert(app->alerts().page()==A::Alert);
            const auto* row=app->alerts().findMatch(app->alerts().focusKey());
            assert(row && row->ble && !std::strcmp(row->kind,"BLE") && !std::strcmp(row->name,"MADE UP") && row->heardAtMs==40000);
            app->perform(A::Navigate);assert(app->alerts().listModel().count==1);
        }
    }
    {   // The names Lookout ships: each is matched whatever its capitals, is a high alert, and is in the family its label says.
        using S=NetworkTracker::Sighting;
        static const recon::Watchlist list{nullptr,0,nullptr,0,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
        static NetworkTracker t;t.watch(&list);
        const S heard[]={{{0x02,0,0,0,8,1},"AB3-X81234",1,20,1,-50},{{0x02,0,0,0,8,2},"axon-fleet",6,20,1,-50},{{0x02,0,0,0,8,3},"flock-1A2B",11,20,1,-50},
                         {{0x02,0,0,0,8,4},"Pineapple_9F",36,20,1,-50},{{0x02,0,0,0,8,5},"ABSOLUTELY",1,20,1,-50},{{0x02,0,0,0,8,6},"Flockhart",1,20,1,-50},
                         {{0x02,0,0,0,8,7},"pwned",1,20,1,-50}};
        // Anything that starts with the plate reader's word is taken, hyphen or not; the joke name is not on the list.
        assert(t.pass(heard,7,0) && t.matched()==5 && t.warned()==0 && t.alerted()==5);
        const auto lease=t.store().acquire();assert(lease);
        int cameras=0,other=0;
        for(std::size_t i=0;i<lease->count;++i)if(const uint16_t w=lease->rows[i].watch) {
            assert(list.tier(w)==recon::watchAlert && lease->rows[i].hit);
            (lookout::family::ofLabel(list.label(w))==lookout::family::Cameras?cameras:other)++;
        }
        assert(cameras==4 && other==1);                                      // The attack tool is in no family: always told.
        {   // Cameras made to be hidden, by their own network: a medium alert in the cameras family; without the hyphen, nothing.
            for(const char* name:{"GHBB-000000-TESTA","FHBB-000000-TESTA","bhcc-000000-testa"}){const auto w=list.matchName(name);
                assert(w && !std::strcmp(list.label(w),"SPY CAMERA") && list.tier(w)==recon::watchWarn && lookout::family::ofLabel(list.label(w))==lookout::family::Cameras);}
            for(const char* name:{"GHBB","GHBBTEST","XGHBB-0","HHBB-000000"})assert(!list.matchName(name));
        }
        assert(lookout::nameWatchShipped==25 && !std::strcmp(lookout::nameWatchShippedEntries[24].label,"DRONE ID"));   // air events are not names.
        {   // Dash and action cameras by the name of their own network: an alert, in the cameras family; one letter off, or a name that only looks alike, is nothing.
            static NetworkTracker cams;cams.watch(&list);
            const S road[]={{{0x02,0,0,0,9,1},"BlackVue750X-TEST01",6,20,1,-50},{{0x02,0,0,0,9,2},"viofo_a129_test",36,20,1,-50},{{0x02,0,0,0,9,3},"70mai_TEST_0001",1,20,1,-50},
                            {{0x02,0,0,0,9,4},"ROVE_R2_TEST",149,20,1,-50},{{0x02,0,0,0,9,5},"GoPro TEST 0001",11,20,1,-50},{{0x02,0,0,0,9,6},"CarDV-TEST",6,20,1,-50},
                            {{0x02,0,0,0,9,7},"BlackVu-TEST",6,20,1,-50},{{0x02,0,0,0,9,8},"Rover Home TEST",1,20,1,-50},{{0x02,0,0,0,9,9},"GoPr TEST",1,20,1,-50},
                            {{0x02,0,0,0,9,10},"My DashCam TEST",1,20,1,-50}};
            assert(cams.pass(road,10,0) && cams.matched()==6 && cams.alerted()==6 && cams.warned()==0);
            const auto held=cams.store().acquire();assert(held);
            int dash=0,action=0;
            for(std::size_t i=0;i<held->count;++i)if(const uint16_t w=held->rows[i].watch) {
                assert(list.tier(w)==recon::watchAlert && lookout::family::ofLabel(list.label(w))==lookout::family::Cameras);
                (!std::strcmp(list.label(w),"DASH CAM")?dash:action)++;
            }
            assert(dash==5 && action==1);
        }
    }
    {   // HUNT anything: a device on no alert, picked in NEARBY, can be hunted from its page.
        using K=lookout::LookoutApp;using R=lookout::ReconApp;using A=lookout::AlertsApp;using D=lookout::DeviceTracker::Sighting;
        static NetworkTracker networks;static lookout::DeviceTracker devices;
        skateboard::Input input;
        static K* app=new K(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),nullptr});
        const D phone{{0x02,0,0,0,7,1},"MY PHONE",true,recon::noCompany,-60};
        assert(devices.pass(&phone,1,0));app->tick(2000);
        app->perform(K::BarNearby);app->perform(R::ChooseList);app->perform(K::BleBase);
        app->perform(R::Find);
        for(const char* key:{"m","y","OK"}){
            for(std::size_t i=0;;++i){
                const auto control=app->recon().reconKeyControl(i);assert(control.action);
                if(!std::strcmp(control.label,key)){app->perform(control.action);break;}
            }
        }
        app->perform(R::OpenBase);
        assert(app->child()==K::Recon && app->recon().page()==R::Device && app->recon().frameModel().tabCount==3 && app->recon().huntable());
        app->perform(R::TabBase+2);
        uint8_t target[6]{};
        assert(app->child()==K::Alerts && app->alerts().page()==A::Hunt && app->huntLevel()==-1 && app->huntTarget(target) && target[4]==7 && target[5]==1);
        app->huntSignal(-45);assert(app->huntLevel()==100 && app->tick(2100));
        app->perform(K::OpenGps);app->perform(skateboard::exitAction);
        assert(app->child()==K::Alerts && app->huntTarget(target));
        app->perform(skateboard::exitAction);
        assert(app->child()==K::Recon && app->recon().page()==R::Device && app->huntLevel()==-1 && app->navModel().selected==2);
        assert(app->recon().huntable() && !std::memcmp(app->recon().huntable()->address,target,6));
        app->perform(R::Navigate);
        assert(app->recon().page()==R::Devices && std::strstr(app->recon().frameModel().tabs[2].label,"my"));
        app->perform(K::BarAlerts);assert(app->alerts().page()==A::Alerts && !app->alerts().huntingDevice());                   // And the hunt is over.
    }
    {   // A match the live table lets go of to make room, as on a drive, stays in ALERTS as last heard.
        using K=lookout::LookoutApp;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"}};
        static const recon::Watchlist list{entries,1};
        static NetworkTracker networks;networks.watch(&list);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{&networks.store(),&networks.pins(),nullptr,nullptr,&list});
        S cam=heard(0,"CAM",-60);cam.bssid[0]=0x0A;cam.bssid[1]=0x0B;cam.bssid[2]=0x0C;
        assert(networks.pass(&cam,1,0));app->tick(1000);
        assert(app->alerts().count()==1);
        // Seventy seconds on, a street's worth of networks fills the table: the camera's row is the one let go.
        std::vector<S> street;for(unsigned i=1;i<=recon::networkCapacity;++i)street.push_back(heard(i,"N",-50));
        assert(networks.pass(street.data(),street.size(),70000));app->tick(71000);
        {const auto lease=networks.store().acquire();bool there=false;
         for(std::size_t i=0;i<lease->count;++i)there|=!std::memcmp(lease->rows[i].bssid,cam.bssid,6);assert(!there);}
        assert(app->alerts().count()==1);
        app->perform(skateboard::navigateTo(lookout::handheld::Alerts,0));app->perform(lookout::AlertsApp::RowBase+0);
        assert(!std::strcmp(app->alerts().frameModel().title,"MAKER A"));
        // Heard again: one row, not two.
        assert(networks.pass(&cam,1,90000));app->tick(91000);assert(app->alerts().count()==1);
    }
    {   // Families: a switch on the settings page turns one family's alerts off, at once, and back on.
        using K=lookout::LookoutApp;using S=lookout::SettingsApp;using D=lookout::DeviceTracker::Sighting;
        static const recon::BleWatchEntry ble[]={{recon::noCompany,"","BODY CAM",recon::watchAlert,0xFC81},{recon::noCompany,"","DRONE ID",recon::watchAlert,0xFFFA},
                                                 {recon::noCompany,"","ODD THING",recon::watchAlert,0xFE45}};
        static const recon::Watchlist list{nullptr,0,ble,3};
        static const uint8_t families[3]={lookout::family::ofLabel("BODY CAM"),lookout::family::ofLabel("DRONE ID"),lookout::family::ofLabel("ODD THING")};
        assert(families[0]==lookout::family::Cameras && families[1]==lookout::family::Drones && families[2]==lookout::family::Other);
        static NetworkTracker networks;static lookout::DeviceTracker devices;devices.watch(&list);
        skateboard::Input input;
        lookout::LookoutFeeds feeds{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list};feeds.families=families;feeds.familyCount=3;
        static K* app=new K(input,{480,320},feeds);
        D cam{{0x02,0,0,0,5,1},"",true,recon::noCompany,-50};cam.service=0xFC81;
        D drone{{0x02,0,0,0,5,2},"",true,recon::noCompany,-60};drone.service=0xFFFA;
        D odd{{0x02,0,0,0,5,3},"",true,recon::noCompany,-70};odd.service=0xFE45;
        const D all[]={cam,drone,odd};
        assert(devices.pass(all,3,0));app->tick(2000);
        assert(app->alerts().count()==3 && app->alertsTold()==1 && !std::strcmp(app->overviewModel().state,"BODY CAM"));
        // CAMERAS off: the camera leaves the list and the landing page at the next tick, with no new table.
        app->perform(K::OpenMenu);app->perform(K::MenuBase+1);assert(app->child()==K::Settings);
        app->perform(S::PageBase+S::Alerts);app->perform(S::actionFor(1));assert(!app->settings().values().cameras);
        app->tick(2100);
        assert(app->alerts().count()==2 && !std::strcmp(app->overviewModel().state,"DRONE ID"));
        // A camera heard while they are off is not told, and is not told late when they come back on.
        D second{{0x02,0,0,0,5,4},"",true,recon::noCompany,-40};second.service=0xFC81;
        const D more[]={cam,drone,odd,second};
        const uint32_t told=app->alertsTold();
        assert(devices.pass(more,4,2000));app->tick(4000);assert(app->alertsTold()==told && app->alerts().count()==2);
        app->perform(S::actionFor(1));app->tick(4100);
        assert(app->settings().values().cameras && app->alerts().count()==4 && app->alertsTold()==told);
        // A thing in no family is told whatever the switches say.
        for(std::size_t i=1;i<5;++i)app->perform(S::actionFor(i));
        app->tick(4200);
        assert(app->alerts().count()==1 && !std::strcmp(app->overviewModel().state,"ODD THING"));
    }
    {   // SPECTRUM is in the menu only once the firmware has given the page its room. It opens as a page of
        // Lookout's, a recording or not, and the sweeps handed to it are what it draws.
        using K=lookout::LookoutApp;using S=lookout::SettingsApp;using Report=lookout::DriveReport;using P=lookout::SpectrumPage;
        auto room=std::make_unique<lookout::SpectrumRoom>();
        for(const skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;K app(input,size,{});
            app.perform(K::OpenMenu);app.perform(K::MenuBase+3);assert(!app.spectrumOpen() && app.sectionMenuModel().count==8);
            app.spectrumRoom(room.get());
            const auto& menu=app.sectionMenuModel();
            static constexpr const char* order[]={"CHANNELS","SPECTRUM","CAPTURE","FIND","HISTORY","FILES","STATUS","SETTINGS","GLOSSARY"};
            assert(menu.count==9 && !menu.tiles[1].note[0]);for(unsigned i=0;i<9;++i)assert(!std::strcmp(menu.tiles[i].label,order[i]));
            app.perform(K::MenuBase+3);
            assert(app.spectrumOpen() && app.spectrum().band()==0 && !app.spectrum().onHold() && !app.tick(1000));
            // A sweep from the radio side is drawn; one of the other band is not.
            auto taking=std::make_unique<lookout::spectrum::Sweep>(0);
            for(std::size_t s=0;s<taking->band().steps();++s)taking->next();
            app.spectrum().row(*taking);assert(app.tick(1100));
            // A new sweep repaints the plots and nothing else, and the buttons stay live; anything else repaints it all.
            {const auto again=app.refreshed();const auto plots=P::moving(skateboard::navBarContent(size));
             assert(again.keepInput && again.damage.y==plots.y && again.damage.h==plots.h && again.damage.w==size.width && again.damage.y+again.damage.h<=skateboard::navBarBounds(size).y);}
            assert(!app.tick(1200) && room->shown.sweeps()==1 && app.refreshed().damage.w==0);
            // The firmware can stop the page (a phone is linked) and say what goes on meanwhile; each is drawn at once.
            app.spectrum().trouble("PHONE LINK CLOSING");assert(app.spectrum().blocked() && app.tick(1210) && !app.tick(1220));
            app.spectrum().note("PHONE LINK PAUSED");assert(app.tick(1230));
            app.spectrum().trouble(nullptr);assert(!app.spectrum().blocked() && app.tick(1240) && !app.tick(1250));
            app.beginFrame();
            // The band, HOLD and CLEAR are the page's own; the radio side reads them.
            app.perform(P::High);assert(app.spectrum().band()==1 && room->shown.bandIndex()==1 && room->shown.sweeps()==0);
            app.spectrum().row(*taking);assert(!app.tick(1300) && room->shown.sweeps()==0);
            app.perform(P::Hold);assert(app.spectrum().onHold());app.perform(P::Hold);assert(!app.spectrum().onHold());
            const uint32_t forgets=app.spectrum().forgets();app.perform(P::Forget);assert(app.spectrum().forgets()==forgets+1);
            // A finger on the plots picks a place; the arrow leaves, and so does the bar.
            const auto l=P::layout(skateboard::navBarContent(size));
            const skateboard::Point plot{size.width/2,l.hills.y+l.hills.h/2};
            const auto picked=app.dispatch({skateboard::PointerPhase::Down,plot,input.generation()},true);
            assert(picked>=lookout::SpectrumApp::PlaceBase);app.perform(picked);assert(app.spectrum().state().chosen>=0 && app.spectrumOpen());
            app.dispatch({skateboard::PointerPhase::Up,plot,input.generation()},true);
            const skateboard::Point arrow{10,10};
            app.dispatch({skateboard::PointerPhase::Down,arrow,input.generation()},true);
            const auto out=app.dispatch({skateboard::PointerPhase::Up,arrow,input.generation()},true);
            assert(out==skateboard::exitAction);app.perform(out);assert(!app.spectrumOpen());
            app.perform(K::MenuBase+3);assert(app.spectrumOpen() && app.spectrum().band()==1 && !app.spectrum().onHold());
            app.perform(K::BarHome);assert(!app.spectrumOpen());
            app.spectrumRoom(nullptr);app.perform(K::OpenMenu);assert(app.sectionMenuModel().count==8);
        }
        skateboard::Input input;K app(input,{480,320},{});app.spectrumRoom(room.get());
        Report ready;ready.stage=Report::Ready;ready.card=1;ready.fixed=true;
        app.driveReport(ready);app.tick(2000);
        app.perform(K::OpenMenu);app.perform(K::MenuBase+1);app.perform(S::PageBase+S::Recording);app.perform(S::actionFor(0));
        app.driveReport(ready);app.tick(3000);assert(app.recording());
        app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+3);assert(app.spectrumOpen() && app.recording());
    }
    {   // AUTO REC: one recording started by itself on a fix, and not started again once stopped by hand.
        using K=lookout::LookoutApp;using S=lookout::SettingsApp;using D=lookout::DriveApp;using Report=lookout::DriveReport;
        skateboard::Input input;K app(input,{480,320},{});
        Report ready;ready.stage=Report::Ready;ready.card=1;ready.fixed=true;
        app.driveReport(ready);app.tick(2000);assert(!app.recording());
        app.perform(K::OpenMenu);app.perform(K::MenuBase+1);app.perform(S::PageBase+S::Recording);app.perform(S::actionFor(0));
        assert(app.settings().autoRec());
        Report noFix=ready;noFix.fixed=false;
        app.driveReport(noFix);app.tick(4000);assert(!app.recording());
        app.driveReport(ready);app.tick(6000);assert(app.recording() && app.drive().automatic());
        auto writing=ready;writing.stage=Report::Writing;writing.dated=true;
        app.driveReport(writing);
        assert(app.navModel().items[3].role==skateboard::Role::Danger);
        app.perform(K::BarDrive);assert(app.recording() && app.drive().page()==D::Live);
        app.perform(D::Primary);assert(app.drive().page()==D::Stop && app.recording());
        app.perform(D::Yes);assert(!app.recording() && app.drive().waitingForFinish());
        auto saved=writing;saved.stage=Report::Saved;saved.csv=3;saved.track=1;
        app.driveReport(saved);app.tick(8000);assert(!app.recording() && app.drive().page()==D::Saved);
        assert(app.navModel().items[3].role==skateboard::Role::Count);
        app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+1);
        app.perform(S::PageBase+S::Recording);app.perform(S::actionFor(0));app.tick(10000);app.perform(S::actionFor(0));app.tick(12000);assert(app.recording());   // Off and on arms it again.
    }
    {   // CHARGE MODE held on BOOT: a drive is ended as STOP ends it, wherever the screen is, and the bar says so.
        using K=lookout::LookoutApp;using D=lookout::DriveApp;using Report=lookout::DriveReport;
        skateboard::Input input;K app(input,{480,320},{});
        Report ready;ready.stage=Report::Ready;ready.card=1;ready.fixed=true;
        app.driveReport(ready);app.perform(K::BarDrive);app.perform(D::Primary);assert(app.recording());
        app.perform(K::BarHome);app.stopDrive();assert(!app.recording() && app.drive().waitingForFinish());
        app.stopDrive();assert(!app.recording());                                    // Nothing to stop: nothing happens.
        app.tell("CHARGE MODE","LET GO OF BOOT");assert(!app.notices().empty() && !std::strcmp(app.notices().front().title,"CHARGE MODE"));
    }
    {   // FILES: asks for a list when opened, shows what it is handed, and asks for a delete only of a file not being written.
        using K=lookout::LookoutApp;using F=lookout::FilesApp;
        skateboard::Input input;K app(input,{480,320},{});
        const uint32_t before=app.files().wantsList();
        app.perform(K::OpenMenu);app.perform(K::MenuBase+2);
        assert(app.child()==K::Files && app.files().wantsList()==before+1 && app.files().count()==0);
        const F::Entry on[]={{"lookout_wardrive_002.csv",28430,true},{"lookout_wardrive_001.csv",26964,false},{"skateboard_matches_040.csv",512,false}};
        app.tick(2000);assert(!app.tick(2010));                                                        // Nothing new: nothing to draw.
        app.filesList(on,3,43,1234,true);assert(app.files().count()==3 && app.tick(2020));             // The list came: the page is drawn again.
        app.perform(F::RowBase+0);assert(app.files().page()==F::File);
        app.perform(F::ButtonA);assert(app.files().page()==F::File && !app.files().wantsDelete());      // Being written: no delete.
        app.perform(F::Navigate);app.perform(F::RowBase+1);app.perform(F::ButtonA);assert(app.files().page()==F::Remove);
        app.perform(F::No);assert(app.files().page()==F::File && !app.files().wantsDelete());
        app.perform(F::ButtonA);app.perform(F::Yes);
        assert(app.files().page()==F::Files && app.files().wantsDelete() && !std::strcmp(app.files().wantsDelete(),"lookout_wardrive_001.csv"));
        const uint32_t asked=app.files().wantsList();
        app.files().deleted();assert(!app.files().wantsDelete() && app.files().wantsList()==asked+1);  // Deleted: a fresh list is wanted.
        const F::Entry after[]={{"lookout_wardrive_002.csv",28430,true},{"skateboard_matches_040.csv",512,false}};
        app.files().list(after,2,42,1207,true);assert(app.files().count()==2);
        // DELETE OLD LOGS asks first; yes sets what the product reads, and the page says how many went.
        app.perform(F::Primary);assert(app.files().page()==F::Purge && !app.files().wantsPurge());
        app.filesList(after,2,42,1207,true); // A delayed directory refresh may arrive while confirmation is open.
        assert(app.files().page()==F::Purge && !app.files().wantsPurge());
        app.perform(F::No);assert(app.files().page()==F::Files && !app.files().wantsPurge());
        app.perform(F::Primary);app.perform(F::Yes);assert(app.files().page()==F::Files && app.files().wantsPurge());
        {const uint32_t want=app.files().wantsList();app.files().purged(40);assert(!app.files().wantsPurge() && app.files().wantsList()==want+1);}
        app.files().list(nullptr,0,0,0,false);assert(app.files().count()==0);                          // No card.
        app.perform(skateboard::exitAction);assert(app.child()==K::None && app.page()==K::Menu);
    }
    // CAPTURE with a real capture source, including the largest loss count.
    for(auto size:{skateboard::Size{320,480},skateboard::Size{480,320}}) {
        using K=lookout::LookoutApp;using R=lookout::ReconApp;
        skateboard::Input input;K app(input,size,{});
        static R::CaptureStatus now;now={};now.card=true;now.file=-1;
        static int turned;turned=0;
        app.captureSource([](void*){return now;},[](void*,bool on){++turned;now.running=on;if(on){now.file=7;now.channel=1;}},nullptr);
        app.perform(K::OpenMenu);
        assert(app.sectionMenuModel().tiles[3].state!=skateboard::Availability::Unavailable);
        app.perform(K::WifiBase+7);assert(app.child()==K::Recon && app.recon().page()==R::Capture);
        struct Words final : skateboard::Painter {
            std::vector<std::string> seen;
            void fill(skateboard::Rect,uint16_t) override {}
            void text(skateboard::Rect r,const char* t,uint16_t,int scale) override {
                if(!t)return;
                seen.emplace_back(t);
                if(std::strstr(t,"LOST")) {
                    const int fit=skateboard::fitScale(r,t,scale);
                    assert(int(std::strlen(t))*6*fit<=r.w && 7*fit<=r.h);
                }
            }
            bool has(const char* w) const {for(const auto& s:seen)if(s==w)return true;return false;}
        };
        {Words w;app.paint(w,size,app.theme());assert(w.has("IDLE") && w.has("NONE") && w.has("START") && !w.has("HOP"));}
        app.perform(R::Record);assert(turned==1 && now.running);
        now.frames=1234;now.bytes=3*1048576+524288;now.seconds=75;app.tick(2000);
        {Words w;app.paint(w,size,app.theme());assert(w.has("CAPTURING") && w.has("1234") && w.has("3.5 MB") && w.has("01:15") && w.has("CAP 007") && w.has("STOP"));}
        now.lost=9;app.tick(4000);
        {Words w;app.paint(w,size,app.theme());assert(w.has("9 LOST"));}
        now.lost=1000000;app.tick(6000);
        {Words w;app.paint(w,size,app.theme());assert(w.has("1000000 LOST"));}
        now.lost=UINT32_MAX;app.tick(8000);
        {Words w;app.paint(w,size,app.theme());assert(w.has("4294967295 LOST") && w.has("STOP"));}
        app.perform(R::Record);assert(turned==2 && !now.running);
        now.card=false;app.tick(10000);
        {Words w;app.paint(w,size,app.theme());assert(w.has("NO CARD"));}
    }
    {   // Drive is navigation. Its controls request recording and marking, and wait for writer acknowledgements.
        using K=lookout::LookoutApp;using D=lookout::DriveApp;using Report=lookout::DriveReport;
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;K app(input,size,{});
            Report report;report.stage=Report::Ready;report.card=1;
            app.driveReport(report);
            app.perform(K::BarDrive);
            assert(app.child()==K::Drive && app.navModel().selected==3 && !app.recording());
            app.perform(D::ButtonA);app.perform(D::ButtonA);
            assert(app.poiMarks()==1 && !std::strcmp(app.drive().frameModel().status[0].text,"POI QUEUED"));
            app.markResult(D::Mark::Logged);
            assert(!std::strcmp(app.drive().frameModel().status[0].text,"POI SAVED"));
            // A mark the log refuses says so; it is never shown as logged. The next mark starts again.
            app.perform(D::ButtonA);
            assert(app.poiMarks()==2 && !std::strcmp(app.drive().frameModel().status[0].text,"POI QUEUED"));
            app.markResult(D::Mark::Failed);
            assert(!std::strcmp(app.drive().frameModel().status[0].text,"POI FAILED"));
            app.perform(D::ButtonA);
            assert(app.poiMarks()==3 && !std::strcmp(app.drive().frameModel().status[0].text,"POI QUEUED"));
            app.markResult(D::Mark::Logged);
            app.perform(D::Primary);
            assert(app.recording() && !app.drive().automatic() && app.drive().page()==D::Live);
            report.stage=Report::WaitDate;report.fixed=true;
            app.driveReport(report);
            assert(!std::strcmp(app.overviewModel().tiles[1].value,"WAIT DATE") && app.navModel().items[3].role==skateboard::Role::Warning);
            app.perform(K::BarAlerts);assert(app.child()==K::Alerts && app.recording());
            app.perform(K::BarDrive);assert(app.drive().page()==D::Live && app.recording());
            app.perform(D::Primary);app.perform(D::No);assert(app.recording());
            report.stage=Report::Writing;report.dated=true;report.wifiRows=17;report.bleRows=5;report.elapsed=31;
            report.metres=100;
            app.driveReport(report);
            assert(!std::strcmp(app.drive().cardsModel().cards[3].value,"328 ft"));    // Feet under a thousand of them, miles from there.
            report.metres=987;
            app.driveReport(report);
            assert(!std::strcmp(app.drive().cardsModel().cards[3].value,"0.61 mi"));
            assert(app.navModel().items[3].role==skateboard::Role::Danger);
            {   // The strip says which bars are which channels, and what a full bar is.
                struct Strip : skateboard::Painter {
                    std::vector<std::string> said;
                    void fill(skateboard::Rect,uint16_t) override {}
                    void text(skateboard::Rect,const char* s,uint16_t,int) override {if(s)said.emplace_back(s);}
                    bool has(const char* s) const {return std::find(said.begin(),said.end(),s)!=said.end();}
                } strip;
                app.paint(strip,size,app.theme());
                for(const char* tick:{"1","6","11","36","100","149","2.4 GHz","5 GHz"})assert(strip.has(tick));
                assert(std::count_if(strip.said.begin(),strip.said.end(),[](const std::string& s){return s.rfind("PEAK ",0)==0;})==2);
            }
            using R=lookout::ReconApp;
            app.channelSource([](void*,uint8_t,uint16_t& rate,int8_t& signal){
                rate=4;signal=-52;return true;
            },nullptr);
            auto touch=[&](skateboard::Action wanted) {
                const auto hits=app.hits(size);
                for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x) {
                    const auto* hit=hits.find({x,y});
                    if(!hit || hit->action!=wanted)continue;
                    const skateboard::Point centre{hit->rect.x+hit->rect.w/2,hit->rect.y+hit->rect.h/2};
                    const auto generation=input.generation();
                    assert(app.dispatch({skateboard::PointerPhase::Down,centre,generation},true)==0);
                    assert(app.dispatch({skateboard::PointerPhase::Up,centre,generation},true)==wanted);
                    app.perform(wanted);
                    return;
                }
                assert(false && "visible action missing");
            };
            for(bool high:{true,false}) {
                touch(high?D::OpenHighBand:D::OpenLowBand);
                assert(app.recon().page()==R::Channels && app.recon().tab()==unsigned(high) && app.recon().showingFrames());
                touch(R::ChannelBase+1);
                touch(R::ViewWaterfall);
                assert(app.recon().tab()==unsigned(high) && app.recon().frameModel().tab==2);
                touch(R::ViewNetworks);
                assert(app.recon().frameModel().tab==0 && app.recording());
                touch(skateboard::exitAction);
                assert(app.child()==K::Drive && app.recording() && app.drive().live().elapsed==31 && app.drive().live().metres==987);
            }
            app.perform(D::Primary);app.perform(D::Yes);
            assert(!app.recording() && app.drive().waitingForFinish() && app.drive().page()==D::Live);
            report.stage=Report::Finishing;report.card=0;
            app.driveReport(report);
            assert(!std::strcmp(app.drive().live().label(),"REINSERT CARD"));
            report.stage=Report::Saved;report.card=1;report.csv=23;report.track=38;report.uploadable=true;report.metres=1050;
            app.driveReport(report);
            assert(app.drive().page()==D::Saved && app.drive().csv()==23 && app.drive().canUpload());
            assert(app.drive().frameModel().tabCount==0 && app.drive().cardsModel().count==4);
            touch(D::OpenSavedFiles);
            assert(app.child()==K::Files && app.files().listing().focused());
            assert(!std::strcmp(app.files().listing().csv,"lookout_wardrive_023.csv"));
            assert(!std::strcmp(app.files().listing().track,"lookout_track_038.gpx"));
            app.perform(skateboard::exitAction);
            assert(app.child()==K::Drive && app.drive().page()==D::Saved);
            assert(!std::strcmp(app.drive().cardsModel().cards[0].value,"17"));
            assert(!std::strcmp(app.drive().cardsModel().cards[1].value,"5"));
            assert(!std::strcmp(app.drive().cardsModel().cards[2].value,"00:31"));
            assert(!std::strcmp(app.drive().cardsModel().cards[3].value,"0.65 mi"));   // 1,050 m, in miles.
            auto ready=report;ready.stage=Report::Ready;ready.wifiRows=ready.bleRows=ready.elapsed=ready.metres=0;ready.uploadable=false;
            app.driveReport(ready);app.perform(D::ButtonA);
            assert(app.drive().page()==D::Saved && !app.drive().canUpload() && app.files().wantsUpload()==0);
            app.perform(K::BarHome);app.perform(K::BarDrive);assert(app.drive().page()==D::Saved);
            ready.uploadable=true;app.driveReport(ready);
            app.perform(D::ButtonA);assert(app.drive().page()==D::Upload && app.files().wantsUpload()==0);
            app.perform(D::Yes);
            assert(app.child()==K::Files && app.files().wantsUpload()==1 && app.files().uploadFromDrive());
            assert(!std::strcmp(app.files().uploadFile(),"lookout_wardrive_023.csv"));
            app.perform(K::BarDrive);app.perform(D::Primary);
            const auto& metrics=app.drive().cardsModel();
            assert(app.recording() && !app.drive().canUpload());
            assert(!std::strcmp(metrics.cards[0].value,"0") && !std::strcmp(metrics.cards[1].value,"0"));
            assert(!std::strcmp(metrics.cards[2].value,"00:00"));
            assert(!std::strcmp(metrics.cards[3].value,"0 ft"));
            app.perform(D::Primary);app.perform(D::Yes);
            Report empty;empty.stage=Report::Empty;empty.card=0;
            app.driveReport(empty);
            assert(app.drive().page()==D::Saved && !app.drive().canUpload() && app.drive().csv()<0);
        }
    }
    {   // Service and maker-data entries, and one that alerts only when its device stays.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;
        static const recon::BleWatchEntry ble[]={
            {0x004C,"","TAG",recon::watchCorroborate,0,0x1219,10},                    // maker, the bytes after it, alert after ten minutes
            {recon::noCompany,"","DRONE",recon::watchAlert,0xFFFA},                   // by service, at once
            {recon::noCompany,"Flipper","FLIPPER",recon::watchAlert},
        };
        static const recon::Watchlist list{nullptr,0,ble,3};
        static lookout::DeviceTracker tracker;tracker.watch(&list);
        static std::vector<uint32_t> told;
        tracker.onMarked([](void*,const recon::DeviceRow& r,uint16_t){told.push_back(r.id*10+(r.hit?1:0));},nullptr);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{nullptr,nullptr,&tracker.store(),&tracker.pins(),&list});
        const D tag{{0x02,0,0,0,2,1},"",true,0x004C,-60,0,0x1219},near{{0x02,0,0,0,2,2},"",true,0x004C,-50,0,0x1202},
                drone{{0x02,0,0,0,2,3},"",true,recon::noCompany,-70,0xFFFA},other{{0x02,0,0,0,2,4},"",true,recon::noCompany,-70,0xFEED};
        const D first[]={tag,near,drone,other};
        assert(tracker.pass(first,4,0));app->tick(2000);
        {
            const auto lease=tracker.store().acquire();const auto& r=lease->rows;
            assert(r[0].watch==1 && r[0].hit==0 && r[0].makerData==0x1219);         // Marked, not yet an alert.
            assert(r[1].watch==0 && r[3].watch==0 && r[3].service==0xFEED);          // The same maker with other bytes; another service.
            assert(r[2].watch==2 && r[2].hit==1 && tracker.alerted()==1);            // The drone is an alert at once.
        }
        assert(app->alertShowing() && !std::strcmp(app->notices().front().title,"DRONE") && !std::strcmp(app->notices().front().message,"HIGH ALERT"));
        app->perform(K::DismissAlert);
        // Nine minutes on it is still only marked; at ten, still heard, it is an alert and says why.
        const D again[]={tag};
        assert(tracker.pass(again,1,9*60000));app->tick(9*60000);
        assert(tracker.alerted()==1 && !app->alertShowing());
        // Ten minutes, but not heard in this pass: nothing yet.
        const D others[]={near};
        assert(tracker.pass(others,1,10*60000));assert(tracker.alerted()==1);
        assert(tracker.pass(again,1,10*60000+3000));app->tick(10*60000+4000);
        assert(tracker.alerted()==2 && tracker.store().acquire()->rows[0].hit==2 && tracker.matched()==2);
        assert(app->alertShowing() && !std::strcmp(app->notices().front().title,"TAG") && !std::strcmp(app->notices().front().message,"NEAR AGAIN"));
        auto said=[&](const char* title,const char* label)->std::string {
            app->perform(K::BarAlerts);
            std::string value="(not listed)";
            for(std::size_t i=0;i<app->alerts().count();++i) {
                app->perform(lookout::SectionApp::RowBase+i);
                const auto& d=app->alerts().detailModel();
                if(!std::strcmp(app->alerts().frameModel().title,title)) {
                    value="(no field)";
                    for(std::size_t f=0;f<d.count;++f)if(!std::strcmp(d.fields[f].label,label))value=d.fields[f].value;
                }
                app->perform(lookout::SectionApp::Navigate);
            }
            app->perform(K::BarHome);
            return value;
        };
        {   // The alert's page says in plain words what matched and why it is at its level.
            assert(said("TAG","REASON")=="10 MIN LATER" && said("TAG","MATCHED")=="BLE SIGNATURE");
            assert(said("DRONE","REASON")=="HIGH RULE" && said("DRONE","MATCHED")=="BLE SIGNATURE");
        }
        // Every wording is drawn at the page's full text size, in both orientations.
        for(const skateboard::Size size: {skateboard::Size{480,320},skateboard::Size{320,480}}) {
            using A=lookout::AlertsApp;
            skateboard::Input in;A page(in,skateboard::navBarContent(size));
            page.perform(lookout::SectionApp::RowBase);assert(page.page()==A::Alert);
            const int scale=page.theme().textScale,width=page.detail().layout(page.contentSize()).fields[0].w;
            auto room=[&](const char* label){
                const int left=std::max(width*2/5,std::min(width*3/5,int(std::strlen(label))*6*scale+22));
                return (width-left-8)/(6*scale);
            };
            for(uint8_t m=A::ByMaker;m<=A::ByBleName;++m)assert(int(std::strlen(A::matchedWord(m)))<=room("MATCHED"));
            for(const auto& [evidence,persistence,minutes]:{std::tuple<uint8_t,bool,uint8_t>{2,true,10},{2,true,60},{2,false,0},{1,false,0},{0,false,10},{0,false,60},{0,false,0}}) {
                char reason[24];A::reasonWord(reason,sizeof reason,evidence,persistence,minutes);
                assert(int(std::strlen(reason))<=room("REASON"));
                // Raised by the places it came along to: said so, whatever the minutes.
                A::reasonWord(reason,sizeof reason,evidence,persistence,minutes,true);
                assert(int(std::strlen(reason))<=room("REASON") && (!persistence || !std::strcmp(reason,"CAME ALONG")));
            }
        }
        assert(app->alerts().count()==2 && (told==std::vector<uint32_t>{10,31,11}));   // Told when marked, and again when it became an alert.
        assert(tracker.pass(again,1,11*60000) && tracker.alerted()==2);                // Once only.
        // An old HIGH is history, not proof it is still accompanying the owner.
        app->perform(K::DismissAlert);
        assert(tracker.pass(others,1,19*60000));app->tick(19*60000);
        assert(tracker.alerted()==2 && !app->alertShowing());
        assert(tracker.store().acquire()->rows[0].hit==2);                         // Keep historical severity.
        assert(tracker.pass(again,1,20*60000));app->tick(20*60000);
        assert(tracker.alerted()==2 && !app->alertShowing());                      // Recovery does not replay promotion.
        auto named=other;named.address[5]=5;named.name="Flipper TEST";named.service=0;
        assert(tracker.pass(&named,1,21*60000));app->tick(21*60000);
        assert(said("FLIPPER","MATCHED")=="BLE NAME" && said("FLIPPER","REASON")=="HIGH RULE");
    }
    {   // Fresh matches outrank historical HIGHs; ageing without a new table still redraws.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;
        static const recon::BleWatchEntry entries[]={
            {recon::noCompany,"","OLD HIGH",recon::watchAlert,0xFFFA},
            {recon::noCompany,"","NEW LOW",recon::watchCorroborate,0xFEED}};
        static const recon::Watchlist watch{nullptr,0,entries,2};
        static lookout::DeviceTracker tracker;tracker.watch(&watch);
        skateboard::Input input;K app(input,{480,320},{nullptr,nullptr,&tracker.store(),&tracker.pins(),&watch});
        const D old{{0x02,0,0,0,8,1},"",true,recon::noCompany,-40,0xFFFA};
        const D fresh{{0x02,0,0,0,8,2},"",true,recon::noCompany,-90,0xFEED};
        assert(tracker.pass(&old,1,1000));app.tick(1000);app.perform(K::DismissAlert);
        assert(tracker.pass(&fresh,1,61000));app.tick(61000);
        assert(!std::strcmp(app.overviewModel().state,"NEW LOW")); // Recent LOW displaces historical HIGH.
        assert(!std::strcmp(app.overviewModel().counts[3].label,"OLD HIGH") && !std::strcmp(app.overviewModel().counts[3].figure,"1"));
        app.perform(K::BarAlerts);
        assert(!std::strcmp(app.alerts().listModel().rows[0].label,"NEW LOW"));
        assert(!std::strncmp(app.alerts().listModel().rows[1].subtitle,"NOT RECENT ",11));
        assert(app.alerts().listModel().rows[1].signalRole==skateboard::Role::Muted);
        assert(app.alerts().listModel().rows[0].signalRole==skateboard::Role::AccentHigh);
        assert(!std::strstr(app.alerts().listModel().rows[0].subtitle,"NOT RECENT"));
        app.tick(120999);assert(!std::strstr(app.alerts().listModel().rows[0].subtitle,"NOT RECENT"));
        assert(app.tick(121000));
        assert(!std::strcmp(app.alerts().listModel().rows[0].label,"OLD HIGH"));
        assert(!std::strncmp(app.alerts().listModel().rows[0].subtitle,"NOT RECENT ",11));
        assert(tracker.pass(&fresh,1,122000));app.tick(122000);
        assert(!std::strcmp(app.alerts().listModel().rows[0].label,"NEW LOW") && !std::strstr(app.alerts().listModel().rows[0].subtitle,"NOT RECENT"));
        D many[14];for(unsigned i=0;i<14;++i){many[i]=old;many[i].address[5]=20+i;}
        assert(tracker.pass(many,14,123000));app.tick(123000);
        assert(tracker.pass(&fresh,1,184000));app.tick(184000);
        assert(app.alerts().count()==16);
        assert(!std::strcmp(app.alerts().listModel().rows[0].label,"NEW LOW")); // Fresh LOW survives bounded list admission.

    }
    {   // ACK takes an alert off the landing page and under the rest of the list, until it has been away or is raised again.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;using S=lookout::SectionApp;using A=lookout::AlertsApp;
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            static const recon::BleWatchEntry entries[]={
                {recon::noCompany,"","LOUD",recon::watchAlert,0xFFFA},{recon::noCompany,"","MIDDLE",recon::watchWarn,0xFEED},
                {recon::noCompany,"","QUIET",recon::watchCorroborate,0xFD5F}};
            static const recon::Watchlist watch{nullptr,0,entries,3};
            auto trackerRoom=std::make_unique<lookout::DeviceTracker>();auto& tracker=*trackerRoom;tracker.watch(&watch);tracker.alertAgainAfter(2);
            skateboard::Input input;auto appRoom=std::make_unique<K>(input,size,K::Feeds{nullptr,nullptr,&tracker.store(),&tracker.pins(),&watch});auto& app=*appRoom;
            K::Power power;power.wifiPasses=power.blePasses=1;
            auto near=[&](const D* list,std::size_t n,uint32_t at){app.tick(at-1);++power.wifiPasses;++power.blePasses;app.power(power);assert(tracker.pass(list,n,at));app.tick(at);};
            auto state=[&]{return std::string(app.overviewModel().state);};auto count=[&](int i){return std::string(app.overviewModel().counts[i].figure);};
            auto first=[&]{return std::string(app.alerts().listModel().rows[0].label);};
            const D loud{{0x02,0,0,0,12,1},"",true,recon::noCompany,-40,0xFFFA},middle{{0x02,0,0,0,12,2},"",true,recon::noCompany,-50,0xFEED},
                    quiet{{0x02,0,0,0,12,3},"",true,recon::noCompany,-60,0xFD5F};
            const D all[]={loud,middle,quiet};
            near(all,3,2000);
            assert(state()=="LOUD" && count(0)=="1" && count(1)=="1" && count(2)=="1");
            // Opened from the landing page and acknowledged there: its own notice goes with it, and the next worst has the band.
            app.perform(K::HomeMatch);assert(app.alerts().page()==A::Alert);app.perform(S::ButtonB);
            for(std::size_t i=0;i<app.notices().size();++i)assert(std::strcmp(app.notices().front().title,"LOUD"));
            app.perform(K::BarHome);
            assert(state()=="MIDDLE" && count(0)=="0" && count(1)=="1" && count(2)=="1");
            app.perform(K::BarAlerts);
            assert(first()=="MIDDLE" && app.alerts().count()==3 && !std::strcmp(app.alerts().listModel().rows[2].label,"LOUD"));
            assert(!std::strncmp(app.alerts().listModel().rows[2].subtitle,"SEEN HIGH",9));
            // Heard again and again it stays acknowledged.
            near(all,3,30000);near(all,3,90000);app.perform(K::BarHome);assert(state()=="MIDDLE" && count(0)=="0");
            // ACK ALL: nothing left, which is not the same as nothing near. The button goes.
            app.perform(K::BarAlerts);assert(!std::strcmp(app.alerts().frameModel().primary.label,"ACK ALL"));
            app.perform(S::Primary);assert(app.alerts().unseen()==0 && app.alerts().count()==3 && app.notices().empty());
            assert(!app.alerts().frameModel().primary.label || !app.alerts().frameModel().primary.label[0] || app.alerts().frameModel().primary.state==skateboard::Availability::Hidden);
            app.perform(K::BarHome);
            assert(state()=="ALL SEEN" && !std::strcmp(app.overviewModel().detail,"3 STILL NEARBY") && count(0)=="0" && count(1)=="0" && count(2)=="0");
            app.perform(app.overviewModel().action);assert(app.child()==K::Alerts);app.perform(K::BarHome);
            // An acknowledged one that goes quiet is not counted as an old high either, and its page still has it.
            near(&quiet,1,160000);assert(state()=="ALL SEEN" && count(3)=="0");
            app.perform(K::OldHighHistory);assert(app.alerts().count()==1);app.perform(K::BarHome);
            // Away for two minutes, then back: new again, on the page and as a notice. One never away is not.
            near(&quiet,1,205000);assert(app.notices().empty());
            const D back[]={loud,quiet};near(back,2,212000);
            assert(state()=="LOUD" && count(0)=="1" && count(2)=="0" && app.notices().size()==1);
            // Taken back by hand.
            app.perform(K::HomeMatch);app.perform(S::ButtonB);app.perform(S::ButtonB);app.perform(K::BarHome);assert(state()=="LOUD");
            // A scan at fault is said before ALL SEEN.
            app.perform(K::BarAlerts);app.perform(S::Primary);app.perform(K::BarHome);assert(state()=="ALL SEEN");
            power.bleFailed=true;app.power(power);app.tick(212100);assert(state()=="CHECK SCAN");
        }
    }
    {   // ACK ALL is for what was listed when the finger went down: one that arrives under it is not swallowed.
        using A=lookout::AlertsApp;
        skateboard::Input input;auto room=std::make_unique<A>(input,skateboard::Size{480,274});auto& app=*room;
        A::LiveAlert two[2]{};two[0].key=1;two[1].key=2;
        for(int i=0;i<2;++i){two[i].kind="BLE";two[i].evidence=2;two[i].signal=-50;two[i].address[5]=uint8_t(i+1);std::snprintf(two[i].why,sizeof two[i].why,"ENTRY %d",i);}
        app.live(two,1);app.open(A::Alerts);
        const skateboard::Rect button=[&]{const auto hits=app.hits({480,274});for(int y=273;y>=0;--y)for(int x=479;x>=0;--x)if(hits.at({x,y})==lookout::SectionApp::Primary)return skateboard::Rect{x,y,1,1};return skateboard::Rect{};}();
        assert(button.w);
        const skateboard::Point at{button.x-6,button.y-6};
        app.dispatch({skateboard::PointerPhase::Down,at,input.generation()},true);
        app.live(two,2);app.perform(lookout::SectionApp::Primary);assert(app.unseen()==2);
        app.dispatch({skateboard::PointerPhase::Down,at,input.generation()},true);
        app.perform(lookout::SectionApp::Primary);assert(app.unseen()==0);
        // The level rising ends it at once: a tracker that has stayed is not the one that was acknowledged.
        app.live(two,2);assert(app.unseen()==0);
        two[0].evidence=1;A::LiveAlert low=two[1];low.evidence=0;low.address[5]=9;low.key=9;
        app.live(&low,1);app.perform(lookout::SectionApp::Primary);assert(app.unseen()==0);
        low.evidence=2;app.live(&low,1);assert(app.unseen()==1);
    }
    {   // A live count opens its own list, and back leads home.
        using K=lookout::LookoutApp;
        lookout::NetworkTracker networks;lookout::DeviceTracker devices;lookout::DeviceTracker clients;lookout::ProbeTracker probes;
        skateboard::Input input;K::Feeds feeds;feeds.networks=&networks.store();feeds.devices=&devices.store();feeds.clients=&clients.store();feeds.probes=&probes.store();
        auto room=std::make_unique<K>(input,skateboard::Size{320,480},feeds);auto& app=*room;
        const lookout::NetworkTracker::Sighting one=heard(1,"ONE",-50),two[]={heard(1,"ONE",-50),heard(2,"TWO",-60)};
        assert(networks.pass(two,2,1000));app.tick(2000);assert(!std::strcmp(app.overviewModel().more[0].figure,"2"));
        assert(networks.pass(&one,1,50000));app.tick(50000);assert(!std::strcmp(app.overviewModel().more[0].figure,"2"));
        assert(networks.pass(&one,1,62000));assert(app.tick(62000));assert(!std::strcmp(app.overviewModel().more[0].figure,"1"));   // Still listed, not heard for a minute: not now.
        const lookout::ReconApp::Page pages[]={lookout::ReconApp::Networks,lookout::ReconApp::Devices,lookout::ReconApp::Clients,lookout::ReconApp::Probes};
        for(int i=0;i<4;++i) {
            assert(app.overviewModel().more[i].action);app.perform(app.overviewModel().more[i].action);
            assert(app.child()==K::Recon && app.recon().page()==pages[i]);
            app.perform(skateboard::exitAction);assert(app.child()==K::None && app.page()==K::Home);
        }
    }
    {   // Home: stale history never conceals scan health or pretends to be current.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            const recon::BleWatchEntry entry{recon::noCompany,"","TAG",recon::watchAlert,0xFFFA};
            const recon::Watchlist watch{nullptr,0,&entry,1};lookout::DeviceTracker tracker;tracker.watch(&watch);
            skateboard::Input input;K app(input,size,{nullptr,nullptr,&tracker.store(),&tracker.pins(),&watch});
            const D target{{0x02,0,0,0,10,1},"",true,recon::noCompany,-45,0xFFFA};
            assert(tracker.pass(&target,1,1000));app.tick(1000);app.perform(K::DismissAlert);
            assert(!std::strcmp(app.overviewModel().state,"TAG"));
            app.perform(K::BarAlerts);
            assert(app.alerts().listModel().rows[0].signalRole==skateboard::Role::Success);
            app.perform(K::BarHome);
            app.tick(61000);assert(!std::strcmp(app.overviewModel().state,"STARTING"));
            assert(!std::strcmp(app.overviewModel().counts[3].figure,"1"));
            K::Power power;power.wifiPasses=1;power.blePasses=1;app.power(power);app.tick(61001);
            assert(!std::strcmp(app.overviewModel().state,"CLEAR") && !std::strcmp(app.overviewModel().detail,"NO RECENT MATCHES"));
            power.bleFailed=true;app.power(power);app.tick(61002);
            assert(!std::strcmp(app.overviewModel().state,"CHECK SCAN"));
            app.perform(K::OldHighHistory);assert(app.alerts().count()==1);
            assert(!std::strncmp(app.alerts().listModel().rows[0].subtitle,"NOT RECENT ",11));
            D crowd[13];for(unsigned i=0;i<13;++i){crowd[i]=target;crowd[i].address[5]=20+i;}
            assert(tracker.pass(crowd,13,61500));app.tick(61500);
            app.perform(lookout::SectionApp::RowBase); // Detail restores normal data, retaining this older target beyond the list cap.
            app.perform(lookout::SectionApp::Navigate);
            assert(app.alerts().count()==1 && !std::strcmp(app.alerts().frameModel().title,"OLD HIGH"));
            app.perform(lookout::SectionApp::RowBase);
            app.perform(lookout::SectionApp::ButtonA);
            uint8_t address[6];assert(app.alerts().huntTarget(address));
            assert(!std::memcmp(address,target.address,6));
            assert(tracker.pass(&target,1,62000));app.tick(62000);
            assert(app.alerts().huntTarget(address) && !std::memcmp(address,target.address,6));
            app.perform(K::BarHome);
            assert(!std::strcmp(app.overviewModel().state,"TAG") && !std::strcmp(app.overviewModel().counts[3].figure,"0"));
            assert(app.overviewModel().tiles[0].role==skateboard::Role::Warning); // Live alert plus failed-radio warning.
            app.perform(K::BarAlerts);assert(app.alerts().count()==14); // Normal list restores after history.
        }
    }
    {   // A delayed notification is tied to its source and repaints when its displayed age changes.
        using D=lookout::DeviceTracker::Sighting;using K=lookout::LookoutApp;
        struct Paint : skateboard::Painter {
            bool age=false,two=false;void fill(skateboard::Rect,uint16_t) override {}
            void text(skateboard::Rect,const char* s,uint16_t,int=1) override {if(s && !std::strcmp(s,"LAST HEARD 1m"))age=true;if(s && !std::strcmp(s,"LAST HEARD 2m"))two=true;}
        };
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            const recon::BleWatchEntry entry{recon::noCompany,"","TAG",recon::watchAlert,0xFFFA};
            const recon::Watchlist watch{nullptr,0,&entry,1};lookout::DeviceTracker tracker;tracker.watch(&watch);
            skateboard::Input input;K app(input,size,{nullptr,nullptr,&tracker.store(),&tracker.pins(),&watch});
            const D target{{0x02,0,0,0,9,1},"",true,recon::noCompany,-45,0xFFFA};
            assert(tracker.pass(&target,1,0));assert(tracker.pass(nullptr,0,119000));
            app.tick(119000);app.perform(K::MenuBase+2); // Static status page, with banner.
            assert(app.notices().front().tag==(0x80000000u|1u));
            Paint p;app.paint(p,size,app.theme());assert(p.age);
            assert(app.tick(120000));Paint q;app.paint(q,size,app.theme());assert(q.two);
        }
    }
    { // Header shortcuts open the correct visible settings row without changing either toggle.
        using K=lookout::LookoutApp;
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;K app(input,size,{});
            K::Power power;power.battery=75;power.card=1;power.gps=true;app.power(power);
            struct Paint : skateboard::Painter {void fill(skateboard::Rect,uint16_t) override {} void text(skateboard::Rect,const char*,uint16_t,int=1) override {}} painter;
            auto shortcut=[&](skateboard::Action wanted,bool child) {
                app.paint(painter,size,app.theme());
                const auto& model=child?app.settings().frameModel():app.frameModel();
                const auto header=skateboard::frameLayout(skateboard::navBarContent(size),model,app.theme().textScale);
                int x=header.indicators.x;skateboard::Point at{};bool found=false;
                for(const auto& item:model.indicators)assert(item.symbol!=skateboard::Symbol::Phone);
                for(const auto& item:model.indicators)if(item.present()) {
                    const int width=skateboard::frame_detail::itemWidth(item,app.theme().textScale);
                    if(item.action==wanted){at={x+width/2,header.header.h/2};found=true;break;}
                    x+=width+skateboard::frame_detail::spacing(app.theme().textScale);
                }
                assert(found);const auto generation=input.generation();
                assert(app.dispatch({skateboard::PointerPhase::Down,at,generation},true)==0);
                const auto action=app.dispatch({skateboard::PointerPhase::Up,at,generation},true);
                assert(action==wanted);app.perform(action);
            };
            for(const bool fault:{false,true}) {
                power.card=fault?0:1;power.cardError=fault;app.power(power);app.tick(2000);
                shortcut(K::OpenFiles,false);assert(app.child()==K::Files);
                app.perform(K::BarHome);
                shortcut(K::OpenStatus,false);assert(app.child()==K::Status);
                app.perform(K::BarHome);
            }
            for(int gps=-1;gps<=1;++gps) {
                power.gps=gps>=0;power.fix=gps>0;app.power(power);
                shortcut(K::OpenGps,false);
                assert(app.child()==K::Status && app.status().page()==lookout::StatusApp::Gps);
                assert(!std::strcmp(app.status().cardsModel().cards[0].value,gps<0?"NOT HEARD":gps==0?"NO FIX":"FIX"));
                app.perform(K::OpenStatus);assert(app.status().page()==lookout::StatusApp::Status);
                app.perform(skateboard::exitAction);assert(app.status().page()==lookout::StatusApp::Gps);
                // Interleave tab changes and header taps many times. The same
                // tab stays a single breadcrumb and Back still reaches Home.
                for(unsigned i=0;i<32;++i){
                    app.perform(lookout::SectionApp::TabBase);
                    app.perform(K::OpenGps);
                }
                app.perform(skateboard::exitAction);assert(app.status().page()==lookout::StatusApp::Status);
                app.perform(skateboard::exitAction);assert(app.child()==K::None && app.page()==K::Home);
            }
            app.perform(K::OpenMenu);app.perform(K::MenuBase+1);shortcut(K::OpenGps,true);
            assert(app.status().page()==lookout::StatusApp::Gps);app.perform(K::BarHome);
            shortcut(K::OpenNodes,false);assert(app.child()==K::Connections);
            app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+1);
            shortcut(K::OpenNodes,true);assert(app.child()==K::Connections);
            app.perform(K::BarHome);
            app.perform(K::OpenMenu);const auto& menu=app.sectionMenuModel();
            const char* ordered[]={"CHANNELS","CAPTURE","FIND","HISTORY","FILES","STATUS","SETTINGS","GLOSSARY"};
            assert(menu.count==8);
            for(unsigned i=0;i<menu.count;++i)assert(!std::strcmp(menu.tiles[i].label,ordered[i]));
            // With nothing to capture with, CAPTURE is there but cannot be opened: never the desk's mock job.
            assert(menu.tiles[1].state==skateboard::Availability::Unavailable);
            app.perform(K::WifiBase+7);assert(app.child()!=K::Recon);
            app.perform(K::BarHome);app.perform(K::OpenMenu);
            for(auto action:{K::OpenNodes}) {
                app.perform(action);assert(app.child()==K::Connections);
                const auto& model=app.connections().model();
                assert(model.rows[0].focused);
                assert(!app.settings().nodes() && !app.settings().bridge());
                app.perform(K::BarHome);
            }
        }
    }
    { // The NODES strip: a tap that lands low under NODES or TAKE ALL opens a page, and never changes a setting.
        using K=lookout::LookoutApp;using C=lookout::ConnectionsApp;using namespace skateboard;
        for(auto screen:{Size{800,480},Size{320,480},Size{480,320}})for(bool takeAll:{false,true})for(bool loss:{false,true})for(const char* plan:{"BALANCE","CUSTOM"}) {
            Input input;const Size page=navBarContent(screen);C fleet(input,page);
            fleet.state(true,false,9,loss,0,loss,lookout::NodeScanState::Healthy,false,false,true,plan,takeAll);
            const HitList hits=fleet.hits(page);
            int planLeft=page.width,planRight=-1,right=-1;
            for(int y=0;y<page.height;++y)for(int x=0;x<page.width;++x) {
                const Action a=hits.at({x,y});
                if(a==C::NextPlan){planLeft=std::min(planLeft,x);planRight=std::max(planRight,x);}
                if(a>=C::ToggleNodes && a<=C::KeepNodes)right=std::max(right,x);
                if(a!=C::ToggleNodes && a!=C::ToggleTakeAll)continue;
                for(int below=y+1;below<page.height && below<=y+100;++below) {   // The whole strip under it, and some of the table.
                    const Action under=hits.at({x,below});
                    assert(under!=C::NextPlan && under!=C::AcceptLoss && under!=C::TogglePassive && under!=C::ToggleShare);
                    assert(under==a || under==C::OpenUpdate || under==C::OpenBridges || !under || (under&0xff000000u)==C::NodeBase);
                }
            }
            assert(planRight>=0 && planRight==right);                    // SCAN PLAN is there, and it is the right end.
        }
        {   // On the 4.3" board, through the whole app: the low tap leaves the plan as it was, and UPDATE is backed out of.
            Input input;const Size screen{800,480};K app(input,screen,{});app.perform(K::OpenNodes);
            assert(app.child()==K::Connections);
            const auto hits=app.hits(screen);
            for(Action above:{Action(C::ToggleNodes),Action(C::ToggleTakeAll)}) {
                int left=screen.width,rightmost=-1,bottom=-1;
                for(int y=0;y<screen.height;++y)for(int x=0;x<screen.width;++x)if(hits.at({x,y})==above){left=std::min(left,x);rightmost=std::max(rightmost,x);bottom=std::max(bottom,y);}
                assert(bottom>=0);
                const Point low{(left+rightmost)/2,bottom+20};
                const auto plan=app.settings().wifiDwell();const bool nodes=app.settings().nodes(),takeAll=app.settings().takeAll();
                const auto generation=input.generation();
                app.dispatch({PointerPhase::Down,low,generation},true);
                const Action taken=app.dispatch({PointerPhase::Up,low,generation},true);
                assert(taken==C::OpenUpdate || taken==C::OpenBridges);
                app.perform(taken);
                assert(app.settings().wifiDwell()==plan && app.settings().nodes()==nodes && app.settings().takeAll()==takeAll);
                app.perform(K::BarHome);app.perform(K::OpenNodes);assert(app.child()==K::Connections);
            }
        }
    }
    { // The table's figures are one size: a chip at 100 degrees or over is drawn as large as one under it, beside the rail too.
        using C=lookout::ConnectionsApp;using namespace skateboard;
        struct Sizes : Painter {
            int two=0,three=0,age=0,zero=0;
            void fill(Rect,uint16_t) override {}
            void text(Rect box,const char* label,uint16_t,int scale) override {
                scale=fitScale(box,label,scale);
                if(!std::strcmp(label,"95"))two=scale;
                if(!std::strcmp(label,"104"))three=scale;
                if(!std::strcmp(label,"77"))age=scale;
                if(!std::strcmp(label,"3110"))zero=scale;                 // An S31-Zero's build, beside its BT or BLE.
            }
        };
        for(auto screen:{Size{320,480},Size{480,320},Size{800,480}})for(std::size_t many:{std::size_t(3),std::size_t(26)}) {
            Input input;const Size page=navBarContent(screen);C fleet(input,page);
            lookout::NodeComings comings;const bool large=screen.height>=440 && screen.width>=720;fleet.follow(&comings,!large);   // As each board does: the handheld with every column.
            std::array<lookout::NodeDiagnostics,32> roster{};
            for(std::size_t i=0;i<many;++i) {
                roster[i].id[2]=uint8_t(i+1);roster[i].build=i<2?3110:29;roster[i].askedBluetooth=i<2;roster[i].askedClassic=i==0;roster[i].signal=-61;roster[i].ageMs=i?1000:77000;
                roster[i].chipSaid=true;roster[i].chipCelsius=i&1?40:35;              // 104 and 95 in Fahrenheit.
            }
            fleet.diagnostics(roster.data(),many);
            Theme read=fleet.theme();read.textScale=screen.height>=440 && screen.width>=720?3:2;   // As each board draws its pages.
            Sizes seen;fleet.paint(seen,page,read);
            assert(seen.two>=2 && seen.three==seen.two && seen.age==seen.two && seen.zero==seen.two);
            {   // Every column can be come to: the table goes sideways under the ID where the page does not hold it, and a row dragged so is not opened.
                struct Heads final : Painter {
                    int width=0,id=-1;std::vector<std::string> whole;
                    void fill(Rect,uint16_t) override {}
                    void text(Rect r,const char* s,uint16_t,int scale) override{
                        if(!s)return;
                        if(!std::strcmp(s,"ID"))id=r.x;
                        if(r.x>=0 && r.x+int(std::strlen(s))*6*scale<=width)whole.emplace_back(s);
                    }
                };
                const auto has=[&](const char* s){Heads h;h.width=page.width;fleet.paint(h,page,read);return std::find(h.whole.begin(),h.whole.end(),s)!=h.whole.end();};
                const auto idAt=[&]{Heads h;h.width=page.width;fleet.paint(h,page,read);return h.id;};
                const auto content=fleet.contentArea(page);const Size inner{content.w,content.h};
                const auto view=fleet.screen().rosterViewport(inner);const int sideways=fleet.screen().acrossLimit(inner);
                assert(large?sideways==0 && fleet.fleet().columnCount==9:sideways>0 && fleet.fleet().columnCount==10);
                assert(has("DEG F") && has("ID"));const int id=idAt();
                if(sideways) {
                    const int y=content.y+view.y+view.h/2;skateboard::Action opened=0;
                    const auto drag=[&](int from,int to,int dy) {
                        const auto send=[&](PointerPhase phase,int x,int at){const auto a=fleet.dispatch({phase,{x,at},input.generation()},true);if(fleet.liveScroll(a))fleet.perform(a);else if(a)opened=a;};
                        send(PointerPhase::Down,from,y);send(PointerPhase::Move,(from+to)/2,y+dy/2);send(PointerPhase::Move,to,y+dy);send(PointerPhase::Up,to,y+dy);
                    };
                    for(int i=0;i<4;++i)drag(page.width-20,20,4);
                    assert(!opened && fleet.fleet().across==sideways && fleet.fleet().offset==0 && has("Q") && has("RETRY") && idAt()==id);
                    fleet.diagnostics(roster.data(),many);assert(fleet.fleet().across==sideways);        // New figures do not move it.
                    if(many>20){drag(page.width/2,page.width/2+4,-60);assert(!opened && fleet.fleet().offset>0 && fleet.fleet().across==sideways);}
                    for(int i=0;i<4;++i)drag(20,page.width-20,4);
                    assert(!opened && fleet.fleet().across==0 && has("ROLE") && idAt()==id);
                }
            }
        }
    }
    { // The 4.3" board, which manages: its NODES strip has no SHARE POS and its bridges no Chameleon; the other switches are all there.
        using K=lookout::LookoutApp;using C=lookout::ConnectionsApp;using namespace skateboard;
        Input input;const Size size{800,480};K app(input,size,{});app.managerBoard();app.perform(K::OpenNodes);
        const auto offered=[&](Action wanted){for(int y=0;y<size.height;y+=3)for(int x=0;x<size.width;x+=3)if(app.hits(size).at({x,y})==wanted)return true;return false;};
        assert(!offered(C::ToggleShare) && offered(C::ToggleNodes) && offered(C::TogglePassive) && offered(C::ToggleTakeAll) && offered(C::NextPlan));
        app.perform(C::OpenBridges);assert(!offered(C::OpenUltra) && offered(C::BridgeWarDriveGo) && offered(C::BridgeBiscuit));
    }
    { // NODES off with nodes held is asked first: YES lets them go, NO, the back arrow and leaving keep them. On never asks, nor off with none held.
        using K=lookout::LookoutApp;using C=lookout::ConnectionsApp;using namespace skateboard;
        for(auto size:{Size{800,480},Size{320,480},Size{480,320}}) {
            Input input;K app(input,size,{});app.perform(K::OpenNodes);
            if(app.settings().nodes()){app.perform(C::ToggleNodes);assert(!app.settings().nodes());}   // None held: off at once.
            app.perform(C::ToggleNodes);assert(app.settings().nodes() && !app.connections().asking()); // On: at once.
            std::array<lookout::NodeDiagnostics,3> roster{};
            for(std::size_t i=0;i<roster.size();++i){roster[i].id[2]=uint8_t(i+1);roster[i].build=25;}
            roster[2].handheld=true;                                     // A handheld heard beside them is not one of the nodes let go.
            app.nodeDiagnostics(roster.data(),roster.size());
            struct Words : Painter {
                bool question=false,count=false;const char* want="";
                void fill(Rect,uint16_t) override {}
                void text(Rect r,const char* text,uint16_t,int scale=1) override {
                    if(!text)return;
                    const bool q=!std::strcmp(text,"NODES OFF?"),c=!std::strcmp(text,want);
                    if(q || c)assert(int(std::strlen(text))*6*scale<=r.w && 7*scale<=r.h);
                    question=question || q;count=count || c;
                }
            };
            const auto shown=[&](const char* want){Words w;w.want=want;app.paint(w,size,app.theme());return w.question && w.count;};
            const auto has=[&](Action wanted){const auto hits=app.hits(size);for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)if(hits.at({x,y})==wanted)return true;return false;};
            const auto tap=[&](Action wanted,bool lowest=false) {            // The first place that takes it, or the last: the header's arrow, or the question's NO.
                const auto hits=app.hits(size);Point point{};bool found=false;
                for(int y=0;y<size.height && (lowest || !found);++y)for(int x=0;x<size.width && (lowest || !found);++x)if(hits.at({x,y})==wanted){point={x,y};found=true;}
                assert(found);
                const auto generation=input.generation();
                app.dispatch({PointerPhase::Down,point,generation},true);
                const Action taken=app.dispatch({PointerPhase::Up,point,generation},true);
                assert(taken==wanted);app.perform(taken);
            };
            assert(!shown("LETS 2 NODES GO"));
            tap(C::ToggleNodes);                                         // Asked, and nothing changed yet.
            assert(app.settings().nodes() && app.connections().asking() && shown("LETS 2 NODES GO"));
            assert(has(C::LetNodesGo) && has(C::KeepNodes) && !has(C::ToggleNodes) && !has(C::NextPlan) && !has(C::NodeBase|1u));   // Only the answers, and the bar.
            app.nodeDiagnostics(roster.data(),1);assert(shown("LETS 1 NODE GO"));                // The number is the one held now.
            app.nodeDiagnostics(roster.data(),roster.size());
            tap(C::KeepNodes,true);assert(app.settings().nodes() && !app.connections().asking() && has(C::ToggleNodes));   // NO.
            app.perform(C::LetNodesGo);assert(app.settings().nodes());                           // A YES with no question is nothing.
            tap(C::ToggleNodes);assert(app.connections().asking());
            {   // The back arrow is a NO, and stays on the page.
                const auto before=app.settings().revision();
                tap(C::KeepNodes);assert(app.child()==K::Connections && app.settings().nodes() && app.settings().revision()==before && !app.connections().asking());
            }
            tap(C::ToggleNodes);assert(app.connections().asking());
            app.perform(K::BarHome);assert(app.settings().nodes() && !app.connections().asking());          // Leaving is a NO.
            app.perform(K::OpenNodes);assert(app.child()==K::Connections && !app.connections().asking() && has(C::ToggleNodes));
            tap(C::ToggleNodes);tap(C::LetNodesGo);                      // YES.
            assert(!app.settings().nodes() && !app.connections().asking() && !std::strcmp(app.connections().model().rows[0].state,"OFF"));
            tap(C::ToggleNodes);assert(app.settings().nodes() && !app.connections().asking());    // On again: not asked.
            app.nodeDiagnostics(roster.data()+2,1);                      // Only the handheld is heard: no node is held.
            tap(C::ToggleNodes);assert(!app.settings().nodes() && !app.connections().asking());
        }
    }
    { // Connections uses requested settings and observed state, never fixture connections.
        using K=lookout::LookoutApp;using C=lookout::ConnectionsApp;
        for(auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;K app(input,size,{});app.perform(K::OpenNodes);
            assert(app.child()==K::Connections && !app.connections().model().accept);
            using BridgeApp=lookout::SettingsApp::BridgeApp;
            using namespace skateboard;
            struct Labels : Painter {
                void fill(Rect,uint16_t) override {}
                void text(Rect r,const char* text,uint16_t,int scale=1) override {
                    if(text && (!std::strcmp(text,"FLEET") || !std::strcmp(text,"WARDRIVE GO") ||
                       !std::strcmp(text,"BISCUIT") || !std::strcmp(text,"PHONE BRIDGE") ||
                       !std::strcmp(text,"BRIDGE") || !std::strcmp(text,"OFF")))
                        assert(int(std::strlen(text))*6*scale<=r.w && 7*scale<=r.h);
                }
            } painter;
            auto tap=[&](Action action) {
                app.paint(painter,size,app.theme());
                const auto hits=app.hits(size);
                Point point{};bool found=false;
                for(int y=0;y<size.height && !found;++y)
                    for(int x=0;x<size.width && !found;++x)
                        if(hits.at({x,y})==action){point={x,y};found=true;}
                assert(found);
                const auto generation=input.generation();
                assert(app.dispatch({PointerPhase::Down,point,generation},true)==0);
                const auto accepted=app.dispatch({PointerPhase::Up,point,generation},true);
                assert(accepted==action);app.perform(accepted);
            };
            const auto& phone=app.connections().model().rows[1];
            assert(phone.selected==0 && !app.settings().bridge());
            tap(C::OpenBridges);                                                             // The bridges are a page behind the strip.
            tap(C::BridgeBiscuit);
            assert(phone.selected==2 && app.settings().bridge() && app.settings().bridgeApp()==BridgeApp::Biscuit);
            tap(C::BridgeWarDriveGo);
            assert(phone.selected==1 && app.settings().bridge() && app.settings().bridgeApp()==BridgeApp::WarDriveGo);
            app.perform(C::ToggleNodes);
            assert(app.settings().nodes());
            K::Power power;power.nodesOn=true;power.nodes=1;power.nodesMissing=true;power.bridge=3;app.power(power);
            assert(app.connections().model().accept==C::AcceptLoss);
            assert(!std::strcmp(app.connections().model().rows[1].state,"SENDING NETWORKS"));
            const auto content=navBarContent(size);
            const auto accept=app.connections().screen().acceptBounds(content);
            assert(accept.y+accept.h<=content.height);
            for(int scale:{1,2}) {
                auto theme=app.theme();theme.textScale=scale;app.paint(painter,size,theme);
            }
            const auto revision=app.settings().revision();
            tap(C::BridgeWarDriveGo);
            assert(app.settings().revision()==revision && !std::strcmp(phone.state,"SENDING NETWORKS"));
            tap(C::BridgeBiscuit);
            assert(phone.selected==2 && !std::strcmp(phone.state,"WAITING"));
            tap(C::OpenUltra);
            assert(app.connections().ultraOpen() && !app.wantsUltra());
            // A phone bridge already enabled suppresses the accessory connection action.
            app.perform(C::ToggleUltra);assert(!app.wantsUltra());
            tap(C::OpenBridgeSelector);
            assert(!app.connections().ultraOpen() && phone.focused && !app.connections().model().rows[0].focused);
            assert(app.settings().bridge() && phone.selected==2);
            tap(C::BridgeOff);
            assert(!app.settings().bridge() && phone.selected==0);
            tap(C::OpenUltra);
            tap(C::ToggleUltra);assert(app.wantsUltra());
            C::UltraStatus ultra;
            ultra.state=C::UltraState::Ready;
            ultra.info={0x0201,67,1,8};
            app.ultraStatus(ultra);
            struct UltraLabels:Painter {
                bool ready=false,battery=false,version=false,mode=false,slot=false;
                void fill(Rect,uint16_t) override {}
                void text(Rect,const char* word,uint16_t,int scale=1) override {
                    if(!word)return;
                    for(auto entry:{std::pair{"CONNECTED",&ready},{"67%",&battery},{"2.1",&version},
                                    {"READER",&mode},{"8",&slot}})
                        if(!std::strcmp(word,entry.first)){assert(scale==2);*entry.second=true;}
                }
            } labels;
            auto large=app.theme();large.textScale=2;app.paint(labels,size,large);
            assert(labels.ready && labels.battery && labels.version && labels.mode && labels.slot);
            tap(C::BackToFleet);assert(!app.wantsUltra());
            const auto before=app.acceptNodesRequests();app.perform(C::AcceptLoss);app.perform(C::AcceptLoss);
            assert(app.acceptNodesRequests()==before+1 && !app.connections().model().accept);
            power.nodes=0;app.power(power);assert(!app.connections().model().accept);
            power.nodes=1;app.power(power);assert(app.connections().model().accept==C::AcceptLoss); // A refused zero-node request must not prevent retry.
            power.nodes=0;app.power(power);
            power.nodesMissing=false;app.power(power);power.nodesMissing=true;app.power(power);
            app.perform(C::AcceptLoss);assert(app.acceptNodesRequests()==before+1); // Zero cannot be accepted.
            app.perform(C::ToggleNodes);assert(!app.settings().nodes() && !std::strcmp(app.connections().model().rows[0].state,"OFF"));
            app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+1);
            {   // SETTINGS > UPLOAD is the page FILES has. Its WI-FI + KEYS asks for the file, and back leads the same way
                // with nothing typed kept, and counts again.
                using F=lookout::FilesApp;
                const auto asked=app.uploadSettings().wantsStatus();const auto counts=app.files().wantsCount();
                app.perform(lookout::SettingsApp::OpenUploads);assert(app.child()==K::Files && app.files().page()==F::Upload && app.files().wantsCount()==counts+1 && app.files().frameModel().tabCount==0);
                app.perform(F::OpenKeys+F::Uploads::services);assert(app.child()==K::Uploads && app.uploadSettings().wantsStatus()==asked+1);
                app.perform(lookout::SectionApp::RowBase+2);assert(app.uploadSettings().page()==lookout::UploadSettingsApp::Typing);
                app.perform(lookout::SectionApp::KeyBase+11);app.perform(lookout::SectionApp::Navigate);   // A letter, then back: asked.
                assert(app.uploadSettings().page()==lookout::UploadSettingsApp::Ask);app.perform(lookout::SectionApp::No);
                assert(app.child()==K::Uploads && app.uploadSettings().page()==lookout::UploadSettingsApp::Fields);
                app.perform(skateboard::exitAction);assert(app.child()==K::Files && app.files().page()==F::Upload && !app.uploadSettings().edits().any() && app.files().wantsCount()==counts+2);
                // NO KEY leads straight to that key; WiGLE, which needs two values, to the page with both.
                using Up=lookout::UploadSettingsApp;
                app.perform(F::OpenKeys+1);assert(app.child()==K::Uploads && app.uploadSettings().page()==Up::Typing);app.perform(lookout::SectionApp::Navigate);assert(app.uploadSettings().page()==Up::Fields);app.perform(skateboard::exitAction);
                app.perform(F::OpenKeys+2);assert(app.uploadSettings().page()==Up::Typing);app.perform(lookout::SectionApp::Navigate);app.perform(skateboard::exitAction);
                app.perform(F::OpenKeys);assert(app.uploadSettings().page()==Up::Fields);app.perform(skateboard::exitAction);
                assert(app.child()==K::Files);app.perform(skateboard::exitAction);assert(app.child()==K::Settings);
                // How uploads stand is on SETTINGS' list once counted.
                {F::Uploads u;u.state=F::Uploads::Idle;u.network=true;u.service[0]={true,true,2,0,0,false};app.filesUploads(u);app.tick(3900000);assert(!std::strcmp(app.settings().topModel().rows[5].value,"2 DUE"));
                 app.filesUploads(F::Uploads{});app.tick(3900100);assert(!app.settings().topModel().rows[5].value[0]);}
                // Something typed and not saved: every way out asks first, and DISCARD goes where it was told.
                using U=lookout::UploadSettingsApp;
                auto typed=[&]{
                    app.perform(lookout::SettingsApp::OpenUploads);app.perform(F::OpenKeys+F::Uploads::services);assert(app.child()==K::Uploads);
                    app.uploadSettings().status(U::Card::NoFile);
                    app.perform(lookout::SectionApp::RowBase+2);app.perform(lookout::SectionApp::KeyBase+11);
                    const auto l=app.uploadSettings().keyboard().layout(app.uploadSettings().contentSize());
                    for(std::size_t i=0;i<l.count;++i)if(l.key[i].func==skateboard::KeyFunc::Accept)app.perform(lookout::SectionApp::KeyBase+i);
                    assert(app.uploadSettings().page()==U::Fields && app.uploadSettings().unsaved());
                };
                const struct {skateboard::Action out;K::Child to;} ways[]={{skateboard::exitAction,K::Files},{K::BarHome,K::None},{K::BarDrive,K::Drive},
                                                                          {K::OpenStatus,K::Status},{K::OpenFiles,K::Files},{K::OpenNodes,K::Connections}};
                for(const auto& way:ways) {
                    typed();
                    app.perform(way.out);assert(app.child()==K::Uploads && app.uploadSettings().page()==U::Ask && app.uploadSettings().edits().any());
                    app.perform(lookout::SectionApp::Navigate);assert(app.uploadSettings().page()==U::Fields && app.uploadSettings().edits().any());
                    app.perform(way.out);app.perform(lookout::SectionApp::No);
                    assert(app.child()==way.to && !app.uploadSettings().edits().any());
                    app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+1);assert(app.child()==K::Settings);
                }
                // SAVE, then out with no question while the card writes and after.
                typed();const auto saves=app.uploadSettings().wantsSave();
                app.perform(K::BarHome);app.perform(lookout::SectionApp::Yes);
                assert(app.child()==K::Uploads && app.uploadSettings().wantsSave()==saves+1);
                app.uploadSettings().saved(U::Card::Saved);app.perform(skateboard::exitAction);assert(app.child()==K::Files);app.perform(skateboard::exitAction);assert(app.child()==K::Settings);
            }
            {   // SETTINGS > NODE UPDATE opens, START is counted for the firmware, and back leads to SETTINGS.
                app.perform(lookout::SettingsApp::OpenNodeUpdate);assert(app.child()==K::NodeUpdate && app.nodeUpdate().wantsStart()==0);
                app.perform(lookout::SectionApp::Primary);assert(app.nodeUpdate().wantsStart()==1 && app.nodeUpdate().wantsStop()==0);
                app.perform(skateboard::exitAction);assert(app.child()==K::Settings);
                // Started to update: the page from anywhere, drawn when the firmware says something, STOP counted.
                app.perform(K::BarHome);assert(!app.onNodeUpdate());app.showNodeUpdate();assert(app.child()==K::NodeUpdate && app.onNodeUpdate());
                // Any way out is seen, so the firmware can bring the page back while it updates.
                app.perform(skateboard::exitAction);assert(!app.onNodeUpdate());app.showNodeUpdate();assert(app.onNodeUpdate());
                app.perform(K::BarHome);assert(!app.onNodeUpdate());app.showNodeUpdate();assert(app.onNodeUpdate());
                lookout::NodeUpdateApp::View view;view.running=true;view.counts.heard=3;app.nodeUpdateView(view);
                assert(app.tick(4000000));
                app.perform(lookout::SectionApp::Primary);assert(app.nodeUpdate().wantsStop()==1 && app.nodeUpdate().wantsStart()==1);
                // Held: nothing leads away, so no other page is drawn in between; STOP and a drag are still the page's.
                app.holdNodeUpdate(true);
                for(const skateboard::Action away:{skateboard::exitAction,skateboard::Action(K::BarHome),skateboard::Action(K::BarAlerts),skateboard::Action(K::BarNearby),
                                                   skateboard::Action(K::BarDrive),skateboard::Action(K::OpenFiles),skateboard::Action(K::OpenStatus),skateboard::Action(K::DismissAlert),
                                                   skateboard::Action(lookout::SectionApp::Navigate),skateboard::Action(K::OpenMenu)}) {
                    app.perform(away);assert(app.onNodeUpdate());
                }
                {const auto stops=app.nodeUpdate().wantsStop();lookout::NodeUpdateApp::View running;running.running=true;app.nodeUpdateView(running);
                 app.perform(lookout::SectionApp::Primary);assert(app.nodeUpdate().wantsStop()==stops+1 && app.onNodeUpdate());app.nodeUpdateView(lookout::NodeUpdateApp::View{});}
                app.holdNodeUpdate(false);
                app.nodeUpdateView(lookout::NodeUpdateApp::View{});
                app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+1);
            }
            {   // FILES > UPLOAD held the same way, for a board that stays up while it sends (the 4.3" board): its node
                // link is aside, so nothing leads away until the run is over. CANCEL is still the page's.
                using F=lookout::FilesApp;
                app.showUploads();assert(app.child()==K::Files && app.onUploads());
                app.perform(K::BarHome);assert(!app.onUploads());app.showUploads();assert(app.onUploads());   // Not held: left as ever.
                F::Uploads sending;sending.stays=true;sending.state=F::Uploads::Sending;sending.network=true;sending.job=sending.jobs=1;app.filesUploads(sending);
                app.holdUploads(true);
                for(const skateboard::Action away:{skateboard::exitAction,skateboard::Action(K::BarHome),skateboard::Action(K::BarAlerts),skateboard::Action(K::BarNearby),
                                                   skateboard::Action(K::BarDrive),skateboard::Action(K::OpenFiles),skateboard::Action(K::OpenStatus),skateboard::Action(K::DismissAlert),
                                                   skateboard::Action(lookout::SectionApp::Navigate),skateboard::Action(K::OpenMenu),
                                                   skateboard::Action(lookout::SectionApp::TabBase),skateboard::Action(lookout::SectionApp::TabBase+1)}) {
                    app.perform(away);assert(app.onUploads() && app.child()==K::Files);
                }
                {const auto cancels=app.files().wantsCancel();app.perform(lookout::SectionApp::Primary);assert(app.files().wantsCancel()==cancels+1 && app.onUploads());}
                // Let go once the run is over, and the page is left as ever.
                F::Uploads over;over.stays=true;over.state=F::Uploads::Idle;over.network=true;over.ended=F::Uploads::Done;app.filesUploads(over);
                app.holdUploads(false);
                app.perform(lookout::SectionApp::TabBase);assert(!app.onUploads() && app.child()==K::Files);
                app.perform(K::BarHome);assert(app.child()!=K::Files);
                app.perform(K::OpenMenu);app.perform(K::MenuBase+1);
            }
            app.perform(lookout::SettingsApp::OpenConnections);assert(app.child()==K::Connections);
            std::array<lookout::NodeDiagnostics,lookout::mostNodes> roster{};
            for(size_t i=0;i<roster.size();++i){roster[i].id[0]=2;roster[i].id[2]=uint8_t(i);roster[i].build=7;}
            roster[1].askedBluetooth=true;                                                   // The second listens for Bluetooth: its tile says so.
            app.nodeDiagnostics(roster.data(),roster.size());
            {   // The roster is a table, one row to a node under the strip of the page's switches; it drags up to the rest.
                const auto& fleet=app.connections().screen();
                const auto content=app.connections().contentArea(skateboard::navBarContent(size));const Size inner{content.w,content.h};
                Rect view=fleet.rosterViewport(inner);view.x+=content.x;view.y+=content.y;
                assert(fleet.table() && fleet.rosterLimit(inner)>0);
                struct Words final : Painter {
                    std::vector<std::pair<std::string,int>> seen;
                    void fill(Rect,uint16_t) override {}
                    void text(Rect,const char* s,uint16_t,int scale) override{if(s)seen.emplace_back(s,scale);}
                } words;
                app.paint(words,size,app.theme());
                bool first=false,second=false,last=false,blue=false,strip=false,bridges=false;
                for(const auto& [w,scale]:words.seen){
                    first=first||w=="020000";second=second||w=="020001";last=last||w=="02001F";
                    blue=blue||w=="BLE";strip=strip||w=="SHARE POS";bridges=bridges||w=="PHONE BRIDGE";
                }
                assert(first && second && !last && blue && strip && !bridges);               // The bridges have a page of their own.
                // One under the other: the first two rows.
                const auto hits=app.hits(size);const int each=fleet.rowHeight(inner);
                const auto top=hits.at({view.x+20,view.y+each/2}),next=hits.at({view.x+20,view.y+each+each/2});
                assert((top&0xff000000u)==C::NodeBase && (next&0xff000000u)==C::NodeBase && (top&255)==0 && (next&255)==1);
                // The strip sets SHARE POSITION and PASSIVE from here, and opens the bridges.
                const bool share=app.settings().sharePosition(),passive=app.settings().listenOnly();
                tap(C::ToggleShare);tap(C::TogglePassive);
                assert(app.settings().sharePosition()==!share && app.settings().listenOnly()==!passive);
                tap(C::ToggleShare);tap(C::TogglePassive);
                assert(app.settings().sharePosition()==share && app.settings().listenOnly()==passive);
                // SCAN PLAN is on the strip too: a tap is the next plan, the same setting SCANNING has, and four taps are back where it was.
                {const auto plan=app.settings().wifiDwell();tap(C::NextPlan);assert(app.settings().wifiDwell()==(plan+1)%lookout::wifidwell::Count);
                 for(int i=0;i<3;++i)tap(C::NextPlan);assert(app.settings().wifiDwell()==plan);}
                // Every switch of the strip is inside the page and clear of the table.
                for(size_t i=0;i<app.connections().fleet().controlCount;++i){const auto r=fleet.controlBounds(inner,i);
                    assert(r.x>=0 && r.w>20 && r.x+r.w<=inner.width && r.y+r.h<=fleet.rosterViewport(inner).y);}
                tap(C::OpenBridges);tap(C::BackToFleet);
                // Drag up by most of the room: on letting go, rows further down are at its head.
                const auto generation=input.generation();const int x=view.x+view.w/2;
                assert(app.dispatch({PointerPhase::Down,{x,view.y+view.h-10},generation},true)==0);
                for(int y=view.y+view.h-20;y>=view.y+10;y-=10){const auto a=app.dispatch({PointerPhase::Move,{x,y},generation},true);if(a)app.perform(a);}
                const auto end=app.dispatch({PointerPhase::Up,{x,view.y+10},generation},true);
                assert(end==C::EndRosterPan);app.perform(end);
                const auto moved=app.hits(size).at({view.x+20,view.y+each/2});
                assert((moved&0xff000000u)==C::NodeBase && int(moved&255)>0);
            }
            skateboard::Action node=0;
            for(int y=0;y<size.height && !node;++y){
                auto action=app.hits(size).at({26,y});
                if((action&0xff000000u)==C::NodeBase)node=action;
            }
            assert(node && (node&255)>0);tap(node);
            const auto selected=node&255;
            assert(app.connections().selectedNode()[2]==selected);
            app.fleetChannelSnapshot().scanTotals(149,{20,3,412});
            app.nodeDiagnostics(roster.data(),roster.size());
            struct Ink : Painter {
                std::vector<std::string> labels;
                void fill(Rect,uint16_t) override {}
                void text(Rect,const char* s,uint16_t,int) override{if(s)labels.emplace_back(s);}
            };
            auto shows=[&](const char* s){Ink ink;app.paint(ink,size,app.theme());return std::find(ink.labels.begin(),ink.labels.end(),s)!=ink.labels.end();};
            assert(shows("412") && shows("SWEEPS"));
            {   // How warm its chip is: on its own page with the unit, and UNKNOWN for a node that has not said; in the table the figure alone.
                const auto fact=[&]{const auto& f=app.connections().fleet();return std::string(f.facts[16].value);};
                const auto& f=app.connections().fleet();
                assert(f.factCount==18 && !std::strcmp(f.facts[16].label,"CHIP TEMP") && fact()=="UNKNOWN");
                roster[selected].chipSaid=true;roster[selected].chipCelsius=47;app.nodeDiagnostics(roster.data(),roster.size());
                assert(fact()=="117 F" && !std::strcmp(f.nodes[selected].cells[4],"117") && !std::strcmp(f.nodes[selected?0:1].cells[4],"-"));
                assert(f.columnCount==9 && !std::strcmp(f.columns[5].heading,"DEG F"));
                roster[selected].chipSaid=false;app.nodeDiagnostics(roster.data(),roster.size());assert(fact()=="UNKNOWN");
            }
            for(unsigned ch=1;ch<=37;++ch)app.fleetChannelSnapshot().scanTotals(ch,{1,0,9000+ch});
            app.nodeDiagnostics(roster.data(),roster.size());
            auto swipe=[&](int from,int to){
                const auto g=input.generation();
                app.dispatch({PointerPhase::Down,{100,from},g},true);
                for(auto phase:{PointerPhase::Move,PointerPhase::Up}){
                    auto a=app.dispatch({phase,{100,to},g},true);
                    if(a)app.perform(a);
                }
            };
            for(int drag=0;drag<12;++drag)swipe(size.height-66,74);
            assert(shows("9037"));
            app.nodeDiagnostics(roster.data(),roster.size());assert(shows("9037"));
            for(int drag=0;drag<12;++drag)swipe(74,size.height-66);
            assert(shows("BUILD"));
            std::swap(roster[0],roster[selected]);app.nodeDiagnostics(roster.data(),roster.size());
            assert(shows("412"));app.nodeDiagnostics(nullptr,0);assert(shows("NODE OFFLINE"));
            std::swap(roster[0],roster[selected]);app.nodeDiagnostics(roster.data(),roster.size());
            tap(C::BackToFleet);tap(node);assert(app.connections().selectedNode()[2]==selected);
            roster[selected].build=6;app.nodeDiagnostics(roster.data(),roster.size());
            assert(shows("REQUIRES NODE BUILD 7") && !shows("412"));
        }
    }
    {   // The backlight: down after the set time without a touch; a touch brings it back and does nothing else.
        using P=skateboard::PointerPhase;
        lookout::BacklightPolicy light;
        assert(light.level(500000,80)==80);                                          // Never, until told otherwise.
        light.after(60000);light.wake(1000);
        assert(light.level(60999,80)==80 && light.level(61000,80)==lookout::BacklightPolicy::dimPercent && light.level(61000,2)==2);
        assert(light.pointer(P::Down,70000) && light.level(70000,80)==80);           // The waking touch is swallowed, to its end,
        assert(light.pointer(P::Move,70100) && light.pointer(P::Up,70200));
        assert(!light.pointer(P::Down,71000) && !light.pointer(P::Up,71100));        // and the next one is an ordinary touch.
        assert(light.level(131099,80)==80 && light.level(131100,80)==lookout::BacklightPolicy::dimPercent);
        light.wake(140000);assert(light.level(140000,80)==80);                       // A notice wakes it without a touch.
        skateboard::Input input;lookout::LookoutApp app(input,{480,320},{});
        assert(app.dimAfterMs()==60000);                                             // DIM AFTER starts at one minute.
    }
    {   // A row and the list picker both return to the scrolled, sorted Nearby list.
        using K=lookout::LookoutApp;using R=lookout::ReconApp;
        skateboard::core::ClientTracker clients;lookout::ProbeTracker probes;
        skateboard::core::ClientTracker::Sighting rows[24]{};
        for(unsigned i=0;i<24;++i)rows[i]={{0x02,0,0,0,1,static_cast<uint8_t>(i)},"",true,recon::noCompany,static_cast<int8_t>(-40-int(i)),6};
        assert(clients.pass(rows,24,1000) && probes.pass(rows,24,1000));
        for(const skateboard::Size size:{skateboard::Size{320,480},skateboard::Size{480,320}}) {
            skateboard::Input input;lookout::LookoutFeeds feeds{};feeds.clients=&clients.store();feeds.probes=&probes.store();
            K app(input,size,feeds);app.tick(2000);
            auto tap=[&](skateboard::Action wanted) {
                const auto hits=app.hits(size);
                for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x) {
                    if(hits.at({x,y})!=wanted)continue;
                    const auto gen=input.generation();
                    assert(!app.dispatch({skateboard::PointerPhase::Down,{x,y},gen},true));
                    auto action=app.dispatch({skateboard::PointerPhase::Up,{x,y},gen},true);
                    assert(action==wanted);app.perform(action);return;
                }
                assert(false);
            };
            tap(K::BarNearby);
            for(auto list:{R::Clients,R::Probes}) {
                tap(R::ChooseList);assert(app.page()==K::Nearby && app.navModel().selected==2);
                tap(list==R::Clients?K::WifiBase+6:K::WifiBase+1);tap(R::SortNext);
                const auto viewport=app.recon().scrollViewport();const auto gen=input.generation();
                const skateboard::Point from{viewport.x+10,viewport.y+viewport.h-6},to{from.x,viewport.y+6};
                app.dispatch({skateboard::PointerPhase::Down,from,gen},true);
                app.perform(app.dispatch({skateboard::PointerPhase::Move,to,gen},true));
                app.perform(app.dispatch({skateboard::PointerPhase::Up,to,gen},true));
                const int offset=app.recon().scrollOffset();const std::string sort=app.recon().frameModel().tabs[1].label;
                assert(offset>0);
                tap(R::OpenBase);assert(app.recon().page()==(list==R::Clients?R::Client:R::Probe));
                const auto detail=app.recon().page();
                tap(K::OpenGps);tap(K::OpenFiles);tap(K::OpenStatus);
                tap(skateboard::exitAction);assert(app.child()==K::Files);
                tap(skateboard::exitAction);assert(app.child()==K::Status && app.status().page()==lookout::StatusApp::Gps);
                tap(skateboard::exitAction);assert(app.child()==K::Recon && app.recon().page()==detail);
                tap(R::Navigate);assert(app.recon().page()==list && app.recon().scrollOffset()==offset);
                tap(R::ChooseList);tap(K::Navigate);
                assert(app.recon().page()==list && app.recon().scrollOffset()==offset && sort==app.recon().frameModel().tabs[1].label);
                tap(K::BarHome);tap(K::BarNearby);assert(app.recon().page()==list);
            }
        }
    }
    {   // Missing and empty probe feeds are distinct; neither may expose fixture sightings.
        using K=lookout::LookoutApp;
        for(skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            NetworkTracker networks;lookout::ProbeTracker probes;
            for(bool available:{false,true}) {
                skateboard::Input input;
                K app(input,size,{&networks.store(),&networks.pins(),nullptr,nullptr,nullptr,
                                  available?&probes.store():nullptr});
                assert(app.valid());app.perform(K::BarNearby);app.perform(lookout::ReconApp::ChooseList);
                constexpr unsigned probeTile=3;
                const auto& tile=app.sectionMenuModel().tiles[probeTile];
                assert(tile.action==K::WifiBase+1 || !available);
                assert(tile.state==(available?skateboard::Availability::Available:skateboard::Availability::Unavailable));
                assert(!std::strcmp(tile.figure,available?"0":"NONE"));
                skateboard::MenuScreen menu(app.sectionMenuModel());
                const auto bounds=menu.tileBounds(skateboard::navBarContent(size),probeTile);
                assert(skateboard::fitScale({bounds.x+6,bounds.y+bounds.h/2,bounds.w-12,bounds.h*3/8},
                                            tile.figure,app.theme().textScale+1)==app.theme().textScale+1);
                assert(app.hits(size).at({bounds.x+bounds.w/2,bounds.y+bounds.h/2})==
                       (available?K::WifiBase+1:0));
                assert(app.recon().probeTotal()==0);
                app.perform(K::WifiBase+1);app.tick(2000);
                if(available) {
                    assert(app.child()==K::Recon && app.recon().page()==lookout::ReconApp::Probes);
                    assert(app.recon().shown()==0);
                    app.perform(skateboard::exitAction);
                } else assert(app.child()==K::None);
                assert(app.page()==(available?K::Home:K::Nearby));
                app.perform(K::BarHome);assert(app.page()==K::Home && app.child()==K::None);
            }
        }
    }
    {   // A network carrying the Remote ID flag, and devices heard asking for networks.
        using K=lookout::LookoutApp;using D=lookout::ProbeTracker::Sighting;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"BODY CAM"}};
        static const recon::NameWatchEntry names[]={{"","DRONE ID",recon::watchAlert,recon::networkRemoteId},{"Flock","FLOCK NAME",recon::watchCorroborate}};
        static const recon::Watchlist list{entries,1,nullptr,0,names,2};
        static NetworkTracker networks;static lookout::ProbeTracker probes;networks.watch(&list);probes.watch(&list);
        skateboard::Input input;
        static K* app=new K(input,{480,320},{&networks.store(),&networks.pins(),nullptr,nullptr,&list,&probes.store()});
        S plain=heard(1,"DRONE AP",-60);S drone=heard(2,"",-70);drone.flags=recon::networkRemoteId;
        const S pass1[]={plain,drone};
        assert(networks.pass(pass1,2,0));
        assert(networks.store().acquire()->rows[0].watch==0 && networks.store().acquire()->rows[1].watch==2 && networks.alerted()==1);
        // The flag stays once heard, though a later pass comes without it.
        S later=heard(2,"",-71);const S pass2[]={later};
        assert(networks.pass(pass2,1,3000) && networks.store().acquire()->rows[1].flags==recon::networkRemoteId);
        // Probes: a maker's address matches; a made-up address never does by address, but its asked-for name can.
        const D heard1[]={{{0x0A,0x0B,0x0C,0,0,1},"",false,recon::noCompany,-50},{{0x0A,0x0B,0x0C,0,0,2},"",true,recon::noCompany,-51},
                          {{0x02,0,0,0,0,3},"flock-1234",true,recon::noCompany,-52},{{0x02,0,0,0,0,4},"HOME",true,recon::noCompany,-53}};
        assert(probes.pass(heard1,4,0));
        {
            const auto lease=probes.store().acquire();const auto& r=lease->rows;
            assert(r[0].watch==1 && r[0].hit==1 && r[1].watch==0 && r[2].watch==3 && r[2].hit==0 && r[3].watch==0 && probes.alerted()==1);
        }
        app->tick(4000);
        assert(app->alerts().count()==3 && app->alertShowing());                     // The drone, the body camera's probe, the name.
        // PROBES shows the listener's table, not the mock probes: strongest first, opened by id.
        using R=lookout::ReconApp;namespace h=lookout::handheld;
        app->perform(K::DismissAlert);app->perform(K::DismissAlert);
        app->perform(K::BarHome);app->perform(K::BarNearby);app->perform(R::ChooseList);app->perform(K::WifiBase+1);app->tick(6000);   // PROBES is in Nearby.
        assert(app->recon().page()==R::Probes && app->recon().shown()==4);
        {   // A watched probe's row names its watchlist entry before what it asked for; a made-up address reads RANDOM.
            struct Rows final : skateboard::Painter {
                bool watched=false,plain=false;
                void fill(skateboard::Rect,uint16_t) override {}
                void text(skateboard::Rect,const char* t,uint16_t,int) override {
                    watched=watched || !std::strncmp(t,"BODY CAM  ANY NETWORK  ",23);plain=plain || !std::strcmp(t,"RANDOM");
                }
            } rows;
            app->paint(rows,{480,320},app->theme());assert(rows.watched && rows.plain);
        }
        app->perform(R::OpenBase+2);                                                  // The third strongest asked for a name on the list.
        assert(app->recon().page()==R::Probe);
        const D gone[]={{{0x0A,0x0B,0x0C,0,0,1},"DOCK",false,recon::noCompany,-49}};
        assert(probes.pass(gone,1,8000));app->tick(8000);
        const auto snapshot=probes.store().acquire();
        assert(app->recon().page()==R::Probe && snapshot && snapshot->count);
        assert(snapshot->rows[0].timesSeen==2 && !std::strcmp(snapshot->rows[0].name,"DOCK"));
        app->perform(R::Navigate);assert(app->recon().page()==R::Probes && app->recon().shown()==4);
    }
    {   // CLIENTS: devices heard exchanging data with a network, from the listener's table and never the fixture's.
        using K=lookout::LookoutApp;using R=lookout::ReconApp;using C=skateboard::core::ClientTracker;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"BODY CAM"}};
        static const recon::Watchlist list{entries,1};
        static NetworkTracker networks;static C clients;clients.watch(&list);
        skateboard::Input input;
        {   // Nothing listens: the tile cannot be opened, and the count reads nothing.
            lookout::LookoutFeeds none{&networks.store(),&networks.pins()};
            static K* closed=new K(input,{480,320},none);
            closed->perform(K::BarNearby);closed->perform(R::ChooseList);closed->perform(K::WifiBase+6);assert(closed->child()!=K::Recon && closed->recon().clientTotal()==0);
        }
        lookout::LookoutFeeds feeds{&networks.store(),&networks.pins(),nullptr,nullptr,&list};feeds.clients=&clients.store();
        static K* app=new K(input,{480,320},feeds);
        const S aps[]={heard(1,"HOME AP",-60),heard(2,"",-70)};
        assert(networks.pass(aps,2,0));
        char first[13],second[13],unlisted[13];
        skateboard::core::clientNetworkName(first,aps[0].bssid);skateboard::core::clientNetworkName(second,aps[1].bssid);
        const uint8_t elsewhere[6]={0x02,0,0x5E,0,0,9};skateboard::core::clientNetworkName(unlisted,elsewhere);
        const C::Sighting heard1[]={{{0x02,0,0,0,0,0x51},first,true,recon::noCompany,-40,6},{{0x0A,0x0B,0x0C,0,0,0x52},first,false,recon::noCompany,-55,6},
                                    {{0x04,0,0,0,0,0x53},second,false,recon::noCompany,-65,36},{{0x02,0,0,0,0,0x54},unlisted,true,recon::noCompany,-75,11}};
        assert(clients.pass(heard1,4,1000));
        assert(clients.store().acquire()->rows[1].watch==1 && clients.store().acquire()->rows[0].watch==0);   // A maker's address is tried; a made-up one is not.
        app->tick(4000);app->perform(K::DismissAlert);
        app->perform(K::BarHome);app->perform(K::BarNearby);app->perform(R::ChooseList);app->perform(K::WifiBase+6);app->tick(6000);   // CLIENTS is in Nearby.
        assert(app->child()==K::Recon && app->recon().page()==R::Clients && app->recon().shown()==4 && app->recon().clientTotal()==4);
        struct Words final : skateboard::Painter {
            const char* want[6]{};bool found[6]{};
            void fill(skateboard::Rect,uint16_t) override {}
            void text(skateboard::Rect,const char* t,uint16_t,int) override {for(int i=0;i<6;++i)if(want[i] && std::strstr(t,want[i]))found[i]=true;}
        };
        {   // A row names the network when the scan lists it, says HIDDEN for one with no name, and gives the address of one not listed.
            Words rows;rows.want[0]="HOME AP  ";rows.want[1]="BODY CAM  ";rows.want[2]="HIDDEN  ";rows.want[3]="02005E000009";rows.want[4]="-40 dBm";
            app->paint(rows,{480,320},app->theme());
            for(int i=0;i<5;++i)assert(rows.found[i]);
        }
        {   // A maker's name leads a row once the card has given it; a made-up address has none and says RANDOM.
            const uint8_t made[6]={0x04,0,0,0,0,0x53};const uint64_t key=lookout::vendor::key(made);
            assert(key && app->vendorKey()==key);                                     // The only row with a maker's address.
            Words before;before.want[0]="Desk Maker";before.want[1]="00:00:53";before.want[2]="RANDOM  HOME AP  ";
            app->paint(before,{480,320},app->theme());assert(!before.found[0] && before.found[1] && before.found[2]);
            lookout::vendor::Result started{};started.key=key;app->vendorResult(started);          // The fetch began: not an answer.
            assert(app->vendorKey()==key);
            lookout::vendor::Result answer{};answer.key=key;std::snprintf(answer.name,sizeof answer.name,"Desk Maker");app->vendorResult(answer);
            Words after;after.want[0]="Desk Maker 00:00:53";after.want[1]="BODY CAM  ";
            app->paint(after,{480,320},app->theme());assert(after.found[0] && after.found[1]);
            assert(app->vendorKey()==0);                                              // Nothing else in view has a maker to look up.
        }
        app->perform(R::OpenBase+0);assert(app->recon().page()==R::Client);          // The strongest.
        {
            Words detail;detail.want[0]="HOME AP";detail.want[1]="02:00:5E:00:00:01";detail.want[2]="RANDOM";detail.want[3]="02:00:00:00:00:51";
            app->paint(detail,{480,320},app->theme());
            // With FIND below, the BSSID line sits under the fold: it is on the page, a scroll away.
            bool bssid=false;const auto& dm=app->recon().detailModel();
            for(std::size_t f=0;f<dm.count;++f)bssid|=!std::strcmp(dm.fields[f].value,"02:00:5E:00:00:01");
            assert(detail.found[0] && bssid && detail.found[2] && detail.found[3]);
        }
        // It moves to the other network: the same row, the new network; the page stays on it.
        const C::Sighting moved[]={{{0x02,0,0,0,0,0x51},second,true,recon::noCompany,-42,36}};
        assert(clients.pass(moved,1,8000));app->tick(8000);
        {
            Words detail;detail.want[0]="02:00:5E:00:00:02";detail.want[1]="HIDDEN";
            app->paint(detail,{480,320},app->theme());
            bool bssid=false;const auto& dm=app->recon().detailModel();
            for(std::size_t f=0;f<dm.count;++f)bssid|=!std::strcmp(dm.fields[f].value,"02:00:5E:00:00:02");
            assert(app->recon().page()==R::Client && bssid && detail.found[1]);
        }
        // FIND on a client's page: the finder opens on it, on the channel it was heard on.
        assert(!std::strcmp(app->recon().detailModel().footer[0].label,"FIND"));
        app->perform(R::FindClient);
        {
            uint8_t target[6];uint8_t channel=0;
            assert(app->child()==K::Alerts && app->alerts().page()==lookout::AlertsApp::Hunt && app->findWifiTarget(target,channel));
            assert(target[5]==0x51 && channel==36 && !std::strcmp(app->alerts().finderModel().subject,"CLIENT 000051"));
            // A product whose own radio has 2.4 GHz alone is not handed it to follow, and the page says why.
            assert(!app->alerts().findBeyond() && std::strcmp(app->alerts().finderModel().trend,"THIS RADIO HAS NO 5 GHZ"));
            app->findNo5Ghz(true);
            assert(!app->findWifiTarget(target,channel) && app->alerts().findBeyond() && app->alerts().page()==lookout::AlertsApp::Hunt);
            assert(!std::strcmp(app->alerts().finderModel().trend,"THIS RADIO HAS NO 5 GHZ") && !std::strcmp(app->alerts().finderModel().reading,"NOT FOLLOWED"));
            assert(app->alerts().finderModel().level==0 && !std::strcmp(app->alerts().finderModel().subject,"CLIENT 000051") && !std::strcmp(app->alerts().finderModel().best,"HEARD ON CH 36"));
            for(std::size_t i=0;i<app->alerts().finderModel().traceCount;++i)assert(!app->alerts().finderModel().trace[i]);          // The list's reading is not drawn as this page's own.
            {Words said;said.want[0]="THIS RADIO HAS NO 5 GHZ";said.want[1]="NOT FOLLOWED";app->paint(said,{480,320},app->theme());assert(said.found[0] && said.found[1]);}
            app->huntClock(20000);assert(!std::strcmp(app->alerts().finderModel().trend,"THIS RADIO HAS NO 5 GHZ"));   // Not NOT HEARD, however long.
            {   // A product that asks another radio to follow it (a lent node) says how that goes, in the same place.
                using L=lookout::AlertsApp::FindLend;const auto& model=app->alerts().finderModel();
                uint8_t beyond[6];uint8_t on=0;
                assert(app->findBeyondTarget(beyond,on) && on==36 && beyond[5]==0x51);
                app->findLend(L::NoNode);assert(!std::strcmp(model.trend,"NO NODE TO LEND") && !std::strcmp(model.reading,"NOT FOLLOWED") && !std::strcmp(model.best,"HEARD ON CH 36"));
                {Words said;said.want[0]="NO NODE TO LEND";app->paint(said,{480,320},app->theme());assert(said.found[0]);}
                app->findLend(L::Asking);assert(!std::strcmp(model.trend,"ASKING A NODE") && std::strcmp(model.reading,"NOT FOLLOWED"));
                // The node is there: the page is as with a radio of its own on the channel, and its readings are the Finder's.
                app->findLend(L::Sitting);app->huntSignal(-61,20100,true);app->huntClock(20200);
                assert(std::strstr(model.reading," dBm") && std::strcmp(model.trend,"THIS RADIO HAS NO 5 GHZ") && std::strcmp(model.trend,"ASKING A NODE") && model.level>0);
                assert(!app->findWifiTarget(target,channel) && app->findBeyondTarget(beyond,on));      // Still not this radio's to follow.
                app->huntClock(24000);assert(!std::strcmp(model.reading,"SIGNAL LOST") && !std::strcmp(model.trend,"NOT HEARD"));   // Three seconds with nothing: the page's own words.
                app->huntSignal(-63,24100,true);app->huntClock(24200);assert(std::strstr(model.reading," dBm"));
                app->findLend(L::GivenBack);assert(!std::strcmp(model.trend,"NODE GIVEN BACK") && !std::strcmp(model.reading,"NOT FOLLOWED"));
                app->findLend(L::None);assert(!std::strcmp(model.trend,"THIS RADIO HAS NO 5 GHZ") && !std::strcmp(model.reading,"NOT FOLLOWED"));
                // A product whose radio follows everything is told nothing by it, whatever is said.
                app->findNo5Ghz(false);app->huntClock(24300);
                const std::string trendBefore=model.trend,readingBefore=model.reading;
                app->findLend(L::Asking);assert(!app->findBeyondTarget(beyond,on) && trendBefore==model.trend && readingBefore==model.reading);
                app->findLend(L::NoNode);assert(trendBefore==model.trend && readingBefore==model.reading);
                app->findLend(L::None);app->findNo5Ghz(true);
            }
            app->findNo5Ghz(false);
            assert(app->findWifiTarget(target,channel) && channel==36 && !app->alerts().findBeyond() && std::strcmp(app->alerts().finderModel().reading,"NOT FOLLOWED"));
        }
        app->perform(skateboard::exitAction);assert(app->child()==K::Recon && app->recon().page()==R::Client);
        app->perform(R::Navigate);assert(app->recon().page()==R::Clients && app->recon().shown()==4);
        // Nearby remembers Clients. Pick Wi-Fi to inspect a network.
        app->perform(K::BarHome);app->perform(K::BarNearby);assert(app->recon().page()==R::Clients);
        app->perform(R::ChooseList);app->perform(K::WifiBase);app->tick(10000);
        assert(app->recon().page()==R::Networks);
        app->perform(R::OpenBase+0);                                                  // HOME AP, the strongest.
        assert(app->recon().page()==R::Network && app->recon().fieldValue("CLIENTS") && !std::strcmp(app->recon().fieldValue("CLIENTS"),"1"));
        {   // FIND on it, by that same product: what is on 2.4 GHz is handed over as ever.
            app->findNo5Ghz(true);app->perform(R::TabBase+2);
            uint8_t target[6];uint8_t channel=0;
            assert(app->child()==K::Alerts && app->alerts().page()==lookout::AlertsApp::Hunt && app->findWifiTarget(target,channel));
            assert(channel && channel<=14 && !app->alerts().findBeyond() && std::strcmp(app->alerts().finderModel().trend,"THIS RADIO HAS NO 5 GHZ"));
            app->huntSignal(-58,10100);app->huntClock(10200);assert(std::strstr(app->alerts().finderModel().reading," dBm"));   // A reading of its own, as on a handheld.
            app->findNo5Ghz(false);app->perform(skateboard::exitAction);
            assert(app->child()==K::Recon && app->recon().page()==R::Network);
        }
        // CHANNELS: with a source of channel activity, a third button turns the bars from
        // networks to frames a second, and the line under names the chosen channel's figures.
        app->perform(K::BarHome);app->perform(K::OpenMenu);app->perform(K::WifiBase+2);app->tick(12000);
        assert(app->recon().page()==R::Channels && !app->recon().showingFrames());
        {Words plain;plain.want[0]="FRAMES";plain.want[1]="12 NETWORKS";app->paint(plain,{480,320},app->theme());assert(!plain.found[0] && plain.found[1]);}
        app->channelSource([](void*,uint8_t channel,uint16_t& rate,int8_t& strongest) {
            if(channel==6){rate=84;strongest=-48;return true;}
            if(channel==11){rate=3;strongest=-128;return true;}
            return false;                                                             // Nobody has listened anywhere else.
        },nullptr);
        {Words offered;offered.want[0]="NETWORKS";app->paint(offered,{480,320},app->theme());assert(offered.found[0] && !app->recon().showingFrames());}
        app->perform(R::ViewFrames);assert(app->recon().showingFrames() && app->recon().page()==R::Channels);
        {Words busy;busy.want[0]="CH 6: 84 FRAMES/S";busy.want[1]="STRONGEST -48 dBm";busy.want[2]="CH 6 / ";
         app->paint(busy,{480,320},app->theme());assert(busy.found[0] && busy.found[1] && !busy.found[2]);}
        app->perform(R::ChannelBase+10);                                              // Channel 11: heard, but no frame to give a strength.
        {Words quiet;quiet.want[0]="CH 11: 3 FRAMES/S";quiet.want[1]="STRONGEST";app->paint(quiet,{480,320},app->theme());assert(quiet.found[0] && !quiet.found[1]);}
        app->perform(R::ChannelBase+0);
        {Words none;none.want[0]="CH 1: NOT LISTENED TO LATELY";app->paint(none,{480,320},app->theme());assert(none.found[0]);}
        app->perform(R::TabBase+1);assert(app->recon().showingFrames());             // The band changes; what the bars show does not.
        app->perform(R::ViewWaterfall);assert(!app->recon().showingFrames() && app->recon().tab()==1);
    }
    {   // Increment 1: every pass accounts for what it heard. heard = kept + over, kept = updated + added + refused.
        using lookout::PassCounts;
        static NetworkTracker tracker;
        // A source that heard more than its buffer holds: 40 asked for a place, 30 got one.
        std::vector<S> some;for(unsigned i=0;i<30;++i)some.push_back(heard(i,"N",-50));
        PassCounts source{};source.heard=40;source.kept=30;source.over=10;
        assert(tracker.pass(some.data(),some.size(),0,&source));
        {
            const PassCounts& c=tracker.lastPass();
            assert(c.heard==40 && c.kept==30 && c.over==10 && c.added==30 && c.updated==0 && c.refused==0 && c.balanced());
            assert(c.saved()==30 && c.dropped()==10 && tracker.saved()==30 && tracker.lostToRoom()==10 && tracker.unbalanced()==0);
        }
        // The same again: all thirty are rows already, and one of them comes twice in the pass.
        some.push_back(some[0]);source.heard=31;source.kept=31;source.over=0;
        assert(tracker.pass(some.data(),some.size(),1000,&source));
        assert(tracker.lastPass().updated==31 && tracker.lastPass().added==0 && tracker.lastPass().balanced());
        // Fill the table, pin four rows, and age nothing: a newcomer takes the weakest row's place; with
        // every candidate pinned it is refused, and still the sums hold.
        std::vector<S> all;for(unsigned i=0;i<recon::networkCapacity;++i)all.push_back(heard(i,"N",-50));
        assert(tracker.pass(all.data(),all.size(),2000));
        assert(tracker.lastPass().kept==recon::networkCapacity && tracker.lastPass().updated==30 && tracker.lastPass().added==recon::networkCapacity-30 && tracker.lastPass().balanced());
        const S extra[]={heard(9000,"X",-40),heard(9001,"Y",-40)};
        assert(tracker.pass(extra,2,3000));
        assert(tracker.lastPass().added==2 && tracker.lastPass().replaced==2 && tracker.lastPass().refused==0 && tracker.lastPass().balanced());
        {   // A table of four with all four pinned: a newcomer has no row to take, is refused, and is counted.
            static lookout::TableTracker<TinyKind> tiny;
            const S four[]={heard(1,"A",-50),heard(2,"B",-50),heard(3,"C",-50),heard(4,"D",-50)};
            assert(tiny.pass(four,4,0));
            {const auto lease=tiny.store().acquire();for(std::size_t i=0;i<4;++i)assert(tiny.pins().pin(lease->rows[i].id));}
            const S more[]={heard(1,"A",-50),heard(5,"E",-30),heard(6,"F",-30)};
            PassCounts from{};from.heard=5;from.kept=3;from.over=2;                     // And its source had no room for two more.
            assert(tiny.pass(more,3,1000,&from));
            const PassCounts& c=tiny.lastPass();
            assert(c.updated==1 && c.added==0 && c.refused==2 && c.balanced() && c.dropped()==4 && c.saved()==1 && tiny.refused()==2);
            // One row let go: the first newcomer takes it, and the second takes it from the first, whose
            // row is not pinned. Both count as added and replaced; neither is refused; the sums hold.
            tiny.pins().unpin(tiny.store().acquire()->rows[0].id);
            assert(tiny.pass(more+1,2,2000) && tiny.lastPass().added==2 && tiny.lastPass().replaced==2 && tiny.lastPass().refused==0 && tiny.lastPass().balanced());
        }
        // A source that miscounts is caught, and counted, without being corrected.
        PassCounts wrong{};wrong.heard=10;wrong.kept=2;wrong.over=3;
        assert(!wrong.balanced());
        assert(tracker.pass(extra,2,4000,&wrong) && !tracker.lastPass().balanced() && tracker.unbalanced()==1);
        PassCounts lying{};lying.heard=5;lying.kept=5;lying.over=0;                        // Says five were kept; two were handed in.
        assert(tracker.pass(extra,2,5000,&lying) && !tracker.lastPass().balanced() && tracker.unbalanced()==2);
        // A pass that finds no bank free counts nothing.
        const uint32_t before=tracker.saved();
        auto a=tracker.store().acquire();assert(tracker.pass(extra,2,6000));auto b=tracker.store().acquire();
        assert(tracker.pass(extra,2,7000));auto c=tracker.store().acquire();
        const uint32_t mid=tracker.saved();
        assert(!tracker.pass(extra,2,8000) && tracker.saved()==mid && mid==before+4);
    }
    {   // Unavailable RSSI never outranks real signals or consumes their capped slots.
        using K=lookout::LookoutApp;using D=lookout::DeviceTracker::Sighting;
        const recon::BleWatchEntry entries[]={{recon::noCompany,"","TEST",recon::watchAlert,0xFFF0}};
        const recon::Watchlist list{nullptr,0,entries,1};
        NetworkTracker networks;lookout::DeviceTracker devices;devices.watch(&list);
        skateboard::Input input;K app(input,{480,320},{&networks.store(),&networks.pins(),&devices.store(),&devices.pins(),&list});
        D heard[14]{};
        for(std::size_t i=0;i<14;++i){
            heard[i].address[0]=0x02;heard[i].address[5]=static_cast<uint8_t>(i+1);
            heard[i].randomAddress=true;heard[i].company=recon::noCompany;
            heard[i].service=0xFFF0;heard[i].signal=i?-70:127;
        }
        assert(devices.pass(heard,2,1000));app.tick(1000);app.perform(K::BarAlerts);
        assert(app.alerts().listModel().rows[0].signalBars>=0);
        assert(app.alerts().listModel().rows[1].signalBars==-1);
        assert(devices.pass(heard,14,2000));app.tick(2000);
        assert(app.alerts().count()==14);
        for(std::size_t i=0;i<app.alerts().listModel().windowCount;++i)assert(app.alerts().listModel().rows[i].signalBars>=0);
    }
    {   // Home with the phone bridge on: a third tile says whether a phone is there and being sent to.
        for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
            skateboard::Input input;lookout::LookoutApp app(input,size,{});
            lookout::SettingsApp::Values v;app.loadSettings(v);app.tick(1000);
            assert(app.overviewModel().tileCount==2);
            v.bridge=true;app.loadSettings(v);
            lookout::LookoutApp::Power p;p.bridge=1;app.power(p);app.tick(2000);
            const auto& m=app.overviewModel();
            if(size.width<size.height) {   // Upright there is room for two tiles: the line over them says it.
                assert(m.tileCount==2 && !std::strcmp(m.tilesCaption,"PHONE WAITING"));
                p.bridge=3;app.power(p);app.tick(3000);
                assert(!std::strcmp(app.overviewModel().tilesCaption,"PHONE SENDING"));
                continue;
            }
            assert(m.tileCount==3 && !std::strcmp(m.tiles[2].label,"PHONE") && !std::strcmp(m.tiles[2].value,"WAITING") && m.tiles[2].role==skateboard::Role::Warning);
            p.bridge=3;app.power(p);app.tick(3000);
            assert(!std::strcmp(app.overviewModel().tiles[2].value,"SENDING") && app.overviewModel().tiles[2].role==skateboard::Role::Success);
            skateboard::OverviewScreen page(app.overviewModel());
            const auto boxes=page.layout(skateboard::navBarContent(size),app.theme().textScale);
            for(std::size_t i=0;i<3;++i)   // Each tile's value fits its box at the size it is drawn, the longest word Drive has too.
                assert(static_cast<int>(std::strlen(i==1?"UNAVAILABLE":app.overviewModel().tiles[i].value))*6*app.theme().textScale<=boxes.tile[i].w);
        }
    }
    {   // Home ranks direct HIGHs above promoted tags; overflow remains scrollable.
        using K=lookout::LookoutApp;using D=lookout::DeviceTracker::Sighting;
        const recon::BleWatchEntry rules[]={
            {recon::noCompany,"","TAG",recon::watchCorroborate,0xFC90,0xFFFF,10},
            {recon::noCompany,"","DIRECT",recon::watchAlert,0xFC91}};
        const recon::Watchlist watch{nullptr,0,rules,2};
        for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) for(uint8_t scale:{1,2}) {
            lookout::DeviceTracker tracker;tracker.watch(&watch);skateboard::Input input;
            const uint8_t families[]={lookout::family::Trackers,lookout::family::Cameras};
            K app(input,size,{nullptr,nullptr,&tracker.store(),&tracker.pins(),&watch,nullptr,families,2});
            lookout::SettingsApp::Values settings;settings.textSize=scale;app.loadSettings(settings);
            D sightings[130]{};
            for(unsigned i=0;i<130;++i){auto& d=sightings[i];d.address[0]=0x02;d.address[5]=i+1;
                d.name="TEST";d.randomAddress=true;d.company=recon::noCompany;
                d.service=i<2?0xFC90:0xFC91;d.signal=i<2?-30:-90;}
            assert(tracker.pass(sightings,2,0));app.tick(0);
            assert(tracker.pass(sightings,2,599000));app.tick(599000);
            assert(!app.overviewModel().secondaryVisible); // No early promotion.
            assert(tracker.pass(sightings,2,600000));app.tick(600000);
            assert(app.overviewModel().secondaryVisible);
            assert(std::strstr(app.overviewModel().detail,"PERSISTENCE"));
            skateboard::OverviewScreen initial(app.overviewModel());
            const auto firstLayout=initial.layout(skateboard::navBarContent(size),scale);
            assert(int(std::strlen(app.overviewModel().detail))*6*scale<=firstLayout.detail.w);
            assert(int(std::strlen(app.overviewModel().secondary.note))*6*scale<=firstLayout.secondaryNote.w);
            assert(tracker.pass(sightings,3,601000));app.tick(601000);
            assert(!std::strcmp(app.overviewModel().state,"DIRECT"));
            assert(!std::strcmp(app.overviewModel().secondary.name,"TAG"));
            assert(!std::strcmp(app.overviewModel().secondary.note,"+1 MORE HIGH"));
            assert(tracker.pass(sightings,130,602000));app.tick(602000);
            assert(!std::strcmp(app.overviewModel().state,"DIRECT"));
            assert(!std::strcmp(app.overviewModel().secondary.name,"DIRECT"));
            assert(!std::strcmp(app.overviewModel().secondary.note,"+128 MORE HIGH"));
            skateboard::OverviewScreen screen(app.overviewModel());
            const auto layout=screen.layout(skateboard::navBarContent(size),app.theme().textScale);
            assert(int(std::strlen(app.overviewModel().secondary.note))*6*app.theme().textScale<=layout.secondaryNote.w);
            app.perform(app.overviewModel().secondary.action);
            assert(app.alerts().page()==lookout::AlertsApp::Alert && app.alerts().focusKey()!=0);
            app.perform(lookout::SectionApp::Navigate);
            assert(app.child()==K::None && app.page()==K::Home);
            app.perform(K::BarAlerts);
            assert(app.alerts().count()==130 && app.alerts().valid());
            assert(app.alerts().listModel().windowCount<=lookout::SectionApp::maxRows);
            auto& alerts=app.alerts();
            // Actual drag dispatch traverses the shared windowed list to its last row.
            for(unsigned n=0;n<200 && alerts.scrollOffset()<alerts.scrollLimit();++n) {
                const auto viewport=alerts.scrollViewport();const auto gen=input.generation();
                const skateboard::Point from{viewport.x+20,viewport.y+viewport.h-10};
                const skateboard::Point to{from.x,viewport.y+10};
                app.dispatch({skateboard::PointerPhase::Down,from,gen},true);
                auto action=app.dispatch({skateboard::PointerPhase::Move,to,gen},true);
                if(action)app.perform(action);
                action=app.dispatch({skateboard::PointerPhase::Up,to,gen},true);
                if(action)app.perform(action);
            }
            const auto& model=alerts.listModel();
            assert(model.windowFirst+model.windowCount==130);
            const auto action=model.rows[model.windowCount-1].action;
            app.perform(action);app.perform(lookout::SectionApp::ButtonA);
            uint8_t address[6];assert(alerts.huntTarget(address));
            const uint8_t chosen=address[5];
            assert(tracker.pass(sightings,130,603000));app.tick(603000);
            assert(alerts.huntTarget(address) && address[5]==chosen);
            app.perform(lookout::SectionApp::TabBase);
            assert(alerts.page()==lookout::AlertsApp::Alerts && alerts.scrollOffset()>0);
            settings.cameras=false;app.loadSettings(settings);
            assert(tracker.pass(sightings,130,604000));app.tick(604000);
            assert(alerts.count()==2 && alerts.scrollOffset()<=alerts.scrollLimit() && alerts.valid());
            app.perform(K::BarHome);app.tick(664000);
            assert(!app.overviewModel().secondaryVisible); // Expiry removes all recent overflow.
        }
    }
    std::puts("tracker test passed");
}
