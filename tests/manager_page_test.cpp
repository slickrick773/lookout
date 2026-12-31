// The manager's first page: what it knows from a handheld's Position frames, and how it draws it.
// Made-up places, all within a degree of nought.
#include "driven_way.h"
#include "manager_page.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace skateboard;
namespace {
namespace link=skateboard::core::nodelink;
struct Labels final : Painter {
    int cut=0,count=0;char seen[64][24]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<64)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut off: \"%s\" in %dx%d\n",label,r.w,r.h);}
    }
    bool has(const char* label) const {for(int i=0;i<count && i<64;++i)if(!std::strcmp(seen[i],label))return true;return false;}
};
link::PositionNow at(double north,double east,uint16_t sequence,uint8_t marks=link::HasFix|link::HasTime) {
    link::PositionNow p;p.marks=marks;p.latitudeE7=link::degreesE7(north);p.longitudeE7=link::degreesE7(east);p.sequence=sequence;
    p.satellites=12;p.networks=340;p.bluetooth=1200;p.alerts=3;p.nodes=12;
    return p;
}
}
int main() {
    using lookout::manager::Heard;using lookout::manager::Page;
    const uint8_t one[3]{0xA1,0xB2,0xC3},two[3]{0x0D,0x0E,0x0F};
    {   // Nothing heard: nothing known.
        Heard h;assert(!h.any() && !h.heard() && !h.route().any && h.sinceMs(5000)==0);
    }
    {   // A ride: places in order, the frames missed counted by their numbers, and a second handheld left alone.
        Heard h;uint32_t now=1000;
        assert(h.take(one,at(0.5,0.5,10),now) && h.any() && h.heard()==1 && h.missed()==0 && h.places()==1);
        assert(h.route().any && h.route().pointCount==1 && !h.route().points[0].gap);
        now+=1000;assert(h.take(one,at(0.5005,0.5,11),now) && h.missed()==0 && h.route().pointCount==2 && !h.route().points[1].gap);
        now+=3000;assert(h.take(one,at(0.5010,0.5,14),now) && h.missed()==2 && h.heard()==3 && h.route().pointCount==3 && !h.route().points[2].gap);   // Two not heard: still one line.
        assert(!h.take(two,at(0.1,0.1,500),now) && h.others()==1 && h.heard()==3 && h.last().sequence==14);
        assert(h.sinceMs(now+2500)==2500);
        // A place closer than five metres to the last one kept is not another point, but the line ends there.
        now+=1000;assert(h.take(one,at(0.50101,0.5,15),now) && h.route().pointCount==3 && h.places()==5-1);
        // Silent for five seconds or more: the way to the next place is not known, and is drawn so.
        now+=7000;assert(h.take(one,at(0.5030,0.5,22),now) && h.missed()==2+6 && h.route().points[h.route().pointCount-1].gap);
        // The fix lost and found: no place while it is lost, and a break where it comes back.
        now+=1000;assert(h.take(one,at(0,0,23,link::HasTime),now) && h.route().pointCount==4);
        now+=1000;assert(h.take(one,at(0.5040,0.5,24),now) && h.route().pointCount==5 && h.route().points[4].gap);
        now+=1000;assert(h.take(one,at(0.5050,0.5,25),now) && !h.route().points[5].gap);
        // The handheld starts again: its numbers start again, and that is not six hundred frames missed.
        const uint32_t missed=h.missed();
        now+=2000;assert(h.take(one,at(0.5060,0.5,0),now) && h.missed()==missed && h.route().points[h.route().pointCount-1].gap);
        now+=1000;assert(h.take(one,at(0.5070,0.5,1),now) && h.missed()==missed);
        // The numbers go round at 65535 without a frame missed.
        Heard round;assert(round.take(one,at(0.5,0.5,65535),0) && round.take(one,at(0.5005,0.5,0),1000) && round.missed()==0 && !round.route().points[1].gap);
        // CLEAR TRAIL: the line goes, what is known of the handheld stays.
        h.clearTrail();assert(!h.route().any && h.places()==0 && h.any() && h.heard()==10);
        now+=1000;assert(h.take(one,at(0.5080,0.5,2),now) && h.route().pointCount==1 && !h.route().points[0].gap);
        // The first handheld silent for half a minute: a second one is taken, from nothing.
        now+=Heard::otherAfterMs;assert(h.take(two,at(0.2,0.2,7),now) && h.heard()==1 && h.others()==0 && h.route().pointCount==1 && h.last().sequence==7);
    }
    {   // A recording begun: the way is that drive's from its first place on.
        constexpr uint8_t on=link::HasFix|link::HasTime|link::Recording,off=link::HasFix|link::HasTime,blind=link::Recording;
        Heard h;uint32_t now=1000;uint16_t n=1;double north=0.5;
        const auto say=[&](uint8_t marks) {now+=1000;north+=0.0005;assert(h.take(one,(marks&link::HasFix)?at(north,0.5,n,marks):at(0,0,n,marks),now));++n;};
        for(int i=0;i<5;++i)say(off);
        assert(h.route().pointCount==5);
        const auto heard=h.heard();say(on);assert(h.route().pointCount==1 && h.route().points[0].north==h.route().last.north && !h.route().points[0].gap && h.places()==1 && h.heard()==heard+1);
        for(int i=0;i<4;++i)say(on);
        assert(h.route().pointCount==5);
        // Ended: the drive stays, its end the last place heard while it was recording, and does not go on while the board is about there. Another begun: the way is that one's.
        const auto end=h.route().last;assert(!h.finished());say(off);assert(h.finished() && h.route().pointCount==5);
        say(off);say(off);assert(h.finished() && h.route().pointCount==5 && h.route().last.north==end.north);
        say(on);assert(!h.finished() && h.route().pointCount==1);
        // Begun with no fix: what was drawn stays until the drive's first place, which nothing is joined to.
        for(int i=0;i<3;++i)say(on);
        say(off);assert(h.finished());say(blind);say(blind);assert(!h.finished() && h.route().pointCount==4);say(on);assert(h.route().pointCount==1 && !h.route().points[0].gap);
        // Begun with no fix and ended with none: nothing was driven, and nothing is cleared.
        say(on);say(off);assert(h.finished() && h.route().pointCount==2);say(blind);say(0);north-=0.0015;assert(h.finished());say(off);assert(h.finished() && h.route().pointCount==2);
        // Ended with no fix: the end is the last place there was, and a fix found close by leaves it there.
        say(on);say(on);say(0);assert(h.finished() && h.route().pointCount==2);say(off);assert(h.finished() && h.route().pointCount==2);
        // A silence, or a fix lost, in the middle of a drive is a break in it and not a new one.
        say(on);say(on);now+=20000;n+=20;say(on);assert(h.route().pointCount==3 && h.route().points[2].gap);say(blind);say(on);assert(h.route().pointCount==4 && h.route().points[3].gap);
        // The handheld restarted in a drive: it says it is not recording, and what it begins then is another.
        n=0;say(off);assert(h.finished() && h.route().pointCount==4);say(on);assert(h.route().pointCount==1);
        // And so with the first word heard of it saying that it records already; numbers that go round, or ten minutes unheard, are no restart.
        n=900;say(on);say(on);assert(h.route().pointCount==3);n=0;say(on);assert(h.route().pointCount==1);
        {Heard far;uint32_t t=0;for(const uint16_t number:{65534,65535,0,1,900}){++t;assert(far.take(one,at(0.5+0.0005*t,0.5,number,on),t*1000));}assert(far.route().pointCount==5);}
        // The end left by the handheld's 150 metres: the finished way and its flag go, and the way is anew from there, as with nothing recorded.
        {
            constexpr double metre=1/111320.0;static_assert(lookout::drives::DrivenWay::leftM==150);
            Heard left;uint32_t t=0;uint16_t number=0;const auto word=[&](double metres,uint8_t marks,uint32_t after=1000) {t+=after;assert(left.take(one,at(0.5+metres*metre,0.5,++number,marks),t));};
            for(int i=0;i<=20;++i)word(i*20,on);
            word(400,off);assert(left.finished() && left.route().pointCount==21);
            for(int i=0;i<600;++i){word(400+(i%8)*20,off);assert(left.finished() && left.route().pointCount==21);}      // Parked for ten minutes, and its fix wanders.
            assert(left.route().last.north==lookout::drives::Route::millionths(0.5+400*metre));
            word(555,off);assert(!left.finished() && left.route().pointCount==1 && !left.route().points[0].gap);
            word(575,off);assert(!left.finished() && left.route().pointCount==2);
            word(595,on);assert(left.route().pointCount==1);word(615,on);
            // The word of the end after some seconds missed, or half a minute: the end is the last place heard before it, and nothing is joined to it.
            const auto flagAt=[&](double metres) {return left.finished() && left.route().last.north==lookout::drives::Route::millionths(0.5+metres*metre);};
            word(815,off,9000);assert(flagAt(615) && left.route().pointCount==2);
            word(835,on);word(855,on);word(1200,off,Heard::otherAfterMs);assert(flagAt(855) && left.route().pointCount==2);
            // It is left by the same distance from where the handheld was first heard after it.
            word(1340,off);assert(flagAt(855));word(1060,off,60000);assert(flagAt(855));
            word(1355,off);assert(!left.finished() && left.route().pointCount==1);
            // CLEAR TRAIL, or another handheld followed, and there is no end to mark.
            word(1210,on);word(1230,off);assert(left.finished());left.clearTrail();assert(!left.finished());word(1240,off);assert(!left.finished());
            word(1250,on);word(1270,off);assert(left.finished());t+=Heard::otherAfterMs;assert(left.take(two,at(0.2,0.2,7),t) && !left.finished());
        }
        // A finished drive and silence, beside what the handheld itself draws (driven_way.h): ten minutes at 15 m/s, unheard for the last of
        // it, then parked and STOP. Both keep the line and the flag, and the board's stands where the drive was last heard.
        for(const unsigned silent:{0u,20u,29u,30u,31u,60u,590u}) {
            constexpr double metre=1/111320.0;
            Heard board;lookout::drives::DrivenWay own;own.placed(0.5,0.5,false,1);own.recorded(true);
            uint32_t t=1000;uint16_t number=0;double metres=0,heardAt=0;
            const auto place=[&] {return 0.5+metres*metre;};
            for(unsigned i=0;i<600;++i) {
                metres+=15;t+=1000;++number;own.tracked(place(),0.5,15,t);own.placed(place(),0.5,true,1);
                if(i<600-silent){assert(board.take(one,at(place(),0.5,number,on),t));heardAt=place();}
            }
            const auto before=board.route().pointCount;own.recorded(false);
            for(int i=0;i<600;++i) {                              // And ten minutes parked, its fix wandering.
                const double here=place()+(i%8)*15*metre;t+=1000;++number;
                assert(board.take(one,at(here,0.5,number,off),t));own.placed(here,0.5,false,1);
                assert(own.finished() && board.finished() && board.route().pointCount==before && board.route().last.north==lookout::drives::Route::millionths(heardAt));
            }
            metres+=200;t+=1000;++number;assert(board.take(one,at(place(),0.5,number,off),t));own.placed(place(),0.5,false,1);
            assert(!own.finished() && !board.finished() && board.route().pointCount==1);
        }
        // STOP pressed and driven on, the next word heard so many seconds later: the flag is at the drive's end all the same.
        for(const unsigned gap:{1u,5u,10u,20u,29u,45u}) {
            constexpr double metre=1/111320.0;Heard board;uint32_t t=1000;uint16_t number=0;double metres=0;
            for(int i=0;i<200;++i){metres+=15;t+=1000;assert(board.take(one,at(0.5+metres*metre,0.5,++number,on),t));}
            const int32_t last=lookout::drives::Route::millionths(0.5+metres*metre);
            metres+=15*gap;t+=1000*gap;number=static_cast<uint16_t>(number+gap);assert(board.take(one,at(0.5+metres*metre,0.5,number,off),t));
            assert(board.finished() && board.route().last.north==last);
        }
        {   // A new recording with no fix yet, as in a garage: no flag from its first word on, on either; the old line waits for the first place.
            constexpr double metre=1/111320.0;Heard board;lookout::drives::DrivenWay own;uint32_t t=1000;uint16_t number=0;
            own.recorded(true);
            for(int i=0;i<20;++i){t+=1000;assert(board.take(one,at(0.5+i*20*metre,0.5,++number,on),t));own.tracked(0.5+i*20*metre,0.5,20,t);own.placed(0.5+i*20*metre,0.5,true,1);}
            own.recorded(false);t+=1000;assert(board.take(one,at(0.5+380*metre,0.5,++number,off),t) && board.finished() && own.finished());
            own.recorded(true);
            for(int i=0;i<30;++i){t+=1000;assert(board.take(one,at(0,0,++number,blind),t) && !board.finished() && !own.finished() && board.route().pointCount==20);}
            t+=1000;assert(board.take(one,at(0.5+400*metre,0.5,++number,on),t) && !board.finished() && board.route().pointCount==1);
        }
        // First heard with a recording under way: from there on.
        Heard late;assert(late.take(one,at(0.5,0.5,9,on),1) && late.take(one,at(0.5005,0.5,10,on),1000) && late.route().pointCount==2);
        // Another handheld's recording, not followed, clears nothing of this one's.
        assert(!h.take(two,at(0.1,0.1,1,off),now) && !h.take(two,at(0.1,0.1,2,on),now) && h.route().pointCount==1);
    }
    {   // The page, at the board's size: words whole, the button only when there is a trail, the state as it changes.
        const Size size{800,480};Input input;Page page(input,size);
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("MANAGER") && l.has("NO HANDHELD HEARD") && l.has("WAITING FOR A HANDHELD") && l.has("CLEAR TRAIL"));}
        assert(page.hits(size).at({120,452})==0 && !page.tick(0) && !page.tick(999));
        {Labels l;page.paint(l,size,page.theme());assert(!l.has("FOLLOW") && page.hits(size).at({120,402})==0 && !page.following());}   // No map: nothing to follow over.
        uint32_t now=2000;
        page.take(one,at(0,0,1,0),now);assert(page.tick(now));
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("HEARING") && l.has("NO FIX") && l.has("NO PLACE YET") && l.has("340") && l.has("1200") && l.has("OFF"));}
        assert(page.hits(size).at({120,452})==0 && !page.tick(now+500));
        for(int i=0;i<40;++i){now+=1000;page.take(one,at(0.5+i*0.0005,0.5+(i>20?(i-20)*0.0005:0),static_cast<uint16_t>(2+i),link::HasFix|link::HasTime|link::Recording),now);assert(page.tick(now));}
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("FIX") && l.has("ON") && l.has("100%") && l.has("12") && l.has("NORTH UP"));}
        assert(page.track().drawn() && page.track().dotCount()>=30 && page.hits(size).at({120,452})==Page::ClearTrail);
        // Silent: said so once a second, after five.
        assert(!page.tick(now+900) && page.tick(now+1000) && page.tick(now+6000));
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("SILENT 6 s"));}
        // A tap on CLEAR TRAIL.
        const auto hits=page.hits(size);Point inside{0,0};
        for(int y=0;y<size.height && !inside.x;y+=4)for(int x=0;x<size.width;x+=4)if(hits.at({static_cast<int16_t>(x),static_cast<int16_t>(y)})==Page::ClearTrail){inside={static_cast<int16_t>(x),static_cast<int16_t>(y)};break;}
        assert(inside.x>0 && inside.x<size.width*3/10);
        assert(page.dispatch({PointerPhase::Down,inside,page.generation()},true)==0);
        assert(page.dispatch({PointerPhase::Up,inside,page.generation()},true)==Page::ClearTrail);
        page.perform(Page::ClearTrail);assert(!page.track().drawn() && page.hits(size).at({120,452})==0 && page.heard().any());
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("NO PLACE YET"));}
    }
    {   // The nodes, from their own Hellos: kept in the order of their addresses, changed only by what matters, forgotten when silent.
        using lookout::manager::Fleet;
        Fleet f;link::Status said;said.build=20;said.channels=11;
        const uint8_t a[3]{0x02,0x00,0x30},b[3]{0x02,0x00,0x10},c[3]{0x02,0x00,0x20},all[3]{0xFF,0xFF,0xFF};
        assert(f.hello(a,one,false,said,-40,1000) && f.hello(b,one,false,said,-50,1100) && f.hello(c,one,false,said,-60,1200) && f.count()==3);
        assert(!std::memcmp(f.node(0).id,b,3) && !std::memcmp(f.node(1).id,c,3) && !std::memcmp(f.node(2).id,a,3));
        assert(!f.hello(a,one,false,said,-41,3000) && f.node(2).hellos==2 && f.node(2).signal==-41 && f.count()==3);   // The same again: nothing to redraw.
        said.channels=0;assert(f.hello(c,one,false,said,-60,3100) && f.node(1).channels==0);                          // Now listening for Bluetooth.
        said.channels=11;said.build=21;assert(f.hello(b,one,false,said,-50,3200) && f.node(0).build==21);
        assert(f.hello(a,all,true,said,-40,3300) && f.node(2).toAll && f.hello(a,two,false,said,-40,3400) && !f.node(2).toAll);   // It lost its handheld, then found another.
        assert(f.fresh(0,3200+Fleet::freshMs-1) && !f.fresh(0,3200+Fleet::freshMs) && f.freshCount(13150)==2 && f.freshCount(13300)==1);
        assert(!f.forget(3100+Fleet::forgetMs-1) && f.forget(3100+Fleet::forgetMs) && f.count()==2 && f.forget(3400+Fleet::forgetMs) && f.count()==0);
        // No room for a twenty-fifth: counted and left out, and the rest stay.
        for(unsigned i=0;i<Fleet::most+1;++i){const uint8_t id[3]{0x02,0x01,static_cast<uint8_t>(i)};f.hello(id,one,false,said,-50,5000);}
        assert(f.count()==Fleet::most && f.over()==1);
    }
    {   // On the page: a tile for each node under the way driven, which gives up that room and no more.
        const Size size{800,480};Input input;Page page(input,size);link::Status said;said.build=20;said.channels=11;
        uint32_t now=1000;
        page.take(one,at(0.5,0.5,1),now);assert(page.tick(now));
        const uint8_t all[3]{0xFF,0xFF,0xFF};
        for(unsigned i=0;i<12;++i) {
            const uint8_t id[3]{0x02,0xA0,static_cast<uint8_t>(0x10+i)};
            said.channels=i==3?0:11;
            page.hello(id,i==10?two:i==11?all:one,i==11,said,-50,now);
        }
        assert(page.tick(now) && page.fleet().count()==12 && !page.tick(now+1));
        {Labels l;page.paint(l,size,page.theme());
         assert(l.cut==0 && l.has("02A010") && l.has("02A01B") && l.has("BUILD 20") && l.has("WI-FI") && l.has("BLUETOOTH") && !l.has("ANOTHER'S") && l.has("ALONE") && l.has("NORTH UP"));}
        // NODES is every node heard, whichever handheld each works for; the handheld here says twelve of its own, and satellites.
        {Labels l;page.paint(l,size,page.theme());int twelves=0;for(int i=0;i<l.count && i<64;++i)twelves+=!std::strcmp(l.seen[i],"12");assert(twelves==2);}
        // The same Hello again changes nothing drawn; a node quiet for ten seconds says so, a second at a time.
        {const uint8_t id[3]{0x02,0xA0,0x10};said.channels=11;page.hello(id,one,false,said,-50,now+500);}
        for(int i=0;i<9;++i){now+=1000;page.take(one,at(0.5,0.5,static_cast<uint16_t>(2+i)),now);page.tick(now);}
        now+=1000;page.take(one,at(0.5,0.5,11),now);assert(page.tick(now));
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("QUIET 10S") && l.has("WI-FI") && !l.has("QUIET 9S") && l.has("1/12"));}   // The one heard half a second later is not quiet yet.
        assert(page.tick(now+1000));
        // Long builds and a full roster still fit their tiles.
        said.build=3104;
        for(unsigned i=0;i<lookout::manager::Fleet::most;++i){const uint8_t id[3]{0x02,0xB0,static_cast<uint8_t>(i)};page.hello(id,one,false,said,-50,now);}
        page.tick(now);
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("BUILD 3104") && l.has("NORTH UP") && page.fleet().count()==lookout::manager::Fleet::most);}
        // Two minutes on, with no Hello: the tiles are gone and the way driven has the page again.
        now+=lookout::manager::Fleet::forgetMs;assert(page.tick(now) && page.fleet().count()==0);
    }
    {   // With squares to draw from: the way over a map while it fits one, the plain drawing when it does not.
        struct Made {
            bool read(uint8_t,uint32_t,uint32_t,uint16_t* into) {for(std::size_t i=0;i<lookout::manager::squares::pixels;++i)into[i]=0x39E7;return true;}
        } made;
        static uint16_t memory[12*lookout::manager::squares::pixels];
        lookout::manager::SquareCache<Made> cache(made,memory,12,1u<<13 | 1u<<16,"MADE-UP MAP");
        const Size size{800,480};Input input;Page page(input,size);
        page.maps(&cache);assert(page.tick(0) && !page.mapped());                     // Nothing heard: nothing to put on a map.
        uint32_t now=1000;
        for(int i=0;i<20;++i){now+=1000;page.take(one,at(0.5+i*0.0001,0.5,static_cast<uint16_t>(i)),now);page.tick(now);}
        assert(page.mapped() && page.map().zoom()==16);
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("MADE-UP MAP") && l.has("HEARING") && !l.has("NORTH UP"));}
        for(int i=0;i<40;++i){now+=1000;page.take(one,at(0.502+i*0.02,0.5,static_cast<uint16_t>(20+i)),now);page.tick(now);}
        assert(!page.mapped());                                                       // Further than the shallowest map there is.
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("NORTH UP") && !l.has("MADE-UP MAP") && l.has("FOLLOW"));}
        // FOLLOW: one zoom with the newest place in the middle, however long the way. Again: the whole way.
        assert(!page.following() && page.hits(size).at({120,402})==Page::FollowView && page.hits(size).at({120,452})==Page::ClearTrail);
        page.perform(Page::FollowView);
        assert(page.following() && page.mapped() && page.map().view()==lookout::manager::MapTrail::View::Following && page.map().zoom()==16 && !page.map().startShown());
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("MADE-UP MAP") && l.has("FOLLOW") && l.has("CLEAR TRAIL") && l.has("HEARD"));}
        now+=1000;page.take(one,at(0.502+40*0.02,0.5,60),now);assert(page.tick(now) && page.mapped() && page.following());
        page.perform(Page::FollowView);assert(!page.following() && !page.mapped());
        page.perform(Page::ClearTrail);now+=1000;page.take(one,at(0.9,0.5,62),now);page.tick(now);
        assert(page.mapped());
        page.maps(nullptr);page.tick(now);assert(!page.mapped());
    }
    {   // A handheld that is on is not told as lost for a quiet spell: counted for thirty seconds, the one followed and the others alike.
        Heard h;const uint8_t a[3]={1,1,1},b[3]={2,2,2};assert(!h.counted(5000));
        h.take(a,at(0.5,0.5,1),1000);h.take(b,at(0.5,0.5,1),1000);assert(h.counted(1000)==2);
        assert(h.counted(13000)==2 && !h.othersFresh(13000));h.take(a,at(0.5,0.5,9),13000);
        assert(h.counted(1000+Heard::otherCountedMs-1)==2 && h.counted(1000+Heard::otherCountedMs)==1 && !h.counted(13000+Heard::otherCountedMs));
    }
    {   // The first heard has no fix and the second has: the one with a fix is followed, after five seconds.
        Heard h;uint32_t now=1000;uint16_t n=1;const uint8_t blind[3]={1,1,1},sees[3]={2,2,2};
        const auto none=[&](uint8_t marks=0){h.take(blind,at(0,0,n,marks),now);};
        none();assert(!h.take(sees,at(0.5,0.5,1),now) && !std::memcmp(h.from(),blind,3));
        for(int i=0;i<4;++i){now+=1000;++n;none();assert(!h.take(sees,at(0.5,0.5,n),now));}
        now+=1000;++n;none();assert(h.take(sees,at(0.5,0.5,n),now) && !std::memcmp(h.from(),sees,3) && h.turned()==1 && (h.last().marks&link::HasFix) && h.route().pointCount==1);
        assert(h.otherCount()==1 && !std::memcmp(h.other(0).from,blind,3));
        // It stays there: with both at a fix, and through a short loss.
        for(int i=0;i<20;++i){now+=1000;++n;none(link::HasFix);assert(h.take(sees,at(0.5,0.5,n,i%4?link::HasFix:0),now));}
        assert(h.turned()==1);
        // Not while the one followed is recording, though its fix is lost: its drive is not cut in two.
        for(int i=0;i<20;++i){now+=1000;++n;assert(h.take(sees,at(0,0,n,link::Recording),now));none(link::HasFix);}
        assert(h.turned()==1 && !std::memcmp(h.from(),sees,3));
        // Nor from one chosen by a tap; nor to one that has no fix either.
        assert(h.followOther(0) && !std::memcmp(h.from(),blind,3));
        for(int i=0;i<20;++i){now+=1000;++n;none();assert(!h.take(sees,at(0.5,0.5,n),now));}
        Heard both;now=1000;for(int i=0;i<20;++i){now+=1000;both.take(blind,at(0,0,uint16_t(i),0),now);assert(!both.take(sees,at(0,0,uint16_t(i),0),now));}
        assert(!both.turned() && !std::memcmp(both.from(),blind,3));
    }
    {   // Other handhelds: kept by what each last said, in the order of their addresses, and let go when silent.
        const uint8_t three[3]{0x02,0x03,0x04},four[3]{0x05,0x06,0x07},five[3]{0x08,0x09,0x0A};
        Heard h;uint32_t now=1000;
        h.take(one,at(0.5,0.5,1),now);
        assert(!h.take(two,at(0.5002,0.5003,70),now) && h.otherCount()==1 && !std::memcmp(h.other(0).from,two,3) && h.other(0).last.sequence==70 && h.otherFresh(0,now));
        now+=1000;h.take(one,at(0.5,0.5,2),now);
        assert(!h.take(three,at(0.6,0.6,5),now) && h.otherCount()==2 && !std::memcmp(h.other(0).from,three,3) && !std::memcmp(h.other(1).from,two,3));   // By address.
        assert(!h.take(two,at(0.5003,0.5003,71),now) && h.otherCount()==2 && h.other(1).last.sequence==71 && h.others()==3);
        h.take(four,at(0.6,0.6,1),now);assert(h.otherCount()==3 && h.othersOver()==0);
        h.take(five,at(0.6,0.6,1),now);assert(h.otherCount()==3 && h.othersOver()==1);                        // No room for a fourth: counted.
        assert(h.othersFresh(now+9999)==3 && h.othersFresh(now+10000)==0 && !h.forgetOthers(now+119999) && h.forgetOthers(now+120000) && h.otherCount()==0);
        // The one followed silent for thirty seconds: the next to speak is followed, and is another no longer.
        h.take(two,at(0.5003,0.5003,72),now);assert(h.otherCount()==1);
        now+=Heard::otherAfterMs;assert(h.take(two,at(0.5003,0.5003,100),now) && !std::memcmp(h.from(),two,3) && h.otherCount()==0 && h.heard()==1);
        now+=1000;assert(!h.take(one,at(0.5,0.5,40),now) && h.otherCount()==1 && !std::memcmp(h.other(0).from,one,3));
        // By choice: the other is followed from where it last said it was, and the one followed is another.
        for(int i=0;i<5;++i){now+=1000;h.take(two,at(0.5003+i*0.0002,0.5003,static_cast<uint16_t>(101+i)),now);}
        assert(h.route().pointCount>=4 && !h.followOther(1) && h.followOther(0));
        assert(!std::memcmp(h.from(),one,3) && h.heard()==1 && h.missed()==0 && h.last().sequence==40 && h.route().pointCount==1 && h.places()==1);
        assert(h.otherCount()==1 && !std::memcmp(h.other(0).from,two,3) && h.other(0).last.sequence==105 && h.other(0).at==now);
        now+=1000;assert(h.take(one,at(0.5,0.5001,41),now) && h.heard()==2 && h.missed()==0 && !h.take(two,at(0.5,0.5,106),now) && !std::memcmp(h.from(),one,3));
    }
    {   // How a handheld itself is, by its own frame: in its row, followed or another, and dashes until it has said.
        Heard h;h.take(one,at(0.5,0.5,1),1000);h.take(two,at(0.5,0.5,1),1000);
        lookout::NodeDiagnostics rows[4];const uint8_t stranger[3]{0x0A,0x0B,0x0C};
        assert(h.hands(rows,4,1000)==2 && !rows[0].handSaid && !rows[0].chipSaid && !rows[1].handSaid);
        link::HandheldNow now;now.version[1]=5;now.version[2]=1;now.chip.marks=link::HasTemperature;now.chip.celsius=41;now.upSeconds=77;now.sweeps=9;now.retries=2;
        h.about(two,now);for(auto& r:rows)r={};
        assert(h.hands(rows,4,1000)==2);unsigned said=0;
        for(int i=0;i<2;++i)if(rows[i].handSaid){++said;assert(!std::memcmp(rows[i].id,two,3) && rows[i].handVersion[1]==5 && rows[i].chipSaid && rows[i].chipCelsius==41 && rows[i].uptimeSeconds==77 && rows[i].sweeps==9 && rows[i].retries==2);}
        assert(said==1);
        // Who may tell this board an alert: a handheld heard lately, and nobody else.
        assert(h.hand(one,2000) && h.hand(two,2000) && !h.hand(stranger,2000) && !h.hand(two,1000+Heard::otherForgetMs));
    }
    {   // On the page: a tile for another handheld ahead of the nodes', and its mark on the map where it is in the room.
        struct Made {
            bool read(uint8_t,uint32_t,uint32_t,uint16_t* into) {for(std::size_t i=0;i<lookout::manager::squares::pixels;++i)into[i]=0x39E7;return true;}
        } made;
        static uint16_t memory[12*lookout::manager::squares::pixels];
        lookout::manager::SquareCache<Made> cache(made,memory,12,1u<<13 | 1u<<16,"MADE-UP MAP");
        const Size size{800,480};Input input;Page page(input,size);
        uint32_t now=1000;
        for(int i=0;i<10;++i){now+=1000;page.take(one,at(0.5+i*0.0001,0.5,static_cast<uint16_t>(i)),now);page.tick(now);}
        {Labels l;page.paint(l,size,page.theme());assert(!l.has("HANDHELD") && l.cut==0);}
        page.take(two,at(0.5004,0.5006,7),now);assert(page.tick(now) && page.heard().otherCount()==1);
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("0D0E0F") && l.has("HANDHELD") && l.has("FIX") && l.has("HEARING"));}
        assert(!page.mapped());                                                       // No map: the tile only.
        page.maps(&cache);page.tick(now);
        assert(page.mapped() && page.map().spotCount()==1 && !page.map().spotDot(0).quiet);
        assert(page.map().spotDot(0).x>page.map().dot(0).x && page.map().spotDot(0).y<page.map().dot(0).y);   // North and east of the start.
        {Labels l;page.paint(l,size,page.theme());int tails=0;for(int i=0;i<l.count && i<64;++i)tails+=!std::strcmp(l.seen[i],"0D0E0F");
         assert(l.cut==0 && l.has("HANDHELD") && l.has("MADE-UP MAP") && tails==1 && l.has("-"));}        // Which it is, on its tile only. No node heard: NODES says none.
        // A tap on its tile follows it: the way starts anew from where it is, and the first is the other. Back again.
        {const auto hits=page.hits(size);Point inside{0,0};
         for(int y=0;y<size.height && !inside.x;y+=2)for(int x=0;x<size.width;x+=2)if(hits.at({static_cast<int16_t>(x),static_cast<int16_t>(y)})==Page::FollowHand){inside={static_cast<int16_t>(x),static_cast<int16_t>(y)};break;}
         assert(inside.x>240 && inside.y>400);
         page.perform(Page::FollowHand);
         assert(!std::memcmp(page.heard().from(),two,3) && page.heard().otherCount()==1 && !std::memcmp(page.heard().other(0).from,one,3) && page.heard().route().pointCount==1);
         {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("A1B2C3") && l.has("HANDHELD") && !l.has("0D0E0F"));}
         assert(page.mapped() && page.map().spotCount()==1 && page.hits(size).at(inside)==Page::FollowHand);
         page.perform(Page::FollowHand);assert(!std::memcmp(page.heard().from(),one,3) && !std::memcmp(page.heard().other(0).from,two,3));
         now+=1000;page.take(one,at(0.5009,0.5,10),now);page.take(two,at(0.5004,0.5006,8),now);page.tick(now);}
        // A node too: its tile after the handheld's. One with no fix: a tile and no mark. One far off: no mark.
        link::Status said;said.build=20;said.channels=11;const uint8_t node[3]{0x02,0xA0,0x10};
        page.hello(node,one,false,said,-50,now);page.tick(now);
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("HANDHELD") && l.has("02A010") && l.has("BUILD 20"));}
        now+=1000;page.take(one,at(0.501,0.5,10),now);page.take(two,at(0.5004,0.5006,8,link::HasTime),now);page.tick(now);
        {Labels l;page.paint(l,size,page.theme());assert(l.has("NO FIX") && page.map().spotCount()==0);}
        now+=1000;page.take(one,at(0.501,0.5,11),now);page.take(two,at(0.7,0.7,9),now);page.tick(now);
        assert(page.mapped() && page.map().spotCount()==0 && page.map().zoom()==16);   // It moves nothing: the room is the followed way's.
        page.perform(Page::FollowView);now+=1000;page.take(one,at(0.501,0.5,12),now);page.take(two,at(0.5012,0.5003,10),now);page.tick(now);
        assert(page.following() && page.map().spotCount()==1);
        // Quiet after ten seconds, grey and saying for how long; gone after two minutes, and its tile with it.
        for(int i=0;i<11;++i){now+=1000;page.take(one,at(0.501,0.5,static_cast<uint16_t>(13+i)),now);page.tick(now);}
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && l.has("QUIET 11S") && page.map().spotCount()==1 && page.map().spotDot(0).quiet);}
        {const auto hits=page.hits(size);for(int y=400;y<size.height;y+=2)for(int x=240;x<size.width;x+=2)assert(hits.at({static_cast<int16_t>(x),static_cast<int16_t>(y)})<Page::FollowHand);}   // A quiet one is not to be followed by a tap.
        for(int i=0;i<110;++i){now+=1000;page.take(one,at(0.501,0.5,static_cast<uint16_t>(24+i)),now);page.hello(node,one,false,said,-50,now);page.tick(now);}
        {Labels l;page.paint(l,size,page.theme());assert(l.cut==0 && !l.has("HANDHELD") && l.has("02A010") && page.heard().otherCount()==0 && page.map().spotCount()==0);}
    }
    {   // Handhelds as rows for the NODES page: the one followed first, each with what it last said, and none gone quiet.
        lookout::manager::Heard heard;
        const uint8_t first[3]{0x02,0xA0,0x01},second[3]{0x02,0xA0,0x02};
        link::PositionNow p;p.marks=link::HasFix|link::Recording;p.satellites=9;p.networks=120;p.bluetooth=45;p.alerts=3;p.nodes=6;
        link::PositionNow q;q.networks=7;
        heard.take(first,p,1000,-41);heard.take(second,q,1500,-70);
        lookout::NodeDiagnostics rows[4];
        assert(heard.hands(rows,4,2000)==2 && !std::memcmp(rows[0].id,first,3) && rows[0].handheld && rows[0].ageMs==1000 && rows[0].signal==-41);
        assert(rows[0].handFix && rows[0].handRecording && rows[0].handSatellites==9 && rows[0].handNetworks==120 && rows[0].handBluetooth==45 && rows[0].handAlerts==3 && rows[0].handNodes==6);
        assert(!std::memcmp(rows[1].id,second,3) && rows[1].handheld && !rows[1].handFix && !rows[1].handRecording && rows[1].handNetworks==7 && rows[1].signal==-70);
        assert(heard.hands(rows,1,2000)==1 && heard.hands(nullptr,4,2000)==0);
        assert(heard.hands(rows,4,1000+lookout::manager::Heard::otherFreshMs)==1 && !std::memcmp(rows[0].id,second,3));   // The first has gone quiet.
        assert(heard.hands(rows,4,1500+lookout::manager::Heard::otherFreshMs)==0);
    }
    std::printf("manager page: a ride heard, frames missed counted, breaks drawn as breaks, a second handheld not followed, with a tile and a mark on the map; nodes by their own Hellos; a map under the way where it fits, or following; the page at 800x480, no label cut off\n");
}
