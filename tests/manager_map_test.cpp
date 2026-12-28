// The map under the manager's trail: the squares' arithmetic, the squares kept in memory, and the drawing.
// Made-up places, all within a degree of nought, and made-up squares.
#include "manager_map.h"
#include "skateboard/slick.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
using namespace skateboard;
using namespace lookout::manager;
namespace {
// Every square there is, each one colour told from its numbers; or none below a column, to try gaps.
struct Made {
    uint32_t reads=0,noneBelowColumn=0;
    static uint16_t colour(uint8_t zoom,uint32_t column,uint32_t row) {return static_cast<uint16_t>(0x0800+zoom*64+(column%8)*8+row%8);}
    bool read(uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {
        ++reads;
        if(column<noneBelowColumn)return false;
        for(std::size_t i=0;i<squares::pixels;++i)into[i]=colour(zoom,column,row);
        return true;
    }
};
// Counts what is drawn: pixels of picture, and whether any fell outside a room.
struct Seen final : Painter {
    Rect room{};long picture=0,outside=0,fills=0,fillsOutside=0;int cut=0;char words[8][40]{};int wordCount=0;
    void fill(Rect r,uint16_t) override {
        ++fills;
        if(r.w>0 && r.h>0 && (r.x<room.x || r.y<room.y || r.x+r.w>room.x+room.w || r.y+r.h>room.y+room.h))++fillsOutside;
    }
    void pixels(int x,int y,const uint16_t*,int count) override {
        picture+=count;
        if(x<room.x || y<room.y || x+count>room.x+room.w || y>=room.y+room.h)++outside;
    }
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(wordCount<8)std::snprintf(words[wordCount++],sizeof words[0],"%s",label);
        const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut off: \"%s\" in %dx%d\n",label,r.w,r.h);}
    }
    bool has(const char* word) const {for(int i=0;i<wordCount;++i)if(!std::strcmp(words[i],word))return true;return false;}
};
bool near(double a,double b,double within=0.01) {return std::fabs(a-b)<within;}
lookout::drives::Route ride(double north,double east,double northTo,double eastTo,int steps) {
    static lookout::drives::Route r;r.clear();
    for(int i=0;i<=steps;++i)r.point(north+(northTo-north)*i/steps,east+(eastTo-east)*i/steps,false);
    return r;
}
}
int main() {
    {   // The arithmetic: the whole map is one square at zoom 0 and doubles each way with each zoom.
        const auto a=squares::world(0,0,0),b=squares::world(0,0,1),c=squares::world(0.5,0.5,10),d=squares::world(-0.25,-0.75,15);
        assert(near(a.x,128) && near(a.y,128) && near(b.x,256) && near(b.y,256));
        assert(near(c.x,131436.089) && near(c.y,130707.906) && static_cast<int>(c.x)/256==513 && static_cast<int>(c.y)/256==510);
        assert(near(d.x,4176827.733) && near(d.y,4200129.441));
        assert(near(squares::world(89,0,3).y,0,0.001) && near(squares::world(-89,0,3).y,2048,0.001));   // Past the map's end is its end.
        assert(near(squares::metresAPixel(0.5,15),4.7771,0.001) && squares::across(0)==1 && squares::across(10)==1024);
        char name[40];
        assert(squares::name(name,sizeof name,"/sdcard/maps",15,16315,16406) && !std::strcmp(name,"/sdcard/maps/15/16315/16406.565"));
        assert(!squares::name(name,12,"/sdcard/maps",15,16315,16406));
        // A place as shares of the whole map, worked out once: the same pixel at every zoom as the long way round.
        for(const double north:{0.5,-0.25,0.9031,-0.0007})for(const double east:{0.5,-0.75,0.1234,0.00001})for(const uint8_t zoom:{0,3,12,16,18}) {
            const auto s=squares::share(north,east);const auto w=squares::world(north,east,zoom);
            assert(std::llabs(squares::pixel(s.x,zoom)-std::llround(w.x))<=(zoom>=17?1:0) && std::llabs(squares::pixel(s.y,zoom)-std::llround(w.y))<=(zoom>=17?1:0));
            assert(near(squares::exact(s.x,zoom),w.x,0.02) && near(squares::exact(s.y,zoom),w.y,0.02));
        }
        assert(squares::share(0,0).x==0x80000000u && squares::share(0,0).y==0x80000000u && squares::share(89,-180).x==0 && squares::share(89,0).y==0 && squares::share(-89,179.9999999).y==0xFFFFFFFFu);
        assert(squares::rgb565(255,255,255)==0xFFFF && squares::rgb565(255,0,0)==0xF800 && squares::rgb565(0,255,0)==0x07E0 && squares::rgb565(0,0,255)==0x001F && squares::bytes==131072);
    }
    {   // The squares kept: read once, a missing one remembered, what a view holds never taken from it.
        Made made;std::vector<uint16_t> memory(4*squares::pixels);
        SquareCache<Made> cache(made,memory.data(),4,1u<<10 | 1u<<15,"MADE UP");
        assert(cache.zooms()==(1u<<10 | 1u<<15) && !std::strcmp(cache.credit(),"MADE UP"));
        cache.view();
        const uint16_t* a=cache.square(10,513,510);
        assert(a && a[0]==Made::colour(10,513,510) && a[squares::pixels-1]==a[0] && made.reads==1);
        assert(cache.square(10,513,510)==a && made.reads==1 && cache.hits()==1);
        assert(!cache.square(11,1,1) && !cache.square(10,1024,0) && !cache.square(10,0,1024) && made.reads==1);     // No such zoom; past the map's edge.
        assert(cache.square(10,514,510) && cache.square(10,513,511) && cache.square(10,514,511) && made.reads==4 && cache.held()==4);
        assert(!cache.square(10,515,510) && cache.full()==1 && made.reads==4 && cache.square(10,513,510)==a);         // No room in this view: not read, nothing lost.
        cache.view();
        assert(cache.square(10,514,510) && cache.square(10,515,510) && made.reads==5 && cache.held()==4);             // The next view: the one longest unasked gave its room.
        assert(cache.square(10,513,510)==a && made.reads==5);
        made.noneBelowColumn=600;cache.view();
        assert(!cache.square(15,500,500) && made.reads==6 && !cache.square(15,500,500) && made.reads==6);            // Not there: asked of the card once.
        cache.forget();made.noneBelowColumn=0;
        assert(cache.held()==0 && cache.square(15,500,500) && made.reads==7);
    }
    const Rect room{240,44,560,436};
    {   // The drawing. A short way: the deepest zoom there is, the room covered once, the way inside it.
        Made made;std::vector<uint16_t> memory(16*squares::pixels);
        SquareCache<Made> cache(made,memory.data(),16,1u<<12 | 1u<<14 | 1u<<16,"MADE-UP MAP");
        MapTrail map;
        auto route=ride(0.5,0.5,0.5008,0.5012,20);
        assert(map.place(room,2,route,&cache) && map.mapped() && map.zoom()==16 && map.squaresHeld()==map.squaresWanted() && map.squaresWanted()<=12);
        assert(map.dotCount()>=10);
        for(std::size_t i=0;i<map.dotCount();++i)assert(map.dot(i).x>=room.x && map.dot(i).x<room.x+room.w && map.dot(i).y>=room.y && map.dot(i).y<room.y+room.h);
        // North is up and east is right.
        assert(map.dot(map.dotCount()-1).y<map.dot(0).y && map.dot(map.dotCount()-1).x>map.dot(0).x);
        Seen seen;seen.room=room;map.paint(seen,slick);
        if(seen.picture!=static_cast<long>(room.w)*room.h || seen.outside || seen.cut)std::printf("  picture %ld of %ld, outside %ld, cut %d, words %s | %s\n",seen.picture,static_cast<long>(room.w)*room.h,seen.outside,seen.cut,seen.words[0],seen.words[1]);
        assert(seen.picture==static_cast<long>(room.w)*room.h && seen.outside==0 && seen.cut==0 && seen.has("MADE-UP MAP") && seen.has("1000 ft"));
        // Strip by strip, as the display asks: the same pixels in all, none twice.
        long inStrips=0;
        for(int top=0;top<480;top+=32) {
            struct Strip final : Painter {
                Rect clip{};long picture=0;
                void fill(Rect,uint16_t) override {}
                Rect kept(Rect r) const override {return intersect(r,clip);}
                void pixels(int,int y,const uint16_t*,int count) override {assert(y>=clip.y && y<clip.y+clip.h);picture+=count;}
                void text(Rect,const char*,uint16_t,int) override {}
            } strip;
            strip.clip={0,top,800,32};map.paint(strip,slick);inStrips+=strip.picture;
        }
        assert(inStrips==seen.picture);
        // A second place() of the same way reads nothing more, and works no place out again; nor does the other view.
        const uint32_t reads=made.reads,worked=map.workedOut();
        assert(worked==route.pointCount && map.place(room,2,route,&cache) && made.reads==reads && map.workedOut()==worked);
        assert(map.place(room,2,route,&cache,MapTrail::View::Following) && map.workedOut()==worked);
        // Every dot where the long way round puts it, to the pixel.
        assert(map.place(room,2,route,&cache));
        {const auto first=squares::world(route.points[0].north*1e-6,route.points[0].east*1e-6,16),end=squares::world(route.last.north*1e-6,route.last.east*1e-6,16);
         assert(map.dot(map.dotCount()-1).x-map.dot(0).x==std::llround(end.x)-std::llround(first.x) && map.dot(map.dotCount()-1).y-map.dot(0).y==std::llround(end.y)-std::llround(first.y));}
        // One place more: one worked out.
        route.point(0.50082,0.50123,false);assert(map.place(room,2,route,&cache) && map.workedOut()==worked+1);
        route=ride(0.5,0.5,0.5008,0.5012,20);
        // A longer way: a shallower zoom, so that it is whole.
        route=ride(0.5,0.5,0.53,0.56,40);
        assert(map.place(room,2,route,&cache) && map.zoom()==12);
        for(std::size_t i=0;i<map.dotCount();++i)assert(map.dot(i).x>=room.x && map.dot(i).x<room.x+room.w && map.dot(i).y>=room.y && map.dot(i).y<room.y+room.h);
        // Too long for any zoom there is: not drawn here, so the plain drawing has it.
        route=ride(0.1,0.1,0.9,0.9,40);
        assert(!map.place(room,2,route,&cache) && !map.mapped());
        Seen none;map.paint(none,slick);assert(none.picture==0 && none.fills==0);
        // Standing still is the deepest zoom.
        route=ride(0.5,0.5,0.5,0.5,1);
        assert(map.place(room,2,route,&cache) && map.zoom()==16 && map.dotCount()==1);
    }
    {   // Squares missing: where some are, they are drawn and the rest left plain; where none is, no map.
        Made made;made.noneBelowColumn=32860;std::vector<uint16_t> memory(16*squares::pixels);
        SquareCache<Made> cache(made,memory.data(),16,1u<<16,"");
        MapTrail map;auto route=ride(0.5,0.5,0.5004,0.5006,10);
        assert(map.place(room,2,route,&cache) && map.squaresHeld()>0 && map.squaresHeld()<map.squaresWanted());
        Seen seen;seen.room=room;map.paint(seen,slick);
        assert(seen.picture>0 && seen.picture<static_cast<long>(room.w)*room.h && seen.outside==0 && seen.has("NORTH UP"));
        made.noneBelowColumn=40000;cache.forget();
        assert(!map.place(room,2,route,&cache) && !map.mapped());
        lookout::drives::Route empty;empty.clear();
        assert(!map.place(room,2,empty,&cache) && !map.place(room,2,route,nullptr));
    }
    {   // Following: one zoom, the newest place in the middle of the room above the foot, the way cut to the room.
        using View=MapTrail::View;
        Made made;std::vector<uint16_t> memory(24*squares::pixels);
        SquareCache<Made> cache(made,memory.data(),24,1u<<12 | 1u<<14 | 1u<<16,"MADE-UP MAP");
        MapTrail map;
        const int middleX=room.x+room.w/2,middleY=room.y+(room.h-28)/2;
        auto inRoom=[&](const MapTrail& m) {
            for(std::size_t i=0;i<m.dotCount();++i)if(m.dot(i).x<room.x-8 || m.dot(i).x>room.x+room.w+8 || m.dot(i).y<room.y-8 || m.dot(i).y>room.y+room.h+8)return false;
            return true;
        };
        auto last=[&](const MapTrail& m) {return m.dot(m.dotCount()-1);};
        auto middle=[&](MapTrail::Dot d) {return std::abs(d.x-middleX)<=1 && std::abs(d.y-middleY)<=1;};   // To the pixel the room's corner was rounded to.
        // A short way: all of it in the room, the start's ring with it, nothing lifted.
        auto route=ride(0.5,0.5,0.5008,0.5012,20);
        assert(map.place(room,2,route,&cache,View::Following) && map.view()==View::Following && map.zoom()==16 && map.startShown() && map.squaresHeld()==map.squaresWanted());
        assert(std::abs(last(map).x-middleX)<=1 && std::abs(last(map).y-middleY)<=1 && map.dotCount()>=10 && inRoom(map));
        for(std::size_t i=1;i<map.dotCount();++i)assert(!map.dot(i).lift);
        assert(map.dot(0).y>last(map).y && map.dot(0).x<last(map).x);                 // North is up and east is right.
        {Seen seen;seen.room=room;map.paint(seen,slick);
         assert(seen.picture==static_cast<long>(room.w)*room.h && seen.outside==0 && seen.fillsOutside==0 && seen.cut==0 && seen.has("MADE-UP MAP") && seen.has("1000 ft"));}
        // A long one, that the whole view shows at zoom 12: the same zoom here, the newest place still in the
        // middle, the start out of the room, and the way coming in at an edge.
        route=ride(0.5,0.5,0.53,0.56,40);
        assert(map.place(room,2,route,&cache) && map.zoom()==12 && map.view()==View::Whole && map.startShown());
        assert(map.place(room,2,route,&cache,View::Following) && map.zoom()==16 && !map.startShown() && inRoom(map));
        assert(std::abs(last(map).x-middleX)<=1 && std::abs(last(map).y-middleY)<=1 && map.dotCount()>=3 && map.dotCount()<12 && map.dot(0).lift);
        assert(map.dot(0).x<=room.x || map.dot(0).y>=room.y+room.h);                  // From the south-west, so in by the left or the bottom.
        {Seen seen;seen.room=room;map.paint(seen,slick);assert(seen.picture==static_cast<long>(room.w)*room.h && seen.outside==0 && seen.fillsOutside==0 && seen.cut==0);}
        // A step on of a few pixels: no square read again. A step of a square and a half east: only what came in.
        uint32_t reads=made.reads;
        route.point(0.53,0.56002,false);assert(map.place(room,2,route,&cache,View::Following) && made.reads==reads);
        route.point(0.53,0.5683,false);assert(map.place(room,2,route,&cache,View::Following) && made.reads>reads && made.reads<=reads+2*static_cast<uint32_t>(MapTrail::mostDown));
        assert(map.squaresHeld()==map.squaresWanted());
        // Out of the room and back: lifted where it comes in again, and a stretch that only crosses is kept.
        route=ride(0.5,0.5,0.5,0.5004,4);
        route.point(0.5,0.52,false);route.point(0.51,0.52,false);route.point(0.51,0.48,false);route.point(0.5,0.48,false);route.point(0.5,0.5,false);
        assert(map.place(room,2,route,&cache,View::Following) && map.startShown() && inRoom(map));
        {int lifts=0;for(std::size_t i=1;i<map.dotCount();++i)lifts+=map.dot(i).lift;assert(lifts==1);}
        assert(middle(map.dot(0)) && middle(last(map)) && map.dot(1).x>map.dot(0).x);
        route=ride(0.5,0.47,0.5,0.53,1);route.point(0.5,0.5,false);                    // West to east straight through the middle, then back to it.
        assert(map.place(room,2,route,&cache,View::Following) && !map.startShown() && map.dotCount()==3 && map.dot(0).x<=room.x && map.dot(1).x>=room.x+room.w && middle(last(map)));
        // Standing still: one place, in the middle.
        route=ride(0.5,0.5,0.5,0.5,1);
        assert(map.place(room,2,route,&cache,View::Following) && map.dotCount()==1 && map.startShown() && middle(last(map)));
        // A way too long for any zoom there is, is followed all the same.
        route=ride(0.1,0.1,0.9,0.9,40);
        assert(!map.place(room,2,route,&cache) && map.place(room,2,route,&cache,View::Following) && map.zoom()==16);
        // The zoom: sixteen, or the nearest there is, shallower first.
        route=ride(0.5,0.5,0.5008,0.5012,20);
        {SquareCache<Made> shallow(made,memory.data(),24,1u<<12 | 1u<<14,"");assert(map.place(room,2,route,&shallow,View::Following) && map.zoom()==14);}
        {SquareCache<Made> deep(made,memory.data(),24,1u<<17 | 1u<<18,"");assert(map.place(room,2,route,&deep,View::Following) && map.zoom()==17);}
        {SquareCache<Made> none(made,memory.data(),24,0,"");assert(!map.place(room,2,route,&none,View::Following));}
        // Spots: marked where they are if that is in the room, in either view, and moving nothing.
        {MapTrail::Spot spots[3];
         spots[0].north=0.5004;spots[0].east=0.5003;
         spots[1].north=0.7;spots[1].east=0.7;                                          // Far off.
         spots[2].north=0.5009;spots[2].east=0.5013;spots[2].quiet=true;
         assert(map.place(room,2,route,&cache) && map.spotCount()==0);
         const auto zoom=map.zoom();const auto end=map.dot(map.dotCount()-1);
         for(const auto view:{View::Whole,View::Following}) {
             assert(map.place(room,2,route,&cache,view,spots,3) && map.spotCount()==2 && map.zoom()==16 && !map.spotDot(0).quiet && map.spotDot(1).quiet);
             const auto first=squares::world(0.5,0.5,16),there=squares::world(0.5004,0.5003,16);
             assert(map.spotDot(0).x-map.dot(0).x==std::llround(there.x)-std::llround(first.x) && map.spotDot(0).y-map.dot(0).y==std::llround(there.y)-std::llround(first.y));
             Seen seen;seen.room=room;map.paint(seen,slick);Seen bare;bare.room=room;
             assert(seen.outside==0 && seen.fillsOutside==0 && seen.cut==0 && seen.wordCount==2);            // The scale and whose map: no word for a spot.
             assert(map.place(room,2,route,&cache,view));map.paint(bare,slick);assert(seen.fills==bare.fills+4);   // Two blocks, each with its dark edge.
             assert(map.place(room,2,route,&cache,view,spots,3));
         }
         assert(map.place(room,2,route,&cache,View::Whole,spots,3) && map.zoom()==zoom && map.dot(map.dotCount()-1).x==end.x && map.dot(map.dotCount()-1).y==end.y);
        }
        // No square under it: not drawn here.
        made.noneBelowColumn=40000;cache.forget();
        assert(!map.place(room,2,route,&cache,View::Following) && !map.mapped());
    }
    std::printf("manager map: the squares' numbers, squares kept and let go, the way drawn whole over them at the deepest zoom that fits, or followed at one zoom and cut to the room, other handhelds marked where they are\n");
}
