// Map packs on the manager's card: a manifest read, which pack has a square and holds a place, the lines for
// the pages, and the map's drawing told that no pack holds where it is. Made-up packs within a degree of
// nought; the first manifest is the one tools/map_pack.py writes for the same pack (tests/map_pack_test.py).
#include "skateboard/presentation.h"
#include "skateboard/slick.h"
#include "manager_packs.h"
#include "manager_way.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
using namespace lookout::manager;
namespace {
const char* town="lookout-map-pack=1\nname=MADE-UP TOWN\nsouth=0.4900000\nwest=0.4900000\nnorth=0.5100000\neast=0.5100000\n"
                 "zooms=12-14\nsquares=6\nbytes=786432\nsource-date=2026-12-20\nstyle=LOOKOUT DARK 1\ncredit=(C) A MADE-UP MAP, NOT A PLACE\n";
const char* coast="lookout-map-pack=1\r\nname=Made-up Coast\r\nsouth=-0.31\r\nwest=-0.42\r\nnorth=-0.22\r\neast=-0.30\r\n"
                  "zooms=11-15\r\nsquares=1700\r\nbytes=1350000000\r\nsource-date=2026-11-02\r\nstyle=another\r\ncredit=(c) Somebody Else's made-up map\r\n";
packs::Read read(const std::string& text,packs::Pack& pack) {return packs::parse(text.data(),text.size(),pack);}
std::string with(std::string text,const std::string& from,const std::string& to) {
    const auto at=text.find(from);assert(at!=std::string::npos);
    return text.replace(at,from.size(),to);
}
// Every square a pack says it has, one colour for each pack; what was asked of the card is counted.
struct Card {
    const Packs* packs=nullptr;uint32_t opened=0,uncovered=0;int gone=-1;      // gone: a pack whose files are not there after all.
    bool read(uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {
        bool covered=false;
        for(int i=packs->next(zoom,column,row);i>=0;i=packs->next(zoom,column,row,i)) {
            covered=true;++opened;
            if(i==gone)continue;
            for(std::size_t p=0;p<squares::pixels;++p)into[p]=static_cast<uint16_t>(0x1000+i);
            return true;
        }
        if(!covered)++uncovered;
        return false;
    }
};
struct Words final : skateboard::Painter {
    char said[4][64]{};int count=0;
    void fill(skateboard::Rect,uint16_t) override {}
    void text(skateboard::Rect,const char* label,uint16_t,int=1) override {if(label && label[0] && count<4)std::snprintf(said[count++],sizeof said[0],"%s",label);}
    bool has(const char* words) const {for(int i=0;i<count;++i)if(!std::strcmp(said[i],words))return true;return false;}
};
lookout::drives::Route at(double north,double east) {
    lookout::drives::Route route{};
    route.any=true;route.last={static_cast<int32_t>(std::lround(north*1e6)),static_cast<int32_t>(std::lround(east*1e6)),false};
    return route;
}
}

int main() {
    // The manifest the tool writes: every word and number of it, and its bounds as the squares the tool counts.
    packs::Pack pack;
    assert(read(town,pack)==packs::Read::Good);
    assert(!std::strcmp(pack.name,"MADE-UP TOWN") && !std::strcmp(pack.credit,"(C) A MADE-UP MAP, NOT A PLACE") && !std::strcmp(pack.date,"2026-12-20"));
    assert(!std::strcmp(pack.style,"LOOKOUT DARK 1") && pack.squares==6 && pack.bytes==786432 && pack.zooms==(1u<<12|1u<<13|1u<<14));
    assert(pack.west==131428 && pack.north==130700 && pack.east==131443 && pack.south==130715);
    assert(pack.has(12,2053,2042) && !pack.has(12,2054,2042) && !pack.has(12,2053,2041));
    assert(pack.has(14,8214,8168) && pack.has(14,8215,8169) && !pack.has(14,8213,8168) && !pack.has(14,8216,8169) && !pack.has(14,8214,8170));
    assert(!pack.has(11,1026,1021) && !pack.has(15,16428,16337) && !pack.has(19,0,0));       // Zooms it does not have.
    assert(pack.holds(squares::share(0.5,0.5)) && pack.holds(squares::share(0.4901,0.5099)));
    assert(!pack.holds(squares::share(0.52,0.5)) && !pack.holds(squares::share(0.5,0.48)) && !pack.holds(squares::share(-0.5,0.5)));
    // Lines ended either way, words in capitals, and a key from a later day passed by.
    assert(read(coast,pack)==packs::Read::Good && !std::strcmp(pack.name,"MADE-UP COAST") && !std::strcmp(pack.credit,"(C) SOMEBODY ELSE'S MADE-UP MAP"));
    assert(pack.west==130766 && pack.north==131232 && pack.east==130853 && pack.south==131297 && pack.has(11,1021,1025) && pack.has(15,16356,16412) && !pack.has(15,16357,16412));
    assert(read(std::string(town)+"later-key=kept for a later format\n",pack)==packs::Read::Good);
    assert(read(with(town,"zooms=12-14","zooms=8,11-13, 16"),pack)==packs::Read::Good && pack.zooms==(1u<<8|1u<<11|1u<<12|1u<<13|1u<<16));
    // A box with its edges on nought, as the tool counts it at zoom 16.
    assert(read(with(with(with(with(town,"south=0.49","south=-0.01"),"west=0.49","west=-0.01"),"north=0.51","north=0.0"),"east=0.51","east=0.0"),pack)==packs::Read::Good);
    assert(pack.west>>2==32766 && pack.north>>2==32768 && pack.east>>2==32768 && pack.south>>2==32769);
    // What is refused, and why.
    assert(read("",pack)==packs::Read::NotAPack && read("(C) SOMEBODY\n",pack)==packs::Read::NotAPack && read(with(town,"lookout-map-pack=1\n",""),pack)==packs::Read::NotAPack);
    assert(read(with(town,"pack=1","pack=2"),pack)==packs::Read::OtherFormat);
    assert(read(with(town,"name=MADE-UP TOWN\n",""),pack)==packs::Read::Lacking && read(with(town,"east=0.5100000\n",""),pack)==packs::Read::Lacking);
    assert(read(with(town,"zooms=12-14","zooms=12-19"),pack)==packs::Read::Lacking && read(with(town,"zooms=12-14","zooms=14-12"),pack)==packs::Read::Lacking);
    assert(read(with(town,"MADE-UP TOWN","A NAME LONGER THAN IS KEPT"),pack)==packs::Read::Lacking && read(with(town,"south=0.49","south=north"),pack)==packs::Read::Lacking);
    assert(read(with(town,"north=0.51","north=0.48"),pack)==packs::Read::NoBox && read(with(town,"east=0.51","east=181"),pack)==packs::Read::NoBox);
    // Without the counts, the date, the style and the credit it is still a pack.
    assert(read("lookout-map-pack=1\nname=BARE\nsouth=0.1\nwest=0.1\nnorth=0.2\neast=0.2\nzooms=14\n",pack)==packs::Read::Good && !pack.credit[0] && !pack.date[0] && !pack.bytes);
    // No more is read of a manifest than its most: a name past that is not found.
    {std::string longer="lookout-map-pack=1\n"+std::string(packs::manifestMost,'#')+"\n"+(town+19);assert(read(longer,pack)==packs::Read::Lacking);}
    assert(packs::folderNamed("made-up-town") && !packs::folderNamed("16") && !packs::folderNamed("") && !packs::folderNamed(".trash") && !packs::folderNamed("a-name-longer-than-is-kept"));
    char text[16];
    packs::sizeText(text,sizeof text,1350000000ull);assert(!std::strcmp(text,"1.35 GB"));
    packs::sizeText(text,sizeof text,370000000ull);assert(!std::strcmp(text,"370 MB"));
    packs::sizeText(text,sizeof text,786432);assert(!std::strcmp(text,"786 KB"));
    packs::zoomsText(text,sizeof text,0x1F800);assert(!std::strcmp(text,"Z11-16"));
    packs::zoomsText(text,sizeof text,1u<<8|1u<<11|1u<<16);assert(!std::strcmp(text,"Z8-16 (3)"));

    // A card with two packs: which has a square, which holds a place, and whose map it is there.
    static Packs held;
    assert(held.add("made-up-town",town,std::strlen(town))==packs::Read::Good && held.add("made-up-coast",coast,std::strlen(coast))==packs::Read::Good);
    assert(held.add("not-one","(C) SOMEBODY\n",13)==packs::Read::NotAPack && held.count()==2 && held.refused()==1 && held.over()==0);
    assert(held.zooms()==0xF800 && held.squares()==1706 && !std::strcmp(held.pack(1).folder,"made-up-coast"));
    assert(held.next(14,8214,8168)==0 && held.next(14,8214,8168,0)==-1 && held.next(15,16345,16404)==1 && held.next(15,8214,8168)==-1 && held.next(12,0,0)==-1);
    const auto inTown=squares::share(0.5,0.5),onCoast=squares::share(-0.25,-0.35),nowhere=squares::share(0.9,0.9);
    assert(held.at(inTown)==0 && held.at(onCoast)==1 && held.at(nowhere)==-1);
    assert(held.zoomsAt(inTown)==0x7000 && held.zoomsAt(onCoast)==0xF800 && held.zoomsAt(nowhere)==0);
    assert(std::strstr(held.creditAt(inTown),"NOT A PLACE") && std::strstr(held.creditAt(onCoast),"SOMEBODY ELSE") && !held.creditAt(nowhere)[0]);
    // The lines for ABOUT: each credit once, then each pack with its zooms, its data's day and its size.
    const Packs::Line* lines=nullptr;
    assert(held.lines(&lines)==4);
    assert(!std::strcmp(lines[0].label,"MAP") && !std::strcmp(lines[0].value,"(C) A MADE-UP MAP, NOT A PLACE") && !std::strcmp(lines[1].value,"(C) SOMEBODY ELSE'S MADE-UP MAP"));
    assert(!std::strcmp(lines[2].label,"PACK 1") && !std::strcmp(lines[2].value,"MADE-UP TOWN") && !std::strcmp(lines[2].hint,"Z12-14  DATA 2026-12-20  786 KB"));
    assert(!std::strcmp(lines[3].label,"PACK 2") && !std::strcmp(lines[3].value,"MADE-UP COAST") && !std::strcmp(lines[3].hint,"Z11-15  DATA 2026-11-02  1.35 GB"));
    assert(!std::strcmp(held.holding(),"THE CARD HOLDS 2 MAP PACKS: SETTINGS, ABOUT"));

    // Squares asked through the packs: one a pack has is opened once; one no pack has costs the card nothing.
    static uint16_t memory[4*squares::pixels];
    Card card;card.packs=&held;
    SquareCache<Card> kept(card,memory,4,held.zooms(),"");
    kept.cover(&held);
    kept.view();
    const uint16_t* got=kept.square(14,8214,8168);
    assert(got && got[0]==0x1000 && card.opened==1 && card.uncovered==0);
    got=kept.square(15,16345,16404);assert(got && got[0]==0x1001);
    assert(!kept.square(14,8300,8168) && !kept.square(15,8214,8168) && card.opened==2 && card.uncovered==2);
    assert(kept.zoomsAt(inTown)==0x7000 && kept.zoomsAt(nowhere)==0 && std::strstr(kept.creditAt(onCoast),"SOMEBODY ELSE"));

    // The drawing: following at the deepest zoom there is where the way is, not the deepest on the card.
    const skateboard::Rect room{0,0,560,400};const skateboard::Theme theme{};
    {
        MapTrail map;auto route=at(0.5,0.5);
        assert(map.place(room,2,route,&kept,MapTrail::View::Following) && map.zoom()==14 && map.miss()==MapTrail::Miss::None && std::strstr(map.credit(),"NOT A PLACE"));
        route=at(-0.25,-0.35);
        assert(map.place(room,2,route,&kept,MapTrail::View::Following) && map.zoom()==15 && std::strstr(map.credit(),"SOMEBODY ELSE"));
        // Where no pack is, there is no map and the reason is that; nothing is asked of the card for it.
        const uint32_t before=card.opened;
        route=at(0.9,0.9);
        assert(!map.place(room,2,route,&kept,MapTrail::View::Following) && map.miss()==MapTrail::Miss::NotCovered && card.opened==before);
        assert(!map.place(room,2,route,&kept,MapTrail::View::Whole) && map.miss()==MapTrail::Miss::NotCovered);
        // In a pack whose squares have gone from the card: said as that, not as no pack.
        card.gone=0;kept.forget();route=at(0.5,0.5);
        assert(!map.place(room,2,route,&kept,MapTrail::View::Following) && map.miss()==MapTrail::Miss::NoSquares);
        card.gone=-1;kept.forget();
        lookout::drives::Route none{};
        assert(!map.place(room,2,none,&kept) && map.miss()==MapTrail::Miss::NoWay && !map.place(room,2,route,nullptr) && map.miss()==MapTrail::Miss::NoMaps);
    }
    // The page's own words for each, and what the card holds under them.
    {
        auto route=at(0.9,0.9);
        Way way(false);way.from(&route,&kept);way.holding(held.holding());way.room(room,2);
        assert(way.moved(0) && !way.mapped());
        Words words;way.paint(words,theme);
        assert(words.has("NO MAP PACK COVERS THIS PLACE") && words.has("THE CARD HOLDS 2 MAP PACKS: SETTINGS, ABOUT"));
        route=at(0.5,0.5);way.changed();
        assert(way.moved(1000) && way.mapped());
        Way bare(false);bare.from(&route,nullptr);bare.room(room,2);bare.moved(0);
        Words none;bare.paint(none,theme);
        assert(none.count==1 && none.has("NO MAP ON THE CARD"));
        lookout::drives::Route nothing{};
        Way waiting(false);waiting.from(&nothing,&kept);waiting.room(room,2);waiting.moved(0);
        Words yet;waiting.paint(yet,theme);
        assert(yet.has("NO PLACE HEARD YET"));
        // A room too narrow for a line at the smallest size gets it in two, whole; one that has the room, in one.
        struct Lines final : skateboard::Painter {
            std::vector<std::pair<std::string,skateboard::Rect>> all;
            void fill(skateboard::Rect,uint16_t) override {}
            void text(skateboard::Rect r,const char* label,uint16_t,int scale=1) override {all.push_back({label,r});assert(static_cast<int>(std::strlen(label))*6*scale<=r.w || scale>1);}
        } narrow;
        route=at(0.9,0.9);
        Way tall(false);tall.from(&route,&kept);tall.holding(held.holding());tall.room({0,40,320,300},1);tall.moved(0);tall.paint(narrow,theme);
        assert(narrow.all.size()==3 && narrow.all[0].first=="NO MAP PACK COVERS THIS PLACE" && narrow.all[1].first+" "+narrow.all[2].first==held.holding());
        for(std::size_t i=1;i<narrow.all.size();++i)assert(narrow.all[i].second.y>=narrow.all[i-1].second.y+narrow.all[i-1].second.h);
    }
    // Whose map it is is said again when the way comes onto another's.
    {
        struct Credits final : skateboard::Painter {
            bool coast=false,town=false;
            void fill(skateboard::Rect,uint16_t) override {}
            void pixels(int,int,const uint16_t*,int) override {}
            void text(skateboard::Rect,const char* label,uint16_t,int=1) override {if(label){coast=coast || std::strstr(label,"SOMEBODY ELSE");town=town || std::strstr(label,"NOT A PLACE");}}
        };
        auto route=at(0.5,0.5);
        Way way(false);way.from(&route,&kept);way.follow(true);way.room(room,2);
        way.moved(0);{Credits c;way.paint(c,theme);assert(c.town);}
        way.moved(100);way.moved(100+Way::creditMs);{Credits c;way.paint(c,theme);assert(!c.town && !c.coast);}        // Said, and then no more.
        route=at(-0.25,-0.35);way.changed();way.moved(20000);
        {Credits c;way.paint(c,theme);assert(c.coast && !c.town);}
        way.moved(20100);way.moved(20100+Way::creditMs);{Credits c;way.paint(c,theme);assert(!c.coast);}
    }

    // Loose squares, as cards had before packs: any place, beside packs or alone.
    static Packs old;
    old.loose(0x1F800,"(c) an older made-up map");
    assert(old.count()==0 && old.zooms()==0x1F800 && old.zoomsAt(nowhere)==0x1F800 && !std::strcmp(old.creditAt(nowhere),"(C) AN OLDER MADE-UP MAP") && !old.holding()[0]);
    assert(old.lines(&lines)==1 && !std::strcmp(lines[0].label,"MAP") && !std::strcmp(lines[0].value,"(C) AN OLDER MADE-UP MAP"));
    held.loose(0x1F800,"(c) an older made-up map");
    assert(held.zoomsAt(nowhere)==0x1F800 && held.zoomsAt(inTown)==0x1F800 && std::strstr(held.creditAt(inTown),"NOT A PLACE") && std::strstr(held.creditAt(nowhere),"OLDER"));
    assert(held.lines(&lines)==5 && !std::strcmp(lines[2].label,"MAP SQUARES") && !std::strcmp(lines[2].hint,"Z11-16") && !std::strcmp(lines[3].label,"PACK 1"));

    // A card put in late, then swapped (the board reads the packs again at each mount). The squares kept are
    // made with no card in: no zooms, so no map. Then a card with the town's pack; then one with the coast's.
    {
        static Packs now;static uint16_t room[4*squares::pixels];
        Card slot;slot.packs=&now;
        SquareCache<Card> cache(slot,room,4,0,"");
        MapTrail map;const skateboard::Rect page{240,44,560,436};
        const auto town1=at(0.5,0.5),coast1=at(-0.25,-0.35);
        assert(!cache.zooms() && !map.place(page,2,town1,&cache,MapTrail::View::Following) && map.miss()==MapTrail::Miss::NoMaps);
        cache.view();assert(!cache.square(14,8214,8168) && slot.opened==0);                   // Nothing is asked of a card that is not there.
        // The first card: its manifest read, and the squares kept told.
        assert(now.add("made-up-town",town,std::strlen(town))==packs::Read::Good);
        cache.card(now.zooms(),"",now.count()?&now:nullptr);
        assert(cache.zooms()==0x7000 && map.place(page,2,town1,&cache,MapTrail::View::Following) && map.zoom()==14 && std::strstr(map.credit(),"NOT A PLACE"));
        cache.view();
        const uint16_t* got=cache.square(14,8214,8168);assert(got && got[0]==0x1000 && cache.held()>=1);
        assert(now.lines(&lines)==2 && !std::strcmp(lines[1].value,"MADE-UP TOWN") && std::strstr(now.holding(),"1 MAP PACK:"));
        // Swapped for another: nothing of the first is kept, not its pack, its counts, its lines or its squares.
        now.add("not-one","(C) SOMEBODY\n",13);assert(now.refused()==1);
        now.clear();
        assert(now.count()==0 && now.zooms()==0 && now.refused()==0 && now.over()==0 && now.lines(&lines)==0 && !now.holding()[0] && now.next(14,8214,8168)==-1);
        assert(now.add("made-up-coast",coast,std::strlen(coast))==packs::Read::Good);
        cache.card(now.zooms(),"",&now);
        assert(cache.held()==0 && cache.zooms()==0xF800);
        cache.view();
        assert(!cache.square(14,8214,8168));                                                  // The town's square is not the second card's: not kept, and not found.
        got=cache.square(15,16345,16404);assert(got && got[0]==0x1000);                       // The coast's is, from the pack now first.
        assert(map.place(page,2,coast1,&cache,MapTrail::View::Following) && std::strstr(map.credit(),"SOMEBODY ELSE"));
        assert(!map.place(page,2,town1,&cache,MapTrail::View::Following) && map.miss()==MapTrail::Miss::NotCovered);
        assert(now.lines(&lines)==2 && !std::strcmp(lines[1].value,"MADE-UP COAST"));
        // A square found missing on one card is asked for again on the next.
        slot.gone=0;cache.card(now.zooms(),"",&now);cache.view();
        assert(!cache.square(15,16345,16404));const uint32_t asked=slot.opened;
        assert(!cache.square(15,16345,16404) && slot.opened==asked);                          // Remembered as missing, on this card.
        slot.gone=-1;cache.card(now.zooms(),"",&now);cache.view();
        assert(cache.square(15,16345,16404) && slot.opened==asked+1);
        // A card with no map after one with: no map again, and its words gone.
        now.clear();cache.card(now.zooms(),"",nullptr);
        assert(!cache.zooms() && cache.held()==0 && !map.place(page,2,coast1,&cache,MapTrail::View::Following) && map.miss()==MapTrail::Miss::NoMaps);
        std::printf("manager packs: the squares kept made with no card take %u bytes beside their squares, on this computer (the board says its own on S31MGR,map)\n",static_cast<unsigned>(sizeof(SquareCache<Card>)));
    }

    // More packs than are kept, and more than the page has lines for.
    static Packs many;
    for(unsigned i=0;i<packs::most+3;++i) {
        char folder[16];std::snprintf(folder,sizeof folder,"pack-%u",i);
        many.add(folder,town,std::strlen(town));
    }
    assert(many.count()==packs::most && many.over()==3 && many.refused()==0);
    const std::size_t count=many.lines(&lines);
    assert(count==Packs::linesMost && !std::strcmp(lines[0].label,"MAP") && !std::strcmp(lines[1].label,"PACK 1") && !std::strcmp(lines[5].label,"PACK 5"));
    assert(!std::strcmp(lines[6].label,"PACKS") && !std::strcmp(lines[6].value,"11 MORE") && !std::strcmp(lines[6].hint,"16 PACKS IN ALL, 12 MB"));
    // A pack in one file: the same manifest with a 2, taken only as a file, its list in the order map_pack.py writes.
    std::string filed=town;filed.replace(filed.find("pack=1")+5,1,"2");
    packs::Pack one;
    assert(packs::parse(filed.data(),filed.size(),one)==packs::Read::OtherFormat && packs::parse(town,std::strlen(town),one,packs::oneFile)==packs::Read::OtherFormat);
    filed.resize(packs::manifestMost,'\n');                // Filled out with new lines.
    assert(packs::parse(filed.data(),filed.size(),one,packs::oneFile)==packs::Read::Good && one.file && one.squares);
    uint64_t at=packs::manifestMost;
    for(uint8_t z=0;z<=packs::deep;++z)if(one.zooms>>z&1)
        for(uint32_t row=one.north>>(packs::deep-z);row<=one.south>>(packs::deep-z);++row)for(uint32_t column=one.west>>(packs::deep-z);column<=one.east>>(packs::deep-z);++column,at+=8)
            assert(one.has(z,column,row) && one.placeAt(z,column,row)==at);
    assert(at==packs::manifestMost+8ull*one.squares);
    Packs both;assert(both.add("a",town,std::strlen(town))==packs::Read::Good && both.add("b",filed.data(),filed.size(),packs::oneFile,4096)==packs::Read::Good);
    assert(both.pack(1).bytes==4096 && both.pack(0).bytes==one.bytes && one.bytes);
    assert(both.count()==2 && !both.pack(0).file && both.pack(1).file && !std::strcmp(both.pack(1).folder,"b"));
    assert(packs::fileNamed("chicago.map")==7 && packs::fileNamed("made-up-town-24-letters-.map")==24 && !packs::fileNamed("made-up-town-24-letters-x.map"));
    assert(!packs::fileNamed(".map") && !packs::fileNamed("12.map") && !packs::fileNamed("._chicago.map") && !packs::fileNamed("chicago.MAP2") && !packs::fileNamed("pack.txt") && !packs::fileNamed(nullptr));
    // A square's eight bytes: its block and its length, and none that would read outside the file or past a square's room.
    packs::Place where;
    const uint8_t good[8]={3,0,0,0,0x10,2,0,0},longer[8]={3,0,0,0,1,0,2,0},none[8]={3,0,0,0,0,0,0,0},early[8]={1,0,0,0,9,0,0,0},far[8]={0xFF,0xFF,0xFF,0xFF,9,0,0,0};
    assert(packs::place(good,1536+0x210,where) && where.at==1536 && where.length==0x210 && !packs::place(good,1536+0x20F,where));
    assert(!packs::place(longer,1u<<30,where) && !packs::place(none,1u<<30,where) && !packs::place(early,1u<<30,where) && !packs::place(far,1u<<30,where));
    // Maps that share ground: the one with all of a square first, of those the newest, then as the card listed them; each asked once.
    {
        const auto box=[](const char* name,const char* south,const char* west,const char* north,const char* east,const char* date) {
            return std::string("lookout-map-pack=1\nname=")+name+"\nsouth="+south+"\nwest="+west+"\nnorth="+north+"\neast="+east+"\nzooms=11-16\n"+(date[0]?std::string("source-date=")+date+"\n":std::string());
        };
        const std::string made[]={box("OLD","0.30","0.30","0.50","0.50","2026-11-02"),box("NEW","0.40","0.40","0.60","0.60","2026-12-20"),
                                  box("UNDATED","0.30","0.30","0.60","0.60",""),box("TWIN","0.40","0.40","0.60","0.60","2026-12-20")};
        static Packs shared;
        for(const auto& text:made)assert(shared.add(text.substr(24,3).c_str(),text.data(),text.size())==packs::Read::Good);
        const auto order=[&](double north,double east,uint8_t zoom) {
            const auto w=squares::world(north,east,zoom);std::string said;
            const uint32_t column=static_cast<uint32_t>(w.x/squares::side),row=static_cast<uint32_t>(w.y/squares::side);
            bool bare=false;
            for(int i=shared.next(zoom,column,row);i>=0;i=shared.next(zoom,column,row,i)) {
                const bool whole=shared.pack(static_cast<std::size_t>(i)).whole(zoom,column,row);
                assert(!(whole && bare) && said.size()<4);bare=!whole;said+=static_cast<char>('0'+i);
            }
            return said;
        };
        assert(order(0.45,0.45,16)=="1302");                     // All four have all of it: the newest, its twin after it, the undated last.
        assert(order(0.35,0.35,16)=="02" && order(0.55,0.55,16)=="132");
        assert(order(0.4999,0.45,16)=="1320");                   // At the old one's north edge: it has only part of that square.
        assert(order(0.4001,0.45,16)=="0213");                   // At the new ones' south edge: older ones that have all of it come first.
        assert(order(0.70,0.45,16).empty());
        // Everywhere: each pack that has the square is given once, and none that has not.
        for(uint32_t row=32650;row<32715;++row)for(uint32_t column=32820;column<32880;++column) {
            unsigned given=0,have=0;
            for(int i=shared.next(16,column,row);i>=0;i=shared.next(16,column,row,i)){assert(!(given>>i&1));given|=1u<<i;}
            for(std::size_t i=0;i<shared.count();++i)if(shared.pack(i).has(16,column,row))have|=1u<<i;
            assert(given==have);
        }
    }
    std::printf("manager packs: manifests read and refused; two packs told apart by place and square; the page's lines and its words for no map; %u bytes for %u packs\n",
                static_cast<unsigned>(sizeof(Packs)),static_cast<unsigned>(packs::most));
    return 0;
}
