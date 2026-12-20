// What an alert's page knows beyond the tables: a tag heard in places far apart, the holder's own devices, and
// what a drone says of itself. Made-up numbers throughout: no real device, and no real place.
#include "skateboard/core/table_tracker.h"
#include "lookout_app.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using lookout::TagPlaces;using lookout::MineList;using lookout::DroneFacts;using A=lookout::AlertsApp;
static std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
static void four(std::vector<uint8_t>& m,size_t at,int32_t v) {for(int i=0;i<4;++i)m[at+i]=static_cast<uint8_t>(uint32_t(v)>>(8*i));}
int main() {
    const uint8_t tag[6]={0x42,0,0,0,0,1},other[6]={0x42,0,0,0,0,2};
    constexpr uint32_t minute=60000;constexpr double step=500/111320.0;        // Half a kilometre north.
    {   // Three places far apart, over five minutes.
        static TagPlaces p;
        assert(!p.heard(tag,0,true,1,1) && !p.heard(tag,minute,true,1+step,1) && p.count(tag)==2);
        assert(!p.heard(tag,2*minute,true,1+2*step,1) && p.count(tag)==3);       // Far enough, too soon.
        assert(p.heard(tag,5*minute,true,1+2*step,1) && !p.heard(other,5*minute,true,1,1) && p.count(other)==1);
        assert(p.heard(tag,6*minute,false,0,0));                                 // A fix lost changes nothing.
        assert(!p.heard(tag,30*minute,true,1,1) && p.count(tag)==1);             // Away a quarter of an hour: from the start.
    }
    {   // Standing still, pacing about, going back and forth, and no position.
        static TagPlaces p;
        for(uint32_t m=0;m<60;++m)assert(!p.heard(tag,m*minute,true,1+(m%3)*100/111320.0,1));
        assert(p.count(tag)==1);
        for(uint32_t m=0;m<60;++m)assert(!p.heard(other,m*minute,true,1+(m%2)*step,1));
        assert(p.count(other)==2);
        static TagPlaces none;for(uint32_t m=0;m<60;++m)assert(!none.heard(tag,m*minute,false,1+m*step,1));
        assert(none.count(tag)==0);
        // Full: the longest unheard gives way, and the rest are kept.
        static TagPlaces full;uint8_t a[6]={0x42};
        for(size_t i=0;i<=TagPlaces::most;++i){a[5]=uint8_t(i);full.heard(a,uint32_t(i*1000),true,1,1);}
        a[5]=0;assert(full.count(a)==0);a[5]=1;assert(full.count(a)==1);a[5]=uint8_t(TagPlaces::most);assert(full.count(a)==1);
        // The clock starts again at nought after 49 days.
        static TagPlaces late;assert(!late.heard(tag,0xFFFFF000u,true,1,1) && !late.heard(tag,minute,true,1+step,1) && late.heard(tag,6*minute,true,1+2*step,1));
    }
    {   // The tracker: one raised early by its places, and once.
        using namespace skateboard::core;
        static const BleWatchEntry entries[]={{0x004C,"","TAG",watchCorroborate,0,0xFFFF,10}};
        static const Watchlist list{nullptr,0,entries,1,nullptr,0};
        static DeviceTracker t;static bool along=false;static int asked=0;
        t.watch(&list);t.onStaying([](void*,const DeviceRow&){++asked;return along;},nullptr);
        DeviceTracker::Sighting s{};std::memcpy(s.address,tag,6);s.company=0x004C;s.signal=-60;
        PassCounts counts{};
        const auto hit=[&]{const auto lease=t.store().acquire();assert(lease && lease->count==1);return lease->rows[0].hit;};
        assert(t.finishPass(&s,1,0,counts,nullptr) && !hit());
        assert(t.finishPass(&s,1,minute,counts,nullptr) && !hit() && asked==2);
        along=true;assert(t.finishPass(&s,1,2*minute,counts,nullptr));const auto first=hit();assert(first && asked==3);
        assert(t.finishPass(&s,1,3*minute,counts,nullptr) && hit()==first && asked==3);
    }
    {   // The holder's own: added, saved, read back, taken off, full.
        MineList m;assert(!m.has(tag) && m.add(tag) && m.add(tag) && m.count()==1 && m.has(tag) && m.revision()==1);
        MineList back;assert(back.load(&m.saved(),sizeof m.saved()) && back.has(tag) && !back.has(other) && back.revision()==0);
        assert(!back.load(&m.saved(),sizeof m.saved()-1) && back.has(tag));
        auto bad=m.saved();bad.count=MineList::most+1;assert(!back.load(&bad,sizeof bad));bad=m.saved();bad.layout=9;assert(!back.load(&bad,sizeof bad));
        m.add(other);m.remove(tag);assert(!m.has(tag) && m.has(other) && m.count()==1);
        uint8_t a[6]={2};for(size_t i=0;m.count()<MineList::most;++i){a[5]=uint8_t(i+10);assert(m.add(a));}
        a[5]=200;assert(m.full() && !m.add(a) && !m.has(a));
        m.clear();assert(!m.count() && !m.has(other));
    }
    // A drone made up here: name, place, pilot, pilot's ID.
    std::vector<uint8_t> pack={0xF2,25,4};
    std::vector<uint8_t> name(25,0),where(25,0),pilot(25,0),id(25,0);
    name[0]=0x02;name[1]=0x12;std::memcpy(&name[2],"TESTSERIAL0001ABCDEF",20);
    where[0]=0x12;where[1]=0x22;where[2]=90;where[3]=40;four(where,5,10100000);four(where,9,10000000);where[17]=(1000+60)*2&255;where[18]=(1000+60)*2>>8;
    pilot[0]=0x42;pilot[1]=1;four(pilot,2,10000000);four(pilot,6,10005000);
    id[0]=0x52;std::memcpy(&id[2],"TEST-PILOT-000000001",20);
    for(const auto* m:{&name,&where,&pilot,&id})pack.insert(pack.end(),m->begin(),m->end());
    static DroneFacts drones;skateboard::core::RemoteId said;
    assert(!drones.of(tag,said));drones.heard(tag,pack.data(),3);assert(!drones.of(tag,said) && !drones.count());
    drones.heard(tag,pack.data(),pack.size());assert(drones.of(tag,said) && said.pilotPlaced() && drones.count()==1);
    {   // Eight at most: the one longest unheard gives way.
        static DroneFacts many;uint8_t a[6]={2};
        for(size_t i=0;i<=DroneFacts::most;++i){a[5]=uint8_t(i);many.heard(a,pack.data(),pack.size());}
        a[5]=0;assert(!many.of(a,said));a[5]=1;assert(many.of(a,said));
        char out[16];
        assert(!std::strcmp(lookout::awayWords(out,sizeof out,1,1,10100000,10000000),"0.7 MI N"));
        assert(!std::strcmp(lookout::awayWords(out,sizeof out,1,1,10000000,10005000),"180 FT E"));
        assert(!std::strcmp(lookout::awayWords(out,sizeof out,1,1,9900000,9900000),"1.0 MI SW"));
        // Across an ocean it goes along the globe: from 40 north, 90 west to the sea off Africa is due east at the start.
        assert(!std::strcmp(lookout::awayWords(out,sizeof out,40,-90,20000,10000),"6218.4 MI E"));
    }
    // The page: what each shows, in both ways of holding it.
    for(skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
        static TagPlaces each[2];TagPlaces& places=each[size.width>size.height];   // One a holding: it has a lock and is not copied.
        for(int i=0;i<3;++i)places.heard(tag,i*3*minute,true,1+i*step,1);
        skateboard::Input input;A page(input,skateboard::navBarContent(size));
        A::LiveAlert a{};a.key=1;a.kind="BLE";a.evidence=2;a.ble=true;std::memcpy(a.address,tag,6);std::strcpy(a.why,"REMOTE ID");std::strcpy(a.name,"REMOTE ID");
        page.facts(&drones,&places);page.live(&a,1);
        const auto buttonIs=[&](int which,const char* label){const auto& c=page.detailModel().footer[which];return c.label && !std::strcmp(c.label,label);};
        page.perform(lookout::SectionApp::RowBase);
        assert(field(page,"DRONE IS")=="NO GPS FIX HERE" && field(page,"PILOT IS")=="NO GPS FIX HERE");
        page.here(true,1,1);page.live(&a,1);
        assert(field(page,"DRONE IS")=="0.7 MI N" && field(page,"PILOT IS")=="180 FT E" && field(page,"FLIGHT")=="IN THE AIR");
        assert(field(page,"HEIGHT")=="197 FT" && field(page,"SPEED")=="22 MPH" && field(page,"HEARD IN").empty());
        for(size_t i=0;i<page.detailModel().count;++i)for(const char* c=page.detailModel().fields[i].value;*c;++c)
            assert(*c!='.' || std::strstr(page.detailModel().fields[i].value," MI "));                                 // Never a coordinate.
        assert(page.valid());
        // The place a drone gives with its pilot is one of three kinds, each under its own words: where the pilot is
        // now (above), where it took off, or a place fixed beforehand. The last two are not the pilot's whereabouts.
        for(int kind:{0,2}) {
            std::vector<uint8_t> other=pack;other[3+25*2+1]=uint8_t(kind);
            static DroneFacts took,fixed;DroneFacts& more=kind?fixed:took;more.heard(tag,other.data(),other.size());
            page.facts(&more,&places);page.live(&a,1);
            assert(field(page,kind?"FIXED AT":"TOOK OFF")=="180 FT E" && field(page,"PILOT IS").empty() && page.valid());
        }
        page.facts(&drones,&places);page.live(&a,1);
        // A tag that came along.
        a.persistence=true;a.stayMinutes=10;std::strcpy(a.why,"AIRTAG");page.live(&a,1);assert(field(page,"HEARD IN")=="3 PLACES" && page.valid());
        // MINE is on DETAILS, and quiets it; NOT MINE undoes it.
        page.perform(skateboard::Action(15));assert(buttonIs(0,"MINE"));
        const auto before=page.ackRevision();page.perform(lookout::SectionApp::ButtonA);
        assert(page.mine().has(tag) && page.ackRevision()!=before);
        a.mine=a.seen=true;page.live(&a,1);assert(buttonIs(0,"NOT MINE") && page.valid() && field(page,"STATE")=="YOURS");
        // And it stays seen when the list is made again, with nothing acknowledged: its row keeps MINE and its
        // grey, and ACK ALL has nothing to do.
        assert(page.unseen()==0 && page.acknowledged(0));
        page.live(&a,1);assert(page.unseen()==0 && page.acknowledged(0));
        page.perform(lookout::SectionApp::ButtonA);assert(!page.mine().has(tag));
    }
    std::puts("alert facts test passed");
}
