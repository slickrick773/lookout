// Long lists and live tables: a list that is handed only the rows in view draws
// what the whole list would; a table is published from another thread while the
// pages read it; and NETWORKS runs over a few hundred rows without building or
// sorting more than it has to.
#include "mock_feed.h"
#include "recon_app.h"
#include "skateboard/slick.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
using namespace skateboard;
using A=lookout::ReconApp;
namespace recon=lookout::recon;
namespace {
Point middle(Rect r){return {r.x+r.w/2,r.y+r.h/2};}
struct Labels final : Painter {
    int cut=0,count=0;char seen[96][24]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<96)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::printf("  cut off: \"%s\" in %dx%d\n",label,r.w,r.h);}
    }
    bool has(const char* label) const {for(int i=0;i<count && i<96;++i)if(!std::strcmp(seen[i],label))return true;return false;}
};
struct NullDisplay final : Display {bool write(Rect,const uint16_t*) override {return true;}};
struct MemoryDisplay final : Display {
    std::vector<uint16_t> image;int width;
    explicit MemoryDisplay(Size s):image(static_cast<std::size_t>(s.width)*s.height),width(s.width){}
    bool write(Rect r,const uint16_t* pixels) override {
        for(int y=0;y<r.h;++y)std::memcpy(&image[static_cast<std::size_t>(r.y+y)*width+r.x],pixels+static_cast<std::size_t>(y)*r.w,static_cast<std::size_t>(r.w)*2);
        return true;
    }
};
std::vector<uint16_t> render(const Screen& screen,Size size) {
    MemoryDisplay display(size);std::vector<uint16_t> strip(static_cast<std::size_t>(size.width)*8);
    Renderer renderer(strip.data(),strip.size());const Theme theme=sized(slick,size);
    assert(renderer.begin(screen,size,theme,8));
    while(renderer.busy())assert(renderer.step(display)!=Step::Retry);
    return display.image;
}
// Every row of a table carries the table's revision and an id: a table seen
// half-written would break one or the other.
bool whole(const recon::NetworkTable& t) {
    if(t.count>recon::networkCapacity)return false;
    for(std::size_t i=0;i<t.count;++i)if(t.rows[i].check!=static_cast<uint16_t>(t.revision) || !t.rows[i].id)return false;
    return true;
}
}
int main() {
    // --- A windowed list draws, and answers touches, exactly as the whole list does.
    {
        constexpr std::size_t count=300;
        static char names[count][12],values[count][8];static ListRow all[count];
        for(std::size_t i=0;i<count;++i) {
            std::snprintf(names[i],sizeof names[i],"ROW %03u",static_cast<unsigned>(i+1));std::snprintf(values[i],sizeof values[i],"%u",static_cast<unsigned>(i*7%100));
            all[i]={static_cast<ItemId>(i+1),names[i],values[i],static_cast<Action>(1000+i),Availability::Available,i%5?Role::Count:Role::Warning};
        }
        const ControlModel hidden{"",0,Availability::Hidden};
        for(Size size:{Size{480,320},Size{320,480},Size{320,240}}) {
            const int limit=listScrollLimit(size,count,false);assert(limit>0);
            for(int offset:{0,1,37,limit/2,limit-1,limit,limit+500}) {
                const ListModel full{"LIST",all,count,0,7,{{hidden,hidden}},offset};
                const ListWindow w=listWindow(size,count,offset,false);
                assert(w.count>0 && w.count<=9 && w.first+w.count<=count);
                const ListModel windowed{"LIST",all+w.first,count,0,7,{{hidden,hidden}},offset,w.first,w.count};
                assert(validateList(full) && validateList(windowed));
                const ListScreen a(full),b(windowed);
                assert(render(a,size)==render(b,size));
                for(std::size_t slot=0;slot<9;++slot) {
                    const Control x=a.rowControl(size,slot),y=b.rowControl(size,slot);
                    assert(x.action==y.action && x.rect.x==y.rect.x && x.rect.y==y.rect.y && x.rect.w==y.rect.w && x.rect.h==y.rect.h && x.state==y.state);
                }
                assert(a.layout(size).thumb.y==b.layout(size).thumb.y && a.layout(size).thumb.h==b.layout(size).thumb.h);
            }
            // A window that does not cover what is in view leaves those rows out; it does not read past its rows.
            const ListModel stale{"LIST",all,count,0,0,{{hidden,hidden}},limit,0,4};
            const ListScreen s(stale);assert(validateList(stale) && s.rowControl(size,0).state==Availability::Hidden);render(s,size);
        }
        const ListModel bad{"LIST",all,count,0,0,{{hidden,hidden}},0,295,9};assert(!validateList(bad));   // runs off the end
        std::puts("windowed list: same pixels, same touch targets and same scroll thumb as the whole list, at three sizes");
    }

    // --- update(): the next table starts as a copy of the current one, and a lease keeps its table.
    {
        static recon::NetworkStore store;
        assert(store.update([](recon::NetworkTable& t){t.revision=1;t.count=2;t.rows[0].id=1;t.rows[1].id=2;}));
        auto first=store.acquire();assert(first && first->count==2 && first.generation()==1);
        assert(store.update([](recon::NetworkTable& t){assert(t.count==2 && t.rows[1].id==2);t.revision=2;t.count=3;t.rows[2].id=3;}));
        assert(first->count==2 && first->revision==1);                 // the leased table did not move
        auto second=store.acquire();assert(second && second->count==3 && second.generation()==2);
        assert(store.update([](recon::NetworkTable& t){t.revision=3;}));    // the third bank was free
        bool ran=false;
        assert(!store.update([&](recon::NetworkTable&){ran=true;}) && !ran);   // now both spare banks are leased: refused, nothing written
        assert(first->revision==1 && second->revision==2);
        first.reset();assert(store.update([](recon::NetworkTable& t){assert(t.revision==3);t.revision=4;}));
        std::puts("snapshot update: copies forward, leaves leased tables alone, refuses when no bank is free");
    }

    // --- A scanner in a thread of its own, publishing as fast as it can, while this thread
    // reads tables and runs the pages over them.
    {
        static lookout::MockScanner scanner;scanner.target(recon::networkCapacity);scanner.churnEvery(3);   // and, once full, rows come and go
        std::atomic<bool> stop{false};std::atomic<uint32_t> clock{0};
        std::thread producer([&]{while(!stop.load()){scanner.step(clock.fetch_add(250)+250);std::this_thread::yield();}});
        Input input;lookout::hal_wifi::Radio wifi;lookout::hal_ble::Radio ble;lookout::RecorderJob recorder(wifi);
        const Size size{320,480};A app(input,size,wifi,ble,recorder,scanner.store());assert(app.valid());
        uint32_t leases=0,empty=0,lastGeneration=0;std::size_t lastCount=0,most=0;
        NullDisplay display;uint16_t strip[480*8];Runtime runtime(app,size,strip,480*8);assert(runtime.start());
        for(uint32_t round=0;round<4000 || scanner.published()<2000;++round) {
            if(auto lease=scanner.store().acquire()) {
                ++leases;
                assert(whole(lease.value()));
                assert(lease.generation()>=lastGeneration && (lease.generation()!=lastGeneration || lease->count==lastCount));
                assert(lease->count>=lastCount);                       // a scan only adds
                lastGeneration=lease.generation();lastCount=lease->count;
            } else ++empty;
            // The pages: a new beat takes the newest table, then a frame is drawn from it.
            const uint32_t now=round*2000;
            runtime.step(now,display);for(int i=0;runtime.busy();++i){assert(i<400);runtime.step(now,display);}
            assert(app.shown()<=recon::networkCapacity && app.shown()==app.networkTotal() && app.window().count<=12);
            for(std::size_t i=1;i<app.shown();++i)assert(app.item(i)!=app.item(i-1));
            most=std::max(most,app.shown());
            Labels drawn;app.paint(drawn,size,app.theme());assert(drawn.cut==0);
        }
        stop.store(true);producer.join();
        assert(leases>1000 && most==recon::networkCapacity && scanner.published()>=2000);
        std::printf("scanner thread: %lu tables published, %lu passes dropped; reader took %lu leases (%lu came back empty), every table whole\n",
                    static_cast<unsigned long>(scanner.published()),static_cast<unsigned long>(scanner.dropped()),
                    static_cast<unsigned long>(leases),static_cast<unsigned long>(empty));
    }

    // --- Which row makes way: the longest unheard if that is over a minute, else the weakest, never a pinned one.
    {
        static recon::NetworkTable t;recon::NetworkPins pins;
        t.count=4;
        const auto set=[&](std::size_t i,uint32_t id,int8_t signal,uint16_t last){t.rows[i].id=id;t.rows[i].signal=signal;t.rows[i].lastSeconds=last;};
        set(0,10,-50,2);set(1,11,-90,30);set(2,12,-60,61);set(3,13,-70,200);
        assert(recon::rowToDrop(t,pins)==3);                           // unheard longest
        assert(pins.pin(13) && recon::rowToDrop(t,pins)==2);            // pinned: the next stale one
        t.rows[2].lastSeconds=60;assert(recon::rowToDrop(t,pins)==1);   // none stale now: the weakest
        assert(pins.pin(11) && pins.pin(11) && recon::rowToDrop(t,pins)==2);
        pins.unpin(13);assert(recon::rowToDrop(t,pins)==3);
        assert(pins.pin(1) && pins.pin(2) && pins.pin(3) && !pins.pin(4) && !pins.pin(0));   // four at most, and never id 0
        std::puts("drop rule: stale first, then weakest, pinned rows kept");
    }

    // --- A full table with networks coming and going: ids are never given out twice, an open
    // network that leaves shows as gone, and a pinned one stays until it is let go.
    for(const bool pinning:{false,true}) {
        const Size size{480,320};
        Input input;lookout::hal_wifi::Radio wifi;lookout::hal_ble::Radio ble;lookout::RecorderJob recorder(wifi);
        static lookout::MockScanner* made=nullptr;delete made;made=new lookout::MockScanner;lookout::MockScanner& scanner=*made;
        scanner.target(40);scanner.churnEvery(1);
        A app(input,size,wifi,ble,recorder,scanner.store(),pinning?&scanner.pins():nullptr);assert(app.valid());
        uint16_t strip[480*8];NullDisplay display;Runtime runtime(app,size,strip,480*8);uint32_t now=0;
        auto settle=[&](){for(int i=0;runtime.busy();++i){assert(i<400);runtime.step(now,display);}};
        auto tap=[&](Rect r){const auto g=input.generation();runtime.pointer({PointerPhase::Down,middle(r),g});runtime.pointer({PointerPhase::Up,middle(r),g});settle();};
        auto at=[&](Rect r){r.x+=app.origin().x;r.y+=app.origin().y;return r;};
        auto drawn=[&](){Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l;};
        std::vector<bool> seen(4096,false),gone(4096,false);uint32_t highest=0;
        // One beat: the scanner passes, the pages take the table; every id is checked against all before it.
        auto beat=[&]() {
            now+=2000;scanner.step(now);runtime.step(now,display);settle();
            const auto t=scanner.store().acquire();std::vector<bool> present(4096,false);
            for(std::size_t i=0;i<t->count;++i) {
                const uint32_t id=t->rows[i].id;assert(id && id<4096 && !present[id] && !gone[id]);   // unique, and never back from the dead
                present[id]=true;if(!seen[id]){assert(id>highest);seen[id]=true;}
            }
            for(uint32_t id=1;id<4096;++id){if(seen[id] && !present[id])gone[id]=true;if(seen[id] && id>highest)highest=id;}
        };
        assert(runtime.start());settle();
        for(int i=0;i<4;++i)beat();
        assert(app.networkTotal()==40 && scanner.replaced()>0);
        // Open the weakest network: the next to make way.
        while(app.scrollOffset()<app.scrollLimit()) {
            const Rect v=app.scrollViewport();const auto g=input.generation();const int x=v.x+v.w/2;
            runtime.pointer({PointerPhase::Down,{x,v.y+v.h-6},g});
            for(int y=v.y+v.h-16;y>v.y+6;y-=10){runtime.pointer({PointerPhase::Move,{x,y},g});settle();}
            runtime.pointer({PointerPhase::Up,{x,v.y+6},g});settle();
        }
        uint32_t id=0;{const auto t=scanner.store().acquire();id=t->rows[app.item(app.shown()-1)].id;}
        tap(at(app.list().rowControl(app.contentSize(),app.window().count-1).rect));
        assert(app.page()==A::Network && app.network()==id-1u && scanner.pins().holds(id)==pinning);
        if(!pinning) {
            // Nobody asked for it to be kept: it goes, and the page says so instead of showing another network.
            int beats=0;while(!gone[id] && beats<40){beat();++beats;}
            assert(gone[id] && !std::strcmp(app.frameModel().title,"GONE") && drawn().has("GONE") && app.page()==A::Network);
            tap(app.frame().chipControl(size).rect);assert(app.page()==A::Networks && app.shown()==40);
        } else {
            // Kept for as long as its page is open, however many others come and go.
            const uint32_t before=scanner.replaced();
            for(int i=0;i<40;++i)beat();
            assert(!gone[id] && scanner.replaced()>=before+40 && std::strcmp(app.frameModel().title,"GONE") && drawn().has("BSSID"));
            tap(app.frame().chipControl(size).rect);assert(app.page()==A::Networks && !scanner.pins().holds(id));
            int beats=0;while(!gone[id] && beats<80){beat();++beats;}
            assert(gone[id]);                                           // let go, it makes way like any other
        }
        std::printf("table churn, %s: %lu networks found for 40 places, no id given out twice, %s\n",pinning?"detail pinned":"nothing pinned",
                    static_cast<unsigned long>(highest),pinning?"the open network stays until its page closes":"an open network that leaves shows GONE");
    }

    // --- NETWORKS over 300 rows.
    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;lookout::hal_wifi::Radio wifi;lookout::hal_ble::Radio ble;lookout::RecorderJob recorder(wifi);
        static lookout::MockScanner* made=nullptr;delete made;made=new lookout::MockScanner;lookout::MockScanner& scanner=*made;
        scanner.target(300);
        A app(input,size,wifi,ble,recorder,scanner.store());assert(app.valid() && app.shown()==recon::networks.size());
        uint16_t strip[480*8];NullDisplay display;Runtime runtime(app,size,strip,480*8);uint32_t now=0;
        auto settle=[&](){for(int i=0;runtime.busy();++i){assert(i<400);runtime.step(now,display);}};
        auto tap=[&](Rect r){const auto g=input.generation();runtime.pointer({PointerPhase::Down,middle(r),g});runtime.pointer({PointerPhase::Up,middle(r),g});settle();};
        auto at=[&](Rect r){r.x+=app.origin().x;r.y+=app.origin().y;return r;};
        auto row=[&](std::size_t i){return at(app.list().rowControl(app.contentSize(),i).rect);};
        auto tab=[&](std::size_t i){return app.frame().tabControl(size,i).rect;};
        auto drawn=[&](){Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l;};
        auto table=[&](){return scanner.store().acquire();};
        assert(runtime.start());settle();
        // The scan finds 24 more each pass; the pages take the newest table once a beat.
        for(int pass=0;pass<12;++pass){now+=250;scanner.step(now);}
        assert(app.shown()==recon::networks.size());                     // not yet: same beat
        now=2000;scanner.step(now);runtime.step(now,display);settle();
        assert(app.networkTotal()==300 && app.shown()==300);
        // Only the rows in view are built, and they are the ones the list shows.
        const ListWindow w=app.window();assert(w.first==0 && w.count>0 && w.count<=12);
        const std::size_t visible=app.list().layout(app.contentSize()).visible;assert(visible==w.count);
        {const auto t=table();for(std::size_t i=1;i<app.shown();++i)assert(t->rows[app.item(i-1)].signal>=t->rows[app.item(i)].signal);}
        // Dragging to the far end puts nothing in order again.
        const uint32_t orders=app.networkOrders();
        for(int pull=0;pull<400 && app.scrollOffset()<app.scrollLimit();++pull) {
            const Rect v=app.scrollViewport();const auto g=input.generation();const int x=v.x+v.w/2;
            runtime.pointer({PointerPhase::Down,{x,v.y+v.h-6},g});
            for(int y=v.y+v.h-16;y>v.y+6;y-=10){runtime.pointer({PointerPhase::Move,{x,y},g});settle();}
            runtime.pointer({PointerPhase::Up,{x,v.y+6},g});settle();
            const ListWindow at=app.window();assert(at.count<=12 && at.first+at.count<=300);
        }
        assert(app.scrollOffset()==app.scrollLimit() && app.networkOrders()==orders);
        const ListWindow end=app.window();assert(end.first+end.count==300);
        // The last row in view is the weakest network; tapping it opens that network, by what it is, not where it was.
        const std::size_t lastSlot=end.count-1;char name[13];uint32_t id=0;
        {const auto t=table();const auto& r=t->rows[app.item(299)];std::snprintf(name,sizeof name,"%s",r.name[0]?r.name:"HIDDEN");id=r.id;}
        assert(drawn().has(name));
        tap(row(lastSlot));assert(app.page()==A::Network && app.network()==id-1u && !std::strcmp(app.frameModel().title,name));
        assert(drawn().has("BSSID"));
        tap(app.frame().chipControl(size).rect);assert(app.page()==A::Networks && app.scrollOffset()==app.scrollLimit());
        // A beat with no new table changes nothing; a new table is put in order once.
        now+=2000;runtime.step(now,display);settle();assert(app.networkOrders()==orders);
        now+=2000;scanner.step(now);runtime.step(now,display);settle();assert(app.networkOrders()==orders+1);
        // SORT by name, then by channel.
        tap(tab(0));assert(app.tab()==1 && app.scrollOffset()==0);
        {const auto t=table();for(std::size_t i=1;i<app.shown();++i){const char* a=t->rows[app.item(i-1)].name;const char* b=t->rows[app.item(i)].name;
            assert(!b[0] || (a[0] && std::strcmp(a,b)<=0));}}
        tap(tab(0));assert(app.tab()==2);
        {const auto t=table();for(std::size_t i=1;i<app.shown();++i)assert(t->rows[app.item(i-1)].channel<=t->rows[app.item(i)].channel);}
        tap(tab(0));assert(app.tab()==0);
        // FIND narrows the 300 to the names that hold the text.
        tap(tab(1));assert(app.page()==A::Search);
        for(const char* key:{"n","e","t","SPACE","2","5","OK"}) {
            bool found=false;
            for(std::size_t i=0;i<keyboardKeyCount(KeyboardModel{}) && !found;++i) {
                const Control c=app.reconKeyControl(i);
                if(c.label && !std::strcmp(c.label,key)){tap(at(c.rect));found=true;}
            }
            assert(found);
        }
        std::size_t expected=0;
        {const auto t=table();for(std::size_t i=0;i<t->count;++i)expected+=std::strstr(t->rows[i].name,"NET 25")!=nullptr;}
        assert(app.page()==A::Networks && expected>1 && app.shown()==expected && app.window().count<=expected);
        tap(tab(1));assert(app.shown()==300);                            // the button clears the search
        // The filter page counts over the whole table.
        app.open(A::WifiFilter);runtime.resize(size);settle();
        std::size_t open=0;{const auto t=table();for(std::size_t i=0;i<t->count;++i)open+=t->rows[i].security==0;}
        tap(at(app.settings().rowLayout(app.contentSize(),1).row));
        char shown[16];std::snprintf(shown,sizeof shown,"%u/300",static_cast<unsigned>(open));
        assert(app.wifiFilter().security==1 && app.shown()==open && drawn().has(shown));
        std::printf("networks at %dx%d: 300 rows from the scanner's table, %u built per frame, scrolling re-sorts nothing; sort, find, filter and open hold\n",
                    size.width,size.height,static_cast<unsigned>(w.count));
    }
}
