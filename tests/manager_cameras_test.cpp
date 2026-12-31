// Plate readers, and police and city cameras, as mapped, and spots not confirmed: the card's list and its index, what is kept of it for the map shown, and the marks.
// Made-up places, all within a degree of nought, and made-up squares.
#include "manager_cameras.h"
#include "skateboard/presentation.h"
#include "manager_way.h"
#include "skateboard/slick.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>
using namespace skateboard;
using namespace lookout::manager;
namespace cam=lookout::manager::cameras;
namespace {
struct Place {uint32_t x,y;uint8_t kind=1;std::vector<uint8_t> looks{};};
void put(std::vector<uint8_t>& to,uint32_t n) {for(int i=0;i<4;++i)to.push_back(static_cast<uint8_t>(n>>8*i));}
std::string words(std::size_t cells,std::size_t cameras,const char* first="lookout-cameras=1",const char* date="2026-12-20") {
    std::string s=std::string(first)+"\nsource-date="+date+"\narea=MADE-UP COUNTY, ELSEWHERE\ncredit=(C) MADE-UP CONTRIBUTORS\ncells="+std::to_string(cells)+"\ncameras="+std::to_string(cameras)+"\n";
    s.resize(512,'\n');return s;
}
// The file as the contract has it: header, index, records; and, given any others, a second index and their records from the next whole block on.
std::vector<uint8_t> file(std::vector<Place> places,std::vector<Place> others={}) {
    const auto key=[](const Place& p) {return (p.y>>20)<<12|p.x>>20;};
    std::vector<uint8_t> all(512);std::size_t squares[2]{};
    const auto part=[&](std::vector<Place>& these,std::size_t& cellCount) {
        std::sort(these.begin(),these.end(),[&](const Place& a,const Place& b) {return std::make_tuple(key(a),a.y,a.x,a.kind)<std::make_tuple(key(b),b.y,b.x,b.kind);});
        std::map<uint32_t,std::pair<uint32_t,uint32_t>> cells;
        for(uint32_t i=0;i<these.size();++i){auto& c=cells.try_emplace(key(these[i]),i,0).first->second;++c.second;}
        for(const auto& c:cells){put(all,c.first);put(all,c.second.first);put(all,c.second.second);}
        while(all.size()%512)all.push_back(0);
        for(const auto& p:these) {
            put(all,p.x);put(all,p.y);all.push_back(p.kind);all.push_back(static_cast<uint8_t>(p.looks.size()));
            for(std::size_t i=0;i<5;++i)all.push_back(i<p.looks.size()?p.looks[i]:255);
            all.push_back(0);
        }
        cellCount=cells.size();
    };
    part(places,squares[0]);
    auto head=words(squares[0],places.size());
    if(!others.empty()) {
        while(all.size()%512)all.push_back(0);
        part(others,squares[1]);
        const auto police=std::count_if(others.begin(),others.end(),[](const Place& p) {return p.kind==2;});
        head.resize(head.find_last_not_of('\n')+2);
        head+="other-cells="+std::to_string(squares[1])+"\npolice="+std::to_string(police)+"\nunconfirmed="+std::to_string(others.size()-static_cast<std::size_t>(police))+"\n";head.resize(512,'\n');
    }
    std::copy(head.begin(),head.end(),all.begin());
    return all;
}
// A card: whether every read was inside the file and of whole blocks, how many, and after how many it is pulled.
struct Card {
    std::vector<uint8_t> file;unsigned reads=0,begins=0,open=0;long pulledAfter=-1;uint64_t bad=UINT64_MAX;   // From `bad` on it cannot be read.
    bool begin() {++begins;if(pulledAfter==0)return false;++open;return true;}
    void end() {--open;}
    bool read(uint64_t offset,void* into,std::size_t bytes) {
        assert(open==1 && offset%512==0 && bytes && bytes<=512 && offset+bytes<=file.size() && (bytes==512 || offset+bytes==file.size()));
        if((pulledAfter>=0 && !pulledAfter) || offset>=bad)return false;
        if(pulledAfter>0)--pulledAfter;
        ++reads;std::memcpy(into,file.data()+offset,bytes);return true;
    }
};
// A cache with a guard at each end of its two rooms.
struct Kept {
    static constexpr std::size_t guard=8;
    std::vector<MappedCamera> memory;std::vector<uint8_t> block;std::size_t room;CameraCache<Card> cache;
    explicit Kept(Card& card,std::size_t count=2048,uint8_t zoom=cam::zoom):memory(count+2*guard),block(512+2*guard,0xA5),room(count),cache(card,memory.data()+guard,count,block.data()+guard,zoom) {
        for(auto& c:memory){c.at={0xA5A5A5A5u,0x5A5A5A5Au};c.bearings=77;}
    }
    bool whole() const {
        for(std::size_t i=0;i<guard;++i) {
            if(block[i]!=0xA5 || block[512+guard+i]!=0xA5)return false;
            for(const auto* c:{&memory[i],&memory[guard+room+i]})if(c->at.x!=0xA5A5A5A5u || c->at.y!=0x5A5A5A5Au || c->bearings!=77)return false;
        }
        return true;
    }
    cam::Read load(const Card& card,uint64_t bytes=0) {
        cam::Header h;const auto r=cam::parse(reinterpret_cast<const char*>(card.file.data()),std::min<std::size_t>(512,card.file.size()),bytes?bytes:card.file.size(),h);
        cache.card(h);return r;
    }
    std::size_t under(uint32_t west,uint32_t north,uint32_t east,uint32_t south,const MappedCamera** out=nullptr) {
        std::size_t n=99999;const auto* c=cache.under({west,north},{east,south},n);if(out)*out=c;return n;
    }
};
constexpr uint32_t oneSquare=1u<<20;
uint32_t in(uint32_t square,uint32_t part=oneSquare/2) {return square*oneSquare+part;}

struct Plain final : Squares {                              // One dark square, everywhere, at any zoom.
    std::vector<uint16_t> one=std::vector<uint16_t>(squares::pixels,0x10A2);uint32_t has=0x7FFFF;
    uint32_t zooms() const override {return has;}
    const char* credit() const override {return "(C) MADE-UP CONTRIBUTORS";}
    void view() override {}
    const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return one.data();}
};
struct List final : MappedCameras {                         // Cameras straight from memory.
    std::vector<MappedCamera> all;unsigned asked=0;
    const MappedCamera* under(squares::Share,squares::Share,std::size_t& count) override {++asked;count=all.size();return all.data();}
    const char* when="2026-12-20";
    const char* date() const override {return when;}
    bool there=true,all_=true;
    bool any() const override {return there;}
    bool whole() const override {return all_;}
    bool due(uint32_t) override {return false;}
    bool wanted=true,othersAll=true;uint32_t policeThere=0,spotsThere=0;
    uint32_t police() const override {return policeThere;}
    uint32_t unconfirmed() const override {return spotsThere;}
    void others(bool on) override {wanted=on;}
    bool othersWhole() const override {return othersAll;}
    void other(uint8_t kind,double north,double east) {add(north,east);all.back().kind=kind;++(kind==MappedCamera::Police?policeThere:spotsThere);}
    void add(double north,double east,std::initializer_list<int> degrees={}) {
        MappedCamera c;c.at=squares::share(north,east);for(const int d:degrees)c.bearing[c.bearings++]=static_cast<uint8_t>(d/2);all.push_back(c);
    }
};
constexpr int wide=800,high=480;
using Glass=std::vector<uint16_t>;
struct Words final : Painter {                              // What is said, and whether any of it is cut.
    std::vector<std::string> said;int cut=0;
    void fill(Rect,uint16_t) override {}
    void pixels(int,int,const uint16_t*,int) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        said.push_back(label);const int used=fitScale(r,label,scale);cut+=static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used;
    }
    bool has(const char* word) const {for(const auto& s:said)if(s==word)return true;return false;}
};
Glass draw(const MapTrail& map,int rows=high) {             // As the display asks for it: strip by strip.
    Glass all(static_cast<std::size_t>(wide)*high,0xF81F);
    for(int top=0;top<high;top+=rows){RasterPainter p(all.data()+static_cast<std::size_t>(top)*wide,wide,top,std::min(rows,high-top));map.paint(p,slick);}
    return all;
}
lookout::drives::Route& stood(double north,double east,double northTo,double eastTo) {
    static lookout::drives::Route r;r.clear();r.point(north,east,false);r.point(northTo,eastTo,false);return r;
}
}
int main() {
    {   // The header: good, and each way it is not.
        cam::Header h;const auto good=words(3,40);
        const auto parse=[&](const std::string& s,uint64_t bytes=512+512+40*16) {return cam::parse(s.data(),s.size(),bytes,h);};
        assert(parse(good)==cam::Read::Good && h.any && h.cells==3 && h.cameras==40 && !std::strcmp(h.date,"2026-12-20") && !std::strcmp(h.area,"MADE-UP COUNTY, ELSEWHERE") && !std::strcmp(h.credit,"(C) MADE-UP CONTRIBUTORS"));
        assert(h.recordAt(0)==1024 && h.entryAt(2)==536 && h.end()==1024+640);
        assert(parse(good,1024+639)==cam::Read::Short && !h.any && !h.cells && parse(good,0)==cam::Read::Short);
        assert(parse(good.substr(0,511))==cam::Read::Short && !h.any && parse("")==cam::Read::Short);
        assert(parse(words(3,40,"lookout-cameras=2"))==cam::Read::OtherFormat && parse(words(3,40,"lookout-cameras=11"))==cam::Read::OtherFormat && parse(words(3,40,"lookout-cameras="))==cam::Read::OtherFormat);
        assert(parse(words(3,40,"lookout-map-pack=1"))==cam::Read::NotAList && parse(std::string(512,'\n'))==cam::Read::NotAList && parse(std::string(512,'\0'))==cam::Read::NotAList && parse("\n"+good.substr(0,511))==cam::Read::NotAList);
        assert(parse(words(41,40),1u<<20)==cam::Read::Lacking && parse(words(0,40))==cam::Read::Lacking && parse(words(3,40,"lookout-cameras=1","20 DECEMBER"))==cam::Read::Lacking);
        assert(parse(words(4000000000u,4000000000u),~0ull)==cam::Read::Lacking && parse(words(16777217,16777217),~0ull)==cam::Read::Lacking && parse(words(16777216,99999999),1u<<30)==cam::Read::Short);
        {auto s=good;s.replace(s.find("cells=3"),7,"cells=x");assert(parse(s)==cam::Read::Lacking);}
        {auto s=good;s.replace(s.find("credit"),6,"cridet");assert(parse(s)==cam::Read::Lacking);}
        {auto s=good;s.replace(s.find("MADE-UP COUNTY"),14,"made-up c\x01unty");assert(parse(s)==cam::Read::Good && !std::strcmp(h.area,"MADE-UP C?UNTY, ELSEWHERE"));}
        assert(parse(words(0,0),512)==cam::Read::Good && h.any && h.end()==512);
        // What ABOUT says: its line after whose maps they are and before the packs, and nothing without a list.
        cam::Words w;Packs::Line out[8];h.cameras=9961;h.any=true;
        const Packs::Line lines[]={{"MAP","(C) MADE-UP CONTRIBUTORS",""},{"PACK 1","MADE-UP TOWN","Z11-16"},{"PACK 2","MADE-UP COAST","Z8-14"}};
        assert(parse(good)==cam::Read::Good);h.cameras=9961;
        assert(cam::about(h,w,"",lines,3,out,8)==4 && !std::strcmp(out[0].label,"MAP") && !std::strcmp(out[1].label,"PLATE READERS") && !std::strcmp(out[1].value,"9,961 MAPPED") && !std::strcmp(out[1].hint,"MADE-UP COUNTY, ELSEWHERE  DATA 2026-12-20") && !std::strcmp(out[3].value,"MADE-UP COAST"));
        assert(cam::about(h,w,"",lines+1,2,out,8)==4 && !std::strcmp(out[0].label,"PLATE READERS") && !std::strcmp(out[1].value,"(C) MADE-UP CONTRIBUTORS"));     // Whose it is, if no map says so.
        assert(cam::about(h,w,"(C) MADE-UP CONTRIBUTORS",nullptr,0,out,8)==1 && cam::about(h,w,"",nullptr,0,out,8)==2 && cam::about(h,w,"",lines,3,out,2)==2);
        assert(cam::about(cam::Header{},w,"",lines,3,out,8)==3 && !std::strcmp(out[1].label,"PACK 1") && cam::about(cam::Header{},w,"",nullptr,0,out,8)==0);
        h.cameras=12;cam::words(h,w);assert(!std::strcmp(w.value,"12 MAPPED"));
    }
    {   // An index with holes, over many blocks: every square found or found empty, its two ends among them.
        std::vector<Place> places;std::map<uint32_t,unsigned> have;
        for(uint32_t row=2000;row<2060;++row)for(uint32_t column=2000;column<2030;++column)if((row*7+column*5)%3)for(uint32_t i=0;i<1+(row+column)%4;++i){places.push_back({in(column,1000+i),in(row,1000+i*7)});++have[row<<12|column];}
        Card card;card.file=file(places);Kept kept(card);assert(kept.load(card)==cam::Read::Good && kept.cache.header().cells==have.size() && have.size()>1000);
        unsigned most=0;
        for(uint32_t row=1998;row<2062;++row)for(uint32_t column=1998;column<2032;++column) {
            const unsigned before=card.reads;const MappedCamera* c=nullptr;const auto it=have.find(row<<12|column);const unsigned want=it==have.end()?0:it->second;
            const std::size_t n=kept.under(in(column),in(row),in(column)+9,in(row)+9,&c);
            assert(n==want && c && kept.cache.squaresKept()==(want>0));most=std::max(most,card.reads-before);
            for(std::size_t i=0;i<n;++i)assert(c[i].at.x>>20==column && c[i].at.y>>20==row);
        }
        assert(most<=9 && kept.whole() && card.open==0 && kept.cache.failures()==0 && kept.cache.spoiled()==0 && kept.cache.reads()==card.reads);   // Twenty-odd blocks of index: never the whole of it.
        assert(kept.under(0,0,9,9)==0 && kept.under(~0u-9,~0u-9,~0u,~0u)==0 && kept.under(in(2005),in(2005),in(2004),in(2005))==0);
        // A list of one, and an empty one, which costs the card nothing but the asking.
        Card one;one.file=file({{in(2000),in(2000)}});Kept small(one);assert(small.load(one)==cam::Read::Good && small.under(in(2000),in(2000),in(2000),in(2000))==1 && small.under(in(2001),in(2000),in(2001),in(2000))==0 && small.under(in(1999),in(1999),in(2001),in(2001))==1);
        Card none;none.file=file({});Kept empty(none);assert(empty.load(none)==cam::Read::Good && empty.under(in(2000),in(2000),in(2000),in(2000))==0 && none.reads==0);
    }
    {   // A room across four squares, their records across the blocks' edges; and nothing read while nothing changes.
        std::vector<Place> places;
        for(uint32_t row=2047;row<2049;++row)for(uint32_t column=2047;column<2049;++column)for(uint32_t i=0;i<37;++i)places.push_back({in(column,5000+i),in(row,5000+i),1,{uint8_t(i),179}});
        places.push_back({in(2047,7),in(2047,7),9,{1}});                          // A kind not known here.
        for(uint32_t i=0;i<200;++i)places.push_back({in(100+i),in(100)});
        Card card;card.file=file(places);Kept kept(card);kept.load(card);
        const MappedCamera* c=nullptr;
        assert(kept.under(in(2047,oneSquare-50),in(2047,oneSquare-50),in(2048,50),in(2048,50),&c)==4*37 && kept.cache.squaresKept()==4 && kept.cache.leftOut()==0);
        unsigned bearings=0;for(int i=0;i<4*37;++i){assert(c[i].bearings==2 && c[i].bearing[1]==179);bearings+=c[i].bearing[0];}
        assert(bearings==4*36*37/2);
        const unsigned reads=card.reads,begins=card.begins;
        for(uint32_t i=0;i<1000;++i)assert(kept.under(in(2047,oneSquare-50-i),in(2047,oneSquare-50-i),in(2048,50+i),in(2048,50+i))==4*37 && !kept.cache.due(i*1000));
        assert(card.reads==reads && card.begins==begins);                         // Standing still, and moving inside the same squares.
        assert(kept.under(in(2047),in(2047),in(2047),in(2047))==37 && card.begins==begins+1);
        // The card changed or left: nothing of it is kept, nor asked of it.
        kept.cache.forget();assert(kept.under(in(2047),in(2047),in(2047),in(2047))==0 && kept.cache.squaresKept()==0 && card.begins==begins+1 && !kept.cache.header().any);
        kept.load(card);assert(kept.under(in(2047),in(2047),in(2047),in(2047))==37 && card.begins==begins+2);
        // A room larger than any there is: its middle.
        assert(kept.under(in(2030),in(2030),in(2060),in(2060))<=4*37 && kept.whole());
    }
    {   // More than there is room for: the squares nearest the middle first, the rest counted, and no write past the room.
        std::vector<Place> places;
        for(uint32_t column=2046;column<2051;++column)for(uint32_t i=0;i<142;++i)places.push_back({in(column,i*3000),in(2048,i*3000)});
        Card card;card.file=file(places);Kept kept(card,200);kept.load(card);const MappedCamera* c=nullptr;
        assert(kept.under(in(2046),in(2048),in(2050),in(2048),&c)==200 && kept.cache.leftOut()==5*142-200 && kept.cache.squaresKept()==2 && kept.whole());
        for(int i=0;i<142;++i)assert(c[i].at.x>>20==2048);
        const unsigned reads=card.reads;assert(kept.under(in(2046),in(2048),in(2050),in(2048))==200 && card.reads==reads);
    }
    {   // The card pulled after any number of reads: no marks, no asking again until its time, then all of them.
        std::vector<Place> places;for(uint32_t i=0;i<900;++i)places.push_back({in(2000+i%45,i*50),in(2040+i/45,i*50)});
        Card card;card.file=file(places);Kept whole(card);whole.load(card);
        const auto ask=[&](Kept& k) {return k.under(in(2010),in(2045),in(2014),in(2048));};
        const std::size_t all=ask(whole);const unsigned takes=card.reads;assert(all==20 && takes>4);
        for(long after=0;after<static_cast<long>(takes);++after) {
            Kept kept(card);kept.load(card);uint32_t now=1000000;assert(!kept.cache.due(now));
            card.pulledAfter=after;assert(ask(kept)==0 && card.open==0 && kept.cache.failures()==1 && kept.cache.kept()==0 && kept.cache.squaresKept()==0 && kept.whole());
            card.pulledAfter=0;const unsigned begins=card.begins;
            for(int i=0;i<49;++i){now+=100;assert(!kept.cache.due(now) && ask(kept)==0 && card.begins==begins);}   // Every tick for as long as the wait: the card is not troubled.
            now+=100;assert(kept.cache.due(now) && !kept.cache.due(now) && ask(kept)==0 && card.begins==begins+1);
            now+=5000;assert(!kept.cache.due(now) && ask(kept)==0);now+=5000;assert(kept.cache.due(now));          // Twice as long after each.
            card.pulledAfter=-1;assert(ask(kept)==all && kept.cache.failures()==2 && !kept.cache.due(now+1000000));
        }
        Kept kept(card);kept.load(card);uint32_t now=0;card.pulledAfter=0;ask(kept);
        for(int i=0;i<12;++i){uint32_t waited=0;while(!kept.cache.due(now)){now+=1000;waited+=1000;}assert(waited<=80000 && (i<5 || waited==80000));ask(kept);}
        card.pulledAfter=-1;kept.load(card);assert(ask(kept)==all);             // Another mount is another card: asked at once.
    }
    {   // A list written over at random: every read inside the file (the card's own assert), no write outside the rooms, few reads.
        std::vector<Place> places;
        for(uint32_t row=2045;row<2051;++row)for(uint32_t column=2030;column<2066;++column)for(uint32_t i=0;i<1+(row*column)%9;++i)places.push_back({in(column,i*9000),in(row,i*9000),1,{uint8_t(i*20)}});
        const auto good=file(places);std::mt19937 dice(7);Card card;unsigned spoiled=0,refused=0;std::size_t shown=0;
        for(int turn=0;turn<6000;++turn) {
            card.file=good;card.reads=0;
            const std::size_t from=turn%4?512:0,to=turn%4==1?512+3*512:good.size();
            for(unsigned n=1+dice()%(turn%5?12:1500);n;--n)card.file[from+dice()%(to-from)]=turn%3?static_cast<uint8_t>(dice()):dice()%2?0xFF:0;
            if(turn%7==0)card.file.resize(dice()%good.size());
            Kept kept(card,turn%2?2048:100);
            if(kept.load(card)!=cam::Read::Good){++refused;assert(kept.under(in(2047),in(2047),in(2048),in(2048))==0 && !card.reads);continue;}
            for(int ask=0;ask<4;++ask) {
                const uint32_t x=2028+dice()%40,y=2044+dice()%8;const unsigned before=card.reads;const MappedCamera* c=nullptr;
                const std::size_t n=kept.under(in(x),in(y),in(x+dice()%6),in(y+dice()%5),&c);
                assert(n<=kept.room && c && kept.whole() && card.open==0 && card.reads-before<=5*12+30*2+64);
                for(std::size_t i=0;i<n;++i){assert(c[i].bearings<=5);for(int b=0;b<c[i].bearings;++b)assert(c[i].bearing[b]<180);}
                shown+=n;
            }
            spoiled+=kept.cache.spoiled();assert(kept.cache.failures()==0);
        }
        assert(spoiled>100 && refused>100 && shown>10000);
    }
    const Rect rooms[]={{0,44,800,436},{240,44,560,436},{0,30,320,200}};
    Plain maps;MapTrail map;map.over(true);
    const auto at=[&](int zoom){maps.has=1u<<zoom;};
    const double each16=360.0/(65536.0*256);                 // A pixel at zoom 16, in degrees, near nought.
    {   // With no camera the drawing is what it was, pixel for pixel: no list given, a card with none, one with nothing in it, and one with none in the room. (At zoom 11 a list has its words: below.)
        for(const Rect room:rooms)for(const int zoom:{11,12,14,16}) {
            at(zoom);const auto& route=stood(0.5,0.5,0.5005,0.5007);map.cameras(nullptr);assert(map.place(room,2,route,&maps));
            const auto bare=draw(map);List list;map.cameras(&list);
            list.there=false;assert(map.place(room,2,route,&maps) && !map.markCount() && draw(map)==bare && !list.asked);list.there=true;
            assert(map.place(room,2,route,&maps) && !map.markCount() && !map.marked() && (draw(map)==bare)==(zoom>11));
            list.add(-0.9,-0.9,{90});assert(map.place(room,2,route,&maps) && !map.marked() && (draw(map)==bare)==(zoom>11));
            // Zoom 11: not marked, and the list not asked for.
            list.asked=0;list.add(0.5003,0.5003,{90});assert(map.place(room,2,route,&maps) && map.marked()==(zoom>11) && list.asked==(zoom>11?1u:0u) && draw(map)!=bare);
        }
    }
    {   // One camera: where it is, with its tick from 14 up; both views; the same whatever the strips; all of it inside the room.
        for(const Rect room:rooms)for(const int scale:{1,2,3})for(const int zoom:{12,13,14,16})for(const auto view:{MapTrail::View::Whole,MapTrail::View::Following}) {
            if(room.w<400 && scale==3)continue;
            at(zoom);const double off=40*each16*(1<<(16-zoom));const auto& route=stood(0.5,0.5,0.5,0.5);
            List list;list.add(0.5+off,0.5+off,{90});map.cameras(&list);assert(map.place(room,scale,route,&maps,view) && map.markCount()==1 && map.marked() && map.zoom()==zoom);
            const auto m=map.mark(0);const auto end=map.dot(map.dotCount()-1);
            assert(std::abs(m.x-end.x-40)<=1 && std::abs(end.y-m.y-40)<=1 && m.ways==1u<<8);        // East is a quarter of the way round.
            const auto with=draw(map);assert(with==draw(map,32) && with==draw(map,7));
            const auto pixel=[&](int x,int y){return with[static_cast<std::size_t>(m.y+y)*wide+static_cast<std::size_t>(m.x+x)];};
            const int half=zoom>=14?2*scale+1:scale+2;
            assert(pixel(0,0)==slick.background && pixel(half,0)==slick.bright && pixel(-half,0)==slick.bright && pixel(0,half)==slick.bright && pixel(0,-half)==slick.bright && pixel(half,half)==0x10A2);
            assert((pixel(half+2*scale,0)==slick.bright)==(zoom>=14) && pixel(-half-3,0)==0x10A2);
            map.cameras(nullptr);assert(map.place(room,scale,route,&maps,view));const auto bare=draw(map);
            const int foot=room.y+room.h-14*scale-20;                                               // What is said grows by a line; above it only the mark is new.
            for(int y=0;y<foot;++y)for(int x=0;x<wide;++x) {
                const std::size_t i=static_cast<std::size_t>(y)*wide+static_cast<std::size_t>(x);
                if(with[i]!=bare[i])assert(std::abs(x-m.x)<=4*scale+6 && std::abs(y-m.y)<=4*scale+6);
            }
        }
    }
    {   // Eight ways round: each tick goes the way it says.
        at(16);const Rect room=rooms[0];const int step[8][2]={{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1}};
        for(int way=0;way<8;++way) {
            List list;list.add(0.5+60*each16,0.5,{way*45});map.cameras(&list);assert(map.place(room,3,stood(0.5,0.5,0.5,0.5),&maps) && map.markCount()==1 && map.mark(0).ways==1u<<(way*4));
            const auto g=draw(map);const auto m=map.mark(0);
            for(int other=0;other<8;++other) {
                const int far=other%2?8:12;                                                          // Past the diamond either way.
                assert((g[static_cast<std::size_t>(m.y+step[other][1]*far)*wide+static_cast<std::size_t>(m.x+step[other][0]*far)]==slick.bright)==(other==way));
            }
        }
        List list;list.add(0.5,0.5,{359});map.cameras(&list);assert(map.place(room,3,stood(0.5,0.5,0.5,0.5),&maps) && map.mark(0).ways==1);   // Just short of north is north.
    }
    {   // Several on one pole: one mark with all their ways; further off, two. And as the map goes by, the same marks.
        at(16);const Rect room=rooms[0];List list;
        list.add(0.5+80*each16,0.5,{0});list.add(0.5+80*each16,0.5+3*each16,{90,180});list.add(0.5+77*each16,0.5,{270});list.add(0.5+80*each16,0.5+60*each16,{45});
        map.cameras(&list);assert(map.place(room,3,stood(0.5,0.5,0.5,0.5),&maps) && map.markCount()==2);
        assert(map.mark(0).ways==(1u<<0|1u<<8|1u<<16|1u<<24) && map.mark(1).ways==1u<<4);
        std::mt19937 dice(3);list.all.clear();for(int i=0;i<300;++i)list.add(0.5+(int(dice()%900)-450)*each16,0.5+(int(dice()%1200)-600)*each16,{int(dice()%360)});
        assert(map.place(room,3,stood(0.5,0.5,0.5,0.5),&maps,MapTrail::View::Following));
        for(std::size_t i=0;i<map.markCount();++i)for(std::size_t j=0;j<i;++j)assert(std::abs(map.mark(i).x-map.mark(j).x)+std::abs(map.mark(i).y-map.mark(j).y)>14);
        assert(map.markCount()<300 && draw(map)==draw(map,32));
        // Clipped: nothing outside a room in the middle of the glass, with marks across every edge of it.
        const Rect inside{200,100,400,250};assert(map.place(inside,3,stood(0.5,0.5,0.5,0.5),&maps,MapTrail::View::Following));
        const auto g=draw(map);unsigned bright=0;
        for(int y=0;y<high;++y)for(int x=0;x<wide;++x) {
            const auto p=g[static_cast<std::size_t>(y)*wide+static_cast<std::size_t>(x)];const bool in=x>=200 && x<600 && y>=100 && y<350;
            assert(in || p==0xF81F);bright+=in && p==slick.bright;
        }
        assert(bright>2000);
        // More places than there is room to keep marks for: counted.
        list.all.clear();for(int y=0;y<26;++y)for(int x=0;x<48;++x)list.add(0.5+(y-13)*16*each16,0.5+(x-24)*16*each16);
        assert(map.place(room,1,stood(0.5,0.5,0.5,0.5),&maps) && map.markCount()==MapTrail::mostMarks && map.marksOver()==26*48-MapTrail::mostMarks);
        // The way, the flag and what is said at the foot are over the marks.
        list.all.clear();list.add(0.5,0.5);map.cameras(&list);const auto& route=stood(0.5,0.5-100*each16,0.5,0.5+100*each16);
        assert(map.place(room,3,route,&maps));const auto over=draw(map);const auto m=map.mark(0);assert(over[static_cast<std::size_t>(m.y)*wide+static_cast<std::size_t>(m.x)]==slick.accent);
    }
    {   // What is said while the credit is: at every size, whole, and only with a mark in the room and only then.
        for(const Rect room:rooms)for(const int scale:{1,2,3})for(const int zoom:{12,16}) {
            at(zoom);List list;list.add(0.5003,0.5003,{90});map.cameras(&list);map.credited(true);assert(map.place(room,scale,stood(0.5,0.5,0.5,0.5),&maps));
            Words w;map.paint(w,slick);assert(w.has("PLATE READERS AS MAPPED 2026-12-20") && w.has("(C) MADE-UP CONTRIBUTORS") && !w.cut);
            map.credited(false);Words later;map.paint(later,slick);assert(!later.has("PLATE READERS AS MAPPED 2026-12-20") && later.said.size()==1);map.credited(true);
            list.all.clear();assert(map.place(room,scale,stood(0.5,0.5,0.5,0.5),&maps));Words none;map.paint(none,slick);assert(!none.has("PLATE READERS AS MAPPED 2026-12-20") && none.has("(C) MADE-UP CONTRIBUTORS"));
        }
    }
    {   // That marks are not shown is said for as long as it is so: too far out, or not all of them. No list: not a word.
        constexpr const char* far="PLATE READERS NOT SHOWN THIS FAR OUT";constexpr const char* some="SOME PLATE READERS NOT SHOWN";
        for(const Rect room:rooms)for(const int scale:{1,2,3}) {
            List list;list.add(0.5003,0.5003,{90});map.cameras(&list);map.credited(false);
            const auto said=[&](const char* what) {assert(map.place(room,scale,stood(0.5,0.5,0.5,0.5),&maps));Words w;map.paint(w,slick);assert(!w.cut);return w.has(what);};
            at(11);assert(said(far) && !map.markCount() && !list.asked);
            at(12);assert(!said(far) && !said(some));
            list.all_=false;assert(said(some));list.all.clear();assert(said(some));                  // Refused: no mark, and it says so.
            list.there=false;assert(!said(some));at(11);assert(!said(far));
        }
        map.credited(true);
    }
    {   // The first mark comes long after the credit has gone: what it is is said then, for six seconds, and once.
        at(16);List list;Way way;const auto& start=stood(0.5,0.5,0.5,0.5);way.from(&start,&maps);way.cameras(&list);way.room(rooms[0],3);
        const auto said=[&] {Words w;way.paint(w,slick);return w.has("PLATE READERS AS MAPPED 2026-12-20");};
        uint32_t now=1000;for(;now<60000;now+=1000){way.changed();way.moved(now);assert(!said());}
        list.add(0.5003,0.5003,{90});way.changed();way.moved(now);assert(way.map().marked() && said());
        way.changed();way.moved(now+=1000);assert(said());way.changed();way.moved(now+=5000);assert(said());
        way.changed();way.moved(now+=1000);way.changed();way.moved(now+=1000);assert(!said());
        for(int i=0;i<20;++i){way.changed();way.moved(now+=1000);assert(!said());}
        // Another list, its first marks coming while another page is open: said when DRIVE is next looked at, however long after.
        list.when="2026-12-28";for(int i=0;i<60;++i){way.changed();way.moved(now+=1000);}
        const auto other=[&] {Words w;way.paint(w,slick);return w.has("PLATE READERS AS MAPPED 2026-12-28");};
        assert(other());way.changed();way.moved(now+=1000);assert(other());way.changed();way.moved(now+=7000);way.changed();way.moved(now+=1000);assert(!other());
        // First with some left out, and only later whole: said then.
        list.when="2026-12-29";list.all_=false;for(int i=0;i<20;++i){way.changed();way.moved(now+=1000);Words w;way.paint(w,slick);assert(w.has("SOME PLATE READERS NOT SHOWN"));}
        list.all_=true;way.changed();way.moved(now+=1000);{Words w;way.paint(w,slick);assert(w.has("PLATE READERS AS MAPPED 2026-12-29"));}
    }
    {   // Where the board is: an arrow for each way, a dot, or the flag; the same whatever the strips, within its reach, and none of it outside the room.
        using End=MapTrail::End;at(16);map.cameras(nullptr);
        for(const Rect room:rooms)for(const int scale:{1,2,3}) {
            if(room.w<400 && scale==3)continue;
            const auto& route=stood(0.5,0.5,0.5,0.5);assert(map.place(room,scale,route,&maps,MapTrail::View::Following));
            const auto end=map.dot(map.dotCount()-1);const int reach=6*scale+3;Glass dot;
            const auto differs=[&](const Glass& a,const Glass& b) {long n=0;for(std::size_t i=0;i<a.size();++i)n+=a[i]!=b[i];return n;};
            map.end(End::Dot);dot=draw(map);assert(dot==draw(map,32) && dot==draw(map,7));
            assert(dot[static_cast<std::size_t>(end.y)*wide+end.x]==slick.accent);
            map.end(End::Flag);const auto flag=draw(map);assert(flag==draw(map,7) && differs(flag,dot)>20);
            for(unsigned w=0;w<32;++w) {
                map.end(End::Arrow,w);const auto arrow=draw(map);assert(arrow==draw(map,32) && arrow==draw(map,7) && differs(arrow,dot)>20);
                // The bright of it reaches further ahead than behind, and lies as much to one side as to the other.
                const double ahead=w*3.14159265358979/16,east=std::sin(ahead),north=std::cos(ahead);double most=-99,least=99,left=0,right=0;
                for(int y=-reach-4;y<=reach+4;++y)for(int x=-reach-4;x<=reach+4;++x) {
                    const auto pixel=arrow[static_cast<std::size_t>(end.y+y)*wide+static_cast<std::size_t>(end.x+x)];
                    if(std::max(std::abs(x),std::abs(y))>reach){assert(pixel==0x10A2);continue;}
                    if(pixel!=slick.bright)continue;
                    const double along=x*east-y*north,off=x*north+y*east;most=std::max(most,along);least=std::min(least,along);(off<0?left:right)+=std::fabs(off);
                }
                assert(most>4.9*scale && most<=6*scale+1 && least<-3.5*scale && least>=-4.5*scale-1 && std::fabs(left-right)<=0.15*(left+right));
            }
        }
        // At the room's edges, as the end of a whole way may be, nothing is drawn outside it.
        for(const auto what:{End::Dot,End::Arrow})for(const Rect tight:{Rect{100,100,300,24},Rect{100,100,300,16}}) {
            map.credited(false);map.end(what,4);assert(map.place(tight,2,stood(0.5,0.5,0.5,0.5),&maps,MapTrail::View::Following));
            const auto g=draw(map);for(int y=0;y<high;++y)for(int x=0;x<wide;++x)if(x<tight.x || x>=tight.x+tight.w || y<tight.y || y>=tight.y+tight.h)assert(g[static_cast<std::size_t>(y)*wide+x]==0xF81F);
        }
        map.end(End::Dot);map.credited(true);
        // The start's square is not under the arrow or the dot; with a way between them, or at a finished drive's flag, it is there.
        for(const Rect room:rooms)for(const int scale:{1,2,3}) {
            if(room.w<400 && scale==3)continue;
            const auto green=[&](const Glass& g) {long n=0;for(const auto pixel:g)n+=pixel==slick.success;return n;};
            assert(map.place(room,scale,stood(0.5,0.5,0.5,0.5),&maps,MapTrail::View::Following));
            map.end(End::Dot);assert(!green(draw(map)));for(unsigned w=0;w<32;++w){map.end(End::Arrow,w);assert(!green(draw(map)));}
            map.end(End::Flag);assert(green(draw(map))>0);
        }
        map.end(End::Dot);
        // The page is drawn again for a change of it, and for nothing else.
        Way way;const auto& route=stood(0.5,0.5,0.5,0.5);way.from(&route,&maps);way.room(rooms[0],3);uint32_t now=1;assert(way.moved(now));
        way.end(End::Dot);assert(!way.moved(++now));way.end(End::Dot,9);assert(!way.moved(++now));
        way.end(End::Arrow,9);assert(way.map().end()==End::Dot);     // Not until it is placed: a drawing may be half done.
        assert(way.moved(++now) && way.map().end()==End::Arrow && way.map().endWay()==9);way.end(End::Arrow,9);assert(!way.moved(++now));
        way.end(End::Arrow,10);assert(way.moved(++now));way.end(End::Flag);assert(way.moved(++now));
    }
    {   // The first mark goes by while another page is open: nothing was said of it, so the next one seen has its words.
        at(16);List list;list.add(0.5003,0.5003,{90});Way way;lookout::drives::Route route;route.clear();route.point(0.5,0.5,false);
        way.from(&route,&maps);way.cameras(&list);way.room(rooms[0],3);way.follow(true);
        const auto said=[&] {Words w;way.paint(w,slick);return w.has("PLATE READERS AS MAPPED 2026-12-20");};
        uint32_t now=1000;for(int i=0;i<5;++i){way.changed();way.moved(now+=1000);assert(way.map().marked());}      // Not painted.
        route.point(0.6,0.6,false);
        for(int i=0;i<12;++i){way.changed();way.moved(now+=1000);assert(!way.map().marked() && !said());}
        route.point(0.5,0.5,false);way.changed();way.moved(now+=1000);assert(way.map().marked() && said());
        for(int i=0;i<4;++i){way.changed();way.moved(now+=1000);assert(said());}
        for(int i=0;i<4;++i){way.changed();way.moved(now+=1000);said();}
        for(int i=0;i<9;++i){way.changed();way.moved(now+=1000);assert(!said());}                                  // And once.
    }
    {   // A drive too long to show whole, on a screen that then follows: what the marks are has the foot while it is said, and then that.
        at(16);List list;Way way;const auto& route=stood(0.1,0.1,0.5,0.5);way.from(&route,&maps);way.cameras(&list);way.room(rooms[1],2);
        const Rect part{rooms[1].x+120,rooms[1].y+40,200,200};way.clear(&part,1);
        const auto has=[&](const char* text) {Words w;way.paint(w,slick);return w.has(text);};
        const char* const mapped="PLATE READERS AS MAPPED 2026-12-20",*const tooLong="DRIVE TOO LONG TO SHOW WHOLE",*const some="SOME PLATE READERS NOT SHOWN";
        uint32_t now=1000;for(int i=0;i<12;++i){way.changed();way.moved(now+=1000);assert(way.mapped() && has(tooLong) && !has(mapped));}
        list.add(0.5003,0.5003,{90});way.changed();way.moved(now+=1000);assert(has(mapped) && !has(tooLong));
        for(int i=0;i<9;++i){way.changed();way.moved(now+=1000);has(mapped);}
        assert(!has(mapped) && has(tooLong));
        list.all_=false;way.changed();way.moved(now+=1000);assert(has(some) && !has(tooLong));
    }
    {   // The page's way with a real list behind it: a refused card is asked again when its time comes, though nothing moves.
        std::vector<Place> places;const auto p=squares::share(0.5003,0.5003);places.push_back({p.x,p.y,1,{45}});
        Card card;card.file=file(places);Kept kept(card);kept.load(card);at(16);
        Way way;const auto& route=stood(0.5,0.5,0.5,0.5);way.from(&route,&maps);way.cameras(&kept.cache);way.room(rooms[0],3);
        card.pulledAfter=0;assert(way.moved(1000) && way.mapped() && !way.map().markCount() && !kept.cache.whole());
        for(uint32_t now=1100;now<6000;now+=100)assert(!way.moved(now));
        card.pulledAfter=-1;assert(way.moved(6000) && way.map().markCount()==1 && kept.cache.whole());
        const unsigned reads=card.reads;for(uint32_t now=7000;now<60000;now+=1000){way.changed();assert(way.moved(now) && way.map().markCount()==1);}
        assert(card.reads==reads);
        kept.cache.forget();way.changed();assert(way.moved(60000) && !way.map().markCount());
    }
    {   // A second part, of police or city cameras and spots not confirmed: its head, and what ABOUT says of it.
        auto f=file({{in(2047),in(2047)}},{{in(2047,9),in(2047),2},{in(2047,8),in(2047),3},{in(2050),in(2047),2}});cam::Header h;
        const auto read=[&](const std::vector<uint8_t>& bytes) {return cam::parse(reinterpret_cast<const char*>(bytes.data()),512,bytes.size(),h);};
        assert(read(f)==cam::Read::Good && h.cells==1 && h.cameras==1 && h.otherCells==2 && h.police==2 && h.unconfirmed==1 && h.others()==3);
        assert(h.readers().end()==1024+16 && h.second().at==1536 && h.end()==2048+3*16 && h.end()==f.size() && h.readersAlone().end()==1024+16 && !h.readersAlone().others());
        f.pop_back();assert(read(f)==cam::Read::Short && !h.any);f.push_back(0);
        const auto as=[&](const char* was,const char* is) {auto g=f;const std::string head(g.begin(),g.begin()+512);const auto at=head.find(was);assert(at!=std::string::npos && std::strlen(was)==std::strlen(is));std::copy(is,is+std::strlen(is),g.begin()+static_cast<long>(at));return read(g);};
        assert(as("police=2","police=x")==cam::Read::Lacking && as("police=2","polize=2")==cam::Read::Lacking && as("other-cells=2","other-cells=9")==cam::Read::Lacking && as("police=2","police=9")==cam::Read::Short);
        assert(as("other-cells=2","other-cells=0")==cam::Read::Lacking && as("police=2","police=2")==cam::Read::Good);
        cam::Words w;Packs::Line out[8];const Packs::Line lines[]={{"MAP","(C) MADE-UP CONTRIBUTORS",""},{"PACK 1","MADE-UP TOWN","Z11-16"}};
        h.police=1547;h.unconfirmed=182;
        assert(cam::about(h,w,"",lines,2,out,8)==4 && !std::strcmp(out[1].label,"PLATE READERS") && !std::strcmp(out[2].label,"POLICE/CITY CAMERAS") && !std::strcmp(out[2].value,"1,547 MAPPED") && !std::strcmp(out[2].hint,"+ 182 SPOTS NOT CONFIRMED") && !std::strcmp(out[3].label,"PACK 1"));
        h.unconfirmed=1;cam::words(h,w);assert(!std::strcmp(w.spots,"+ 1 SPOT NOT CONFIRMED"));
        h.unconfirmed=0;assert(cam::about(h,w,"",lines,2,out,8)==4 && !out[2].hint[0]);h.police=0;assert(cam::about(h,w,"",lines,2,out,8)==3);
        assert(cam::about(h,w,"",nullptr,0,out,8)<=cam::aboutMost);
    }
    {   // Every kind from its own part and no other; none of the others unless they are wanted, and then not a block of them read.
        std::vector<Place> readers,others;
        for(uint32_t row=2040;row<2056;++row)for(uint32_t column=2030;column<2066;++column) {
            if((row+column)%3)for(uint32_t i=0;i<1+column%3;++i)readers.push_back({in(column,1000+i),in(row,1000+i)});
            if((row*column)%4)for(uint32_t i=0;i<1+row%4;++i)others.push_back({in(column,2000+i),in(row,2000+i),static_cast<uint8_t>(2+i%2),{7}});
        }
        others.push_back({in(2047,1),in(2047,1),1});readers.push_back({in(2047,1),in(2047,1),2});readers.push_back({in(2047,2),in(2047,2),3});others.push_back({in(2047,2),in(2047,2),9});   // Of the wrong part, and not known: passed by.
        Card card;card.file=file(readers,others);Kept kept(card);assert(kept.load(card)==cam::Read::Good && kept.cache.police()>100 && kept.cache.unconfirmed()>100);
        const auto count=[&](const std::vector<Place>& of,uint8_t kind,uint32_t west,uint32_t north,uint32_t east,uint32_t south) {
            std::size_t n=0;for(const auto& p:of)n+=p.kind==kind && p.x>>20>=west && p.x>>20<=east && p.y>>20>=north && p.y>>20<=south;return n;};
        std::mt19937 dice(5);
        for(int i=0;i<400;++i) {
            const uint32_t west=2028+dice()%38,north=2038+dice()%18,east=west+dice()%4,south=north+dice()%4;const bool wanted=i%3;kept.cache.others(wanted);
            const MappedCamera* c=nullptr;const std::size_t n=kept.under(in(west),in(north),in(east),in(south),&c);std::size_t got[4]{};uint8_t last=1;
            for(std::size_t k=0;k<n;++k){assert(c[k].kind>=1 && c[k].kind<=3 && (last==1 || c[k].kind!=1));last=c[k].kind;++got[c[k].kind];assert(c[k].bearings==(c[k].kind>1));}
            assert(c && got[1]==count(readers,1,west,north,east,south) && got[2]==(wanted?count(others,2,west,north,east,south):0) && got[3]==(wanted?count(others,3,west,north,east,south):0));
            assert(kept.cache.whole() && kept.cache.othersWhole() && kept.whole() && !card.open);
        }
        // The plate readers not wanted, or the spots not confirmed: none of them is given, the rest are as they were, and it is no want of anything.
        for(const bool plates:{false,true})for(const bool spots:{false,true}) {
            kept.cache.others(true);kept.cache.kinds(plates,spots);const MappedCamera* c=nullptr;const std::size_t n=kept.under(in(2044),in(2044),in(2047),in(2046),&c);std::size_t got[4]{};for(std::size_t k=0;k<n;++k)++got[c[k].kind];
            assert(got[1]==(plates?count(readers,1,2044,2044,2047,2046):0) && got[2]==count(others,2,2044,2044,2047,2046) && got[3]==(spots?count(others,3,2044,2044,2047,2046):0) && got[2]);
            assert(kept.cache.whole() && kept.cache.othersWhole() && !kept.cache.crowded());
        }
        kept.cache.kinds(true,true);
        // Wanted or not is another asking: read again only when it changes, and fewer blocks without them.
        kept.cache.forget();kept.load(card);kept.cache.others(false);const auto ask=[&] {return kept.under(in(2044),in(2044),in(2046),in(2046));};
        unsigned was=card.reads;const std::size_t alone=ask();const unsigned few=card.reads-was;was=card.reads;ask();assert(card.reads==was);
        kept.cache.others(true);assert(ask()>alone && card.reads-was>few);was=card.reads;ask();assert(card.reads==was);
        // Pulled after any number of reads: in the plate readers' part nothing is kept, and in the other they are, and it is said that some are not there.
        kept.cache.forget();kept.load(card);kept.cache.others(false);was=card.reads;ask();const unsigned first=card.reads-was;kept.cache.forget();kept.load(card);kept.cache.others(true);was=card.reads;ask();const unsigned takes=card.reads-was;
        for(long after=0;after<static_cast<long>(takes);++after){
            Kept k(card);k.load(card);card.pulledAfter=after;const bool readersIn=after>=static_cast<long>(first);
            assert(k.under(in(2044),in(2044),in(2046),in(2046))==(readersIn?alone:0) && k.cache.whole()==readersIn && !k.cache.othersWhole() && !card.open && k.whole());card.pulledAfter=-1;
        }
        {   // The second part cannot be read: the plate readers stay, wherever the map goes. It is asked for again after five seconds, ten, twenty, and that part alone.
            Kept k(card);k.load(card);cam::Header h;cam::parse(reinterpret_cast<const char*>(card.file.data()),512,card.file.size(),h);card.bad=h.second().at;
            const auto look=[&](uint32_t at,std::size_t many) {const MappedCamera* c=nullptr;const std::size_t n=k.under(in(at),in(at),in(at+2),in(at+2),&c);assert(c && n==many && k.cache.whole() && k.whole() && !card.open);for(std::size_t i=0;i<n;++i)assert(c[i].kind==1);};
            uint32_t now=1000;k.cache.due(now);look(2044,alone);assert(!k.cache.othersWhole() && k.cache.failures()==1);
            unsigned begun=card.begins,failed=1;
            for(const uint32_t wait:{5000u,10000u,20000u}) {
                assert(!k.cache.due(now+wait-1));look(2044,alone);assert(card.begins==begun && k.cache.failures()==failed);
                if(wait==10000)card.pulledAfter=0;assert(k.cache.due(now+=wait) && !k.cache.due(now));look(2044,alone);card.pulledAfter=-1;assert(card.begins==++begun && k.cache.failures()==++failed && !k.cache.othersWhole());
            }
            k.cache.others(false);const std::size_t there=k.under(in(2047),in(2047),in(2049),in(2049));assert(there>10 && k.cache.othersWhole());k.cache.others(true);   // Not wanted: nothing is owed.
            look(2047,there);assert(k.cache.failures()==failed && !k.cache.othersWhole());   // Another part while it waits: the readers alone are read.
            card.bad=UINT64_MAX;look(2047,there);assert(k.cache.due(now+=40000));const unsigned before=card.reads;
            assert(k.under(in(2047),in(2047),in(2049),in(2049))>there && k.cache.othersWhole() && k.cache.whole());const unsigned again=card.reads-before;
            Kept fresh(card);fresh.load(card);const unsigned from=card.reads;fresh.under(in(2047),in(2047),in(2049),in(2049));assert(card.reads-from>again);
            assert(!k.cache.due(now+=99999));                  // Good again: nothing is waited for.
        }
    }
    {   // By finer squares than the index's: all there is in those under the room, and nothing else, whatever corner it lies across.
        std::vector<Place> readers,others;std::mt19937 dice(29);
        for(int i=0;i<3000;++i)for(auto* of:{&readers,&others})of->push_back({in(2046)+dice()%(4*oneSquare),in(2046)+dice()%(4*oneSquare),static_cast<uint8_t>(of==&readers?1:2+i%2)});
        for(auto& p:readers)p.kind=1;
        Card card;card.file=file(readers,others);
        for(const uint8_t zoom:{uint8_t{13},uint8_t{14},uint8_t{16}}) {
            Kept kept(card,900,zoom);kept.load(card);const unsigned down=32u-zoom;
            for(int i=0;i<300;++i) {
                const uint32_t w=in(2046)+dice()%(3*oneSquare),n=in(2046)+dice()%(3*oneSquare),e=w+dice()%(oneSquare/2),s=n+dice()%(oneSquare/2);const bool wanted=i%2;kept.cache.others(wanted);
                const auto there=[&](const std::vector<Place>& of) {return static_cast<std::size_t>(std::count_if(of.begin(),of.end(),[&](const Place& p) {return p.x>>down>=w>>down && p.x>>down<=e>>down && p.y>>down>=n>>down && p.y>>down<=s>>down;}));};
                const MappedCamera* c=nullptr;const std::size_t got=kept.under(w,n,e,s,&c),want=there(readers)+(wanted?there(others):0);
                assert(c && got==want && kept.cache.whole() && kept.cache.othersWhole() && !kept.cache.crowded() && kept.whole());
            }
        }
        // More there than the room holds: said as that, and no write outside it.
        Kept few(card,20,14);few.load(card);assert(few.under(in(2047),in(2047),in(2048),in(2048))==20 && few.cache.crowded() && !few.cache.whole() && few.cache.leftOut()>20 && few.whole());
    }
    {   // The room, by the densest there is on the list it was sized by: nine squares with 866 plate readers and 598 of the other
        // kinds, four with 502 and 417. No plate reader is ever left out for another kind, however many of those there are.
        const auto dense=[&](uint32_t across,std::size_t readers,std::size_t others,std::size_t room) {
            std::vector<Place> a,b;for(std::size_t i=0;i<readers;++i)a.push_back({in(2047+static_cast<uint32_t>(i)%across,static_cast<uint32_t>(i)*100),in(2047+static_cast<uint32_t>(i)/across%across,static_cast<uint32_t>(i)*90)});
            for(std::size_t i=0;i<others;++i)b.push_back({in(2047+static_cast<uint32_t>(i)%across,static_cast<uint32_t>(i)*80),in(2047+static_cast<uint32_t>(i)/across%across,static_cast<uint32_t>(i)*70),static_cast<uint8_t>(i%4?2:3)});
            Card card;card.file=file(a,b);Kept kept(card,room);kept.load(card);const MappedCamera* c=nullptr;
            const std::size_t n=kept.under(in(2047),in(2047),in(2046+across),in(2046+across),&c),want=std::min(readers,room);
            for(std::size_t i=0;i<n;++i)assert((c[i].kind==1)==(i<want));
            assert(n==std::min(room,readers+others) && kept.cache.whole()==(readers<=room) && kept.cache.othersWhole()==(readers+others<=room) && kept.whole());
            assert(kept.cache.leftOut()==readers-want && kept.cache.othersLeftOut()==others-(n-want));
        };
        dense(3,866,598,1024);dense(2,502,417,1024);dense(3,866,598,2048);dense(3,866,5000,1024);dense(3,1024,300,1024);dense(3,1100,300,1024);
    }
    {   // A list with two parts written over at random: every read inside the file, no write outside the rooms, no kind that is none.
        std::vector<Place> a,b;for(uint32_t row=2045;row<2051;++row)for(uint32_t column=2030;column<2066;++column)for(uint32_t i=0;i<1+(row*column)%7;++i){a.push_back({in(column,i*9000),in(row,i*9000),1,{uint8_t(i*20)}});b.push_back({in(column,i*8000),in(row,i*7000),static_cast<uint8_t>(2+i%2)});}
        const auto good=file(a,b);std::mt19937 dice(17);Card card;unsigned refused=0;std::size_t shown=0;
        for(int turn=0;turn<4000;++turn) {
            card.file=good;const std::size_t from=turn%4?512:0;
            for(unsigned n=1+dice()%(turn%5?12:1500);n;--n)card.file[from+dice()%(turn%4?good.size()-512:512)]=turn%3?static_cast<uint8_t>(dice()):dice()%2?0xFF:0;
            if(turn%7==0)card.file.resize(dice()%good.size());
            Kept kept(card,turn%2?2048:100);if(kept.load(card)!=cam::Read::Good){++refused;continue;}
            for(int ask=0;ask<4;++ask) {
                const uint32_t x=2028+dice()%40,y=2044+dice()%8;const MappedCamera* c=nullptr;const std::size_t n=kept.under(in(x),in(y),in(x+dice()%6),in(y+dice()%5),&c);
                assert(n<=kept.room && c && kept.whole() && !card.open);for(std::size_t i=0;i<n;++i)assert(c[i].kind>=1 && c[i].kind<=3 && c[i].bearings<=5);
                shown+=n;
            }
        }
        assert(refused>100 && shown>10000);
    }
    {   // Each kind's own shape, in one colour: no two of them alike, at every scale and from zoom 13 up, whole whatever the strips.
        for(const Rect room:rooms)for(const int scale:{1,2,3})for(const int zoom:{13,14,16}) {
            if(room.w<400 && scale==3)continue;
            at(zoom);const double off=40*each16*(1<<(16-zoom));const auto& route=stood(0.5,0.5,0.5,0.5);Glass shape[4];int reach=0;
            const auto cut=[&](const Glass& g) {
                const auto m=map.mark(0);reach=4*scale+4;Glass one;
                for(int y=-reach;y<=reach;++y)for(int x=-reach;x<=reach;++x)one.push_back(g[static_cast<std::size_t>(m.y+y)*wide+static_cast<std::size_t>(m.x+x)]);
                return one;
            };
            for(uint8_t kind=1;kind<=4;++kind) {               // 4: a police or city camera on a plate reader's pole.
                List list;map.cameras(&list);
                if(kind==1)list.add(0.5+off,0.5+off);else if(kind<4)list.other(kind,0.5+off,0.5+off);
                else {list.add(0.5+off,0.5+off);list.other(2,0.5+off,0.5+off);}
                assert(map.place(room,scale,route,&maps) && map.markCount()==1 && map.marked() && list.wanted==(kind>1) && map.markKind(0)==(kind==4?1:kind) && map.markWithPolice(0)==(kind==4));
                assert(map.kindsMarked()==(kind==4?6:1<<kind));
                const auto g=draw(map);assert(g==draw(map,32) && g==draw(map,7));shape[kind-1]=cut(g);
            }
            for(int a=0;a<4;++a)for(int b=0;b<a;++b){int off_=0;for(std::size_t i=0;i<shape[a].size();++i)off_+=(shape[a][i]==slick.bright)!=(shape[b][i]==slick.bright);assert(off_>=(scale==1?5:12));}
            // The diamond is hollow and the triangle solid, wide at the top and a point at the foot; the shared pole's diamond has its middle filled.
            const int side=2*reach+1;const auto of=[&](int kind,int x,int y) {return shape[kind][static_cast<std::size_t>(y+reach)*static_cast<std::size_t>(side)+static_cast<std::size_t>(x+reach)];};
            const int half=zoom>=14?2*scale+1:scale+2;
            assert(of(0,0,0)==slick.background && of(1,0,0)==slick.bright && of(3,0,0)==slick.bright && of(1,half/2+1,-half)==slick.bright && of(1,half/2+1,half)!=slick.bright && of(1,0,half)==slick.bright);
        }
    }
    {   // Which mark stands where kinds meet; the plate readers have the marks there are first; and further out than zoom 13 no other kind.
        at(16);const Rect room=rooms[0];const auto& route=stood(0.5,0.5,0.5,0.5);List list;map.cameras(&list);
        list.other(3,0.5+60*each16,0.5);list.other(2,0.5+60*each16,0.5+2*each16);list.other(3,0.5-60*each16,0.5);list.add(0.5-60*each16,0.5,{90});list.other(3,0.5,0.5+90*each16);
        assert(map.place(room,3,route,&maps) && map.markCount()==3 && map.markKind(0)==1 && map.markKind(1)==2 && map.markKind(2)==3 && !map.markWithPolice(0) && map.kindsMarked()==14);
        // 110 m apart they are one mark at zoom 13, the reader's with its middle filled, and a spot there has none; from zoom 16 each has its own. The guide says so.
        for(const int zoom:{13,16})for(const uint8_t kind:{uint8_t{2},uint8_t{3}}) {
            at(zoom);list.all.clear();list.add(0.5002,0.5002);list.other(kind,0.5002,0.5002+110*360/40075016.7);
            assert(map.place(room,2,route,&maps) && map.markCount()==(zoom==13?1u:2u) && map.markWithPolice(0)==(zoom==13 && kind==2));
        }
        at(16);
        list.all.clear();for(int y=0;y<26;++y)for(int x=0;x<20;++x){list.other(2,0.5+(y-13)*16*each16,0.5+(x-24)*16*each16);list.add(0.5+(y-13)*16*each16,0.5+(x+2)*16*each16);}
        assert(map.place(room,1,route,&maps) && map.markCount()==MapTrail::mostMarks);std::size_t readers=0;for(std::size_t i=0;i<map.markCount();++i)readers+=map.markKind(i)==1;
        assert(readers==512 && map.marksOver()==528);
        for(const int zoom:{12,13}) {
            at(zoom);list.all.clear();list.add(0.52,0.5);list.other(2,0.5,0.52);list.other(3,0.48,0.5);
            assert(map.place(room,3,route,&maps) && list.wanted==(zoom==13) && map.markCount()==(zoom==13?3u:1u));
        }
    }
    {   // What is said at the foot is true of what is marked, whole at every size: one kind, two, a spot nobody has confirmed, too far out, some left out.
        for(const Rect room:rooms)for(const int scale:{1,2,3}) {
            const auto& route=stood(0.5,0.5,0.5,0.5);List list;map.cameras(&list);
            const auto says=[&](bool credited) {map.credited(credited);assert(map.place(room,scale,route,&maps));Words w;map.paint(w,slick);assert(!w.cut);std::string note;for(const auto& one:w.said)if(one.find("MAPPED")!=std::string::npos || one.find("SHOWN")!=std::string::npos || one.find("CONFIRMED")!=std::string::npos){assert(note.empty());note=one;}assert(note.size()<=41);return note;};   // 41 letters are what the handheld has between its buttons on its side.
            const auto have=[&](bool reader,bool police,bool spot) {list.all.clear();list.policeThere=list.spotsThere=0;if(reader)list.add(0.5002,0.5002);if(police)list.other(2,0.5002,0.4998);if(spot)list.other(3,0.4999,0.5003);};
            at(16);
            have(true,false,false);assert(says(true)=="PLATE READERS AS MAPPED 2026-12-20" && says(false).empty());
            have(false,true,false);assert(says(true)=="POLICE/CITY CAMERAS AS MAPPED 2026-12-20" && says(false).empty());
            have(true,true,false);assert(says(true)=="READERS, POLICE/CITY MAPPED 2026-12-20");
            have(false,false,true);assert(says(true)=="? A CAMERA BOUGHT, NOT CONFIRMED" && says(false).empty());
            have(true,false,true);assert(says(true)=="CAMERAS MAPPED 2026-12-20, ? UNCONFIRMED");have(true,true,true);assert(says(true)=="CAMERAS MAPPED 2026-12-20, ? UNCONFIRMED");
            list.othersAll=false;assert(says(false)=="SOME POLICE/CITY CAMERAS NOT SHOWN");list.all_=false;assert(says(false)=="SOME CAMERAS NOT SHOWN");list.othersAll=true;assert(says(false)=="SOME PLATE READERS NOT SHOWN");
            list.all_=true;list.othersAll=false;have(true,false,true);assert(says(false)=="SOME UNCONFIRMED SPOTS NOT SHOWN");list.othersAll=true;
            at(12);have(true,true,true);assert(says(true)=="PLATE READERS AS MAPPED 2026-12-20" && says(false)=="POLICE/CITY CAMERAS NOT SHOWN SO FAR OUT");have(true,false,true);assert(says(false)=="UNCONFIRMED SPOTS NOT SHOWN THIS FAR OUT");
            at(11);assert(says(false)=="CAMERAS NOT SHOWN THIS FAR OUT");have(true,false,false);assert(says(false)=="PLATE READERS NOT SHOWN THIS FAR OUT");
        }
        map.credited(true);
    }
    {   // Another kind's first mark, long after the first of the plate readers was said: it is said again, once.
        at(16);List list;list.add(0.5003,0.5003);list.policeThere=1;Way way;const auto& start=stood(0.5,0.5,0.5,0.5);way.from(&start,&maps);way.cameras(&list);way.room(rooms[0],3);
        const auto said=[&](const char* what) {Words w;way.paint(w,slick);return w.has(what);};constexpr const char* one="PLATE READERS AS MAPPED 2026-12-20";constexpr const char* both="READERS, POLICE/CITY MAPPED 2026-12-20";
        uint32_t now=1000;for(int i=0;i<4;++i){way.changed();way.moved(now+=1000);assert(said(one));}
        for(int i=0;i<20;++i){way.changed();way.moved(now+=1000);said(one);}assert(!said(one));
        list.other(2,0.5003,0.4997);way.changed();way.moved(now+=1000);assert(said(both));
        for(int i=0;i<20;++i){way.changed();way.moved(now+=1000);said(both);}assert(!said(both) && !said(one));
        list.all.pop_back();for(int i=0;i<9;++i){way.changed();way.moved(now+=1000);assert(!said(one));}
    }
    std::printf("manager cameras: the card's list and its index by halving, squares kept while they are wanted, a card pulled, a list written over, and the marks: one a pole, its ways from zoom 14, none under 12, police or city cameras and spots not confirmed in shapes of their own from 13 and never in a plate reader's place, clipped, and nothing drawn otherwise without them\n");
}
