// RADAR's core at the desk: several devices at once from one turn, what a plain antenna gives, and who keeps a place.
#include "lookout_app.h"
#include "network_tracker.h"
#include "radar.h"
#include <memory>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
namespace {
std::mt19937 dice(11);
double apart(double a,double b){double d=std::fmod(std::abs(a-b),360);return d>180?360-d:d;}
// Level from `source` while facing `way`: `front` dB louder ahead than behind, fading by `fade`.
int8_t level(double way,double source,double base,double front,double fade) {
    std::normal_distribution<double> n(0,fade);
    return int8_t(std::lround(base+front/2*std::cos(apart(way,source)/57.29578)+n(dice)));
}
void address(uint8_t out[6],uint8_t n){const uint8_t a[6]={0x02,0,0x5E,0,0,n};for(int i=0;i<6;++i)out[i]=a[i];}
}
int main() {
    using lookout::Radar;
    // One slow turn (45 s) with a panel on: five devices, each heard a few times a second, at five bearings.
    {
        Radar r;const double at[5]={20,95,170,250,330};uint32_t ms=0;
        for(double way=0;way<360;way+=0.4,ms+=50) {
            r.turned(float(way),ms);
            for(uint8_t d=0;d<5;++d)if((ms/50+d)%5==0){uint8_t a[6];address(a,d+1);r.heard(a,d%2,level(way,at[d],-60-4*d,10,2),ms,float(way));}
        }
        Radar::Seen seen[Radar::most];const std::size_t n=r.solve(ms,seen,Radar::most);
        assert(n==5 && r.circle()==100);
        int worst=0;
        for(std::size_t i=0;i<n;++i) {
            const int d=seen[i].contact->address[5]-1;
            assert(seen[i].known);
            // The turn ended facing 0 again (359.6), so "ahead" is the bearing itself.
            worst=std::max(worst,int(apart(seen[i].ahead,at[d])));
        }
        std::printf("radar: one turn, 5 of 5 placed, worst %d degrees off; loudest first %d\n",worst,seen[0].contact->address[5]);
        assert(worst<=20 && seen[0].contact->address[5]==1);
        // Turned to face 90: what was at 95 is now 5 to the right of ahead.
        r.turned(90,ms);
        const std::size_t again=r.solve(ms,seen,Radar::most);
        for(std::size_t i=0;i<again;++i)if(seen[i].contact->address[5]==2)assert(apart(seen[i].ahead,5)<=20);
    }
    // A plain antenna: the same all round, under 3 dB of fading. Nothing is placed, and all are still listed.
    {
        int placed=0,listed=0;
        for(int run=0;run<20;++run) {
            Radar r;uint32_t ms=0;
            for(double way=0;way<360;way+=0.4,ms+=50) {
                r.turned(float(way),ms);
                for(uint8_t d=0;d<4;++d)if((ms/50+d)%5==0){uint8_t a[6];address(a,d+1);r.heard(a,true,level(way,90*d,-65,0,3),ms,float(way));}
            }
            Radar::Seen seen[Radar::most];const std::size_t n=r.solve(ms,seen,Radar::most);
            listed+=int(n);for(std::size_t i=0;i<n;++i)placed+=seen[i].known;
        }
        std::printf("radar: plain antenna, %d of %d placed\n",placed,listed);
        assert(listed==80 && placed==0);
    }
    // Standing still, no turn at all: everything heard is listed by strength, nothing is placed, the circle is small.
    {
        Radar r;uint32_t ms=0;
        for(int i=0;i<400;++i,ms+=50){r.turned(10,ms);uint8_t a[6];address(a,1+i%3);r.heard(a,true,int8_t(-50-10*(i%3)),ms,10);}
        Radar::Seen seen[Radar::most];const std::size_t n=r.solve(ms,seen,Radar::most);
        assert(n==3 && !seen[0].known && !seen[1].known && !seen[2].known && seen[0].contact->last==-50 && seen[2].contact->last==-70 && r.circle()<10);
    }
    // Room runs out. A louder stranger puts out the weakest; an equal one does not; a pinned one stays; the quiet go.
    {
        Radar r;uint8_t a[6];
        // The first two are the weakest, at -115 and -114; the rest of the table is louder, each with its own address.
        for(std::size_t d=0;d<Radar::most;++d){address(a,uint8_t(d+1));a[1]=uint8_t(d>>8);r.heard(a,true,int8_t(std::min(-5,-115+int(d))),1000,0);}
        assert(r.count()==Radar::most);
        address(a,1);r.pin(a);                                   // The weakest of all, and an alert.
        address(a,200);a[2]=9;r.heard(a,true,-112,1100,0);       // No louder than the weakest unpinned (-114) by 6.
        assert(!r.contact(a));
        address(a,201);a[2]=9;r.heard(a,true,-40,1200,0);
        assert(r.contact(a));
        address(a,1);assert(r.contact(a));                       // Pinned: still there.
        address(a,2);assert(!r.contact(a));                      // The weakest unpinned went.
        Radar::Seen seen[Radar::most];
        assert(r.solve(1300,seen,Radar::most)==Radar::most && seen[0].contact->pinned);
        assert(r.solve(1300+Radar::goneMs,seen,Radar::most)==0 && r.count()==0);
    }
    // The page: the first tile of the menu once the product has given it room. Standing still it lists everything
    // heard by loudness and places nothing; names come with the readings; the gyro is wanted while it is open so a
    // turn with a directional antenna places them; back leaves it, and readings are taken only while it is open.
    for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
        using K=lookout::LookoutApp;namespace recon=lookout::recon;using S=lookout::NetworkTracker::Sighting;
        static const recon::WatchEntry entries[]={{{0x0A,0x0B,0x0C},"MAKER A"}};
        static const recon::Watchlist list{entries,1};
        const S heard[]={{{0x02,0,0x5E,0,0,1},"ALPHA",1,20,1,-41},{{0x0A,0x0B,0x0C,0,0,4},"CAM 4",11,20,1,-49}};
        auto tracker=std::make_unique<lookout::NetworkTracker>();tracker->watch(&list);
        assert(tracker->pass(heard,2,0));
        skateboard::Input input;K app(input,size,{&tracker->store(),&tracker->pins(),nullptr,nullptr,&list});assert(app.valid());
        app.power({64,false,false,1});app.tick(2000);app.perform(K::DismissAlert);
        const uint8_t cam[6]={0x0A,0x0B,0x0C,0,0,4},other[6]={0x02,0,0x5E,0,0,9};
        app.perform(K::OpenMenu);
        assert(std::strcmp(app.sectionMenuModel().tiles[0].label,"RADAR"));       // No room given: no tile, and nothing opens.
        app.perform(K::MenuBase+5);assert(!app.radarOpen());
        auto room=std::make_unique<Radar>();app.radarRoom(room.get());app.turnThere(true);
        app.radarHeard(cam,false,-50,2100);assert(room->count()==0);      // Closed: nothing is taken.
        app.perform(K::BarHome);app.perform(K::OpenMenu);
        assert(!std::strcmp(app.sectionMenuModel().tiles[0].label,"RADAR") && app.sectionMenuModel().tiles[0].action==K::MenuBase+5);
        app.perform(K::MenuBase+5);
        assert(app.radarOpen() && app.wantsTurn());
        uint32_t ms=3000;
        // Standing still: both are there by loudness, named, and neither is placed.
        for(;ms<8000;ms+=50) {
            app.turned(10,ms);
            if(ms%250==0){app.radarHeard(cam,false,-55,ms,"CAM 4");app.radarHeard(other,true,-70,ms,"Tile");}
            app.tick(ms);
        }
        Radar::Seen seen[Radar::most];
        assert(room->count()==2 && room->solve(ms,seen,Radar::most)==2);
        assert(seen[0].contact->pinned && !seen[0].known && !seen[1].known && !std::strcmp(seen[1].contact->name,"Tile") && seen[1].contact->level()==-70);
        // One turn with a directional antenna: both are placed.
        for(double way=0;way<360;way+=0.4,ms+=50) {
            app.turned(float(way),ms);
            if(ms%250==0){app.radarHeard(cam,false,level(way,40,-55,10,1),ms);app.radarHeard(other,true,level(way,200,-70,10,1),ms);}
            app.tick(ms);
        }
        app.tick(ms+1100);
        assert(room->circle()==100 && room->solve(ms,seen,Radar::most)==2);
        assert(seen[0].known && apart(seen[0].ahead,40)<=20 && seen[1].known && apart(seen[1].ahead,200)<=20);
        app.perform(skateboard::exitAction);                              // The back arrow.
        assert(!app.radarOpen() && !app.wantsTurn());
        app.radarHeard(cam,false,-50,ms+3000);assert(room->count()==0 || !app.radarOpen());
        const std::size_t kept=room->count();app.radarHeard(other,true,-50,ms+3100);assert(room->count()==kept);
        // A Wi-Fi thing that gives no name is called by its maker, in capitals and cut to fit, once the card has
        // answered; the first empty result is only the notice that the asking began. Its own name, if it comes, wins.
        {
            app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+5);assert(app.radarOpen());
            const uint8_t hidden[6]={0x00,0x11,0x22,0x33,0,7};ms+=5000;
            for(int i=0;i<30;++i,ms+=50){if(i%5==0)app.radarHeard(hidden,false,-60,ms);app.tick(ms);}
            const uint64_t key=lookout::vendor::key(hidden);
            assert(key && app.vendorKey()==key && !room->contact(hidden)->name[0]);
            lookout::vendor::Result r{};r.key=key;app.vendorResult(r);
            assert(app.vendorKey()==key && !room->contact(hidden)->makerTried);
            std::snprintf(r.name,sizeof r.name,"Acme Networks of Somewhere Inc.");app.vendorResult(r);
            assert(!std::strcmp(room->contact(hidden)->name,"ACME NETWORKS OF SOM") && room->contact(hidden)->byMaker && app.vendorKey()==0);
            app.radarHeard(hidden,false,-60,ms,"BACK OFFICE");
            assert(!std::strcmp(room->contact(hidden)->name,"BACK OFFICE") && !room->contact(hidden)->byMaker);
            app.perform(skateboard::exitAction);assert(!app.radarOpen());
        }
        // The filters: a kind left off the glass, never both; only the named, or only the alerts. An alert stays
        // on the glass whatever is asked for. The counts say what is drawn, the word what is shown.
        {
            using A=lookout::AlertsApp;using P=lookout::RadarPage;
            app.perform(K::BarHome);app.perform(K::OpenMenu);app.perform(K::MenuBase+5);assert(app.radarOpen());
            const uint8_t quietWifi[6]={0x02,0x44,0x22,0x33,0,9},quietBle[6]={0x02,0x55,0x22,0x33,0,9};ms+=130000;
            for(int i=0;i<60;++i,ms+=50) {
                if(i%5==0){app.radarHeard(cam,false,-55,ms,"CAM 4");app.radarHeard(other,true,-70,ms,"Tile");app.radarHeard(quietWifi,false,-80,ms);app.radarHeard(quietBle,true,-82,ms);}
                app.tick(ms);
            }
            const auto& v=app.radarView();
            const auto alerts=[&]{unsigned n=0;for(std::size_t i=0;i<v.count;++i)n+=v.dots[i].alert;return n;};
            assert(v.count==4 && v.wifi==2 && v.ble==2 && v.heard==4 && !v.wifiOff && !v.bleOff && !v.some && !std::strcmp(v.heardWord,"HEARD") && alerts()==1);
            app.perform(A::RadarWifi);                         // Wi-Fi off: the Bluetooth, and the alert though it is Wi-Fi.
            assert(v.wifiOff && !v.bleOff && v.count==3 && v.ble==2 && v.wifi==1 && alerts()==1 && v.heard==4);
            app.perform(A::RadarBle);                          // Bluetooth off: Wi-Fi comes back.
            assert(v.bleOff && !v.wifiOff && v.count==2 && v.wifi==2 && v.ble==0);
            app.perform(A::RadarBle);assert(!v.bleOff && v.count==4);
            app.perform(A::RadarOnly);                         // The named: the alert and the tag.
            assert(v.some && !std::strcmp(v.heardWord,"NAMED") && v.count==2 && v.heard==2 && alerts()==1);
            app.perform(A::RadarWifi);assert(v.count==2 && v.wifiOff);          // The tag, and the alert still.
            app.perform(A::RadarWifi);
            app.perform(A::RadarOnly);assert(!std::strcmp(v.heardWord,"ALERTS") && v.count==1 && v.heard==1 && v.dots[0].alert);
            app.perform(A::RadarOnly);assert(!v.some && v.count==4 && v.heard==4);
            // The range: near is -70 dBm and louder, close -55 and louder; the alert stays, and the count is what matches.
            app.perform(A::RadarRange);assert(v.range==1 && v.count==2 && v.heard==2);          // The alert (-55) and the tag (-70).
            app.perform(A::RadarRange);assert(v.range==2 && v.count==1 && v.dots[0].alert);
            app.perform(A::RadarRange);assert(v.range==0 && v.count==4 && v.heard==4);
            // Each is where a finger finds it, apart from the others, and a tap there asks for it.
            for(const skateboard::Size size:{skateboard::Size{320,480},skateboard::Size{480,320}}) {
                skateboard::Rect box[4];
                for(int i=0;i<4;++i){box[i]=P::filterBox(size,2,i);assert(box[i].w>=40 && box[i].h>=40);}
                for(int i=0;i<4;++i)for(int k=i+1;k<4;++k)assert(!skateboard::intersect(box[i],box[k]).w || !skateboard::intersect(box[i],box[k]).h);
            }
            // With a street's worth on the glass, everything that takes a tap still does: the kit's list of places
            // to tap has room for 48, and the marks must leave the filters, the arrow back and the bar theirs.
            // (2026-12-18: forty marks and four filters left a board deaf to the rest.)
            {
                for(int i=0;i<40;++i,ms+=50) {
                    for(unsigned d=0;d<80;++d){const uint8_t a[6]={0x02,uint8_t(0x60+d),0x33,uint8_t(d*7),1,uint8_t(d)};app.radarHeard(a,d%2,int8_t(-50-int(d%30)),ms,d%3?"SOME NAME":"");}
                    app.tick(ms);
                }
                assert(v.count>=80);
                const auto hits=app.hits(size);
                bool wifi=false,ble=false,only=false,range=false,home=false,back=false,mark=false;
                for(int y=2;y<size.height;y+=4)for(int x=2;x<size.width;x+=4) {
                    const skateboard::Action at=hits.at({x,y});
                    wifi|=at==A::RadarWifi;ble|=at==A::RadarBle;only|=at==A::RadarOnly;range|=at==A::RadarRange;
                    home|=at==K::BarHome;back|=at==skateboard::exitAction;mark|=at>=400 && at<A::RadarWifi;
                }
                assert(wifi && ble && only && range);
                assert(home && back && mark);
                // And of the many of one name, two are named: the places go to different names.
                lookout::RadarView crowd=v;P::labelAll(crowd,size,2);
                unsigned same=0,all=0;
                for(const auto& a:crowd.labels)if(a.id){++all;same+=!std::strcmp(a.words,"SOME NAME") && a.id!=crowd.selected && !a.alert;}
                assert(same==2 && all>=3 && all<=crowd.labels.size());
            }
            // Names: one for each of the four, none over another, none over a corner's words.
            {
                lookout::RadarView names=v;P::labelAll(names,skateboard::Size{320,480},2);
                unsigned n=0;
                for(const auto& a:names.labels)if(a.id) {
                    ++n;
                    for(const auto& b:names.labels)if(b.id && b.id!=a.id)assert(!skateboard::intersect(a.box,b.box).w || !skateboard::intersect(a.box,b.box).h);
                    for(int c=0;c<4;++c){const auto corner=P::part(skateboard::Size{320,480},2,c);assert(!skateboard::intersect(a.box,corner).w || !skateboard::intersect(a.box,corner).h);}
                }
                assert(n>=2);                                  // The alert and the tag at least; the nameless two say what kind they are.
            }
            app.perform(skateboard::exitAction);assert(!app.radarOpen());
        }
    }
    std::puts("radar: several at once from one turn, a plain antenna places none, standing still lists by strength, places kept and given up, the page from the menu, a maker for the nameless, the filters");
}
