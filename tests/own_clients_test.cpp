// The holder's own list against CLIENTS (src/told_things.h): an address= line and a device joined to a network. Told once,
// as one of his in any other table is; one line of ALERTS for a device that PROBES has as well; and nothing of Lookout's own
// list tried there. Made-up names and addresses.
#include "device_tracker.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include "own_watch.h"
#include "told_alerts.h"
#include "skateboard/core/client_link.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace lookout::ownwatch;
namespace recon=lookout::recon;namespace nl=skateboard::core::nodelink;
using D=lookout::DeviceTracker::Sighting;using A=lookout::AlertsApp;using App=lookout::LookoutApp;using lookout::ToldThings;
namespace {
void parse(OwnWatch& own,const std::string& text) {
    OwnWatch::List* const to=own.spare();assert(to);
    Parser parser(*to);parser.take(text.data(),text.size());parser.end();own.use();
}
const recon::WatchEntry makers[]={{{0x02,0x00,0x5E},"MADE UP CAM"}};
const uint8_t families[]={lookout::family::Cameras};
const char* const on="0200700000A1";                              // The network joined, as a client's row has it.
// A device joined to that network on channel 6, by its last pair; and the same device asking for one.
D joined(uint8_t last,int signal=-60,uint8_t third=0x71,uint16_t channel=6) {return D{{0x02,0x00,third,0,0,last},on,true,recon::noCompany,static_cast<int8_t>(signal),channel};}
D asking(uint8_t last,int signal=-60,uint8_t third=0x71) {return D{{0x02,0x00,third,0,0,last},"BENCH NET",true,recon::noCompany,static_cast<int8_t>(signal)};}
struct Board {
    OwnWatch own;recon::Watchlist list{makers,1};lookout::ProbeTracker probes;skateboard::core::ClientTracker clients;
    skateboard::Input input;App* app=nullptr;std::vector<nl::Alert> saidOn;std::vector<recon::DeviceRow> log;uint32_t now=0;
    explicit Board(const char* file) {
        list.own=&own;parse(own,file);probes.watch(&list);probes.alertAgainAfter(2);
        lookout::LookoutFeeds feeds{};feeds.watchlist=&list;feeds.probes=&probes.store();feeds.clients=&clients.store();feeds.families=families;feeds.familyCount=1;
        app=new App(input,{480,320},feeds);assert(app->valid());
        App::Power power{};power.battery=100;power.external=true;app->power(power,100);app->tick(100);
        app->onTold([](void* self,const nl::Alert& a){static_cast<Board*>(self)->saidOn.push_back(a);},this);
        app->onOwnClient([](void* self,const recon::DeviceRow& r,uint16_t which) {
            auto& b=*static_cast<Board*>(self);assert(b.list.isOwn(which) && r.watch==which && r.hit);b.log.push_back(r);
        },this);
    }
    ~Board() {delete app;}
    void tick(uint32_t ms) {now=ms;app->tick(ms);}
    // One pass of the radio: both tables are published, as each board's are.
    void pass(uint32_t ms,const std::vector<D>& links,const std::vector<D>& asks={}) {
        assert(probes.pass(asks.data(),asks.size(),ms) && clients.pass(links.data(),links.size(),ms));tick(ms);
    }
    void quiet(uint32_t from,uint32_t to) {for(uint32_t ms=from;ms<to;ms+=5000)pass(ms,{});}
    unsigned told() const {return app->alertsTold();}
    std::string front() const {const auto n=app->inFront();return n.title[0]?std::string(n.title)+"|"+n.message:"";}
    unsigned rows() const {unsigned n=0;while(app->alerts().listed(n))++n;return n;}
    const A::LiveAlert& row(unsigned i=0) const {const auto* a=app->alerts().listed(i);assert(a);return *a;}
};
std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
const char* const line="address=02:00:71:00:00:01\n";
}
int main() {
    {   // Told once, HIGH, by its line and nothing else, with the row, the log's line and the word to another board to match.
        auto* b=new Board(line);
        b->pass(1000,{joined(1),joined(2,-30),joined(9,-30,0x5E)});                    // Another device, and one of a maker on Lookout's own list.
        assert(b->told()==1 && b->app->warnsTold()==0 && b->front()=="MY LIST|HIGH ALERT" && b->rows()==1);
        const auto& row=b->row();
        assert(row.evidence==2 && !std::strcmp(row.why,"MY LIST") && !std::strcmp(row.kind,"WIFI CLIENT") && row.matched==A::ByOwnList && row.address[5]==1 && row.channel==6 && !row.ble && row.randomAddress);
        assert(b->app->inFront().tag==row.key && ToldThings::keyed(row.key));
        assert(b->log.size()==1 && b->log[0].address[5]==1 && b->log[0].signal==-60 && !std::strcmp(b->log[0].name,on));
        assert(b->saidOn.size()==1 && b->saidOn[0].entry==0xFFFF && b->saidOn[0].radio==nl::AlertWifiClient && b->saidOn[0].channel==6 && b->saidOn[0].level==lookout::told::HisLevel && b->saidOn[0].address[5]==1);
        // Its bar opens its page, which says what it is; and FIND there has its address and its channel to sit on.
        b->app->perform(App::OpenNoticeMatch);
        const auto& page=b->app->alerts();
        assert(page.page()==A::Alert && !std::strcmp(page.cardModel().name,"MY LIST") && !std::strcmp(page.cardModel().level,"HIGH"));
        b->app->perform(page.cardModel().footer[0].action);
        assert(field(page,"MATCHED")=="MY LIST" && field(page,"KIND")=="WIFI CLIENT" && field(page,"NETWORK")==on && field(page,"NAME").empty() && field(page,"CHANNEL")=="6" && field(page,"STATE")=="NEW");
        b->app->perform(lookout::SectionApp::Navigate);b->app->perform(page.cardModel().footer[1].action);
        uint8_t target[6]{},channel=0;assert(b->app->findWifiTarget(target,channel) && target[5]==1 && channel==6);
        delete b;
    }
    {   // Heard all the while, or back within the two minutes: not again. After them: again, and what was acknowledged is new.
        auto* b=new Board(line);uint32_t ms=1000;
        for(;ms<200000;ms+=5000)b->pass(ms,{joined(1)});
        assert(b->told()==1 && b->log.size()==1 && b->saidOn.size()==1 && b->rows()==1);
        b->app->perform(App::HomeAck);assert(b->row().seen);
        b->quiet(ms,ms+90000);ms+=90000;b->pass(ms,{joined(1)});assert(b->told()==1 && b->row().seen);
        b->quiet(ms+5000,ms+125000);assert(b->told()==1 && b->rows()==1);                     // Gone, and still listed as last heard.
        b->pass(ms+125000,{joined(1)});assert(b->told()==2 && b->log.size()==2 && b->rows()==1 && !b->row().seen);
        delete b;
    }
    {   // The bar says how old it is by the last time it was heard.
        auto* b=new Board(line);b->app->perform(App::BarNearby);b->pass(1000,{joined(1)});b->tick(1250);
        assert(b->app->bannerShown() && std::string(b->app->bannerSays())=="HIGH ALERT");
        delete b;
    }
    {   // MINE keeps it quiet, on the card's log all the same; TELL ME at nothing says it to no one and lists it.
        auto* b=new Board(line);b->app->alerts().mine().add(joined(1).address);b->pass(1000,{joined(1)});
        assert(!b->told() && b->saidOn.empty() && b->log.size()==1 && b->rows()==1 && b->row().mine && b->row().seen);
        delete b;
        b=new Board(line);auto set=b->app->settings().values();set.alertMinimum=2;b->app->loadSettings(set);b->pass(1000,{joined(1)});
        assert(!b->told() && !b->app->alertShowing() && b->log.size()==1 && b->rows()==1 && !b->row().seen);
        set.alertMinimum=0;b->app->loadSettings(set);b->pass(2000,{joined(1)});assert(!b->told());      // And turning it up tells nothing late.
        delete b;
    }
    {   // Names mean nothing here, the network's address in the row least of all; no list, nothing.
        for(const char* file:{"wifi=0200700000A1\nble=0200700000A1\nwifi=BENCH NET\naddress=02:00:72","# nothing\n"}) {
            auto* b=new Board(file);b->pass(1000,{joined(1),joined(2)});assert(!b->told() && !b->rows() && b->log.empty());delete b;
        }
    }
    {   // A changed list tells what is near once more, and nothing of what has gone; the same list read again, nothing.
        auto* b=new Board("address=02:00:71\n");
        b->pass(1000,{joined(1),joined(2)});assert(b->told()==1 && b->log.size()==2 && b->rows()==2);          // Two at once are one notice, as in the other tables.
        b->pass(6000,{joined(1)});parse(b->own,"address=02:00:71\n");b->pass(11000,{joined(1)});assert(b->told()==1 && b->log.size()==2);
        parse(b->own,"address=02:00:71\nwifi=Another\n");b->pass(16000,{joined(1)});assert(b->told()==2 && b->log.size()==3 && b->log[2].address[5]==1);
        b->pass(21000,{joined(1),joined(2)});assert(b->told()==3 && b->log.size()==4);                                  // Heard at last, and new to this list.
        parse(b->own,"wifi=Another\n");b->pass(200000,{joined(1),joined(2)});assert(b->told()==3 && b->log.size()==4 && b->rows()==2);
        // A list that comes when it was heard already, as at a start: told when it is heard next, not for the row it has.
        delete b;b=new Board("");b->pass(1000,{joined(1)});b->pass(6000,{});parse(b->own,line);b->pass(11000,{});assert(!b->told());b->pass(16000,{joined(1)});assert(b->told()==1);
        delete b;
    }
    // One that asks for networks as well: one telling, one line of ALERTS, whichever table had it first or both in one pass.
    for(int first=0;first<3;++first) {
        auto* b=new Board(line);
        if(first==0)b->pass(1000,{joined(1)});else if(first==1)b->pass(1000,{},{asking(1)});else b->pass(1000,{joined(1)},{asking(1)});
        assert(b->told()==1 && b->rows()==1 && b->saidOn.size()==1);
        const uint32_t key=b->row().key;assert(b->app->inFront().tag==key);
        b->app->perform(App::OpenNoticeMatch);const auto& page=b->app->alerts();assert(page.page()==A::Alert);
        b->app->perform(page.cardModel().footer[2].action);assert(b->row().seen);                       // ACK, on its page.
        for(uint32_t ms=6000;ms<300000;ms+=5000) {
            // By turns, each away from its own table for longer than the two minutes a table waits.
            const bool link=(ms/130000)%2==(first==0?1:0);
            b->pass(ms,link?std::vector<D>{joined(1,-50)}:std::vector<D>{},link?std::vector<D>{}:std::vector<D>{asking(1,-70)});
            assert(b->told()==1 && b->rows()==1 && b->row().key==key && b->row().seen && b->row().lastSeconds==0);
            assert(b->row().signal==(link?-50:-70) && b->row().channel==6);                        // The line is the later hearing's, and the channel the last one it was joined on.
            assert(!std::strcmp(page.cardModel().name,"MY LIST") && std::strcmp(page.cardModel().extra,"NO LONGER HEARD"));
        }
        assert(b->saidOn.size()==1);
        // Unheard by both for the two minutes: told once more, by one of them, and its bar finds its line.
        b->quiet(300000,430000);b->pass(430000,{joined(1)},{asking(1)});
        assert(b->told()==2 && b->rows()==1 && b->row().key==key && !b->row().seen && b->app->inFront().tag==key);
        b->quiet(435000,565000);b->pass(565000,{},{asking(1)});
        assert(b->told()==3 && b->rows()==1 && b->row().key==key && b->app->inFront().tag==key);
        delete b;
    }
    // FIND sits on the channel it was last heard joined on, also while PROBES, which has no channel, is the later hearing; and so does
    // another board, told of it again. On 5 GHz too.
    for(const uint16_t channel:{uint16_t(11),uint16_t(149)}) {
        auto* b=new Board(line);b->pass(1000,{joined(1,-60,0x71,channel)});b->pass(6000,{},{asking(1)});
        assert(b->rows()==1 && b->row().lastSeconds==0 && b->row().channel==channel);
        b->app->perform(App::OpenNoticeMatch);b->app->perform(b->app->alerts().cardModel().footer[1].action);
        uint8_t target[6]{},found=0;assert(b->app->findWifiTarget(target,found) && target[5]==1 && found==channel);
        b->quiet(11000,136000);b->pass(136000,{},{asking(1)});
        assert(b->saidOn.size()==2 && b->saidOn[1].channel==channel);
        delete b;
    }
    // Marked in PROBES by Lookout's own list before his was read, and by his since: one line of ALERTS, by his, whichever table it is from.
    for(const bool both:{false,true}) {
        auto* b=new Board("");D cam=asking(1,-60,0x5E),link=joined(1,-50,0x5E);cam.randomAddress=link.randomAddress=false;
        b->pass(1000,{link},{cam});assert(b->rows()==1 && !std::strcmp(b->row().why,"MADE UP CAM") && b->told()==1);const uint32_t key=b->row().key;
        parse(b->own,"address=02:00:5E\n");
        b->pass(6000,{link},both?std::vector<D>{cam}:std::vector<D>{});
        assert(b->rows()==1 && !std::strcmp(b->row().why,"MY LIST") && b->row().key==key && b->told()==1);           // The same thing: it has sounded.
        b->pass(11000,{},{cam});assert(b->rows()==1 && !std::strcmp(b->row().why,"MY LIST") && b->row().key==key && b->told()==1);
        delete b;
    }
    {   // Unheard for a month on a board that is never switched off: told as new, not for ever as heard tomorrow.
        auto* b=new Board(line);constexpr uint32_t hour=3600000u,month=30*24*hour;b->pass(1000,{joined(1)});assert(b->told()==1);
        for(uint32_t ms=hour;ms<=month;ms+=hour)b->pass(ms,{});
        assert(b->told()==1);b->pass(month+1000,{joined(1)});assert(b->told()==2 && b->log.size()==2);
        delete b;
    }
    {   // A day out: hundreds of cameras go by and are gone. His device, joined to a network, is told when it comes, and told again after as many more.
        auto* b=new Board(line);uint32_t ms=1000;unsigned camera=0;
        const auto street=[&](unsigned cameras) {
            for(unsigned end=camera+cameras;camera<end;) {
                std::vector<D> asks;for(int i=0;i<20;++i,++camera){D d=asking(uint8_t(camera),-60,0x5E);d.address[3]=uint8_t(camera>>8);d.randomAddress=false;asks.push_back(d);}
                b->pass(ms+=1000,{},asks);
            }
            ms+=1000;b->quiet(ms,ms+125000);ms+=130000;
        };
        for(const unsigned cameras:{260u,600u}) {
            street(cameras);const unsigned was=b->told();assert(was>cameras/40);const std::size_t logged=b->log.size(),said=b->saidOn.size();
            b->pass(ms+=1000,{joined(1)});assert(b->told()==was+1 && b->log.size()==logged+1 && b->saidOn.size()==said+1);
            b->pass(ms+=5000,{joined(1)});assert(b->told()==was+1 && b->log.size()==logged+1);
        }
        delete b;
    }
    {   // Between two boards: a manager's telling of one this board then hears itself is one telling, and one line; the other way too.
        for(const bool here:{false,true}) {
            auto* manager=new Board(line);auto* hand=new Board(line);
            manager->pass(1000,{joined(1)});assert(manager->saidOn.size()==1);
            nl::Alert said=manager->saidOn[0];said.number=7;
            if(here)hand->pass(1000,{joined(1)});
            assert(hand->app->managerTold(said,0,2000)==!here);hand->tick(2000);
            if(!here){assert(hand->rows()==1 && hand->row().relayed && hand->row().channel==6);hand->pass(6000,{joined(1)});}
            assert(hand->told()==1 && hand->rows()==1 && !hand->row().relayed);
            delete manager;delete hand;
        }
    }
    {   // More of them than there is room for: the longest unheard makes room, and none is told twice while it is heard.
        static ToldThings known;known.tick(1,0);constexpr auto client=ToldThings::Client;
        const auto address=[](unsigned n){static uint8_t a[6];a[0]=2;a[1]=0;a[2]=0x71;a[3]=0;a[4]=uint8_t(n>>8);a[5]=uint8_t(n);return a;};
        const auto told=[&](unsigned n,uint32_t ms) {                                                 // As noticeClients() asks it.
            auto& one=*known.heard(client,address(n),ms,true);one.his=true;one.key=ToldThings::keySpace+n+1;
            if(one.raised && !one.away)return false;
            one.raised=known.number();return true;
        };
        for(unsigned n=0;n<ToldThings::most+20;++n)assert(told(n,1000+n*100));
        for(unsigned n=20;n<ToldThings::most+20;++n)assert(!told(n,40000));
        assert(!known.find(client,address(19)) && known.find(client,address(20)) && known.client(ToldThings::keySpace+21) && known.anyClient());
        known.tick(1,40000);assert(known.anyClient());known.tick(2,40000);assert(!known.anyClient() && !known.find(client,address(20))->raised);
        for(const uint32_t key:{lookout::told::keySpace|7u,lookout::airalert::pastKeys|7u,0x80000007u,0x40000007u,7u})assert(!ToldThings::keyed(key));
    }
    {   // His give way to one of Lookout's own there, a table's before a client's, and one of his takes the place of none of Lookout's.
        ToldThings known;known.tick(1,0);
        const auto at=[](uint8_t kind,unsigned n){static uint8_t a[6];a[0]=2;a[1]=0;a[2]=kind;a[3]=0;a[4]=uint8_t(n>>8);a[5]=uint8_t(n);return a;};
        assert(known.heard(ToldThings::Network,at(0x5E,0),1000,true,true));                              // A camera, unheard for longest.
        assert(known.heard(ToldThings::Client,at(0x71,0),1001,true));
        for(unsigned n=0;n<ToldThings::most-2;++n)assert(known.heard(ToldThings::Network,at(0x70,n),2000+n,true));
        assert(known.heard(ToldThings::Network,at(0x5E,1),4000,true,true) && known.find(ToldThings::Network,at(0x5E,0)) && known.find(ToldThings::Client,at(0x71,0)) && !known.find(ToldThings::Network,at(0x70,0)));
        for(unsigned n=0;n<ToldThings::most;++n)known.heard(ToldThings::Network,at(0x72,n),5000+n,true);
        assert(known.find(ToldThings::Network,at(0x5E,0)) && known.find(ToldThings::Network,at(0x5E,1)) && known.find(ToldThings::Client,at(0x71,0)));
        for(unsigned n=2;n<ToldThings::most;++n)assert(known.heard(ToldThings::Network,at(0x5E,n),6000+n,true,true));
        assert(!known.heard(ToldThings::Network,at(0x70,0),70000,true) && known.find(ToldThings::Network,at(0x5E,0)));
        {   // Two minutes unheard, they hold no place against his: a device of his is told, and a camera's sign it shows later is news.
            constexpr uint32_t later=6000+ToldThings::most+ToldThings::awayMs;
            ToldThings::One* late=known.heard(ToldThings::Client,at(0x70,0),later,true);assert(late && late->made && !late->lookouts);
            late=known.heard(ToldThings::Client,at(0x70,0),later+1000,true,true);assert(late && !late->made && ToldThings::raised(*late,later+1000,false,2,false));
        }
        // One of Lookout's own that is forgotten there while it is heard has been told: no news, unless its table raises it.
        ToldThings::One* one=known.heard(ToldThings::Network,at(0x5E,900),71000,true,true);assert(one->made && !ToldThings::raised(*one,71000,false,2,false));
        one=known.heard(ToldThings::Network,at(0x5E,901),71000,true,true);assert(ToldThings::raised(*one,71000,true,2,false));
    }
    std::puts("own clients test passed");
}
