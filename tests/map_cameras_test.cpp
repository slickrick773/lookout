// Plate readers as mapped where the card is another task's (src/map_cameras.h): what the page gets against the
// list itself, what stays while the next part is read, a card that refuses or is changed at any moment, and two
// threads. Made-up places, all within a degree of nought.
#include "arduino_names.h"
#include "map_cameras.h"
#include "skateboard/presentation.h"
#include "manager_way.h"
#include "skateboard/slick.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>
using namespace skateboard;
using namespace lookout::manager;
namespace {
struct Place {uint32_t x,y;};
void put(std::vector<uint8_t>& to,uint32_t n) {for(int i=0;i<4;++i)to.push_back(static_cast<uint8_t>(n>>8*i));}
std::vector<uint8_t> file(std::vector<Place> places,const char* date="2026-12-20") {
    const auto key=[](const Place& p) {return (p.y>>20)<<12|p.x>>20;};
    std::sort(places.begin(),places.end(),[&](const Place& a,const Place& b) {return std::make_tuple(key(a),a.y,a.x)<std::make_tuple(key(b),b.y,b.x);});
    std::map<uint32_t,std::pair<uint32_t,uint32_t>> cells;
    for(uint32_t i=0;i<places.size();++i)++cells.try_emplace(key(places[i]),i,0).first->second.second;
    std::string head=std::string("lookout-cameras=1\nsource-date=")+date+"\narea=MADE-UP COUNTY\ncredit=(C) MADE-UP CONTRIBUTORS\ncells="+std::to_string(cells.size())+"\ncameras="+std::to_string(places.size())+"\n";
    head.resize(512,'\n');std::vector<uint8_t> all(head.begin(),head.end());
    for(const auto& c:cells){put(all,c.first);put(all,c.second.first);put(all,c.second.second);}
    while(all.size()%512)all.push_back(0);
    for(const auto& p:places){put(all,p.x);put(all,p.y);for(const int b:{1,1,45,255,255,255,255,0})all.push_back(static_cast<uint8_t>(b));}
    return all;
}
cameras::Header headed(const std::vector<uint8_t>& f) {cameras::Header h;assert(cameras::parse(reinterpret_cast<const char*>(f.data()),512,f.size(),h)==cameras::Read::Good);return h;}
struct Card {
    std::vector<uint8_t> file;std::atomic<bool> pulled{false};unsigned begins=0,reads=0;int open=0;uint64_t bad=UINT64_MAX;
    bool begin() {++begins;if(pulled)return false;++open;return true;}
    void end() {--open;}
    bool read(uint64_t at,void* into,std::size_t bytes) {
        if(pulled || at>=bad)return false;
        assert(open==1 && at+bytes<=file.size());++reads;std::memcpy(into,file.data()+at,bytes);return true;
    }
};
struct Lock {std::mutex m;void enter() {m.lock();} void leave() {m.unlock();}};
using Relay=CameraRelay<Lock,Card>;
struct Board {
    static constexpr std::size_t edge=8;
    std::size_t room;std::vector<MappedCamera> memory;std::vector<uint8_t> block=std::vector<uint8_t>(512+2*edge,0xA5);Relay relay;
    explicit Board(Card& card,std::size_t most=1024):room(most),memory(2*most+2*edge),relay(card,memory.data()+edge,most,block.data()+edge) {for(auto& c:memory)c.bearings=77;}
    ~Board() {for(std::size_t i=0;i<edge;++i)assert(memory[i].bearings==77 && memory[edge+2*room+i].bearings==77 && block[i]==0xA5 && block[512+edge+i]==0xA5);}
};
std::mt19937 dice(11);
uint32_t roll(uint32_t below) {return dice()%below;}
using Spots=std::multiset<std::pair<uint32_t,uint32_t>>;
Spots within(const MappedCamera* c,std::size_t n,squares::Share a,squares::Share b) {
    Spots s;for(std::size_t i=0;i<n;++i)if(c[i].at.x>=a.x && c[i].at.x<=b.x && c[i].at.y>=a.y && c[i].at.y<=b.y)s.insert({c[i].at.x,c[i].at.y});return s;
}
Spots within(const std::vector<Place>& all,squares::Share a,squares::Share b) {
    Spots s;for(const auto& p:all)if(p.x>=a.x && p.x<=b.x && p.y>=a.y && p.y<=b.y)s.insert({p.x,p.y});return s;
}
constexpr uint32_t one=1u<<20,middle=2048u*one;            // A zoom 12 square, and the map's middle.
std::vector<Place> scattered(int count,uint32_t across=8*one) {
    std::vector<Place> p;for(int i=0;i<count;++i)p.push_back({middle-across/2+roll(across),middle-across/2+roll(across)});return p;
}
struct Plain final : Squares {
    std::vector<uint16_t> square_=std::vector<uint16_t>(squares::pixels,0x10A2);
    uint32_t zooms() const override {return 1u<<16;}
    const char* credit() const override {return "(C) MADE-UP CONTRIBUTORS";}
    void view() override {}
    const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return square_.data();}
};
struct Words final : Painter {
    std::vector<std::string> said;
    void fill(Rect,uint16_t) override {}
    void pixels(int,int,const uint16_t*,int) override {}
    void text(Rect,const char* label,uint16_t,int=1) override {if(label)said.push_back(label);}
    bool has(const char* text) const {for(const auto& s:said)if(s==text)return true;return false;}
};
// A page's loop and a card's task, each at its own pace: every part said to be there is the list's own, and none is of another card.
void threads(int turns) {
    std::vector<std::vector<Place>> lists;std::vector<Card> cards(3);
    for(int i=0;i<3;++i){lists.push_back(scattered(900));cards[i].file=file(lists[i]);}
    struct Changing {
        std::vector<Card>* all;std::atomic<int> in{0};int began=0;
        bool begin() {began=in;return (*all)[began].begin();}
        void end() {(*all)[began].end();}
        bool read(uint64_t at,void* into,std::size_t bytes) {return (*all)[began].read(at,into,bytes);}
    } card{&cards};
    std::vector<MappedCamera> memory(2*1024);std::vector<uint8_t> block(512);
    CameraRelay<Lock,Changing> relay(card,memory.data(),1024,block.data());
    std::atomic<bool> stop{false};std::atomic<uint32_t> now{1};std::atomic<int> told{0};long parts=0,right=0;
    std::thread reader([&] {while(!stop)if(!(told==card.in+1 && relay.serve(now)))std::this_thread::yield();});   // Only the card the loop was told of, as on the board.
    squares::Share a{middle,middle};int in=0;relay.card(headed(cards[0].file));told=1;
    for(int i=0;i<turns || right<turns/20;++i) {
        now+=20;relay.due(now);
        if(roll(200)==0){told=0;std::this_thread::yield();in=(in+1)%3;relay.card(headed(cards[in].file));card.in=in;told=in+1;}
        if(roll(6)==0)a={middle+roll(4*one)-2*one,middle+roll(4*one)-2*one};
        else a={a.x+roll(one/8)-one/16,a.y+roll(one/8)-one/16};
        const squares::Share b{a.x+2*one-1,a.y+one};std::size_t n=0;const auto* c=relay.under(a,b,n);++parts;
        std::set<std::pair<uint32_t,uint32_t>> known;
        if(c && relay.whole() && within(lists[in],a,b)==within(c,n,a,b))++right;
        for(std::size_t k=0;c && k<n;k+=17) {              // Whatever is there is this card's, or it was changed while being read and is not kept.
            bool of=false;for(const auto& p:lists[in])of=of || (p.x==c[k].at.x && p.y==c[k].at.y);
            assert(of || told!=in+1);
        }
        if(i%8==0)std::this_thread::yield();
    }
    stop=true;reader.join();
    std::printf("  two threads: %ld askings, %ld of them with all of it there\n",parts,right);
}
}
int main(int argc,char** argv) {
    static_assert(sizeof(MappedCamera)==16);
    if(argc>1){threads(std::atoi(argv[1]));return 0;}      // The threads alone: for a run under the thread sanitizer.
    {   // Everywhere it goes: once served, all the list has there and nothing else; nothing is read twice for a part that is there.
        const auto places=scattered(3000);Card card;card.file=file(places);Board b(card);b.relay.card(headed(card.file));
        squares::Share a{middle,middle};uint32_t now=100;unsigned served=0;
        for(int i=0;i<4000;++i) {
            now+=100;a={a.x+roll(one/2)-one/4,a.y+roll(one/2)-one/4};
            if(roll(100)==0)a={middle+roll(6*one)-3*one,middle+roll(6*one)-3*one};
            const squares::Share c{a.x+2*one-one/8,a.y+one+one/4};std::size_t n=0;
            b.relay.due(now);b.relay.under(a,c,n);
            if(b.relay.serve(now)){++served;assert(b.relay.due(now));}
            assert(!b.relay.serve(now) && !b.relay.due(now));
            const auto* got=b.relay.under(a,c,n);assert(got && n<=1024 && b.relay.whole() && within(got,n,a,c)==within(places,a,c));
        }
        assert(served==card.begins && served>100 && served<3000 && !card.open);
    }
    {   // No list: nothing asked, nothing said. A list, and nobody asking: nothing read.
        Card card;card.file=file(scattered(10));Board b(card);std::size_t n=5;
        assert(!b.relay.any() && !b.relay.under({middle,middle},{middle+one,middle+one},n) && !n && !b.relay.serve(1) && !b.relay.due(9000) && !card.begins);
        b.relay.card(headed(card.file));assert(b.relay.any() && !std::strcmp(b.relay.date(),"2026-12-20") && !b.relay.serve(1) && !card.begins);
        b.relay.under({middle,middle},{middle+one,middle+one},n);b.relay.card({});assert(!b.relay.any() && !b.relay.serve(1) && !card.begins);
        b.relay.card(headed(card.file));assert(!b.relay.serve(1) && !b.relay.under({5,5},{4,4},n) && !b.relay.serve(1));   // Asked again only by the page.
    }
    {   // While the next part is read the last one's stay. Two seconds without it, and it is said once that some are not there.
        const auto places=scattered(600);Card card;card.file=file(places);Board b(card);b.relay.card(headed(card.file));std::size_t n=0;
        const squares::Share a{middle,middle},c{middle+one-1,middle+one-1},a2{middle+one,middle},c2{middle+2*one-1,middle+one-1};
        b.relay.due(1000);assert(!b.relay.under(a,c,n) && b.relay.whole());   // Not there yet: no word of it.
        assert(b.relay.serve(1000) && b.relay.due(1100));const auto* first=b.relay.under(a,c,n);const auto was=within(first,n,a,c);assert(first && was==within(places,a,c));
        assert(b.relay.under(a2,c2,n)==first && within(first,n,a,c)==was && b.relay.whole());
        for(uint32_t t=1200;t<3100;t+=100)assert(!b.relay.due(t) && b.relay.under(a2,c2,n)==first && b.relay.whole());
        assert(b.relay.due(3100) && b.relay.under(a2,c2,n)==first && !b.relay.whole() && !b.relay.due(3200) && !b.relay.whole());
        // Back where it was: all there, and nothing more to say.
        b.relay.under(a,c,n);assert(b.relay.whole());b.relay.due(3300);b.relay.under(a2,c2,n);assert(b.relay.whole());
        assert(b.relay.serve(3400) && b.relay.due(3400));const auto* next=b.relay.under(a2,c2,n);assert(next!=first && b.relay.whole() && within(next,n,a2,c2)==within(places,a2,c2));
        // One not taken yet is not written over: the card's task waits.
        b.relay.under(a,c,n);assert(b.relay.serve(3500) && !b.relay.serve(3500));
        assert(b.relay.under(a2,c2,n) && within(places,a2,c2).size());
        const auto* still=b.relay.under(a,c,n);assert(!within(still,n,a,c).empty());   // On a line of its own: under() sets n, and a call's own values may be read last first.
    }
    {   // A card that refuses: what is there stays, it is said, and it is asked again after five seconds, then ten. Then a new card.
        const auto places=scattered(600);Card card;card.file=file(places);Board b(card);b.relay.card(headed(card.file));std::size_t n=0;
        const squares::Share a{middle,middle},c{middle+one-1,middle+one-1},a2{middle+one,middle},c2{middle+2*one-1,middle+one-1};
        b.relay.under(a,c,n);b.relay.serve(1000);const auto* first=b.relay.under(a,c,n);const std::size_t many=n;assert(first && many);
        card.pulled=true;b.relay.under(a2,c2,n);assert(b.relay.serve(1000) && b.relay.due(1000) && b.relay.under(a2,c2,n)==first && n==many && !b.relay.whole());
        for(uint32_t t=1100;t<6000;t+=100)assert(!b.relay.serve(t) && !b.relay.due(t));
        const unsigned before=card.begins;assert(b.relay.serve(6000) && card.begins==before+1 && !b.relay.due(6000) && !b.relay.whole());
        card.pulled=false;assert(!b.relay.serve(15900) && b.relay.serve(16000) && b.relay.due(16000) && b.relay.under(a2,c2,n)!=first && b.relay.whole() && b.relay.counts().failures==2);
        // Another card while a part is being handed over: the old one's never shows.
        b.relay.under(a,c,n);assert(b.relay.serve(17000));Card other;const auto more=scattered(500);card.file=file(more,"2026-12-28");b.relay.card(headed(card.file));
        assert(!b.relay.due(17000) && !b.relay.under(a,c,n) && !n && !std::strcmp(b.relay.date(),"2026-12-28"));
        assert(b.relay.serve(17100) && b.relay.due(17100));const auto* got=b.relay.under(a,c,n);assert(within(got,n,a,c)==within(more,a,c));
    }
    {   // More than there is room for: as many as fit, and it is said.
        Card card;card.file=file(scattered(3000,one));Board b(card,100);b.relay.card(headed(card.file));std::size_t n=0;
        b.relay.under({middle-one/2,middle-one/2},{middle+one/2,middle+one/2},n);b.relay.serve(1);b.relay.under({middle-one/2,middle-one/2},{middle+one/2,middle+one/2},n);
        assert(n==100 && !b.relay.whole() && b.relay.crowded() && b.relay.counts().leftOut==2900);
        // Late or refused is not that.
        Card good;good.file=file(scattered(50,one));Board c(good,100);c.relay.card(headed(good.file));good.pulled=true;c.relay.due(1);c.relay.under({middle,middle},{middle,middle},n);
        assert(!c.relay.crowded() && c.relay.serve(1) && c.relay.due(1) && !c.relay.under({middle,middle},{middle,middle},n) && !c.relay.whole() && !c.relay.crowded());
        c.relay.due(3000);assert(!c.relay.whole() && !c.relay.crowded());
    }
    {   // Cut short, and then a smaller part in it: read by itself, and all there.
        std::vector<Place> places;for(uint32_t y=0;y<3;++y)for(uint32_t x=0;x<3;++x)for(int i=0;i<150;++i)places.push_back({middle+x*one+roll(one),middle+y*one+roll(one)});
        for(uint32_t y=0;y<3;++y)for(uint32_t x=0;x<3;++x) {
            Card card;card.file=file(places);Board b(card);b.relay.card(headed(card.file));std::size_t n=0;uint32_t now=1;
            const auto ask=[&](squares::Share from,squares::Share to) {b.relay.due(++now);b.relay.under(from,to,n);b.relay.serve(now);b.relay.due(now);return b.relay.under(from,to,n);};
            ask({middle,middle},{middle+3*one-1,middle+3*one-1});assert(n==1024 && !b.relay.whole());
            const unsigned begun=card.begins;ask({middle,middle},{middle+3*one-1,middle+3*one-1});assert(card.begins==begun);   // The same again is not read again.
            const squares::Share from{middle+x*one,middle+y*one},to{from.x+one-1,from.y+one-1};const auto* got=ask(from,to);
            assert(got && b.relay.whole() && within(got,n,from,to)==within(places,from,to));
        }
    }
    {   // A part asked for and left before it was read, refused or not: its answer does not take away what is there.
        for(const bool refused:{false,true}) {
            const auto places=scattered(600);Card card;card.file=file(places);Board b(card);b.relay.card(headed(card.file));std::size_t n=0;
            const squares::Share a{middle,middle},c{middle+one-1,middle+one-1},a2{middle+one,middle},c2{middle+2*one-1,middle+one-1};
            b.relay.under(a,c,n);b.relay.serve(1000);const auto* first=b.relay.under(a,c,n);const auto was=within(first,n,a,c);assert(!was.empty());
            b.relay.under(a2,c2,n);if(refused){card.pulled=true;assert(b.relay.serve(1000));card.pulled=false;}
            for(uint32_t t=1100;t<30000;t+=100){b.relay.due(t);const auto* got=b.relay.under(a,c,n);assert(b.relay.whole() && within(got,n,a,c)==was);b.relay.serve(t);}
        }
    }
    {   // A list with a second part: asked for with the other kinds or without; what is there with them does for a page that wants none.
        const auto places=scattered(200,one);Card card;card.file=file(places);
        std::string head(card.file.begin(),card.file.begin()+512);head.resize(head.find_last_not_of('\n')+2);head+="other-cells=1\npolice=1\nunconfirmed=1\n";head.resize(512,'\n');std::copy(head.begin(),head.end(),card.file.begin());
        while(card.file.size()%512)card.file.push_back(0);
        const uint32_t key=(middle>>20)<<12|middle>>20;put(card.file,key);put(card.file,0);put(card.file,2);while(card.file.size()%512)card.file.push_back(0);
        for(const int kind:{2,3}){put(card.file,middle+50);put(card.file,middle+60+static_cast<uint32_t>(kind));for(const int b:{kind,0,255,255,255,255,255,0})card.file.push_back(static_cast<uint8_t>(b));}
        Board b(card);b.relay.card(headed(card.file));std::size_t n=0;assert(b.relay.police()==1 && b.relay.unconfirmed()==1);
        const squares::Share a{middle,middle},c{middle+one-1,middle+one-1};
        const auto kinds=[&](const MappedCamera* got) {int k[4]{};for(std::size_t i=0;i<n;++i)++k[got[i].kind];return k[2]*10+k[3];};
        b.relay.others(false);b.relay.under(a,c,n);assert(b.relay.serve(1));const auto* got=b.relay.under(a,c,n);assert(got && n==within(places,a,c).size() && !kinds(got) && b.relay.whole());
        b.relay.others(true);b.relay.under(a,c,n);assert(b.relay.serve(2));got=b.relay.under(a,c,n);assert(kinds(got)==11 && b.relay.whole() && b.relay.othersWhole());
        const unsigned begun=card.begins;b.relay.others(false);b.relay.under(a,c,n);assert(!b.relay.serve(3) && card.begins==begun && b.relay.whole());
        {   // The second part cannot be read: the plate readers are there all the same, and it is asked for again after five seconds, and then ten.
            Card worn;worn.file=card.file;const auto head2=headed(card.file);worn.bad=head2.second().at;Board w(worn);w.relay.card(head2);w.relay.others(true);const std::size_t all=within(places,a,c).size();
            const auto there=[&](bool others) {const auto* some=w.relay.under(a,c,n);assert(some && n==all+(others?2:0) && w.relay.whole() && w.relay.othersWhole()==others && !w.relay.crowded());};
            w.relay.under(a,c,n);assert(w.relay.serve(1000) && w.relay.due(1000));there(false);
            for(uint32_t t=1100;t<6000;t+=100){assert(!w.relay.serve(t) && !w.relay.due(t));there(false);}
            assert(w.relay.serve(6000) && w.relay.due(6000) && w.relay.counts().failures==2);there(false);
            worn.bad=UINT64_MAX;assert(!w.relay.serve(15900) && w.relay.serve(16000) && w.relay.due(16000));there(true);assert(!w.relay.serve(99000));
        }
        // One that wants plate readers alone is given the head without the rest, and never reads past the first part.
        Board d(card);d.relay.card(headed(card.file).readersAlone());d.relay.under(a,c,n);const unsigned reads=card.reads;assert(d.relay.serve(1));got=d.relay.under(a,c,n);assert(got && !kinds(got) && card.reads-reads<=2+200*16/512+1);
    }
    {   // On the page: the marks come though nothing moves, no line of words before them, and a map taken away takes them with it.
        const auto at=squares::share(0.5003,0.5003);Card card;card.file=file({{at.x,at.y}});Board b(card);b.relay.card(headed(card.file));
        Plain maps;auto way=std::make_unique<Way>();lookout::drives::Route route;route.clear();route.point(0.5,0.5,false);
        way->from(&route,&maps);way->cameras(&b.relay);way->room({0,34,480,286},2);way->follow(true);
        const auto says=[&](const char* text) {Words w;way->paint(w,slick);return w.has(text);};
        assert(way->moved(100) && way->mapped() && !way->map().markCount() && !says("SOME PLATE READERS NOT SHOWN") && !way->moved(200));
        assert(b.relay.serve(300) && way->moved(300) && way->map().markCount()==1 && says("PLATE READERS AS MAPPED 2026-12-20") && !way->moved(400));
        way->cameras(nullptr);way->from(&route,nullptr);assert(way->moved(500) && !way->mapped() && !way->map().noted());
        way->cameras(&b.relay);way->from(&route,&maps);assert(way->moved(600) && way->map().markCount()==1);
        b.relay.card({});way->changed();assert(way->moved(700) && way->mapped() && !way->map().markCount());
    }
    threads(20000);
    std::printf("map cameras: a part at a time from the card's own task, the last one's marks until it is there, a card refused or changed\n");
}
