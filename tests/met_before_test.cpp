// "Heard on earlier drives" (src/met_before.h): its record, its drive, its table and the card's side of them against a
// made-up card, then what an alert's DETAILS says. Made-up addresses, locally administered, and made-up drives.
#include "arduino_names.h"
#include "lookout_app.h"
#include "manager_tally.h"
#include "met_before.h"
#include <map>
using namespace lookout;
namespace {
using met::Record;
struct Address {uint8_t b[6];};
Address thing(unsigned n) {return {{0x02,0,0,0,static_cast<uint8_t>(n>>8),static_cast<uint8_t>(n)}};}
uint32_t keyOf(unsigned n,bool bluetooth=false) {return drives::Distinct::key(thing(n).b,bluetooth);}

struct Card {
    std::vector<uint8_t> file;bool there=false,open_=false,writing=false,refuseOpen=false,refuseWrite=false,refuseRead=false,refuseClose=false;
    unsigned opens=0,writes=0,reads=0;const bool* held=nullptr;
    met::Opened open(bool write) {
        assert(!open_ && !*held);++opens;                      // Never two at once, and never with a lock held.
        if(refuseOpen)return met::Opened::Failed;
        if(!there && !write)return met::Opened::None;
        there=open_=true;writing=write;return met::Opened::Yes;
    }
    uint32_t bytes() {assert(open_);return static_cast<uint32_t>(file.size());}
    bool read(uint32_t at,void* to,std::size_t n) {
        assert(open_ && !writing && !*held);++reads;
        if(refuseRead || at+n>file.size())return false;
        std::memcpy(to,file.data()+at,n);return true;
    }
    bool write(uint32_t at,const void* from,std::size_t n) {
        assert(open_ && writing && !*held && at<=file.size());++writes;
        if(refuseWrite){n/=3;}                                 // Some of it, and no more.
        if(file.size()<at+n)file.resize(at+n);
        std::memcpy(file.data()+at,from,n);return !refuseWrite;
    }
    bool close() {assert(open_);open_=false;return !refuseClose;}
    std::size_t records() const {return file.size()/8;}
};
template<std::size_t Most> struct Memory {
    static constexpr std::size_t most=Most;                    // As much as the board lets a table have.
    std::size_t there=100000,out=0;unsigned takes=0;
    Record* take(std::size_t n) {assert(n<=most);++takes;if(n>there)return nullptr;++out;return new Record[n];}
    void give(Record* r) {assert(out);--out;delete[] r;}
};
struct Lock {
    bool held=false,busy=false;
    void enter() {assert(!held);held=true;}
    void leave() {assert(held);held=false;}
    bool tryEnter() {if(busy)return false;enter();return true;}
};
template<std::size_t Most> struct BoardOf {
    using Keeper=met::Keeper<Card,Memory<Most>,Lock>;
    Card card;Memory<Most> memory;Lock lock;std::vector<uint32_t> room=std::vector<uint32_t>(met::Drive::most);
    std::unique_ptr<Keeper> keeper;uint32_t now=1000,mount=0;bool in=true,mayRead=true;
    BoardOf() {card.held=&lock.held;start();}
    ~BoardOf() {keeper->cardGone();assert(!memory.out);}
    void start() {if(keeper)keeper->cardGone();keeper.reset(new Keeper(card,memory,lock,lock));keeper->drive.room(room.data());}   // As after a power cut.
    void pass(unsigned times=1) {while(times--){now+=50;keeper->service(in,mount,mayRead,now);assert(!card.open_ && !lock.held);}}
    void tell(unsigned n,bool bluetooth=false) {keeper->drive.told(thing(n).b,bluetooth);}
    // Its start, and a place at 0.5,0.5 or that many metres north of it.
    void known(uint32_t minutes) {keeper->drive.known(minutes);}
    void at(double metres) {keeper->drive.at(0.5+metres/111320,0.5);}
    void known(uint32_t minutes,double metres) {known(minutes);at(0);at(metres);}
    // A whole recording: `minutes` is its start, `metres` how far from its first place it got.
    void drive(uint32_t minutes,double metres,std::initializer_list<unsigned> things) {
        keeper->drive.began();for(unsigned n:things)tell(n);
        known(minutes,metres);pass(3);keeper->drive.ended(now);pass(6);
    }
    unsigned on(unsigned n,uint32_t* last=nullptr,bool bluetooth=false) {
        const met::Found f=found(n,bluetooth);if(last)*last=f.last;return f.drives;
    }
    met::Found found(unsigned n,bool bluetooth=false) {met::Found f;f.drives=9;f.atLeast=true;const bool said=keeper->ask(thing(n).b,bluetooth,f);assert(said);return f;}
};
using Board=BoardOf<4096>;
void records() {
    const Record r=Record::of(keyOf(1),3000000);assert(r.good() && r.minutes()==3000000);
    for(int bit=0;bit<32;++bit){Record bad=r;bad.rest^=1u<<bit;if(bit>=24)assert(!bad.good());}
    unsigned passed=0;for(int i=0;i<64;++i){Record bad=r;(i<32?bad.key:bad.rest)^=1u<<(i&31);passed+=bad.good();}
    assert(passed<=2);                                         // One in 256 may; of the 64 single bits turned, hardly any.
    assert(!Record{}.good() && !(Record{0xFFFFFFFFu,0xFFFFFFFFu}.good()));
    assert(keyOf(1)!=keyOf(1,true) && keyOf(1)!=keyOf(2));
    // The number a drive's own count goes by is the same one.
    uint32_t slots[8];drives::Distinct d(slots,8);assert(d.add(thing(1).b,false));
    bool found=false;for(uint32_t s:slots)found=found || s==keyOf(1);
    assert(found);
    assert(met::minutesOf("2020-01-01 00:01")==1 && met::minutesOf("2026-12-15 21:57")==uint32_t((clocks::dayNumber(2026,12,15)-clocks::dayNumber(2020,1,1))*1440+21*60+57));
    assert(!met::minutesOf("") && !met::minutesOf("2019-12-31 23:59") && !met::minutesOf("2080-01-01 00:00"));
}
void aDrive() {
    // A drive that never got far enough, or never knew the date, leaves nothing; nor does the card then get asked.
    {Board b;b.drive(1000,499,{1,2});assert(!b.card.there && !b.card.writes);}
    {Board b;b.drive(0,9000,{1,2});assert(!b.card.there);}
    Board b;
    b.keeper->drive.began();b.tell(1);b.pass(3);assert(!b.card.there);
    assert(b.keeper->drive.wantsDate() && b.keeper->drive.wants(0.5,0.5));
    b.known(5000,100);b.pass(3);assert(!b.card.there && !b.keeper->drive.wantsDate() && !b.keeper->drive.wants(0.5+499/111320.0,0.5) && b.keeper->drive.wants(0.5+501/111320.0,0.5));
    b.known(5001);b.at(501);b.pass();assert(b.card.records()==1 && !b.keeper->drive.wants(0.6,0.5));         // Its start is the first time known.
    Record r;std::memcpy(&r,b.card.file.data(),8);assert(r.good() && r.minutes()==5000 && r.key==keyOf(1));
    // The same thing again is nothing new; another waits for the minute, and STOP does not.
    b.tell(1);b.tell(2);b.pass(10);assert(b.card.records()==1);
    b.now+=60000;b.pass();assert(b.card.records()==2);
    b.tell(3);b.pass();assert(b.card.records()==2 && !b.keeper->drive.owing(b.now));
    b.keeper->drive.ended(b.now);assert(b.keeper->drive.owing(b.now) && !b.keeper->drive.owing(b.now+2000));
    b.pass();assert(b.card.records()==3 && !b.keeper->drive.owing(b.now));
    // What the air told in its last moments comes after the end and is still the drive's.
    b.tell(4);assert(b.keeper->drive.owing(b.now));b.pass();assert(b.card.records()==4);
    // Many at once go in pieces, a pass each.
    b.keeper->drive.began();b.known(6000,900);for(unsigned i=100;i<200;++i)b.tell(i);
    b.now+=60000;b.pass();assert(b.card.records()==4+32);b.pass(3);assert(b.card.records()==104);
    // More than there is room for: the rest is counted, not kept.
    for(unsigned i=200;i<100+met::Drive::most+5;++i)b.tell(i);
    assert(b.keeper->drive.lost()==5);
}
// How far: in a straight line from its first place, at any moment of it, and never the track's length.
void howFar() {
    const auto counts=[](auto places) {
        Board b;b.keeper->drive.began();b.tell(1);b.known(5000);places(b.keeper->drive);b.pass(2);b.keeper->drive.ended(b.now);b.pass(2);return b.card.records()==1;
    };
    const double m=1/111320.0;
    // An hour parked with the recording on: a receiver's wander, sixteen metres from its place at the most and kilometres long.
    double track=0;
    assert(!counts([&](met::Drive& d) {
        double was=0.5,wasEast=0.5;
        for(int s=0;s<3600;++s) {
            const double north=0.5+16*m*std::sin(s*0.35)*std::cos(s*0.011),east=0.5+16*m*std::cos(s*0.35)*std::cos(s*0.011);
            track+=gpx::Gate::metresApart(was,wasEast,north,east);was=north;wasEast=east;d.at(north,east);
        }
    }) && track>10000);
    // Laps of a small loop, four hundred metres off at the furthest.
    assert(!counts([&](met::Drive& d) {for(int i=0;i<40;++i){d.at(0.5,0.5);d.at(0.5+400*m,0.5);}}));
    // Out and home again: it was far enough once. East and west count as north does.
    assert(counts([&](met::Drive& d) {for(int i=0;i<=12;++i)d.at(0.5,0.5+(i<6?i:12-i)*100*m);}) && counts([&](met::Drive& d) {d.at(0.5,0.5);d.at(0.5-505*m,0.5);d.at(0.5,0.5);}));
    // One place is nowhere far, and what is said after the end is not the recording's. The next one is measured from its own first place.
    assert(!counts([&](met::Drive& d) {d.at(0.7,0.7);}));
    assert(!counts([&](met::Drive& d) {d.at(0.5,0.5);d.ended(0);d.at(0.6,0.5);}));
    assert(!counts([&](met::Drive& d) {d.at(0.5,0.5);d.began();d.at(0.6,0.5);d.told(thing(1).b,false);d.known(6000);}));
}
void earlier() {
    Board b;b.pass();assert(b.on(1)==0 && !b.memory.takes);     // An empty card: no memory is taken.
    uint32_t last=0;
    b.drive(1000,800,{1,2});
    assert(b.on(1)==0 && b.memory.out==1);                     // The latest is not an earlier one,
    b.keeper->drive.began();assert(b.on(1,&last)==1 && last==1000 && b.on(3)==0);   // until the next begins.
    b.tell(1);b.known(2000,700);b.pass(4);
    assert(b.on(1,&last)==1 && last==1000);                    // Nor is the one under way.
    b.keeper->drive.ended(b.now);b.pass(5);assert(b.on(1)==1);
    b.start();b.pass(3);assert(b.on(1,&last)==2 && last==2000 && b.on(2)==1);        // The board restarted: all of them are.
    assert(b.on(1,nullptr,true)==0);                           // By Bluetooth it is another thing.
    b.drive(3000,300,{1});b.keeper->drive.began();assert(b.on(1)==2);                // Too short a one counts for nothing.
    // STOP and START again at once: the finished drive's things are in the table all the same.
    b.known(4000,900);b.tell(2);b.pass();b.keeper->drive.ended(b.now);b.keeper->drive.began();b.pass(4);assert(b.on(2)==2);
    // A card pulled: nothing is said, and the memory is given back. The same card again: read again.
    b.in=false;b.pass();assert(b.on(1)==0 && !b.memory.out);
    b.in=true;++b.mount;b.pass(3);assert(b.on(1)==2);
    ++b.mount;b.card.file.clear();b.card.there=false;b.pass(3);assert(b.on(1)==0);   // Another card, swapped between two passes.
}
void damage() {
    Board b;b.drive(1000,800,{1,2});
    // A torn tail is written over, and one bad record costs that record alone.
    b.card.file.resize(b.card.file.size()+5,0xAB);b.drive(2000,800,{1,3});
    assert(b.card.file.size()==32);b.card.file[9]^=0x10;
    b.start();b.pass(3);assert(b.on(1)==2 && b.on(2)==0 && b.on(3)==1 && b.keeper->counts().records==3 && b.keeper->counts().drives==2);
    // A write the card refuses is tried again in a minute, over what it left; twice written is one drive.
    b.keeper->drive.began();b.tell(5);b.known(3000,800);b.card.refuseWrite=true;b.pass(20);
    assert(b.keeper->counts().refused==1 && b.card.file.size()==34);
    b.card.refuseWrite=false;b.card.refuseClose=true;b.now+=60000;b.pass(5);assert(b.keeper->counts().refused==2 && b.card.file.size()==40);
    b.card.refuseClose=false;b.now+=60000;b.pass(5);assert(b.card.file.size()==48);
    b.start();b.pass(3);assert(b.on(5)==1);
    // A card that will not be read is asked three times, ten seconds apart, and then left alone.
    b.card.refuseRead=true;b.start();b.pass(100);assert(b.keeper->counts().failed==1);
    for(int i=0;i<5;++i){b.now+=10000;b.pass(3);}
    assert(b.keeper->counts().failed==3 && b.on(1)==0 && !b.memory.out);
}
void memory() {
    // Five thousand records: the newest 4,096, in two pieces of a pass each.
    Board b;b.card.there=true;
    for(unsigned i=0;i<5000;++i){const Record r=Record::of(keyOf(i),10+i/50);const auto* p=reinterpret_cast<const uint8_t*>(&r);b.card.file.insert(b.card.file.end(),p,p+8);}
    b.mayRead=false;b.pass(5);assert(!b.card.opens);           // Something more pressing goes first.
    b.mayRead=true;b.pass();met::Found f;assert(!b.keeper->ask(thing(4999).b,false,f));         // Half read: it cannot be said yet.
    b.pass();assert(b.on(4999)==1 && b.on(904)==1 && b.on(903)==0 && b.card.reads==2 && b.keeper->counts().records==4096 && b.keeper->counts().drives==82);
    // Short of memory: half of it, the newest; with none, nothing, and asked for again in a minute.
    b.memory.there=1500;b.start();b.pass(3);assert(b.keeper->counts().room==1024 && b.on(4999)==1 && b.on(3976)==1 && b.on(3975)==0);
    b.memory.there=100;b.start();b.pass(10);assert(b.keeper->counts().room==0 && b.on(4999)==0 && !b.memory.out);
    const unsigned takes=b.memory.takes;b.pass(10);assert(b.memory.takes==takes);
    b.memory.there=5000;b.now+=60000;b.pass(3);assert(b.on(4999)==1);
    // Without the waiting list's own room nothing is remembered, and nothing goes wrong.
    Board none;none.keeper->drive.room(nullptr);none.drive(1000,900,{1});assert(!none.card.there);
}
// Only the end of the file looked through: the count is a floor, and the page says so. A file read whole is never one.
template<std::size_t Most> void plus() {
    BoardOf<Most> b;b.card.there=true;char w[met::wordRoom];
    const auto file=[&](unsigned drives,unsigned over) {       // The same thing first on each of `drives` drives of 47 things, after `over` older records.
        b.card.file.clear();
        const auto put=[&](unsigned n,uint32_t minutes) {const Record r=Record::of(keyOf(n),minutes);const auto* p=reinterpret_cast<const uint8_t*>(&r);b.card.file.insert(b.card.file.end(),p,p+8);};
        for(unsigned i=0;i<over;++i)put(9000,5);
        for(unsigned d=0;d<drives;++d)for(unsigned i=0;i<47;++i)put(i,100+d);
    };
    // How many drives the table reaches back: 43 on a board with room for 2,048, 87 with 4,096.
    const unsigned whole=Most/47,older=Most%47;assert(whole==(Most==2048?43u:87u));
    file(whole,older);b.start();b.pass(4);assert(b.keeper->counts().room==Most && b.keeper->counts().records==Most);
    met::Found f=b.found(0);assert(f.drives==whole && !f.atLeast && !std::strchr(met::drivesWord(w,f),'+'));       // Full to the last place, and whole.
    file(whole,older+1);b.start();b.pass(4);f=b.found(0);assert(f.drives==whole && f.atLeast);                       // One record more than it holds.
    std::string says=std::to_string(whole)+"+ DRIVES";assert(says==met::drivesWord(w,f));
    file(400,0);b.start();b.pass(4);f=b.found(0);assert(f.drives==whole && f.atLeast);
    // Short of memory it is the same with less of the file.
    file(20,0);b.start();b.pass(4);f=b.found(0);assert(f.drives==20 && !f.atLeast);
    b.memory.there=500;b.start();b.pass(4);f=b.found(0);assert(b.keeper->counts().room==470 && f.drives==10 && f.atLeast);
    // Deleted, and begun again: nothing of the plus is left.
    b.card.file.clear();b.card.there=false;b.keeper->deleted(met::path);f=b.found(0);assert(!f.drives && !f.atLeast);
    b.drive(9000,800,{1});b.keeper->drive.began();f=b.found(1);assert(f.drives==1 && !f.atLeast);
}
void deleted() {
    Board b;b.drive(1000,800,{1});b.drive(2000,800,{1});b.keeper->drive.began();assert(b.on(1)==2);
    b.keeper->deleted("/Lookout/Drives/Drive 001/Sightings.csv");assert(b.on(1)==2);          // Another file: a drive's.
    b.tell(1);b.tell(2);b.known(3000,900);
    b.card.file.clear();b.card.there=false;b.keeper->deleted("/lookout/MET BEFORE.bin");
    assert(b.on(1)==0 && !b.memory.out);b.pass(5);assert(!b.card.there);                       // And what waited is forgotten with it.
    b.now+=60000;b.tell(1);b.pass();b.keeper->drive.ended(b.now);b.pass(5);assert(b.card.records()==1);
    b.keeper->drive.began();assert(b.on(1)==1 && b.on(2)==0);
}
void words() {
    char w[met::wordRoom];
    met::Found f;const auto says=[&](unsigned drives,bool atLeast,const char* word) {f.drives=drives;f.atLeast=atLeast;return !std::strcmp(met::drivesWord(w,f),word);};
    assert(says(1,false,"1 DRIVE") && says(5,false,"5 DRIVES") && says(1,true,"1+ DRIVES") && says(87,true,"87+ DRIVES") && says(4096,true,"4096+ DRIVES"));
    f.last=met::minutesOf("2026-12-12 03:00");f.now=clocks::seconds({2026,12,30,12,0});
    assert(!std::strcmp(met::lastWord(w,f,0),"DEC 12") && !std::strcmp(met::lastWord(w,f,8),"DEC 11"));     // Still the evening before, in New York.
    f.now=clocks::seconds({2027,1,1,3,0});
    assert(!std::strcmp(met::lastWord(w,f,0),"DEC 12 2026") && !std::strcmp(met::lastWord(w,f,8),"DEC 11"));  // And still the old year there.
    f.now=0;assert(!std::strcmp(met::lastWord(w,f,0),"DEC 12 2026"));                          // The board's clock not set.
    assert(met::leftOut(airalert::floodWord) && met::leftOut(airalert::pwnagotchiWord) && !met::leftOut(airalert::twinWord) && !met::leftOut("WIFI") && met::leftOut("MY LIST"));
    // As the 4.3" board asks it: of the list's name in a line of its match log.
    for(const bool his:{true,false}) {
        char line[96];const int size=std::snprintf(line,sizeof line,"1000,WIFI,%s,ALERT,02:00:00:00:00:01,made up,,-50,,,,\n",his?"MY LIST":"FLOCK SAFETY");
        uint8_t address[6];bool bluetooth=true;char list[manager::Tally::listRoom];
        const bool told=manager::Tally::told(line,static_cast<std::size_t>(size),address,bluetooth,list);
        assert(told && !bluetooth && met::leftOut(list)==his);
    }
}
using A=AlertsApp;
std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
met::Found answer;bool able=true,askedBluetooth=false;unsigned asks=0;Address asked;
bool ask(const uint8_t address[6],bool bluetooth,met::Found& found) {++asks;std::memcpy(asked.b,address,6);askedBluetooth=bluetooth;if(able)found=answer;return able;}
// The size a value of its DETAILS is drawn at; nought when no row draws it whole.
int drawnAt(const A& page,const char* value,uint8_t scale) {
    struct Seen : skateboard::Painter {
        const char* value;int scale=0;
        void fill(skateboard::Rect,uint16_t) override {}
        void text(skateboard::Rect r,const char* word,uint16_t,int s) override {if(!std::strcmp(word,value) && int(std::strlen(word))*6*s<=r.w)scale=s;}
    } seen;
    seen.value=value;
    skateboard::DetailModel model=page.detailModel();skateboard::Theme theme;theme.textScale=scale;
    for(std::size_t i=0;i<model.count;++i){model.scrollOffset=int(i)*skateboard::detailRowPitch(page.size());skateboard::DetailScreen(model).paint(seen,page.size(),theme);}
    return seen.scale;
}
void page() {
    for(skateboard::Size size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}}) {
        skateboard::Input input;A page(input,skateboard::navBarContent(size));page.metBefore(ask);page.timeZone(8);
        A::LiveAlert a{};a.key=7;a.kind="BLE";a.ble=true;a.evidence=2;a.matched=A::ByBluetooth;std::memcpy(a.address,thing(9).b,6);std::strcpy(a.why,"MADE UP");std::strcpy(a.name,"MADE UP");
        answer={};answer.drives=5;answer.last=met::minutesOf("2026-12-12 20:00");answer.now=clocks::seconds({2026,12,30,12,0});able=true;asks=0;
        page.live(&a,1);page.perform(A::RowBase);assert(!asks && field(page,"EARLIER").empty());                                    // Not on its first page.
        page.perform(skateboard::Action(15));                                                                                      // DETAILS.
        assert(field(page,"EARLIER")=="5 DRIVES" && field(page,"LAST MET")=="DEC 12" && page.valid() && askedBluetooth && !std::memcmp(asked.b,a.address,6));
        assert(field(page,"EVIDENCE")=="HIGH" && page.listed(0)->evidence==2 && !page.listed(0)->seen);                             // And nothing else of it is changed.
        // It cannot be said at this moment: what was said stands. Then nothing is found: no row.
        able=false;page.live(&a,1);assert(field(page,"EARLIER")=="5 DRIVES");
        able=true;answer.drives=0;page.live(&a,1);assert(field(page,"EARLIER").empty() && field(page,"LAST MET").empty());
        // More of them than were looked through: drawn whole, and as large as the page's other rows, at each text size there is.
        answer.drives=87;answer.atLeast=true;page.live(&a,1);assert(field(page,"EARLIER")=="87+ DRIVES");
        for(uint8_t scale:{1,2,3})if(scale<3 || size.width==800)assert(drawnAt(page,"87+ DRIVES",scale)==scale);
        answer.atLeast=false;
        // Another alert's page does not keep this one's answer.
        answer.drives=3;page.live(&a,1);assert(field(page,"EARLIER")=="3 DRIVES");
        able=false;A::LiveAlert other=a;other.key=8;page.openMatch(other);page.live(&other,1);page.perform(skateboard::Action(15));assert(field(page,"EARLIER").empty());
        able=true;page.live(&other,1);assert(field(page,"EARLIER")=="3 DRIVES");
        // Never of the holder's own; never of a flood or a Pwnagotchi, whose address is not theirs.
        other.mine=true;page.live(&other,1);assert(field(page,"STATE")=="YOURS" && field(page,"EARLIER").empty());
        other.mine=false;
        for(const char* kind:{"DEAUTH FLOOD","PWNAGOTCHI","EVIL TWIN"}) {
            other.kind=kind;other.matched=A::ByAir;other.ble=false;page.live(&other,1);assert(field(page,"EARLIER").empty()==(std::strcmp(kind,"EVIL TWIN")!=0));
        }
        // A page nobody gave an answer to says nothing.
        // One told by the holder's own list says nothing of earlier drives; the same thing told by Lookout's does.
        other.kind="WIFI";other.matched=A::ByOwnList;page.live(&other,1);assert(field(page,"EARLIER").empty() && field(page,"LAST MET").empty());
        other.matched=A::ByNetworkName;page.live(&other,1);assert(!field(page,"EARLIER").empty());
        page.metBefore(nullptr);page.live(&other,1);assert(field(page,"EARLIER").empty());
    }
    // Through the whole application: the feed is what is asked, and the zone is SETTINGS'.
    LookoutFeeds feeds;feeds.metBefore=ask;skateboard::Input input;static LookoutApp app(input,{480,320},feeds);assert(app.valid());
    auto values=app.settings().values();values.zone=8;app.loadSettings(values);
    A::LiveAlert a{};a.key=7;a.kind="WIFI";a.evidence=1;std::strcpy(a.why,"MADE UP");std::memcpy(a.address,thing(9).b,6);
    answer.drives=1;answer.last=met::minutesOf("2026-12-12 03:00");app.alerts().live(&a,1);app.alerts().perform(A::RowBase);app.alerts().perform(skateboard::Action(15));
    assert(field(app.alerts(),"EARLIER")=="1 DRIVE" && field(app.alerts(),"LAST MET")=="DEC 11");
}
}
int main() {
    records();aDrive();howFar();earlier();damage();memory();plus<2048>();plus<4096>();deleted();words();page();
    std::puts("met before: records, a drive, how far it got, the table, its plus, the card's trouble, deleting and DETAILS: pass");
}
