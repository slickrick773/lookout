#pragma once
// A map under the manager's trail, from squares on a card: the ordinary web-map squares, 256 by 256, numbered
// by zoom, column and row (Web Mercator), each a file of plain RGB565 with no header, as
// `<root>/<zoom>/<column>/<row>.565`. Nothing is decoded and nothing is fetched: a square is read whole and
// its rows are handed to the painter as they are.
//
// squares:: is the arithmetic. Squares is what the drawing asks of wherever they are kept; SquareCache keeps
// some in memory the caller gives it, over anything that can read one. MapTrail is the drawing, one of three
// views. Whole: the deepest zoom there is at which the whole way driven fits its room, the squares under it,
// and the way over them. Following: one zoom, the newest place in the middle, and as much of the way as is in
// the room. Around, for a drive that is over: the same, with any place in the middle, on a map there or not. A
// way that fits at no zoom there is, or with no square under it, is not drawn here at all otherwise: the
// plain drawing (drive_track_page.h) shows it whole instead. On a small screen, where the page gives the parts it leaves
// clear (clearParts), one that fits at no zoom is followed.
//
// MappedCameras is what the drawing asks of a list of cameras other people have mapped (manager_cameras.h): marks
// under the way, which say that one is mapped there and nothing of what is heard.
#include "drive_route.h"
#include "skateboard/core.h"
#include <algorithm>
#include <array>
#include <bitset>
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
// How far north a share down the map is, in degrees.
inline double north(uint32_t down) {return std::atan(std::sinh(pi*(1-down/2147483648.0)))*180/pi;}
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
    // Or they draw themselves, from a picture that somebody else fills as the card gives it (map_picture.h): then the
    // drawing asks for no square, and says instead which part of the whole map its room shows, in pixels at that zoom.
    // False: it is known that there is nothing there. What has not come yet is not known: it is left as the ground.
    virtual bool draws() const {return false;}
    virtual bool want(uint8_t /*zoom*/,int64_t /*left*/,int64_t /*top*/,int /*wide*/,int /*high*/) {return false;}
    // What there is of that part, in the strip the painter shows; `left` and `top` are the room's corner, as wanted.
    virtual void draw(skateboard::Painter&,skateboard::Rect /*room*/,skateboard::Rect /*strip*/,uint8_t /*zoom*/,int64_t /*left*/,int64_t /*top*/) const {}
    // More of it has come than was there at the last want(): the page is to be placed and drawn again.
    virtual bool came(uint32_t /*nowMs*/) {return false;}
    virtual bool more() const {return false;}           // More is there than the last asking had, for a page that a finger is dragging and no clock turns.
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

// A camera where a public map has one, and which ways it is mapped as looking; or a spot where a list says one was
// bought and nobody has confirmed it. The kinds are the file's own numbers (manager_cameras.h).
struct MappedCamera {
    enum Kind : uint8_t {PlateReader=1,Police,Unconfirmed};   // Police: run by the police, or by a town, a city or a county itself. One kind, one mark.
    squares::Share at{};uint8_t bearings=0;std::array<uint8_t,5> bearing{};uint8_t kind=PlateReader;   // Degrees clockwise from north, halved: 0 to 179.
};
class MappedCameras {
public:
    // Those from one corner of a part of the map to the other, and maybe more around it. None, and null, is no word
    // that there are none. They stay where they are until the next asking.
    virtual const MappedCamera* under(squares::Share northWest,squares::Share southEast,std::size_t& count)=0;
    virtual const char* date() const=0;                // As of when they were mapped.
    virtual bool any() const=0;                        // There is a list.
    virtual bool whole() const=0;                      // All the plate readers it has of the part last asked for were given.
    // The part last asked for has come, and there was no room for all its plate readers. One that is late, or was refused, is no such thing.
    virtual bool crowded() const {return false;}
    // The other kinds, on a list that has any: how many in the whole of it, whether they are wanted from the next asking
    // on, and whether all of them were given. Any of them that are given come after every plate reader.
    virtual uint32_t police() const {return 0;}
    virtual uint32_t unconfirmed() const {return 0;}
    virtual void others(bool /*wanted*/) {}
    // From the next asking on: whether the plate readers are wanted, and among the other kinds the spots not confirmed. All are, unless this
    // says otherwise. What is not wanted takes no room.
    virtual void kinds(bool /*readers*/,bool /*spots*/) {}
    virtual bool othersWhole() const {return true;}
    // The time, said often. True once when a card that refused them is worth asking again.
    virtual bool due(uint32_t nowMs)=0;
protected:
    ~MappedCameras()=default;
};

class MapTrail {
public:
    static constexpr int mostAcross=5,mostDown=4;      // Squares under a room of up to 1,024 by 768 pixels.
    enum class View : uint8_t {Whole,Following,Around};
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
    // Cameras other people have mapped, marked under the way from `markZoom` in; further out they would be a smear.
    // From `tickZoom` in, a mark says which ways too. Those within a mark's width of one another are one mark with
    // all their ways: several on one pole. Null: none, and the drawing is as it was. Say so before place().
    // With the foot on its own band, what the marks are has a line of it for as long as there is a list, so nothing moves as they
    // come. At a text scale of two or more it is out of room the band has already, so no drive is shown smaller for it.
    // Police and city cameras and spots not confirmed from `othersZoom` in: there the room holds all there are of every kind
    // (four squares of zoom 12 at most on the handheld), and one step further out they would lie over the plate readers.
    static constexpr uint8_t markZoom=12,othersZoom=13,tickZoom=14;
    static constexpr std::size_t mostMarks=512;
    static constexpr unsigned kindsMost=4;             // One more than the last kind's number.
    static constexpr unsigned ways=32;                 // A bearing is drawn to the nearest of these: under a pixel off at a tick's length.
    struct Mark {int16_t x,y;uint32_t ways;};          // Bit w set: one looks w of the 32 ways round from north.
    void cameras(MappedCameras* from) {cameras_=from;}
    // What stands at the way's newest place. An arrow while it goes, `way` of the 32 round from north; a dot while it
    // stands, or while which way is not known; and the checkered flag at the end of a drive that is over, alone.
    enum class End : uint8_t {Dot,Arrow,Flag};
    void end(End what,unsigned way=0) {end_=what;endWay_=static_cast<uint8_t>(way%ways);}
    End end() const {return end_;}
    unsigned endWay() const {return endWay_;}
    // Drones that say where they are, over the map and the way: each where it is, its pilot, or where it took off, and a dashed
    // line between the two. One beyond the room, or under what the page lays over it, is an arrow at the edge of the clear part, with how far off it is from the way's newest place. They move
    // nothing. Kept as they are given until they are given again. Say so before place().
    static constexpr std::size_t mostFlyers=8;
    struct Flyer {
        enum Stands : uint8_t {TookOff,Pilot,Fixed};
        squares::Share at{},pilot{};bool placed=false,piloted=false,quiet=false;uint8_t stands=TookOff;   // Quiet: the last place heard, some while ago.
        bool operator==(const Flyer& o) const {return placed==o.placed && piloted==o.piloted && quiet==o.quiet && stands==o.stands && at.x==o.at.x && at.y==o.at.y && pilot.x==o.pilot.x && pilot.y==o.pilot.y;}
    };
    void drones(const Flyer* from,std::size_t count) {flyerCount_=from?std::min(count,mostFlyers):0;for(std::size_t i=0;i<flyerCount_;++i)flyers_[i]=from[i];}
    // Where each is drawn, once placed: in the room, or beyond it at its edge; nothing at all of one with only its pilot known.
    struct Flown {
        enum Shown : uint8_t {No,Here,Beyond};
        uint8_t drone=No,stands=Flyer::TookOff,way=0;bool quiet=false,pilot=false,line=false;int16_t x=0,y=0,pilotX=0,pilotY=0,lineX[2]{},lineY[2]{};char far[9]{};
    };
    std::size_t flownCount() const {return flyerCount_;}
    const Flown& flown(std::size_t i) const {return flown_[i];}
    // Parts of the room that nothing the page lays over the map covers, on a small screen, where the whole way fitted
    // to the room would have its ends under the buttons. The whole way goes into the one that takes it at the deepest
    // zoom, the one it is in already if that is as deep; and once no zoom puts it into any of them the newest place is
    // followed, and the foot says that it is not the whole way. None given, and it goes into the
    // room, with no map once it is too wide for that. In the page's own measure. Say so before place().
    static constexpr std::size_t mostParts=3;
    void clearParts(const skateboard::Rect* parts,std::size_t count) {partCount_=std::min(count,mostParts);partIn_=mostParts;for(std::size_t i=0;i<partCount_;++i)parts_[i]=parts[i];}
    // A drive that is over, whole: places beside the way that are to be in the room too, and its map is that of the first
    // of its end, its start and its middle that has one. They stay where they are until place(). Say so before it.
    // `button`: where the page lays one over the map while there is a closer view (closerZoom()). A drive that would be under it
    // is moved over as far as the room lets it, if less is covered so. It keeps its zoom and its map either way.
    void saved(const squares::Share* beside,std::size_t count,skateboard::Rect button={}) {saved_=true;beside_=beside;besideCount_=beside?count:0;button_=button;}
    // After place() of a drive that is over, whole, on the map or not: the zoom to come closer to, if that is closer than what is
    // shown, or -1; and round where. It is `tickZoom`, or the nearest there is that has every kind of camera marked, and with
    // none that has, the deepest. Round the first place beside the way that a map holds, or the way's start, middle or end.
    int closerZoom() const {return closerZoom_;}
    squares::Share closerAt() const {return closerAt_;}
    // What View::Around has in its middle, and the zoom it keeps to where no map holds that place. Say so before place().
    // `exactly`: that zoom, or the nearest there is, and not the one that has every kind of camera marked.
    void around(squares::Share middle,uint8_t zoom,bool exactly=false) {here_=middle;zoom_=zoom;exactly_=exactly;}
    // Following: another zoom than followZoom. Kept until it is said again. Say so before place().
    void followAt(uint8_t zoom) {followAt_=zoom;}
    // The next zoom there is closer in (1) or further out (-1) round what is in the middle of the room, or -1. After place(), on a map.
    int nextZoom(const Squares& from,int way) const {
        const auto g=ground();uint32_t zooms=from.zoomsAt(placeAt(g.x+g.w/2,g.y+g.h/2));if(!zooms)zooms=from.zooms();
        for(int z=zoom_+way;z>=0 && z<=squares::deepest;z+=way)if(zooms>>z&1)return z;
        return -1;
    }
    // A place moved over by so many pixels of what is shown, as a finger drags the map: the map goes with it.
    squares::Share dragged(squares::Share from,int dx,int dy) const {return {shareOf(squares::pixel(from.x,zoom_)-dx),shareOf(squares::pixel(from.y,zoom_)-dy)};}
    // The room above the foot, once placed; and which place is at a point of the page, none beyond the map's own edge.
    skateboard::Rect ground() const {return {room_.x,room_.y,room_.w,room_.h-foot()};}
    squares::Share placeAt(int x,int y) const {return {shareOf(left_+(x-room_.x)),shareOf(top_+(y-room_.y))};}
    // Where in the page's own measure a place is, once placed: beside the way it is to the pixel.
    void at(squares::Share p,int& x,int& y) const {x=room_.x+static_cast<int>(squares::pixel(p.x,zoom_)-left_);y=room_.y+static_cast<int>(squares::pixel(p.y,zoom_)-top_);}
    void at(int32_t north,int32_t east,int& x,int& y) const {at(squares::share(north*1e-6,east*1e-6),x,y);}
    std::size_t markCount() const {return markCount_;}     // Of every kind: the plate readers' first, then the police and city cameras', then the spots'.
    const Mark& mark(std::size_t i) const {return marks_[i];}
    uint8_t markKind(std::size_t i) const {return i<kindEnd_[MappedCamera::PlateReader]?MappedCamera::PlateReader:i<kindEnd_[MappedCamera::Police]?MappedCamera::Police:MappedCamera::Unconfirmed;}
    bool markWithPolice(std::size_t i) const {return withPolice_[i];}   // A plate reader's, with a police or city camera on its pole, or too near to draw apart at this zoom.
    uint8_t kindsMarked() const {return kindsMarked_;}  // Bit k: kind k has a mark in the room.
    bool noted() const {return marked_ && !noteStays_;}   // The line of what the marks are is there to be said.
    bool marked() const {return marked_;}              // A mark's middle is in the room.
    uint32_t marksOver() const {return marksOver_;}    // Marks there was no room to keep, at the last place().
    // Works out where everything goes, once. False, and nothing to draw, if there is no way driven, no zoom at
    // which it fits `room` whole (following: no zoom at all), or no square under it.
    bool place(skateboard::Rect room,int scale,const drives::Route& route,Squares* from,View view=View::Whole,const Spot* spots=nullptr,std::size_t spotCount=0) {
        spots_=spots;spotsGiven_=spots?spotCount:0;spotCount_=0;drawing_=nullptr;
        room_=room;scale_=std::max(1,scale);mapped_=false;dotCount_=0;held_=0;columns_=rows_=0;bar_=0;barText_[0]=0;credit_="";startShown_=false;endShown_=true;view_=view;closerZoom_=-1;
        markCount_=0;kindEnd_.fill(0);withPolice_.reset();kindsMarked_=0;marked_=othersFar_=false;marksOver_=0;note_[0]=0;noteStays_=tooLong_=false;
        noteLine_=!over_ && cameras_ && cameras_->any();
        miss_=Miss::None;
        if(!from || !from->zooms()){miss_=Miss::NoMaps;return false;}
        if(!route.any || room.w<=0 || room.h<=0){miss_=Miss::NoWay;return false;}
        if(view!=View::Whole)return follow(route,from);
        // The way's corners, as shares of the whole map: north and west are the lesser.
        uint32_t west=0xFFFFFFFFu,east=0,north=0xFFFFFFFFu,south=0;int32_t least=route.last.north,most=route.last.north;
        const std::size_t count=route.pointCount+1;
        for(std::size_t i=0;i<count;++i) {
            const auto at=flat(route,i);
            west=std::min(west,at.x);east=std::max(east,at.x);north=std::min(north,at.y);south=std::max(south,at.y);
            const int32_t n=(i<route.pointCount?route.points[i]:route.last).north;least=std::min(least,n);most=std::max(most,n);
        }
        for(std::size_t i=0;i<besideCount_;++i) {
            const auto at=beside_[i];
            west=std::min(west,at.x);east=std::max(east,at.x);north=std::min(north,at.y);south=std::max(south,at.y);
        }
        const int edge=7*scale_,head=13*scale_+2;      // Room for the start's ring at each side and the end's flag above.
        here_=flat(route,route.pointCount);
        uint32_t zooms=from->zoomsAt(here_);              // What there is where the way now is.
        if(saved_ && route.pointCount)for(const std::size_t i:{std::size_t{0},route.pointCount/2})if(!zooms){here_=flat(route,i);zooms=from->zoomsAt(here_);}
        if(!zooms){offer(route,from,-1);miss_=Miss::NotCovered;return false;}
        const auto wideIn=[&](skateboard::Rect r) {return static_cast<double>(std::max(1,r.w-2*edge));};
        const auto highIn=[&](skateboard::Rect r) {return static_cast<double>(std::max(1,r.h-head-edge));};
        const auto deepestIn=[&](skateboard::Rect r) {
            if(r.w<=2*edge || r.h<=head+edge)return -1;    // No room for the start's ring and the flag.
            for(int z=squares::deepest;z>=0;--z)if((zooms>>z&1) && squares::exact(east-west,static_cast<uint8_t>(z))<=wideIn(r) && squares::exact(south-north,static_cast<uint8_t>(z))<=highIn(r))return z;
            return -1;
        };
        int zoom=-1;skateboard::Rect in{room.x,room.y,room.w,room.h-foot()};
        if(partCount_) {
            if(!route.pointCount)partIn_=mostParts;            // Nothing driven yet: it is in none.
            if(partIn_<partCount_)zoom=deepestIn(parts_[partIn_]);
            for(std::size_t i=0;i<partCount_;++i)if(const int z=deepestIn(parts_[i]);z>zoom){zoom=z;partIn_=i;}
            if(zoom<0) {
                view_=View::Following;partIn_=mostParts;
                if(!follow(route,from))return false;
                tooLong_=true;                         // Said unless what the marks are is being said, or that some are not shown.
                return true;
            }
            in=parts_[partIn_];
        } else zoom=deepestIn(in);
        offer(route,from,zoom);
        if(zoom<0){miss_=Miss::TooWide;return false;}
        zoom_=static_cast<uint8_t>(zoom);
        {   // In the middle: the whole map's pixel that sits at the room's top left corner.
            const double left=squares::exact(static_cast<double>(west)+east,zoom_)/2-(in.x-room.x+in.w/2.0),top=squares::exact(static_cast<double>(north)+south,zoom_)/2-(in.y-room.y+head+highIn(in)/2.0);
            left_=static_cast<int64_t>(std::floor(left));top_=static_cast<int64_t>(std::floor(top));
        }
        if(const int covered=underButton(route)) {     // Or as far over to the right and down as it goes.
            const int64_t left=left_,top=top_;
            left_-=static_cast<int64_t>((wideIn(in)-squares::exact(east-west,zoom_))/2);top_-=static_cast<int64_t>((highIn(in)-squares::exact(south-north,zoom_))/2);
            if(underButton(route)>=covered){left_=left;top_=top;}
        }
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
        mark();
        fly(route);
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
    bool startShown() const {return startShown_;}      // Following, or around: the way's start is in the room.
    bool endShown() const {return endShown_;}          // And its end.
    uint8_t zoom() const {return zoom_;}
    int squaresWanted() const {return columns_*rows_;}
    int squaresHeld() const {return held_;}            // None of squares that draw themselves.
    std::size_t dotCount() const {return dotCount_;}
    struct Dot {int16_t x,y;bool gap,lift;};           // Gap: dashed from the one before. Lift: no line from the one before.
    const Dot& dot(std::size_t i) const {return dots_[i];}

    void paint(skateboard::Painter& p,const skateboard::Theme& t) const {
        if(!mapped_)return;
        p.fill(room_,t.background);
        const skateboard::Rect strip=p.kept(room_);
        if(drawing_)drawing_->draw(p,room_,strip,zoom_,left_,top_);
        else if(strip.w>0 && strip.h>0)for(int r=0;r<rows_;++r)for(int c=0;c<columns_;++c) {
            const uint16_t* pixels=squares_[r*mostAcross+c];
            if(!pixels)continue;                       // Not on the card: left plain.
            const int x=room_.x+static_cast<int>((firstColumn_+c)*squares::side-left_),y=room_.y+static_cast<int>((firstRow_+r)*squares::side-top_);
            const skateboard::Rect shown=skateboard::intersect({x,y,squares::side,squares::side},strip);
            for(int line=shown.y;line<shown.y+shown.h;++line)p.pixels(shown.x,line,pixels+static_cast<std::size_t>(line-y)*squares::side+(shown.x-x),shown.w);
        }
        if(markCount_)paintMarks(p,strip,t);
        paintWay(p,strip,t);
        if(flyerCount_)paintDrones(p,strip,t);
        // The foot: the scale, and whose map this is. On its own band, or laid over the map's lower left.
        // Over the map it is a size under the page's text, and only as wide as what it says.
        const int fs=over_?std::max(1,scale_-1):scale_;
        const int creditWide=static_cast<int>(std::strlen(credit_[0]?credit_:"NORTH UP"))*6,textWide=static_cast<int>(std::strlen(barText_))*6*fs;
        // Over the map it is one box at the middle of the room's foot, no wider than what it says: the scale, and
        // under it in the smallest text whose map this is, while that is to be said (credited).
        // With a camera marked, a line more, for as long: that they are as mapped, and as of when. That some or all
        // are not shown is said for as long as it is so: a map with none on it must not read as a place with none.
        const char* note=note_[0] && (credited_ || noteStays_)?note_:othersFar_?cameras_->police()?"POLICE/CITY CAMERAS NOT SHOWN SO FAR OUT":"UNCONFIRMED SPOTS NOT SHOWN THIS FAR OUT":tooLong_?"DRIVE TOO LONG TO SHOW WHOLE":over_?"":note_;
        const bool crediting=over_ && credited_ && credit_[0],noting=over_ && note[0];
        const int tuck=over_?(crediting?10:0)+(noting?10:0):creditLine()+noteUp(),noteWide=static_cast<int>(std::strlen(note))*6;
        const int wide=std::min(room_.w,std::max({bar_?bar_+textWide+11*fs:0,crediting?creditWide+8*fs:0,noting?noteWide+8*fs:0}));
        const skateboard::Rect band=over_?skateboard::Rect{room_.x+(room_.w-wide)/2,room_.y+room_.h-14*fs-tuck,wide,14*fs+tuck}
                                         :skateboard::Rect{room_.x,room_.y+room_.h-foot(),room_.w,foot()};
        if(band.w<=0)return;
        p.fill(band,t.background);
        const int line=band.y+band.h-tuck-5*fs,left=band.x+4*fs;
        if(bar_) {
            p.fill({left,line,bar_,fs},t.text);p.fill({left,line-2*fs,fs,3*fs},t.text);p.fill({left+bar_-fs,line-2*fs,fs,3*fs},t.text);
            p.label({left+bar_+3*fs,band.y+band.h-tuck-11*fs,over_?textWide+2:band.w/4,9*fs},barText_,t.text,skateboard::Align::Left,fs);
        }
        if(noting)p.label({band.x,band.y+band.h-10,band.w,9},note,t.muted,skateboard::Align::Center,1);
        else if(noteLine_)p.label({band.x+4*fs,band.y+band.h-10,band.w-8*fs,9},note,t.muted,skateboard::Align::Left,1);
        if(crediting)p.label({band.x,band.y+band.h-tuck,band.w,9},credit_,t.muted,skateboard::Align::Center,1);
        else if(!over_ && creditLine())p.label({band.x+4*fs,band.y+band.h-(noteLine_?20:10),band.w-8*fs,9},credit_[0]?credit_:"NORTH UP",t.muted,skateboard::Align::Left,1);
        else if(!over_)p.label({band.x+band.w/2,band.y+band.h-tuck-11*fs,band.w/2-4*fs,9*fs},credit_[0]?credit_:"NORTH UP",t.muted,skateboard::Align::Right,1);
    }
    static constexpr uint32_t creditMs=6000;           // How long a page says it: five seconds and the tick it is counted by.
    // Over the map: whether whose map it is is being said now, under the scale. A page that stops it says it elsewhere.
    // What the marks are is said with it, there or on the foot's own band; then what kinds are not drawn so far out, if any are not.
    void credited(bool on) {credited_=on;}
    // The scale and the credit laid over the map, which then has the whole room. Say so before place().
    void over(bool on) {over_=on;}
private:
    bool exactly_=false;uint8_t followAt_=followZoom;
    int footHigh() const {return 14*scale_;}
    // On its own band in a narrow room, whose map it is goes under the scale: beside it there is no room for the words.
    int creditLine() const {return over_ || room_.w>=400?0:10;}
    // For the line of what the marks are, at the band's very foot, the scale goes up so far; and the band is higher only where that is more than it has above it.
    int noteUp() const {return noteLine_?std::max(0,12-3*scale_):0;}
    int foot() const {return over_?0:footHigh()+creditLine()+std::max(0,noteUp()+2-4*scale_);}
    // The way and its marks, none of it outside the room: following, the way runs off its edges.
    void paintWay(skateboard::Painter& all,skateboard::Rect strip,const skateboard::Theme& t) const {
        skateboard::ClippedPainter p(all,room_);
        // Dark under bright, so it reads over any map.
        for(int pass=0;pass<2;++pass)for(std::size_t i=1;i<dotCount_;++i) {
            if(dots_[i].lift)continue;
            const bool dashed=dots_[i].gap;
            way(p,strip,dots_[i-1],dots_[i],pass?(dashed?t.bright:t.accent):t.background,dashed,(dashed?scale_:scale_+1)+(pass?0:2));
        }
        // Others: a block, amber or grey once quiet. Under what stands at the end, so the one followed is on top where they
        // stand together.
        for(std::size_t i=0;i<spotCount_;++i) {
            const auto& o=spotDots_[i];const int r=3*scale_;
            p.fill({o.x-r-2,o.y-r-2,2*r+4,2*r+4},t.background);p.fill({o.x-r,o.y-r,2*r,2*r},o.quiet?t.muted:t.warning);
        }
        if(dotCount_) {                                // The start is a ring; a finished drive's end a checkered flag, as on the plain drawing.
            const auto& a=dots_[0];const auto& b=dots_[dotCount_-1];const int r=4*scale_;
            // Not under the arrow or the dot: where the board stands on its start, or has none, only the one is drawn.
            const bool clear=end_==End::Flag || std::max(std::abs(a.x-b.x),std::abs(a.y-b.y))>10*scale_+3;
            if(startShown_ && clear){p.fill({a.x-r-1,a.y-r-1,2*r+2,2*r+2},t.background);p.fill({a.x-r,a.y-r,2*r,2*r},t.success);p.fill({a.x-r/2,a.y-r/2,r,r},t.background);}
            if(!endShown_)return;
            if(end_!=End::Flag){paintHere(p,strip,b,t);return;}
            const int wide=11*scale_,high=12*scale_,c=2*scale_;
            const bool right=b.x+wide+2<=room_.x+room_.w;
            const skateboard::Rect f{right?b.x:b.x+scale_-wide,b.y-high,wide,high+scale_};
            p.fill({f.x-2,f.y-2,f.w+4,3*c+4},t.background);p.fill({b.x-2,f.y-2,scale_+4,f.h+4},t.background);
            p.fill({b.x,f.y,scale_,f.h},t.bright);
            for(int y=0;y<3;++y)for(int x=0;x<5;++x)if((x+y)%2==0)p.fill({f.x+(right?scale_:0)+x*c,f.y+y*c,c,c},t.bright);
        }
    }
    // Where the board is: its shape in the brightest colour, with a dark edge two pixels wide so it reads over any map.
    void paintHere(skateboard::Painter& p,skateboard::Rect strip,const Dot& at,const skateboard::Theme& t) const {
        const int s=std::min(scale_,4),reach=6*s+3;            // A row of it is a word of 64 bits: 27 to a side at the largest.
        if(at.y+reach<strip.y || at.y-reach>=strip.y+strip.h || at.x+reach<strip.x || at.x-reach>=strip.x+strip.w)return;
        uint64_t rows[2*27+1]{};
        const auto each=[&](auto&& in) {for(int y=-reach;y<=reach;++y){uint64_t row=0;for(int x=-reach;x<=reach;++x)if(in(x,y))row|=uint64_t{1}<<(x+reach);rows[y+reach]=row;}};
        const auto fill=[&](int y,uint64_t row,uint16_t color) {
            if(at.y+y<strip.y || at.y+y>=strip.y+strip.h)return;
            for(int x=0;row>>x;) {
                if(!(row>>x&1)){++x;continue;}
                int end=x;while(row>>end&1)++end;
                p.fill({at.x-reach+x,at.y+y,end-x,1},color);x=end;
            }
        };
        const auto disc=[](int of10) {return [of10](int x,int y) {return 100*(x*x+y*y)<=of10*of10;};};
        if(end_==End::Arrow) {
            // Along the way it goes and off it, in 256ths. The tip six units ahead, the tail four and a half behind and as
            // wide each way, with a notch in it.
            const int east=sine(endWay_),north=sine(endWay_+ways/4),unit=256*s,tip=6*unit,tail=-9*unit/2,notch=-3*unit/2,wide=9*unit/2;
            each([&](int x,int y) {
                const int along=x*east-y*north,off=std::abs(x*north+y*east);
                if(along>tip || along<tail || int64_t{off}*(tip-tail)>int64_t{tip-along}*wide)return false;
                return along>=notch || int64_t{off}*(notch-tail)>=int64_t{notch-along}*wide;
            });
        } else each(disc(37*s));
        for(int y=-reach;y<=reach;++y) {
            uint64_t dark=0;
            for(int by=-2;by<=2;++by)if(y+by>=-reach && y+by<=reach) {
                const uint64_t row=rows[y+by+reach];dark|=row|row<<1|row>>1;
                if(by>-2 && by<2)dark|=row<<2|row>>2;
            }
            fill(y,dark,t.background);
        }
        for(int y=-reach;y<=reach;++y)fill(y,rows[y+reach],t.bright);
        if(end_==End::Arrow)return;
        each(disc(24*s));
        for(int y=-reach;y<=reach;++y)fill(y,rows[y+reach],t.accent);
    }
    // The marks, each on a dark one a little larger. A plate reader is a hollow diamond, as nothing else here is, with a short
    // tick for each way. A police or city camera is a solid triangle, point down; where it is on a reader's pole, or too near to be
    // drawn apart from it, the diamond's middle is solid instead. A spot not confirmed is a question mark. Told apart by shape: some themes have one colour. Of a kind all
    // the dark goes first, so no mark's edge covers another's tick; and the kinds one after another, the plate readers on top.
    int markHalf() const {return zoom_>=tickZoom?2*scale_+1:scale_+2;}
    int markReach() const {return markHalf()+(zoom_>=tickZoom?2*scale_+2:0)+2;}   // As far as anything of one goes from its middle.
    void paintMarks(skateboard::Painter& all,skateboard::Rect strip,const skateboard::Theme& t) const {
        skateboard::ClippedPainter p(all,room_);
        const int reach=markReach();
        for(uint8_t kind=MappedCamera::Unconfirmed;kind>=MappedCamera::PlateReader;--kind)for(int pass=0;pass<2;++pass)for(std::size_t i=kindEnd_[kind-1];i<kindEnd_[kind];++i) {
            const Mark& m=marks_[i];
            if(m.y+reach<strip.y || m.y-reach>=strip.y+strip.h || m.x+reach<strip.x || m.x-reach>=strip.x+strip.w)continue;
            if(kind==MappedCamera::PlateReader)paintReader(p,strip,m,withPolice_[i],pass,t);
            else if(kind==MappedCamera::Police)paintPolice(p,strip,m,pass,t);
            else paintUnconfirmed(p,m,pass,t);
        }
    }
    void paintReader(skateboard::Painter& p,skateboard::Rect strip,const Mark& m,bool withPolice,int pass,const skateboard::Theme& t) const {
        const bool ticks=zoom_>=tickZoom;
        const int half=markHalf(),line=ticks?scale_:1,tick=std::max(1,scale_-1),tip=markReach()-2,out=pass?half:half+2,thick=pass?tick:tick+2,core=half-line-1;
        for(int y=std::max(-out,strip.y-m.y);y<=std::min(out,strip.y+strip.h-1-m.y);++y) {
            const int w=out-std::abs(y),in=w-line;           // The bright one's inside is left as the dark one made it.
            if(!pass || in<=0)p.fill({m.x-w,m.y+y,2*w+1,1},pass?t.bright:t.background);
            else {p.fill({m.x-w,m.y+y,line,1},t.bright);p.fill({m.x+in+1,m.y+y,line,1},t.bright);}
            if(const int solid=core-std::abs(y);pass && withPolice && solid>=0)p.fill({m.x-solid,m.y+y,2*solid+1,1},t.bright);
        }
        if(ticks)for(unsigned w=0;w<ways;++w)if(m.ways>>w&1) {
            const int east=sine(w),north=sine(w+ways/4),edge=half*256/(std::abs(east)+std::abs(north));   // Where that way leaves the diamond.
            for(int far=edge;far<=tip;++far)p.fill({m.x+rounded(east*far)-thick/2,m.y-rounded(north*far)-thick/2,thick,thick},pass?t.bright:t.background);
        }
    }
    void paintPolice(skateboard::Painter& p,skateboard::Rect strip,const Mark& m,int pass,const skateboard::Theme& t) const {
        const int half=markHalf(),edge=pass?0:2;
        const auto wide=[&](int y) {return (half-y)*(half+1)/(2*half);};                     // To each side of the middle: most at the top, none at the point.
        for(int y=std::max(-half-edge,strip.y-m.y);y<=std::min(half+edge,strip.y+strip.h-1-m.y);++y) {
            const int w=wide(std::min(half,std::max(-half,y-edge)))+edge;
            p.fill({m.x-w,m.y+y,2*w+1,1},pass?t.bright:t.background);
        }
    }
    void paintUnconfirmed(skateboard::Painter& p,const Mark& m,int pass,const skateboard::Theme& t) const {
        static constexpr uint8_t rows[7]={0x0E,0x11,0x01,0x02,0x04,0x00,0x04};               // "?", five to a row.
        const int dot=zoom_>=tickZoom?std::max(2,scale_):1,left=m.x-5*dot/2,top=m.y-7*dot/2;
        if(!pass){p.fill({left-2,top-2,5*dot+4,7*dot+4},t.background);return;}
        for(int r=0;r<7;++r)for(int c=0;c<5;++c)if(rows[r]>>(4-c)&1)p.fill({left+c*dot,top+r*dot,dot,dot},t.bright);
    }
    // The sine of so many of the 32 ways round, in 256ths: whole numbers, for a chip that lacks the rest.
    static int sine(unsigned w) {
        static constexpr int quarter[ways/4+1]={0,50,98,142,181,213,237,251,256};
        w%=ways;const unsigned at=w%(ways/2);const int s=quarter[at<=ways/4?at:ways/2-at];
        return w<ways/2?s:-s;
    }
    static int rounded(int of256) {return of256>=0?(of256+128)/256:-((128-of256)/256);}
    // The cameras under the room as marks: asked for only where they are drawn.
    void mark() {
        const auto stays=[&](const char* text) {std::snprintf(note_,sizeof note_,"%s",text);noteStays_=true;};
        if(!cameras_ || !cameras_->any())return;
        const bool more=cameras_->police() || cameras_->unconfirmed(),others=more && zoom_>=othersZoom;
        if(zoom_<markZoom){stays(more?"CAMERAS NOT SHOWN THIS FAR OUT":"PLATE READERS NOT SHOWN THIS FAR OUT");return;}
        othersFar_=more && !others;cameras_->others(others);
        // Two that would touch are one. Those a little outside are taken with the rest, or a mark at the room's edge would jump as the map goes by.
        const int touch=2*markHalf(),beyond=markReach()+touch;
        std::size_t count=0;uint32_t readersOver=0;
        const MappedCamera* c=cameras_->under({shareOf(left_-beyond),shareOf(top_-beyond)},{shareOf(left_+room_.w+beyond),shareOf(top_+room_.h+beyond)},count);
        for(uint8_t kind=MappedCamera::PlateReader;kind<kindsMost;++kind) {                  // The plate readers first: they have the marks there are before any other.
            const std::size_t from=markCount_;
            for(std::size_t i=0;c && i<count && (kind==MappedCamera::PlateReader || others);++i) {
                if(c[i].kind!=kind)continue;
                const int64_t x=squares::pixel(c[i].at.x,zoom_)-left_,y=squares::pixel(c[i].at.y,zoom_)-top_;
                if(x<-beyond || x>=room_.w+beyond || y<-beyond || y>=room_.h+beyond)continue;
                const bool seen=x>=0 && x<room_.w && y>=0 && y<room_.h-foot();
                uint32_t looks=0;
                for(std::size_t b=0;b<c[i].bearings && b<c[i].bearing.size();++b)looks|=1u<<((c[i].bearing[b]*ways+90)/180%ways);
                const int atX=room_.x+static_cast<int>(x),atY=room_.y+static_cast<int>(y);
                std::size_t same=0;
                while(same<markCount_ && std::abs(marks_[same].x-atX)+std::abs(marks_[same].y-atY)>touch)++same;
                if(same<from) {
                    // One of another kind is there, or too near to draw apart. A police or city camera is said by the reader's mark; a spot has none until it is nearer.
                    if(kind==MappedCamera::Police){withPolice_.set(same);if(seen)kindsMarked_|=1u<<kind;}
                    continue;
                }
                if(same<markCount_){marks_[same].ways|=looks;continue;}
                if(markCount_==marks_.size()){++marksOver_;readersOver+=kind==MappedCamera::PlateReader;continue;}
                marks_[markCount_++]={static_cast<int16_t>(atX),static_cast<int16_t>(atY),looks};
                if(seen){marked_=true;kindsMarked_|=1u<<kind;}
            }
            kindEnd_[kind]=markCount_;
        }
        const bool someReaders=!cameras_->whole() || readersOver,someOthers=others && (!cameras_->othersWhole() || marksOver_>readersOver);
        const uint8_t readers=1u<<MappedCamera::PlateReader,police=1u<<MappedCamera::Police;
        const auto mapped=[&](const char* text) {std::snprintf(note_,sizeof note_,text,cameras_->date());};
        if(someReaders)stays(someOthers?"SOME CAMERAS NOT SHOWN":"SOME PLATE READERS NOT SHOWN");
        else if(someOthers)stays(cameras_->police()?"SOME POLICE/CITY CAMERAS NOT SHOWN":"SOME UNCONFIRMED SPOTS NOT SHOWN");
        else if(!marked_)return;
        else if(kindsMarked_==readers)mapped("PLATE READERS AS MAPPED %.10s");
        else if(kindsMarked_==police)mapped("POLICE/CITY CAMERAS AS MAPPED %.10s");
        else if(kindsMarked_==(readers|police))mapped("READERS, POLICE/CITY MAPPED %.10s");
        else if(kindsMarked_&(readers|police))mapped("CAMERAS MAPPED %.10s, ? UNCONFIRMED");
        else std::snprintf(note_,sizeof note_,"? A CAMERA BOUGHT, NOT CONFIRMED");
    }
    // The squares under the room, with its corner at left_, top_ of zoom_. False if there is none, as far as is known.
    bool under(Squares* from) {
        const int64_t size=static_cast<int64_t>(squares::side)*squares::across(zoom_);
        firstColumn_=floorOver(left_);firstRow_=floorOver(top_);
        columns_=static_cast<int>(std::min<int64_t>(mostAcross,floorOver(left_+room_.w-1)-firstColumn_+1));
        rows_=static_cast<int>(std::min<int64_t>(mostDown,floorOver(top_+room_.h-1)-firstRow_+1));
        if(from->draws()){drawing_=from;return from->want(zoom_,left_,top_,room_.w,room_.h);}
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
    // A pixel of the whole map at zoom_ as a share of it, or the map's edge for one beyond that.
    uint32_t shareOf(int64_t pixel) const {return static_cast<uint32_t>(std::max<int64_t>(0,std::min<int64_t>(0xFFFFFFFFll,pixel*(int64_t{1}<<(24-zoom_)))));}
    // The zoom to look at a finished drive closely at, of those there are (closerZoom()).
    static int closest(uint32_t zooms) {
        for(int z=tickZoom;z>=othersZoom;--z)if(zooms>>z&1)return z;
        for(int z=tickZoom+1;z<=squares::deepest;++z)if(zooms>>z&1)return z;
        for(int z=othersZoom-1;z>=0;--z)if(zooms>>z&1)return z;
        return -1;
    }
    // `shown` is the zoom the drive is whole at, or -1 where it is on no map: a button is there for what is closer than that.
    void offer(const drives::Route& route,Squares* from,int shown) {
        if(button_.w<=0)return;
        const std::size_t ways[]={0,route.pointCount/2,route.pointCount};
        for(std::size_t i=0;i<besideCount_+std::size(ways) && closerZoom_<0;++i) {
            const auto at=i<besideCount_?beside_[i]:flat(route,ways[i-besideCount_]);
            if(const int zoom=closest(from->zoomsAt(at));zoom>shown){closerZoom_=zoom;closerAt_=at;}
        }
    }
    // What of a finished drive the page's button would lie over, as the room's corner now is: 2 for a place beside the way,
    // the start's ring or the end's flag; 1 for no more than the line; 0 for nothing.
    int underButton(const drives::Route& route) {
        if(closerZoom_<0)return 0;
        const auto& b=button_;const int edge=7*scale_,line=scale_+2;int x=0,y=0,wasX=0,wasY=0,covered=0;
        const auto near=[&](int below) {return x>b.x-edge && x<b.x+b.w+edge && y>b.y-edge && y<b.y+b.h+below;};
        for(std::size_t i=0;i<besideCount_;++i){at(beside_[i],x,y);if(near(edge))return 2;}
        for(std::size_t i=0;i<=route.pointCount;++i) {
            at(flat(route,i),x,y);
            if((!i && near(edge)) || (i==route.pointCount && near(13*scale_+2)))return 2;
            if(i && !covered && crosses({b.x-line,b.y-line,b.w+2*line,b.h+2*line},wasX,wasY,x,y))covered=1;
            wasX=x;wasY=y;
        }
        return covered;
    }
    // Whether a stretch goes through a box: it does unless it is wholly off one side, or all four corners are on one side of it.
    static bool crosses(skateboard::Rect r,int x0,int y0,int x1,int y1) {
        if(std::max(x0,x1)<r.x || std::min(x0,x1)>=r.x+r.w || std::max(y0,y1)<r.y || std::min(y0,y1)>=r.y+r.h)return false;
        const auto side=[&](int x,int y) {const int64_t off=int64_t{x1-x0}*(y-y0)-int64_t{y1-y0}*(x-x0);return off>0?1:off<0?-1:0;};
        return std::abs(side(r.x,r.y)+side(r.x+r.w,r.y)+side(r.x,r.y+r.h)+side(r.x+r.w,r.y+r.h))<4;
    }
    // Whose map there is anywhere in the room, with its middle on none. By the squares' own corners: a map ends inside its outermost squares.
    const char* creditInRoom(Squares* from) const {
        const int below=32-zoom_;const int64_t across=squares::across(zoom_);
        for(int r=0;r<rows_;++r)for(int c=0;c<columns_;++c) {
            const int64_t column=firstColumn_+c,row=firstRow_+r;
            if(column<0 || row<0 || column>=across || row>=across)continue;
            for(int right=0;right<2;++right)for(int down=0;down<2;++down) {
                const squares::Share at{static_cast<uint32_t>(((column+right)<<below)-right),static_cast<uint32_t>(((row+down)<<below)-down)};
                if(from->zoomsAt(at)>>zoom_&1)return from->creditAt(at);
            }
        }
        return noMap;
    }
    // One place in the middle of the room above the foot, at one zoom: following, the newest; around, the one given, on
    // the bare ground where no map holds it, so that a drive can be gone along past a map's edge.
    bool follow(const drives::Route& route,Squares* from) {
        const std::size_t count=route.pointCount+1;const bool around=view_==View::Around;
        if(!around)here_=flat(route,count-1);
        const uint32_t zooms=from->zoomsAt(here_);        // What there is where the way now is.
        if(!zooms && !around){miss_=Miss::NotCovered;return false;}
        int zoom=around?!zooms?zoom_:exactly_?-1:closest(zooms):-1;const int wanted=around?zoom_:followAt_;
        for(int z=wanted;z>=0 && zoom<0;--z)if(zooms>>z&1)zoom=z;
        for(int z=wanted+1;z<=squares::deepest && zoom<0;++z)if(zooms>>z&1)zoom=z;
        if(zoom<0){miss_=Miss::NoSquares;return false;}
        zoom_=static_cast<uint8_t>(zoom);
        const auto here=here_;
        left_=static_cast<int64_t>(std::floor(squares::exact(here.x,zoom_)-room_.w/2.0));top_=static_cast<int64_t>(std::floor(squares::exact(here.y,zoom_)-(room_.h-foot())/2.0));
        const bool some=under(from);
        if(!some && !around){miss_=Miss::NoSquares;return false;}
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
            const bool shown=x>=room_.x && x<room_.x+room_.w && y>=room_.y && y<room_.y+room_.h-foot();
            if(i==0)startShown_=shown;
            if(i+1==count)endShown_=shown;
            if(i==0) {}                                // No stretch ends at the first.
            else if((beforeX<x0 && x<x0) || (beforeX>x1 && x>x1) || (beforeY<y0 && y<y0) || (beforeY>y1 && y>y1)) {}   // Wholly off one side: most of a long way.
            else if(inside(beforeX,beforeY) && inside(x,y)) {
                if(!joined(static_cast<long>(beforeX),static_cast<long>(beforeY)))put(static_cast<long>(beforeX),static_cast<long>(beforeY),false,true);
                put(static_cast<long>(x),static_cast<long>(y),gap,false);
            } else {
                long ends[4];
                if(inBox(beforeX,beforeY,x,y,x0,y0,x1,y1,ends)) {
                    if(!joined(ends[0],ends[1]))put(ends[0],ends[1],false,true);
                    put(ends[2],ends[3],gap,false);
                }
            }
            beforeX=x;beforeY=y;
        }
        if(!dotCount_ && endShown_)put(static_cast<long>(beforeX),static_cast<long>(beforeY),false,true);   // One place and no more.
        scaleBar(around?squares::north(here_.y):route.last.north*1e-6,from);
        if(!some)credit_=noMap;
        else if(around && !zooms)credit_=creditInRoom(from);
        spot();
        mark();
        fly(route);
        mapped_=true;
        return true;
    }
    // Liang and Barsky: the part of a stretch inside a box, from `ends` 0 and 1 to 2 and 3. False if none is.
    static bool inBox(int64_t ax,int64_t ay,int64_t bx,int64_t by,int x0,int y0,int x1,int y1,long (&ends)[4]) {
        double from01=0,to01=1;
        const double dx=static_cast<double>(bx-ax),dy=static_cast<double>(by-ay),x=static_cast<double>(ax),y=static_cast<double>(ay);
        const double sides[4][2]={{-dx,x-x0},{dx,x1-x},{-dy,y-y0},{dy,y1-y}};
        for(const auto& side:sides) {
            if(side[0]==0){if(side[1]<0)return false;continue;}
            const double part=side[1]/side[0];
            if(side[0]<0)from01=std::max(from01,part);else to01=std::min(to01,part);
        }
        if(from01>to01)return false;
        ends[0]=std::lround(x+dx*from01);ends[1]=std::lround(y+dy*from01);ends[2]=std::lround(x+dx*to01);ends[3]=std::lround(y+dy*to01);
        return true;
    }
    // The drones given, where each goes.
    void fly(const drives::Route& route) {
        const skateboard::Rect g=ground();const int r=droneReach();
        skateboard::Rect clear=g;                              // The largest part of the room the page lays nothing over: where one beyond it is told of.
        if(partCount_){clear=parts_[0];for(std::size_t i=1;i<partCount_;++i)if(parts_[i].w*parts_[i].h>clear.w*clear.h)clear=parts_[i];clear=skateboard::intersect(clear,g);}
        else if(over_ && g.w>=400)clear={g.x+g.w/4,g.y,g.w/2,g.h-28*std::max(1,scale_-1)/2};   // A large page says none, and has its tiles and its buttons down the sides and the scale at the foot.
        flyClear_=clear;
        const auto covered=[&](int64_t x,int64_t y) {
            for(std::size_t i=0;i<partCount_;++i)if(const auto& c=parts_[i];x>=c.x-r && x<c.x+c.w+r && y>=c.y-r && y<c.y+c.h+r)return false;   // Some of its mark is to be seen.
            return partCount_>0;
        };
        const auto within=[&](int64_t x,int64_t y) {return x>=g.x && x<g.x+g.w && y>=g.y && y<g.y+g.h;};
        for(std::size_t i=0;i<flyerCount_;++i) {
            const Flyer& f=flyers_[i];Flown& o=flown_[i];o=Flown{};o.quiet=f.quiet;o.stands=f.stands;
            const int64_t x=room_.x+(squares::pixel(f.at.x,zoom_)-left_),y=room_.y+(squares::pixel(f.at.y,zoom_)-top_);
            const int64_t px=room_.x+(squares::pixel(f.pilot.x,zoom_)-left_),py=room_.y+(squares::pixel(f.pilot.y,zoom_)-top_);
            const bool here=f.placed && within(x,y) && !covered(x,y);
            if(f.piloted && within(px,py)){o.pilot=true;o.pilotX=static_cast<int16_t>(px);o.pilotY=static_cast<int16_t>(py);}
            if(f.placed && f.piloted && (here || o.pilot)) {
                long ends[4];
                if(inBox(x,y,px,py,g.x,g.y,g.x+g.w,g.y+g.h,ends)){o.line=true;o.lineX[0]=static_cast<int16_t>(ends[0]);o.lineY[0]=static_cast<int16_t>(ends[1]);o.lineX[1]=static_cast<int16_t>(ends[2]);o.lineY[1]=static_cast<int16_t>(ends[3]);}
            }
            if(here){o.drone=Flown::Here;o.x=static_cast<int16_t>(x);o.y=static_cast<int16_t>(y);continue;}
            if(!f.placed || clear.w<=2*r || clear.h<=2*r)continue;
            // On the line to it from the middle of the clear part, as far as that goes.
            const double mx=clear.x+clear.w/2.0,my=clear.y+clear.h/2.0,dx=static_cast<double>(x)-mx,dy=static_cast<double>(y)-my;
            const double part=std::min({1.0,dx==0?1.0:(clear.w/2.0-r)/std::fabs(dx),dy==0?1.0:(clear.h/2.0-r)/std::fabs(dy)});
            o.drone=Flown::Beyond;o.x=static_cast<int16_t>(std::lround(mx+dx*part));o.y=static_cast<int16_t>(std::lround(my+dy*part));
            o.way=static_cast<uint8_t>(static_cast<unsigned>(std::lround(std::atan2(dx,-dy)*(ways/2)/squares::pi)+ways)%ways);
            const auto me=flat(route,route.pointCount);
            const double metres=std::hypot(static_cast<double>(f.at.x)-me.x,static_cast<double>(f.at.y)-me.y)/16777216.0*squares::metresAPixel(squares::north(me.y),0);
            if(metres<160)std::snprintf(o.far,sizeof o.far,"%d FT",static_cast<int>(std::lround(metres*3.28084/10)*10));
            else std::snprintf(o.far,sizeof o.far,metres<1609344?"%.1f MI":"FAR",metres/1609.344);
        }
    }
    int droneReach() const {const int s=std::min(scale_,4);return 3*s+(3*s+1)/2+2;}   // As far as a drone's mark goes from its middle, its dark edge and all.
    // One mark from its middle: `in(x,y)` says which pixels are it. A dark edge of two round it.
    template<class In> static void stamp(skateboard::Painter& p,skateboard::Rect strip,int atX,int atY,int reach,uint16_t dark,uint16_t color,In in) {
        if(atY+reach<strip.y || atY-reach>=strip.y+strip.h || atX+reach<strip.x || atX-reach>=strip.x+strip.w)return;
        for(int pass=0;pass<2;++pass)for(int y=std::max(-reach,strip.y-atY);y<=std::min(reach,strip.y+strip.h-1-atY);++y) {
            const auto set=[&](int x) {
                if(pass)return in(x,y);
                for(int by=-2;by<=2;++by)for(int bx=-2;bx<=2;++bx)if(std::abs(bx)+std::abs(by)<4 && in(x+bx,y+by))return true;
                return false;
            };
            for(int x=-reach;x<=reach;) {
                if(!set(x)){++x;continue;}
                int end=x;while(end<=reach && set(end))++end;
                p.fill({atX+x,atY+y,end-x,1},pass?color:dark);x=end;
            }
        }
    }
    void paintDrones(skateboard::Painter& all,skateboard::Rect strip,const skateboard::Theme& t) const {
        const skateboard::Rect g=ground();skateboard::ClippedPainter p(all,g);
        const int s=std::min(scale_,4),reach=droneReach(),fs=std::max(1,scale_-1),thick=std::max(2,s-1);
        // What one is, in a box of its own: a drone's over it and its pilot's under it, so that one over the other covers neither's.
        const auto say=[&](int x,int y,bool over,const char* words,skateboard::Rect g) {
            const int w=static_cast<int>(std::strlen(words))*6*fs+2*fs,h=9*fs;
            int top=over?y-reach-h:y+reach;
            if(top<g.y)top=y+reach;
            if(top+h>g.y+g.h)top=y-reach-h;
            skateboard::Rect r{std::max(g.x,std::min(g.x+g.w-w,x-w/2)),top,w,h};
            // Not over a drone that is in the room: on the other side then, if there is room there.
            for(std::size_t i=0;i<flyerCount_;++i)if(const Flown& o=flown_[i];o.drone==Flown::Here && (o.x!=x || o.y!=y)) {
                const auto both=skateboard::intersect(r,{o.x-reach,o.y-reach-h,2*reach+1,2*reach+1+h});
                if(both.w<=0 || both.h<=0)continue;
                const int other=top<y?y+reach:y-reach-h;
                if(other>=g.y && other+h<=g.y+g.h)r.y=other;
                break;
            }
            if(r.y>=strip.y+strip.h || r.y+r.h<=strip.y)return;
            p.fill(r,t.background);p.label({r.x+fs,r.y,r.w-fs,r.h},words,t.text,skateboard::Align::Center,fs);
        };
        for(std::size_t i=0;i<flyerCount_;++i)if(const Flown& f=flown_[i];f.line) {
            const Dot a{f.lineX[0],f.lineY[0],false,false},b{f.lineX[1],f.lineY[1],false,false};
            way(p,strip,a,b,t.background,false,thick+2);way(p,strip,a,b,t.warning,true,thick);
        }
        for(std::size_t i=0;i<flyerCount_;++i)if(const Flown& f=flown_[i];f.pilot) {
            if(f.stands==Flyer::Pilot)stamp(p,strip,f.pilotX,f.pilotY,reach,t.background,t.warning,[s](int x,int y) {   // Head and shoulders.
                const int head=y+2*s,body=y-3*s;
                return x*x+head*head<=(3*s*s+s) || (y>=0 && y<=3*s && x*x+body*body<=9*s*s+2*s);
            });
            else stamp(p,strip,f.pilotX,f.pilotY,reach,t.background,t.warning,[s](int x,int y) {                        // An H, as on a landing place.
                const int ax=std::abs(x),ay=std::abs(y);
                return ay<=3*s && (ax<=s/2 ? ay<=s/2 : ax<=2*s+s/2 && (ax>s+s/2 || ay<=s/2));
            });
            say(f.pilotX,f.pilotY,false,f.stands==Flyer::Pilot?"PILOT":f.stands==Flyer::Fixed?"FIXED AT":"TOOK OFF",g);
        }
        for(const auto shown:{Flown::Beyond,Flown::Here})for(std::size_t i=0;i<flyerCount_;++i)if(const Flown& f=flown_[i];f.drone==shown) {   // One in the room over what points to another.
            char words[24];
            if(f.drone==Flown::Here) {
                const int out=3*s,rotor=(3*s+1)/2,hole=f.quiet?rotor-std::max(1,s-1):0;
                stamp(p,strip,f.x,f.y,reach,t.background,t.warning,[=](int x,int y) {                                  // Four rotors on a cross.
                    const int ax=std::abs(x),ay=std::abs(y),rx=ax-out,ry=ay-out,far=rx*rx+ry*ry;
                    if(far<=rotor*rotor+rotor/2)return !hole || far>hole*hole;
                    return ax<=out && ay<=out && std::abs(ax-ay)<=s/2;
                });
                std::snprintf(words,sizeof words,"DRONE");
            } else {
                const int east=sine(f.way),north=sine(f.way+ways/4),unit=256*s;
                stamp(p,strip,f.x,f.y,reach,t.background,t.warning,[=](int x,int y) {                                  // The way to it: an arrowhead, as the board's own.
                    const int along=x*east-y*north,off=std::abs(x*north+y*east),tip=4*unit,tail=-7*unit/2,notch=-3*unit/2,wide=3*unit;
                    if(along>tip || along<tail || int64_t{off}*(tip-tail)>int64_t{tip-along}*wide)return false;
                    return along>=notch || int64_t{off}*(notch-tail)>=int64_t{notch-along}*wide;
                });
                std::snprintf(words,sizeof words,f.quiet?"DRONE WAS %s":"DRONE %s",f.far);
            }
            say(f.x,f.y,true,words,f.drone==Flown::Beyond?flyClear_:g);
        }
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
    static constexpr const char* noMap="NO MAP HERE";   // In place of whose map it is, where View::Around has none.
    int64_t left_=0,top_=0,firstColumn_=0,firstRow_=0;int columns_=0,rows_=0,held_=0;
    const uint16_t* squares_[mostAcross*mostDown]{};const Squares* drawing_=nullptr;   // Squares that draw themselves, in place of those.
    std::array<skateboard::Rect,mostParts> parts_{};std::size_t partCount_=0,partIn_=mostParts;
    std::array<Flyer,mostFlyers> flyers_{};std::array<Flown,mostFlyers> flown_{};std::size_t flyerCount_=0;skateboard::Rect flyClear_{};
    const Spot* spots_=nullptr;std::size_t spotsGiven_=0,spotCount_=0;std::array<SpotDot,mostSpots> spotDots_{};
    struct Flat {int32_t north=0,east=0;squares::Share at{};bool known=false;};
    std::array<Flat,drives::Route::mostPoints+1> flat_{};uint32_t workedOut_=0;
    std::array<Dot,2*(drives::Route::mostPoints+1)> dots_{};std::size_t dotCount_=0;   // Following: two for a stretch that crosses the room alone.
    MappedCameras* cameras_=nullptr;std::array<Mark,mostMarks> marks_{};std::size_t markCount_=0;uint32_t marksOver_=0;bool marked_=false,noteStays_=false,tooLong_=false,othersFar_=false;char note_[56]{};
    std::array<std::size_t,kindsMost> kindEnd_{};std::bitset<mostMarks> withPolice_{};uint8_t kindsMarked_=0;   // Where each kind's marks end.
    End end_=End::Dot;uint8_t endWay_=0;
    const squares::Share* beside_=nullptr;std::size_t besideCount_=0;bool saved_=false,endShown_=true;
    int8_t closerZoom_=-1;squares::Share closerAt_{};skateboard::Rect button_{};
    int bar_=0;char barText_[12]{};const char* credit_="";bool over_=false,credited_=true,noteLine_=false;Miss miss_=Miss::NoMaps;squares::Share here_{};
};
}
