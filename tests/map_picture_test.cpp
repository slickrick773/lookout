// The map on a board with no room for whole squares (src/map_picture.h): the picture against what the 4.3" board's
// kept squares draw, pixel for pixel; long drives; everything changed in the middle of a square; and squares read
// a piece at a time from packs in one file, good and damaged. Made-up squares and places, all but the ones at the
// map's own ends within a degree of nought.
#include "arduino_names.h"
#include "skateboard/presentation.h"
#include "manager_way.h"
#include "map_picture.h"
#include "skateboard/slick.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include <zlib.h>
using namespace skateboard;
using namespace lookout::manager;
using lookout::drives::Route;
using picture::Got;
namespace {
constexpr uint16_t ground=0x0001;                          // No made-up pixel is this.
// The made-up map: every pixel told from where it is on the whole map and which card it is of. Blocks of a few
// pixels, so that it packs; finer in one square of three, so that those take several pieces.
uint16_t made(uint32_t card,uint8_t zoom,int64_t x,int64_t y) {
    const bool fine=(x/256+y/256)%3==0;
    uint64_t h=static_cast<uint64_t>(fine?x/2:x/4)*0x9E3779B97F4A7C15ull^static_cast<uint64_t>(fine?y:y/4)*0xC2B2AE3D27D4EB4Full^(uint64_t{card}*64+zoom)*0x165667B19E3779F9ull;
    h^=h>>29;h*=0xBF58476D1CE4E5B9ull;h^=h>>32;
    return static_cast<uint16_t>(h|2);
}
bool onMap(uint8_t zoom,int64_t x,int64_t y) {const int64_t size=int64_t{256}<<zoom;return x>=0 && y>=0 && x<size && y<size;}
void square(uint32_t card,uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {
    for(int y=0;y<256;++y)for(int x=0;x<256;++x)*into++=made(card,zoom,int64_t{column}*256+x,int64_t{row}*256+y);
}
struct Lock {std::mutex m;void enter() {m.lock();} void leave() {m.unlock();}};
using Picture=MapPicture<Lock>;
struct Memory {std::vector<uint16_t> room=std::vector<uint16_t>(picture::bytes/2,0xDEAD);};
// Kept squares, as the 4.3" board has them.
struct Kept {
    uint32_t card=1;bool (*gone)(uint8_t,uint32_t,uint32_t)=nullptr;
    bool read(uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {if(gone && gone(zoom,column,row))return false;square(card,zoom,column,row,into);return true;}
};
// A screen drawn as the run loop draws it: a strip of so many rows at a time.
struct Screen {
    int w,h;std::vector<uint16_t> pixels;
    Screen(int wide,int high):w(wide),h(high),pixels(static_cast<std::size_t>(wide)*high,ground) {}
    template<class Draw> void draw(int rows,Draw&& d) {
        for(int top=0;top<h;top+=rows){const int n=std::min(rows,h-top);RasterPainter p(&pixels[static_cast<std::size_t>(top)*w],w,top,n);p.fill({0,0,w,h},ground);d(p);}
    }
    uint16_t at(int x,int y) const {return pixels[static_cast<std::size_t>(y)*w+x];}
};
std::mt19937 dice(7);
int roll(int below) {return static_cast<int>(dice()%static_cast<unsigned>(below));}
// One square given to the picture as the card's task would, in pieces of any size. False if none was wanted.
struct Filler {
    Picture& to;uint32_t card=1;bool (*gone)(uint8_t,uint32_t,uint32_t)=nullptr;uint32_t read=0;std::vector<uint16_t> room=std::vector<uint16_t>(squares::pixels);
    template<class Between> bool one(Between&& between) {
        picture::Job job;
        if(!to.next(job))return false;
        ++read;const uint32_t from=card;                   // The card it is of, though another may be put in meanwhile.
        if(gone && gone(job.zoom,job.column,job.row)){to.done(Got::Missing);return true;}
        square(from,job.zoom,job.column,job.row,room.data());
        const auto* bytes=reinterpret_cast<const uint8_t*>(room.data());
        for(std::size_t at=0;at<squares::bytes;) {
            const std::size_t n=std::min<std::size_t>(squares::bytes-at,1+static_cast<std::size_t>(roll(40000)));
            if(!to.put(bytes+at,n)){to.done(Got::Dropped);return true;}
            at+=n;between();
        }
        to.done(Got::Good);
        return true;
    }
    bool one() {return one([]{});}
    void all() {while(one()){}}
};
// Where the room is on the whole map, as the drawing says it.
struct Part {uint8_t zoom=16;int64_t left=0,top=0;Rect room{};};
void want(Picture& p,const Part& v) {p.want(v.zoom,v.left,v.top,v.room.w,v.room.h);}
// Draws the part and counts what is not there. A pixel that is there and is not the map's is a failure.
long plain(const Picture& p,const Part& v,uint32_t card,Screen& s,int rows=16) {
    s.draw(rows,[&](Painter& to){p.draw(to,v.room,to.kept(v.room),v.zoom,v.left,v.top);});
    long none=0;
    for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x) {
        const uint16_t is=s.at(x,y);
        if(x<v.room.x || y<v.room.y || x>=v.room.x+v.room.w || y>=v.room.y+v.room.h){assert(is==ground);continue;}
        const int64_t mx=v.left+x-v.room.x,my=v.top+y-v.room.y;
        if(!onMap(v.zoom,mx,my)){assert(is==ground);continue;}
        if(is==ground){++none;continue;}
        assert(is==made(card,v.zoom,mx,my));
    }
    return none;
}
struct Shape {int w,h;Rect room;};
const Shape shapes[]={{480,320,{0,36,480,284}},{320,480,{0,40,320,440}},{480,320,{0,0,480,320}},{320,480,{0,0,320,480}},{480,320,{7,21,301,203}}};
Route ride(double north,double east,double northTo,double eastTo,int steps) {
    Route r;r.clear();
    for(int i=0;i<=steps;++i)r.point(north+(northTo-north)*i/steps,east+(eastTo-east)*i/steps,false);
    return r;
}
// The page's drawing over the picture against the same over kept squares: every pixel the same.
long compared=0;
void same(Picture& p,Filler& fill,SquareCache<Kept>& kept,const Shape& shape,const Route& route,MapTrail::View view,bool over) {
    static MapTrail a,b;                                   // As the page's: kept from one placing to the next.
    a.over(over);b.over(over);
    const MapTrail::Spot spots[]={{route.last.north*1e-6+0.0002,route.last.east*1e-6+0.0003,false}};
    // Around: a little way back from the end, so that the way runs through the room and off it.
    const auto back=[&](MapTrail& m) {if(view==MapTrail::View::Around)m.around(squares::share(route.last.north*0.9e-6+route.points[0].north*0.1e-6,route.last.east*0.9e-6+route.points[0].east*0.1e-6),14);};
    back(a);back(b);
    const bool there=a.place(shape.room,2,route,&kept,view,spots,1);
    b.place(shape.room,2,route,&p,view,spots,1);
    fill.all();back(b);
    const bool also=b.place(shape.room,2,route,&p,view,spots,1);
    assert(there==also && a.miss()==b.miss());
    if(!there)return;
    assert(p.whole() && a.zoom()==b.zoom() && a.dotCount()==b.dotCount() && a.squaresWanted()==b.squaresWanted() && !std::strcmp(a.credit(),b.credit()));
    Screen one(shape.w,shape.h),two(shape.w,shape.h);
    one.draw(16,[&](Painter& to){a.paint(to,slick);});two.draw(1+roll(40),[&](Painter& to){b.paint(to,slick);});
    assert(one.pixels==two.pixels);++compared;
}
void asKept() {
    Memory memory;Picture p(memory.room.data(),picture::most);Filler fill{p};Kept reader;
    std::vector<uint16_t> room(20*squares::pixels);SquareCache<Kept> kept(reader,room.data(),20,0,"");
    using View=MapTrail::View;
    const auto cards=[&](uint32_t zooms,bool (*gone)(uint8_t,uint32_t,uint32_t)) {
        reader.gone=fill.gone=gone;++reader.card;fill.card=reader.card;
        kept.card(zooms,"MADE-UP MAP",nullptr);p.card(zooms,"MADE-UP MAP",nullptr);
    };
    const auto none=[](uint8_t,uint32_t c,uint32_t r) {return (c+r)%3==0;};
    for(int turn=0;turn<2;++turn) {
        cards(1u<<0|1u<<3|1u<<10|1u<<12|1u<<14|1u<<16,turn?+none:nullptr);
        for(const auto& shape:shapes)for(const auto view:{View::Whole,View::Following,View::Around}) {
            for(int i=0;i<12;++i) {
                const double north=roll(1800)*1e-3-0.9,east=roll(1800)*1e-3-0.9,far=(i%4==0?0.05:0.003)*(roll(200)-100)/100;
                same(p,fill,kept,shape,ride(north,east,north+far,east-far*0.7,10),view,i%2);
            }
            // The map's own ends, where part of the room is off it; and all of it in one square.
            for(const double up:{1.0,-1.0,0.0})for(const double side:{1.0,-1.0}) {
                const double north=up*(lookout::manager::squares::furthest-1e-4),east=side*(180-1e-4);       // Where the map ends.
                same(p,fill,kept,shape,ride(north,east,north,east,1),view,true);
            }
            same(p,fill,kept,shape,ride(-60,-170,60,170,3),view,true);
        }
    }
    cards(1u<<17|1u<<18,nullptr);
    for(const auto& shape:shapes)same(p,fill,kept,shape,ride(0.5,0.5,0.5001,0.5001,3),View::Following,true);
    assert(compared>200);
}
// So many seconds of driving: the place moves once a second by up to `speed` pixels, and `fills` squares are read in it.
void drives() {
    long steps=0,seconds=0,late=0,most=0;
    for(const auto& shape:{shapes[0],shapes[1]}) {
        Memory memory;Picture p(memory.room.data(),picture::most);Filler fill{p};p.card(1u<<16,"",nullptr);Screen s(shape.w,shape.h);
        Part v;v.room=shape.room;double x=(1<<23)+200,y=(1<<23)-300,way=0.3;
        const auto put=[&]{v.left=static_cast<int64_t>(x);v.top=static_cast<int64_t>(y);want(p,v);};
        put();fill.all();
        // A place ten times a second, and one square a time.
        for(int i=0;i<4000;++i,++steps) {
            way+=(roll(100)-50)*0.002;if(roll(400)==0)way+=1.57;
            const double fast=i%1000<800?2:roll(20)*0.1;
            x+=std::cos(way)*fast;y+=std::sin(way)*fast;put();fill.one();
            assert(plain(p,v,1,s)==0);
        }
        // A place once a second, twenty pixels on, and eight squares between: whole before the next, and all but a few
        // times, where the way has turned back on itself, as soon as it is there.
        for(int i=0;i<2000;++i,++seconds) {
            way+=(roll(100)-50)*0.004;if(roll(60)==0)way+=1.57;
            x+=std::cos(way)*20;y+=std::sin(way)*20;put();
            const long none=plain(p,v,1,s);late+=none!=0;most=std::max(most,none);
            for(int f=0;f<8;++f)fill.one();
            assert(plain(p,v,1,s)==0);
        }
        // Standing still, the place wandering by a few pixels: nothing more is read.
        put();fill.all();const uint32_t before=fill.read;const double sx=x,sy=y;
        for(int i=0;i<500;++i){x=sx+roll(5)-2;y=sy+roll(5)-2;put();fill.all();assert(plain(p,v,1,s)==0);}
        assert(fill.read<=before+8);
    }
    std::printf("  drives: %ld steps of up to 2 pixels with a square each, %ld of 20 pixels with eight, an edge late in %ld of those, by %ld pixels of picture at most\n",steps,seconds,late,most);
    assert(late*200<seconds && most<480*20);
}
// How many squares a straight mile takes, at half a degree north, zoom 16.
void mile() {
    for(const auto& shape:{shapes[0],shapes[1]})for(const double way:{0.0,lookout::manager::squares::pi/2,lookout::manager::squares::pi/4}) {
        Memory memory;Picture p(memory.room.data(),picture::most);Filler fill{p};p.card(1u<<16,"",nullptr);
        Part v;v.room=shape.room;const double metres=squares::metresAPixel(0.5,16),pixels=1609.344/metres;
        const int64_t x=(1<<23)+7777,y=(1<<23)-5555;v.left=x;v.top=y;want(p,v);fill.all();
        const uint32_t before=fill.read;
        for(double far=0;far<=pixels;far+=11){v.left=x+std::llround(std::cos(way)*far);v.top=y+std::llround(std::sin(way)*far);want(p,v);fill.all();}
        const uint32_t took=fill.read-before;
        std::printf("  a straight mile, %dx%d, %3.0f degrees from east: %u squares read over %.0f pixels, %u for the first screen\n",v.room.w,v.room.h,way*57.2958,took,pixels,before);
        assert(took>0 && took<160);
    }
}
// Everything changed in the middle of a square: what is drawn is the map's or plain, and it comes whole after.
void changes() {
    Memory memory;Picture p(memory.room.data(),picture::most);Filler fill{p};p.card(1u<<14|1u<<16,"",nullptr);
    Part v;Shape shape=shapes[0];int moved=0,within=0;
    v.room=shape.room;v.left=1<<23;v.top=1<<23;want(p,v);
    const auto change=[&]{
        const int what=roll(30);
        if(what<8){v.left+=roll(81)-40;v.top+=roll(81)-40;}
        else if(what==8){v.left+=roll(3000)-1500;v.top+=roll(3000)-1500;}
        else if(what==9){v.zoom=v.zoom==16?14:16;v.left=(int64_t{1}<<(v.zoom+7))+roll(500);v.top=(int64_t{1}<<(v.zoom+7))-roll(500);}
        else if(what==10){shape=shapes[roll(5)];v.room=shape.room;}
        else if(what==11){++fill.card;p.card(1u<<14|1u<<16,"",nullptr);}
        else if(what==12){v.left=roll(2)?-roll(400):(int64_t{256}<<v.zoom)-roll(700);}
        else return;
        ++moved;want(p,v);
        Screen s(shape.w,shape.h);plain(p,v,fill.card,s);
    };
    for(int i=0;i<6000;++i) {
        if(!fill.one([&]{const int was=moved;change();within+=moved-was;}))change();
        if(i%50==0){fill.all();Screen s(shape.w,shape.h);assert(p.whole() && plain(p,v,fill.card,s)==0);}
    }
    // Nothing of it wanted any more: let go of before its end, and not remembered as missing.
    fill.all();v={16,1<<22,1<<22,shapes[0].room};want(p,v);
    picture::Job job,other;assert(p.next(job));square(fill.card,job.zoom,job.column,job.row,fill.room.data());
    const auto* bytes=reinterpret_cast<const uint8_t*>(fill.room.data());
    assert(p.put(bytes,30000));Part away=v;away.left+=5000;want(p,away);assert(!p.put(bytes+30000,100));p.done(Got::Dropped);
    want(p,v);assert(p.next(other) && other.column==job.column && other.row==job.row);
    // More than a square, or less, is none: remembered as such.
    square(fill.card,other.zoom,other.column,other.row,fill.room.data());
    assert(p.put(bytes,131072) && !p.put(bytes,1));p.done(Got::Good);assert(p.count(Got::Bad)==1);
    assert(p.next(job) && !(job.column==other.column && job.row==other.row));assert(p.put(bytes,131071));p.done(Got::Good);assert(p.count(Got::Bad)==2);
    // Too large a room for the picture is drawn as far as it goes; no picture at all is nothing.
    {Part big;big.left=1<<23;big.top=1<<23;big.room={0,0,800,480};Memory m;Picture q(m.room.data(),picture::most);q.card(1u<<16,"",nullptr);Filler f{q};want(q,big);f.all();
     Screen s(800,480);const long none=plain(q,big,1,s);assert(none>0 && none<800*480 && q.whole());}
    {   // Its counts: none before it is asked for anything, all late at first, none when it is whole, and as whole() says.
        Memory more;Picture q(more.room.data(),picture::most);assert(!q.cells().wanted);
        Filler fill{q};q.card(1u<<15|1u<<16,"",nullptr);Part at=v;at.zoom=16;at.left=int64_t{1}<<23;at.top=at.left;want(q,at);
        const auto none=q.cells();assert(none.wanted>0 && !none.there && !none.plain && none.late>0 && none.late<=none.wanted && !q.whole());
        fill.all();const auto all=q.cells();assert(all.wanted==none.wanted && all.there+all.plain==all.wanted && !all.late && q.whole());}
    {Picture q(nullptr,0);q.card(1u<<16,"",nullptr);assert(!q.want(16,0,0,480,284) && !q.next(job) && q.whole() && q.came(0));}
    std::printf("  changes: %d, %d of them in the middle of a square\n",moved,within);
    assert(within>1000);
}
// The card gone in the middle, squares that are not there, and when the page is told.
void goneAndTold() {
    Memory memory;Picture p(memory.room.data(),picture::most);Filler fill{p};p.card(1u<<16,"",nullptr);
    Part v;v.room=shapes[0].room;v.left=(1<<23)+100;v.top=(1<<23)+100;Screen s(480,320);
    want(p,v);assert(!p.came(1000));
    picture::Job first,job;assert(p.next(first));
    square(1,first.zoom,first.column,first.row,fill.room.data());const auto* bytes=reinterpret_cast<const uint8_t*>(fill.room.data());
    const long all=v.room.w*v.room.h;
    p.put(bytes,100000);assert(plain(p,v,1,s)==all);        // None of it is drawn before the end.
    p.done(Got::Card);assert(plain(p,v,1,s)==all && !p.came(1000));
    for(int i=1;i<Picture::tries;++i){assert(p.next(job) && job.column==first.column && job.row==first.row);p.done(Got::Card);}
    assert(p.next(job) && !(job.column==first.column && job.row==first.row));p.done(Got::Dropped);   // Let be after so many.
    // Another card: asked for again, and what the last one was giving comes to nothing.
    assert(p.next(job));p.put(bytes,50000);p.card(1u<<16,"",nullptr);assert(!p.put(bytes+50000,50000));p.done(Got::Good);assert(plain(p,v,1,s)==all);
    assert(p.next(job) && job.column==first.column && job.row==first.row);p.done(Got::Dropped);
    // Told of what comes: at once, then no oftener than four times a second, and at once when it is all there.
    want(p,v);uint32_t now=5000;int told=0;uint32_t last=0;
    while(fill.one()) {
        const bool whole=p.whole(),came=p.came(now);
        if(came){assert(!told || now-last>=Picture::againMs || whole);++told;last=now;}
        assert(!p.came(now));now+=60;
        if(whole){assert(came);break;}
    }
    assert(told>=2);fill.all();assert(!p.came(now+1000) && plain(p,v,1,s)==0);     // What came about the room is not told of.
    // A square that is not there is plain ground, and asked for once however the room goes by.
    fill.gone=[](uint8_t,uint32_t c,uint32_t) {return c==(1u<<15)+1;};p.card(1u<<16,"",nullptr);want(p,v);
    const uint32_t missing=p.count(Got::Missing);
    for(int i=0;i<200;++i){v.left+=i<100?6:-6;want(p,v);fill.all();assert(p.whole());const long none=plain(p,v,1,s);
        long should=0;for(int x=0;x<v.room.w;++x)should+=(v.left+x)/256==(1<<15)+1;assert(none==should*v.room.h);}
    assert(p.count(Got::Missing)-missing<=3);
    // None there at all: said to be so once it is known, and until then not.
    {static MapTrail map;p.card(1u<<16,"",nullptr);fill.gone=[](uint8_t,uint32_t,uint32_t) {return true;};const auto route=ride(0.5,0.5,0.5,0.5,1);
     assert(map.place(v.room,2,route,&p,MapTrail::View::Following) && map.mapped());
     fill.all();assert(!map.place(v.room,2,route,&p,MapTrail::View::Following) && map.miss()==MapTrail::Miss::NoSquares);}
    // The page itself: placed again as the map comes, and not when nothing has.
    {fill.gone=nullptr;p.card(1u<<16,"",nullptr);static Way way(false);const auto route=ride(0.5,0.5,0.5,0.5,1);
     way.from(&route,&p);way.room(v.room,2);assert(way.moved(1000) && way.mapped() && !way.moved(1010));
     int drawn=0;for(now=2000;fill.one();now+=100)drawn+=way.moved(now);
     drawn+=way.moved(now+300);assert(drawn>=2 && drawn<=6 && p.whole() && !way.moved(now+1000));
     way.changed();assert(way.moved(now+1100));}
}

// ---- Squares out of a pack in one file.
struct Zlib {                                              // As the board's, over the desk's.
    z_stream z{};bool on=false;
    void begin() {if(on)inflateReset(&z);else on=inflateInit(&z)==Z_OK;}
    picture::Step step(const uint8_t* in,std::size_t& inBytes,bool more,uint8_t* dictionary,std::size_t at,std::size_t& outBytes) {
        (void)more;
        z.next_in=const_cast<uint8_t*>(in);z.avail_in=static_cast<uInt>(inBytes);z.next_out=dictionary+at;z.avail_out=static_cast<uInt>(outBytes);
        const int is=inflate(&z,Z_NO_FLUSH);
        inBytes-=z.avail_in;outBytes-=z.avail_out;
        if(is==Z_STREAM_END)return picture::Step::Done;
        if(is!=Z_OK && is!=Z_BUF_ERROR)return picture::Step::Broken;
        return z.avail_out==0?picture::Step::Full:z.avail_in==0?picture::Step::More:picture::Step::Broken;
    }
    ~Zlib() {if(on)inflateEnd(&z);}
};
struct Card {                                              // Files by name. Reads are held to whole blocks of 512.
    std::vector<std::pair<std::string,std::vector<uint8_t>>> files;const std::vector<uint8_t>* now=nullptr;int failAfter=-1,open_=0,reads=0;std::size_t most=0;
    bool open(const packs::Pack& pack) {
        for(const auto& f:files)if(f.first==pack.folder){now=&f.second;++open_;return true;}
        return false;
    }
    void close() {assert(now);now=nullptr;--open_;}
    uint64_t bytes() const {return now->size();}
    std::size_t read(uint64_t at,uint8_t* into,std::size_t bytes) {
        assert(at%512==0 && bytes && bytes%512==0 && bytes<=picture::packedBytes);
        ++reads;most=std::max(most,bytes);
        if(failAfter>=0 && failAfter--==0)return 0;
        if(at>=now->size())return 0;
        const std::size_t n=static_cast<std::size_t>(std::min<uint64_t>(bytes,now->size()-at));
        std::memcpy(into,now->data()+at,n);
        return n;
    }
};
const char* town="lookout-map-pack=2\nname=MADE-UP TOWN\nsouth=0.4900000\nwest=0.4900000\nnorth=0.5100000\neast=0.5100000\nzooms=14-16\ncredit=(C) A MADE-UP MAP\n";
std::vector<uint8_t> packFile(const packs::Pack& pack,uint32_t card) {
    std::vector<uint8_t> index,body;const auto four=[&](uint32_t v) {for(int i=0;i<4;++i)index.push_back(static_cast<uint8_t>(v>>8*i));};
    std::vector<std::vector<uint8_t>> each;std::vector<uint16_t> room(squares::pixels);
    for(uint8_t z=0;z<=packs::deep;++z)if(pack.zooms>>z&1)for(uint32_t r=pack.north>>(18-z);r<=pack.south>>(18-z);++r)for(uint32_t c=pack.west>>(18-z);c<=pack.east>>(18-z);++c) {
        square(card,z,c,r,room.data());
        uLongf size=compressBound(squares::bytes);std::vector<uint8_t> out(size);
        assert(compress2(out.data(),&size,reinterpret_cast<const Bytef*>(room.data()),squares::bytes,9)==Z_OK && size<=squares::bytes);
        out.resize(size);each.push_back(out);
    }
    uint32_t at=static_cast<uint32_t>((1024+each.size()*8+511)/512);
    for(const auto& e:each){four(at);four(static_cast<uint32_t>(e.size()));at+=static_cast<uint32_t>((e.size()+511)/512);}
    std::vector<uint8_t> file(std::size_t{at}*512);
    std::memset(file.data(),'\n',1024);std::memcpy(file.data(),town,std::strlen(town));std::memcpy(file.data()+1024,index.data(),index.size());
    std::size_t to=(1024+index.size()+511)/512*512;
    for(const auto& e:each){std::memcpy(file.data()+to,e.data(),e.size());to+=(e.size()+511)/512*512;}
    assert(to==file.size());
    return file;
}
void packed() {
    static Packs held;std::vector<uint8_t> in(picture::packedBytes),dictionary(picture::dictionaryRoom);Zlib unpack;
    assert(held.add("made-up-town",town,std::strlen(town),packs::oneFile)==packs::Read::Good);
    const auto good=packFile(held.pack(0),1);
    Card card;card.files.push_back({"made-up-town",good});
    Memory memory;Picture p(memory.room.data(),picture::most);p.card(held.zooms(),"",&held);
    const auto turn=[&]{return picture::fillOne(p,card,unpack,in.data(),dictionary.data());};
    const auto at=squares::world(0.5,0.5,16);
    Part v;v.room=shapes[0].room;v.left=static_cast<int64_t>(at.x)-240;v.top=static_cast<int64_t>(at.y)-142;Screen s(480,320);
    want(p,v);while(turn()){}
    assert(plain(p,v,1,s)==0 && p.whole() && card.open_==0 && p.count(Got::Good)>=6 && !p.count(Got::Bad) && card.most==picture::packedBytes);
    // Every square of it, byte for byte.
    std::vector<uint16_t> is(squares::pixels),got(squares::pixels);std::size_t largest=0;int squaresRead=0;
    const auto& pack=held.pack(0);assert(card.open(pack));
    for(uint8_t z=14;z<=16;++z)for(uint32_t r=pack.north>>(18-z);r<=pack.south>>(18-z);++r)for(uint32_t c=pack.west>>(18-z);c<=pack.east>>(18-z);++c) {
        std::size_t have=0;const picture::Job job{z,c,r};
        assert(picture::readSquare(pack,job,card,unpack,in.data(),dictionary.data(),[&](const uint8_t* b,std::size_t n){assert(have+n<=squares::bytes);std::memcpy(reinterpret_cast<uint8_t*>(got.data())+have,b,n);have+=n;return true;})==Got::Good);
        square(1,z,c,r,is.data());assert(have==squares::bytes && is==got);++squaresRead;
        packs::Place where;packs::place(&good[static_cast<std::size_t>(pack.placeAt(z,c,r))],good.size(),where);largest=std::max<std::size_t>(largest,where.length);
    }
    assert(largest>3*picture::packedBytes);
    assert(picture::readSquare(pack,{16,0,0},card,unpack,in.data(),dictionary.data(),[](const uint8_t*,std::size_t){return true;})==Got::Missing);
    card.close();
    // Past the pack's edge no pack has it: plain, and the card is not asked.
    {const int before=card.reads;v.left-=100000;want(p,v);while(turn()){}assert(card.reads==before && p.whole() && plain(p,v,1,s)==long{v.room.w}*v.room.h);v.left+=100000;}
    // The card gone in the middle of a square, then back.
    p.card(held.zooms(),"",&held);want(p,v);assert(card.open_==0);
    for(int k=0;k<12;++k) {                                // At each of its reads in turn.
        p.card(held.zooms(),"",&held);want(p,v);const uint32_t before=p.count(Got::Card);
        card.failAfter=k;while(p.count(Got::Card)==before){assert(turn());plain(p,v,1,s);}
        assert(card.open_==0 && card.failAfter==-1 && plain(p,v,1,s)>0);while(turn()){}assert(plain(p,v,1,s)==0);
    }
    // Two packs with the same squares: one that is bad in the first comes from the second.
    {static Packs two;assert(two.add("bad-town",town,std::strlen(town),packs::oneFile)==packs::Read::Good && two.add("made-up-town",town,std::strlen(town),packs::oneFile)==packs::Read::Good);
     auto bad=good;for(std::size_t i=1024+512*4;i<bad.size();i+=700)bad[i]^=0x10;
     card.files.push_back({"bad-town",bad});p.card(two.zooms(),"",&two);want(p,v);const uint32_t before=p.count(Got::Bad);
     while(picture::fillOne(p,card,unpack,in.data(),dictionary.data())){}
     assert(plain(p,v,1,s)==0 && p.count(Got::Bad)==before);card.files.pop_back();}
    // Damage at random. In the squares: never a wrong pixel. In the list of where they are: no harm done, though a
    // place turned into another square's own cannot be told, there being nothing in the file to tell it by.
    long bad=0,whole=0,cut=0;
    for(int i=0;i<600;++i) {
        auto& file=card.files[0].second;file=good;const int what=i%4;const std::size_t body=1024+512*4;
        if(what==0)for(int n=1+roll(40);n--;)file[body+dice()%(file.size()-body)]^=static_cast<uint8_t>(1u<<roll(8));
        else if(what==1){const std::size_t a=body+dice()%(file.size()-body),n=std::min<std::size_t>(file.size()-a,dice()%60000);for(std::size_t k=0;k<n;++k)file[a+k]=static_cast<uint8_t>(dice());}
        else if(what==2){file.resize(1+dice()%file.size());++cut;}
        else for(int n=1+roll(60);n--;)file[1024+dice()%(body-1024)]=static_cast<uint8_t>(dice());
        const uint32_t before=p.count(Got::Bad)+p.count(Got::Card);
        p.card(held.zooms(),"",&held);want(p,v);while(turn()){}
        assert(p.whole() && card.open_==0);
        if(what<3)whole+=plain(p,v,1,s)==0;
        bad+=p.count(Got::Bad)+p.count(Got::Card)-before;
    }
    assert(bad>100);
    std::printf("  packs: %d squares byte for byte, the largest %zu bytes packed; 600 damaged packs, %ld cut short, %ld readings refused, %ld screens whole all the same\n",squaresRead,largest,cut,bad,whole);
}
// The two tasks as two threads: one drives, turns the screen, changes the card and draws, and checks every pixel; the
// other reads. The card's number goes with the squares as the packs would: each square is of the card its reading began on.
void threads(int turns) {
    Memory memory;Picture p(memory.room.data(),picture::most);std::atomic<uint32_t> card{1};std::atomic<bool> stop{false};std::atomic<long> read{0};
    p.card(1u<<15|1u<<16,"",nullptr);
    std::thread reader([&]{
        std::vector<uint16_t> room(squares::pixels);picture::Job job;std::mt19937 own(11);
        while(!stop) {
            if(!p.next(job)){std::this_thread::yield();continue;}
            const uint32_t of=card;                        // After next(): if it is a later card's, card() makes this square nothing.
            square(of,job.zoom,job.column,job.row,room.data());
            const auto* bytes=reinterpret_cast<const uint8_t*>(room.data());bool on=true;
            for(std::size_t at=0;at<squares::bytes && on;){const std::size_t n=std::min<std::size_t>(squares::bytes-at,1+own()%33000);on=p.put(bytes+at,n);at+=n;if(own()%4==0)std::this_thread::yield();}
            p.done(on?own()%50==0?Got::Card:Got::Good:Got::Dropped);++read;
        }
    });
    Part v;Shape shape=shapes[0];v.room=shape.room;v.left=1<<23;v.top=1<<23;uint32_t now=0;long there=0,all=0,told=0;
    for(int i=0;i<turns;++i) {
        const int what=roll(200);
        if(what<150){v.left+=roll(21)-4;v.top+=roll(21)-10;}
        else if(what==150){v.zoom=v.zoom==16?15:16;v.left=int64_t{128}<<v.zoom;v.top=v.left;}
        else if(what==151){shape=shapes[roll(4)];v.room=shape.room;}
        else if(what==152){v.left+=roll(4000)-2000;}
        else if(what==153){++card;p.card(1u<<15|1u<<16,"",nullptr);}
        want(p,v);Screen s(shape.w,shape.h);const long none=plain(p,v,card,s);all+=long{v.room.w}*v.room.h;there+=long{v.room.w}*v.room.h-none;
        told+=p.came(now+=40);
        if(i%16==0)std::this_thread::yield();
    }
    stop=true;reader.join();
    assert(read>0 && there>0);
    std::printf("  two threads: %d drawings, %ld squares read, %ld told, %.0f %% of the pixels there\n",turns,read.load(),told,100.0*there/all);
}
}
int main(int argc,char** argv) {
    static_assert(picture::bytes==393216 && sizeof(Picture)<7*1024);
    if(argc>1){threads(std::atoi(argv[1]));return 0;}      // The threads alone, so many turns: for a run under the thread sanitizer.
    asKept();
    std::printf("  %ld screens the same as over kept squares\n",compared);
    drives();mile();changes();goneAndTold();packed();threads(1500);
    std::printf("map picture: a picture that wraps round, filled a square at a time and never drawn wrong, and squares read a piece at a time\n");
}
