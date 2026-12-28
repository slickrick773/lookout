#pragma once
// A map under the manager's trail, from squares on a card: the ordinary web-map squares, 256 by 256, numbered
// by zoom, column and row (Web Mercator), each a file of plain RGB565 with no header, as
// `<root>/<zoom>/<column>/<row>.565`. Nothing is decoded and nothing is fetched: a square is read whole and
// its rows are handed to the painter as they are.
//
// squares:: is the arithmetic. Squares is what the drawing asks of wherever they are kept; SquareCache keeps
// some in memory the caller gives it, over anything that can read one. MapTrail is the drawing, one of two
// views. Whole: the deepest zoom there is at which the whole way driven fits its room, the squares under it,
// and the way over them. Following: one zoom, the newest place in the middle, and as much of the way as is in
// the room. A way that fits at no zoom there is, or with no square under it, is not drawn here at all: the
// plain drawing (drive_track_page.h) shows it whole instead.
#include "drive_route.h"
#include "skateboard/core.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::manager {
namespace squares {
constexpr int side=256;
constexpr std::size_t pixels=static_cast<std::size_t>(side)*side,bytes=pixels*2;
constexpr uint8_t deepest=18;                          // Zooms 0 to 18: a bit for each in a 32-bit word.
constexpr double pi=3.14159265358979323846,furthest=85.05112878;   // Degrees north or south where the map ends.
struct World {double x,y;};                            // Pixels from the whole map's top left corner, at one zoom.
inline World world(double north,double east,uint8_t zoom) {
    const double size=256.0*static_cast<double>(1u<<zoom),latitude=std::max(-furthest,std::min(furthest,north))*pi/180;
    return {(east+180)/360*size,(1-std::asinh(std::tan(latitude))/pi)/2*size};
}
// The same place as two shares of the whole map, 32 bits each: good for every zoom, so worked out once for a
// place, since it costs a tangent and a logarithm where a chip has no arithmetic of this width.
struct Share {uint32_t x,y;};
inline Share share(double north,double east) {
    const auto w=world(north,east,0);
    const auto fixed=[](double part) {const double f=part/256*4294967296.0;return f<=0?0u:f>=4294967295.0?0xFFFFFFFFu:static_cast<uint32_t>(f);};
    return {fixed(w.x),fixed(w.y)};
}
// A share as a pixel of the whole map at a zoom, to the nearest; and as it is, for where between pixels.
inline int64_t pixel(uint32_t share,uint8_t zoom) {return (static_cast<int64_t>(share)+(int64_t{1}<<(23-zoom)))>>(24-zoom);}
inline double exact(double share,uint8_t zoom) {return std::ldexp(share,static_cast<int>(zoom)-24);}
inline double metresAPixel(double north,uint8_t zoom) {return 156543.03392804097*std::cos(north*pi/180)/static_cast<double>(1u<<zoom);}
// How many squares there are each way at a zoom.
inline uint32_t across(uint8_t zoom) {return 1u<<zoom;}
// The file's name. Zero if there is no room for it.
inline std::size_t name(char* out,std::size_t room,const char* root,uint8_t zoom,uint32_t column,uint32_t row) {
    const int n=std::snprintf(out,room,"%s/%u/%lu/%lu.565",root,static_cast<unsigned>(zoom),static_cast<unsigned long>(column),static_cast<unsigned long>(row));
    return n>0 && static_cast<std::size_t>(n)<room?static_cast<std::size_t>(n):0;
}
// One pixel as the files hold it: five bits of red, six of green, five of blue, low byte first.
constexpr uint16_t rgb565(uint8_t red,uint8_t green,uint8_t blue) {return static_cast<uint16_t>((red&0xF8)<<8 | (green&0xFC)<<3 | blue>>3);}
}

// What may be known of where a card's squares are, beyond which zooms it has: its map packs (manager_packs.h).
struct Cover {
    virtual uint32_t zoomsAt(squares::Share at) const=0;       // Bit z set: something that holds this place has zoom z. None: nothing holds it.
    virtual const char* creditAt(squares::Share at) const=0;   // Whose map it is there.
protected:
    ~Cover()=default;
};

class Squares {
public:
    virtual ~Squares()=default;
    virtual uint32_t zooms() const=0;                  // Bit z set: there are squares at zoom z.
    virtual const char* credit() const=0;              // Whose map it is, for the page to say.
    // The same at one place, where the squares know where they are: otherwise what there is anywhere.
    virtual uint32_t zoomsAt(squares::Share) const {return zooms();}
    virtual const char* creditAt(squares::Share) const {return credit();}
    // A drawing is about to ask for its squares: every one given from here on stays where it is until the next view().
    virtual void view()=0;
    // The square's 65,536 pixels, or null: there is none, or no room is left for it in this view.
    virtual const uint16_t* square(uint8_t zoom,uint32_t column,uint32_t row)=0;
};

// Some squares kept in memory. Reader has `bool read(uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into)`,
// false if there is no such square, and is asked once for each: a square that is not there is remembered so,
// for as long as the last `missesKept` of them.
template<class Reader> class SquareCache final : public Squares {
public:
    static constexpr std::size_t missesKept=48,most=96;   // Missing squares remembered; squares kept at most.
    // `memory` is room for `count` squares, squares::pixels each.
    SquareCache(Reader& reader,uint16_t* memory,std::size_t count,uint32_t zooms,const char* credit)
        : reader_(reader),memory_(memory),count_(std::min(count,most)),zooms_(zooms) {std::snprintf(credit_,sizeof credit_,"%s",credit?credit:"");}
    uint32_t zooms() const override {return zooms_;}
    const char* credit() const override {return credit_;}
    // Where the squares are, if that is known: then a place nothing holds has no zoom, and each place its own credit.
    void cover(const Cover* cover) {cover_=cover;}
    uint32_t zoomsAt(squares::Share at) const override {return cover_?cover_->zoomsAt(at)&zooms_:zooms_;}
    const char* creditAt(squares::Share at) const override {return cover_?cover_->creditAt(at):credit_;}
    void view() override {++view_;}
    const uint16_t* square(uint8_t zoom,uint32_t column,uint32_t row) override {
        if(zoom>squares::deepest || !(zooms_>>zoom&1) || column>=squares::across(zoom) || row>=squares::across(zoom))return nullptr;
        const Key key{zoom,column,row};
        for(std::size_t i=0;i<count_;++i)if(slots_[i].used && slots_[i].key==key){slots_[i].view=view_;slots_[i].asked=++clock_;++hits_;return at(i);}
        for(std::size_t i=0;i<missCount_;++i)if(misses_[i]==key)return nullptr;
        // The slot longest unasked that this view does not hold.
        std::size_t best=count_;
        for(std::size_t i=0;i<count_;++i) {
            if(!slots_[i].used){best=i;break;}
            if(slots_[i].view==view_)continue;
            if(best==count_ || slots_[i].asked<slots_[best].asked)best=i;
        }
        if(best==count_){++full_;return nullptr;}
        slots_[best].used=false;
        ++reads_;
        if(!reader_.read(zoom,column,row,at(best))) {
            misses_[missNext_]=key;missNext_=(missNext_+1)%missesKept;missCount_=std::min(missCount_+1,missesKept);
            return nullptr;
        }
        slots_[best]={key,view_,++clock_,true};
        return at(best);
    }
    // The card was changed: nothing kept is to be trusted.
    void forget() {for(auto& s:slots_)s.used=false;missCount_=missNext_=0;}
    // Another card's squares, or none (no zooms): what there is now and whose, and nothing kept of the last.
    void card(uint32_t zooms,const char* credit,const Cover* cover) {
        zooms_=zooms;std::snprintf(credit_,sizeof credit_,"%s",credit?credit:"");cover_=cover;forget();
    }
    uint32_t reads() const {return reads_;}            // Squares asked of the reader, found or not.
    uint32_t hits() const {return hits_;}
    uint32_t full() const {return full_;}              // Squares a view wanted and had no room for.
    std::size_t held() const {std::size_t n=0;for(std::size_t i=0;i<count_;++i)n+=slots_[i].used;return n;}
private:
    struct Key {uint8_t zoom;uint32_t column,row;bool operator==(const Key& o) const {return zoom==o.zoom && column==o.column && row==o.row;}};
    struct Slot {Key key{};uint32_t view=0,asked=0;bool used=false;};
    uint16_t* at(std::size_t i) const {return memory_+i*squares::pixels;}
    Reader& reader_;uint16_t* memory_;std::size_t count_;uint32_t zooms_;char credit_[40]{};const Cover* cover_=nullptr;
    std::array<Slot,most> slots_{};
    std::array<Key,missesKept> misses_{};std::size_t missCount_=0,missNext_=0;
    uint32_t view_=1,clock_=0,reads_=0,hits_=0,full_=0;
};

class MapTrail {
public:
    static constexpr int mostAcross=5,mostDown=4;      // Squares under a room of up to 1,024 by 768 pixels.
    enum class View : uint8_t {Whole,Following};
    static constexpr uint8_t followZoom=16;            // Following: this zoom, or the nearest there is, shallower first.
    // Something else to mark where it is, if that is in the room: another handheld. A block and no word: which
    // it is, is for the page to say elsewhere. It moves nothing: the room is the followed way's, in either view.
    static constexpr std::size_t mostSpots=4;
    struct Spot {double north=0,east=0;bool quiet=false;};
    // Why there is no map to draw, for a page that says so: no squares at all; no place yet; squares, but none
    // that hold the newest place; no zoom there at which the whole way fits its room; or no square under it
    // after all (a map with no bounds that the way has left, or squares gone from the card).
    enum class Miss : uint8_t {None,NoMaps,NoWay,NotCovered,TooWide,NoSquares};
    Miss miss() const {return miss_;}
    const char* credit() const {return credit_;}       // Whose map is under the room, once placed.
    // Works out where everything goes, once. False, and nothing to draw, if there is no way driven, no zoom at
    // which it fits `room` whole (following: no zoom at all), or no square under it.
    bool place(skateboard::Rect room,int scale,const drives::Route& route,Squares* from,View view=View::Whole,const Spot* spots=nullptr,std::size_t spotCount=0) {
        spots_=spots;spotsGiven_=spots?spotCount:0;spotCount_=0;
        room_=room;scale_=std::max(1,scale);mapped_=false;dotCount_=0;held_=0;columns_=rows_=0;bar_=0;barText_[0]=0;credit_="";startShown_=false;view_=view;
        miss_=Miss::None;
        if(!from || !from->zooms()){miss_=Miss::NoMaps;return false;}
        if(!route.any || room.w<=0 || room.h<=0){miss_=Miss::NoWay;return false;}
        if(view==View::Following)return follow(route,from);
        // The way's corners, as shares of the whole map: north and west are the lesser.
        uint32_t west=0xFFFFFFFFu,east=0,north=0xFFFFFFFFu,south=0;int32_t least=route.last.north,most=route.last.north;
        const std::size_t count=route.pointCount+1;
        for(std::size_t i=0;i<count;++i) {
            const auto at=flat(route,i);
            west=std::min(west,at.x);east=std::max(east,at.x);north=std::min(north,at.y);south=std::max(south,at.y);
            const int32_t n=(i<route.pointCount?route.points[i]:route.last).north;least=std::min(least,n);most=std::max(most,n);
        }
        const int edge=7*scale_,head=13*scale_+2;      // Room for the start's ring at each side and the end's flag above.
        const double wide=std::max(1,room.w-2*edge),high=std::max(1,room.h-head-edge-foot());
        here_=flat(route,route.pointCount);
        const uint32_t zooms=from->zoomsAt(here_);        // What there is where the way now is.
        if(!zooms){miss_=Miss::NotCovered;return false;}
        int zoom=-1;
        for(int z=squares::deepest;z>=0 && zoom<0;--z) {
            if(!(zooms>>z&1))continue;
            if(squares::exact(east-west,static_cast<uint8_t>(z))<=wide && squares::exact(south-north,static_cast<uint8_t>(z))<=high)zoom=z;
        }
        if(zoom<0){miss_=Miss::TooWide;return false;}
        zoom_=static_cast<uint8_t>(zoom);
        // The whole map's pixel that sits at the room's top left corner.
        const double left=squares::exact(static_cast<double>(west)+east,zoom_)/2-room.w/2.0,top=squares::exact(static_cast<double>(north)+south,zoom_)/2-(head+high/2.0);
        left_=static_cast<int64_t>(std::floor(left));top_=static_cast<int64_t>(std::floor(top));
        if(!under(from)){miss_=Miss::NoSquares;return false;}
        for(std::size_t i=0;i<count;++i) {
            const auto at=flat(route,i);const bool gap=i<route.pointCount?route.points[i].gap:route.gapWaiting;
            // From the squares' own corner, so the way and the map agree to the pixel.
            const Dot d{static_cast<int16_t>(room.x+(squares::pixel(at.x,zoom_)-left_)),static_cast<int16_t>(room.y+(squares::pixel(at.y,zoom_)-top_)),gap,false};
            if(dotCount_ && !d.gap && dots_[dotCount_-1].x==d.x && dots_[dotCount_-1].y==d.y)continue;
            if(dotCount_<dots_.size())dots_[dotCount_++]=d;
        }
        startShown_=true;
        scaleBar((least*1e-6+most*1e-6)/2,from);          // The scale at the middle of the way's latitude.
        spot();
        mapped_=true;
        return true;
    }
    // Places whose share of the map had to be worked out, since the start: one for each new place, and all of
    // them again only when the way thins itself.
    uint32_t workedOut() const {return workedOut_;}
    std::size_t spotCount() const {return spotCount_;}  // Spots that are in the room.
    struct SpotDot {int16_t x,y;bool quiet;};
    const SpotDot& spotDot(std::size_t i) const {return spotDots_[i];}
    bool mapped() const {return mapped_;}
    View view() const {return view_;}
    bool startShown() const {return startShown_;}      // Following: the way's start is in the room.
    uint8_t zoom() const {return zoom_;}
    int squaresWanted() const {return columns_*rows_;}
    int squaresHeld() const {return held_;}
    std::size_t dotCount() const {return dotCount_;}
    struct Dot {int16_t x,y;bool gap,lift;};           // Gap: dashed from the one before. Lift: no line from the one before.
    const Dot& dot(std::size_t i) const {return dots_[i];}

    void paint(skateboard::Painter& p,const skateboard::Theme& t) const {
        if(!mapped_)return;
        p.fill(room_,t.background);
        const skateboard::Rect strip=p.kept(room_);
        if(strip.w>0 && strip.h>0)for(int r=0;r<rows_;++r)for(int c=0;c<columns_;++c) {
            const uint16_t* pixels=squares_[r*mostAcross+c];
            if(!pixels)continue;                       // Not on the card: left plain.
            const int x=room_.x+static_cast<int>((firstColumn_+c)*squares::side-left_),y=room_.y+static_cast<int>((firstRow_+r)*squares::side-top_);
            const skateboard::Rect shown=skateboard::intersect({x,y,squares::side,squares::side},strip);
            for(int line=shown.y;line<shown.y+shown.h;++line)p.pixels(shown.x,line,pixels+static_cast<std::size_t>(line-y)*squares::side+(shown.x-x),shown.w);
        }
        paintWay(p,strip,t);
        // The foot: the scale, and whose map this is. On its own band, or laid over the map's lower left.
        // Over the map it is a size under the page's text, and only as wide as what it says.
        const int fs=over_?std::max(1,scale_-1):scale_;
        const int creditWide=static_cast<int>(std::strlen(credit_[0]?credit_:"NORTH UP"))*6,textWide=static_cast<int>(std::strlen(barText_))*6*fs;
        // Over the map it is one box at the middle of the room's foot, no wider than what it says: the scale, and
        // under it in the smallest text whose map this is, while that is to be said (credited).
        const bool crediting=over_ && credited_ && credit_[0];
        const int tuck=crediting?10:0,wide=std::min(room_.w,std::max(bar_?bar_+textWide+11*fs:0,crediting?creditWide+8*fs:0));
        const skateboard::Rect band=over_?skateboard::Rect{room_.x+(room_.w-wide)/2,room_.y+room_.h-14*fs-tuck,wide,14*fs+tuck}
                                         :skateboard::Rect{room_.x,room_.y+room_.h-foot(),room_.w,foot()};
        if(band.w<=0)return;
        p.fill(band,t.background);
        const int line=band.y+band.h-tuck-5*fs,left=band.x+4*fs;
        if(bar_) {
            p.fill({left,line,bar_,fs},t.text);p.fill({left,line-2*fs,fs,3*fs},t.text);p.fill({left+bar_-fs,line-2*fs,fs,3*fs},t.text);
            p.label({left+bar_+3*fs,band.y+band.h-tuck-11*fs,over_?textWide+2:band.w/4,9*fs},barText_,t.text,skateboard::Align::Left,fs);
        }
        if(crediting)p.label({band.x,band.y+band.h-tuck,band.w,tuck-1},credit_,t.muted,skateboard::Align::Center,1);
        else if(!over_)p.label({band.x+band.w/2,band.y+band.h-11*fs,band.w/2-4*fs,9*fs},credit_[0]?credit_:"NORTH UP",t.muted,skateboard::Align::Right,1);
    }
    // Over the map: whether whose map it is is being said now, under the scale. A page that stops it says it elsewhere.
    void credited(bool on) {credited_=on;}
    // The scale and the credit laid over the map, which then has the whole room. Say so before place().
    void over(bool on) {over_=on;}
private:
    int footHigh() const {return 14*scale_;}
    int foot() const {return over_?0:footHigh();}
    // The way and its marks, none of it outside the room: following, the way runs off its edges.
    void paintWay(skateboard::Painter& all,skateboard::Rect strip,const skateboard::Theme& t) const {
        skateboard::ClippedPainter p(all,room_);
        // Dark under bright, so it reads over any map.
        for(int pass=0;pass<2;++pass)for(std::size_t i=1;i<dotCount_;++i) {
            if(dots_[i].lift)continue;
            const bool dashed=dots_[i].gap;
            way(p,strip,dots_[i-1],dots_[i],pass?(dashed?t.bright:t.accent):t.background,dashed,(dashed?scale_:scale_+1)+(pass?0:2));
        }
        // Others: a block, amber or grey once quiet. Under the flag, so the one followed is on top where they
        // stand together.
        for(std::size_t i=0;i<spotCount_;++i) {
            const auto& o=spotDots_[i];const int r=3*scale_;
            p.fill({o.x-r-2,o.y-r-2,2*r+4,2*r+4},t.background);p.fill({o.x-r,o.y-r,2*r,2*r},o.quiet?t.muted:t.warning);
        }
        if(dotCount_) {                                // The start is a ring, the end a checkered flag, as on the plain drawing.
            const auto& a=dots_[0];const auto& b=dots_[dotCount_-1];const int r=4*scale_;
            if(startShown_){p.fill({a.x-r-1,a.y-r-1,2*r+2,2*r+2},t.background);p.fill({a.x-r,a.y-r,2*r,2*r},t.success);p.fill({a.x-r/2,a.y-r/2,r,r},t.background);}
            const int wide=11*scale_,high=12*scale_,c=2*scale_;
            const bool right=b.x+wide+2<=room_.x+room_.w;
            const skateboard::Rect f{right?b.x:b.x+scale_-wide,b.y-high,wide,high+scale_};
            p.fill({f.x-2,f.y-2,f.w+4,3*c+4},t.background);p.fill({b.x-2,f.y-2,scale_+4,f.h+4},t.background);
            p.fill({b.x,f.y,scale_,f.h},t.bright);
            for(int y=0;y<3;++y)for(int x=0;x<5;++x)if((x+y)%2==0)p.fill({f.x+(right?scale_:0)+x*c,f.y+y*c,c,c},t.bright);
        }
    }
    // The squares under the room, with its corner at left_, top_ of zoom_. False if there is none.
    bool under(Squares* from) {
        const int64_t size=static_cast<int64_t>(squares::side)*squares::across(zoom_);
        firstColumn_=floorOver(left_);firstRow_=floorOver(top_);
        columns_=static_cast<int>(std::min<int64_t>(mostAcross,floorOver(left_+room_.w-1)-firstColumn_+1));
        rows_=static_cast<int>(std::min<int64_t>(mostDown,floorOver(top_+room_.h-1)-firstRow_+1));
        from->view();
        for(int r=0;r<rows_;++r)for(int c=0;c<columns_;++c) {
            const int64_t column=firstColumn_+c,row=firstRow_+r;
            const uint16_t* pixels=column>=0 && row>=0 && column*squares::side<size && row*squares::side<size
                ?from->square(zoom_,static_cast<uint32_t>(column),static_cast<uint32_t>(row)):nullptr;
            squares_[r*mostAcross+c]=pixels;held_+=pixels!=nullptr;
        }
        return held_>0;
    }
    // The scale: the longest round length that takes up to a third of the width. And whose map it is.
    void scaleBar(double north,Squares* from) {
        const double metres=squares::metresAPixel(north,zoom_);
        struct Length {double metres;const char* text;};
        static constexpr Length lengths[]={{15.24,"50 ft"},{30.48,"100 ft"},{60.96,"200 ft"},{152.4,"500 ft"},{304.8,"1000 ft"},{804.672,"0.5 mi"},{1609.344,"1 mi"},{3218.688,"2 mi"},
            {8046.72,"5 mi"},{16093.44,"10 mi"},{32186.88,"20 mi"},{80467.2,"50 mi"},{160934.4,"100 mi"}};
        for(const auto& l:lengths)if(l.metres/metres<=room_.w/3.0){bar_=static_cast<int>(std::lround(l.metres/metres));std::snprintf(barText_,sizeof barText_,"%s",l.text);}
        credit_=from->creditAt(here_);
    }
    // The following view: the newest place in the middle of the room above the foot, at one zoom.
    bool follow(const drives::Route& route,Squares* from) {
        const std::size_t count=route.pointCount+1;
        here_=flat(route,count-1);
        const uint32_t zooms=from->zoomsAt(here_);        // What there is where the way now is.
        if(!zooms){miss_=Miss::NotCovered;return false;}
        int zoom=-1;
        for(int z=followZoom;z>=0 && zoom<0;--z)if(zooms>>z&1)zoom=z;
        for(int z=followZoom+1;z<=squares::deepest && zoom<0;++z)if(zooms>>z&1)zoom=z;
        if(zoom<0){miss_=Miss::NoSquares;return false;}
        zoom_=static_cast<uint8_t>(zoom);
        const auto here=here_;
        left_=static_cast<int64_t>(std::floor(squares::exact(here.x,zoom_)-room_.w/2.0));top_=static_cast<int64_t>(std::floor(squares::exact(here.y,zoom_)-(room_.h-foot())/2.0));
        if(!under(from)){miss_=Miss::NoSquares;return false;}
        // Each stretch cut to the room and a little over, so one that leaves it ends at its edge and one far off is not kept.
        const int over=4*scale_,x0=room_.x-over,y0=room_.y-over,x1=room_.x+room_.w+over,y1=room_.y+room_.h+over;
        auto put=[&](long x,long y,bool gap,bool lift) {
            const Dot d{static_cast<int16_t>(x),static_cast<int16_t>(y),gap,lift};
            if(dotCount_ && dots_[dotCount_-1].x==d.x && dots_[dotCount_-1].y==d.y && (lift || !gap))return;
            if(dotCount_<dots_.size())dots_[dotCount_++]=d;
        };
        auto joined=[&](long x,long y) {return dotCount_ && dots_[dotCount_-1].x==x && dots_[dotCount_-1].y==y;};
        auto inside=[&](int64_t x,int64_t y) {return x>=x0 && x<=x1 && y>=y0 && y<=y1;};
        int64_t beforeX=0,beforeY=0;
        for(std::size_t i=0;i<count;++i) {
            const auto at=flat(route,i);const bool gap=i<route.pointCount?route.points[i].gap:route.gapWaiting;
            const int64_t x=room_.x+(squares::pixel(at.x,zoom_)-left_),y=room_.y+(squares::pixel(at.y,zoom_)-top_);
            if(i==0)startShown_=x>=room_.x && x<room_.x+room_.w && y>=room_.y && y<room_.y+room_.h-foot();
            else if((beforeX<x0 && x<x0) || (beforeX>x1 && x>x1) || (beforeY<y0 && y<y0) || (beforeY>y1 && y>y1)) {}   // Wholly off one side: most of a long way.
            else if(inside(beforeX,beforeY) && inside(x,y)) {
                if(!joined(static_cast<long>(beforeX),static_cast<long>(beforeY)))put(static_cast<long>(beforeX),static_cast<long>(beforeY),false,true);
                put(static_cast<long>(x),static_cast<long>(y),gap,false);
            } else {
                // Liang and Barsky: the part of the stretch inside the box, as two shares of its length.
                double from01=0,to01=1;bool in=true;
                const double dx=static_cast<double>(x-beforeX),dy=static_cast<double>(y-beforeY),bx=static_cast<double>(beforeX),by=static_cast<double>(beforeY);
                const double sides[4][2]={{-dx,bx-x0},{dx,x1-bx},{-dy,by-y0},{dy,y1-by}};
                for(const auto& side:sides) {
                    if(side[0]==0){in=in && side[1]>=0;continue;}
                    const double part=side[1]/side[0];
                    if(side[0]<0)from01=std::max(from01,part);else to01=std::min(to01,part);
                }
                if(in && from01<=to01) {
                    const long ax=std::lround(bx+dx*from01),ay=std::lround(by+dy*from01);
                    if(!joined(ax,ay))put(ax,ay,false,true);
                    put(std::lround(bx+dx*to01),std::lround(by+dy*to01),gap,false);
                }
            }
            beforeX=x;beforeY=y;
        }
        if(!dotCount_)put(static_cast<long>(room_.x+(squares::pixel(here.x,zoom_)-left_)),static_cast<long>(room_.y+(squares::pixel(here.y,zoom_)-top_)),false,true);   // One place and no more.
        scaleBar(route.last.north*1e-6,from);
        spot();
        mapped_=true;
        return true;
    }
    // The spots given that are in the room above the foot, where each is to the pixel.
    void spot() {
        for(std::size_t i=0;i<spotsGiven_ && spotCount_<mostSpots;++i) {
            const auto at=squares::share(spots_[i].north,spots_[i].east);
            const int64_t x=room_.x+(squares::pixel(at.x,zoom_)-left_),y=room_.y+(squares::pixel(at.y,zoom_)-top_);
            const int r=3*scale_+2;
            if(x-r<room_.x || x+r>room_.x+room_.w || y-r<room_.y || y+r>room_.y+room_.h-foot())continue;
            spotDots_[spotCount_++]={static_cast<int16_t>(x),static_cast<int16_t>(y),spots_[i].quiet};
        }
    }
    // Where on the whole map the way's place `i` is, the newest being the one after the last kept. Kept beside
    // the place it was worked out for, so asked of the arithmetic once.
    squares::Share flat(const drives::Route& route,std::size_t i) {
        const bool newest=i>=route.pointCount;
        const auto& point=newest?route.last:route.points[i];
        Flat& f=flat_[newest?drives::Route::mostPoints:i];
        if(f.known && f.north==point.north && f.east==point.east)return f.at;
        // The newest is most often the last kept, again.
        const Flat* same=newest && route.pointCount?&flat_[route.pointCount-1]:nullptr;
        if(same && same->known && same->north==point.north && same->east==point.east)f=*same;
        else {f={point.north,point.east,squares::share(point.north*1e-6,point.east*1e-6),true};++workedOut_;}
        return f.at;
    }
    static int64_t floorOver(int64_t pixel) {return pixel>=0?pixel/squares::side:-((-pixel+squares::side-1)/squares::side);}
    // One stretch of the way, in squares `thick` across. The plain drawing's own line, with the thickness given.
    static void way(skateboard::Painter& p,skateboard::Rect strip,Dot a,Dot b,uint16_t color,bool dashed,int thick) {
        const int half=thick/2;
        if(std::max(a.y,b.y)+thick<strip.y || std::min(a.y,b.y)-thick>strip.y+strip.h || std::max(a.x,b.x)+thick<strip.x || std::min(a.x,b.x)-thick>strip.x+strip.w)return;
        const int dx=b.x-a.x,dy=b.y-a.y,steps=std::max({std::abs(dx),std::abs(dy),1});
        for(int i=0;i<=steps;++i) {
            if(dashed && i/8%2)continue;
            const int y=a.y+dy*i/steps-half;
            if(y+thick<=strip.y || y>=strip.y+strip.h)continue;
            p.fill({a.x+dx*i/steps-half,y,thick,thick},color);
        }
    }
    skateboard::Rect room_{};int scale_=1;bool mapped_=false,startShown_=false;View view_=View::Whole;uint8_t zoom_=0;
    int64_t left_=0,top_=0,firstColumn_=0,firstRow_=0;int columns_=0,rows_=0,held_=0;
    const uint16_t* squares_[mostAcross*mostDown]{};
    const Spot* spots_=nullptr;std::size_t spotsGiven_=0,spotCount_=0;std::array<SpotDot,mostSpots> spotDots_{};
    struct Flat {int32_t north=0,east=0;squares::Share at{};bool known=false;};
    std::array<Flat,drives::Route::mostPoints+1> flat_{};uint32_t workedOut_=0;
    std::array<Dot,2*(drives::Route::mostPoints+1)> dots_{};std::size_t dotCount_=0;   // Following: two for a stretch that crosses the room alone.
    int bar_=0;char barText_[12]{};const char* credit_="";bool over_=false,credited_=true;Miss miss_=Miss::NoMaps;squares::Share here_{};
};
}
