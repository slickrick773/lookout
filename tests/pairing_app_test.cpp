// PAIRING at the desk (src/pairing_app.h): the page alone at every size it is shown at; its taps put to a board with a
// made-up store; and inside the application, with its row in SETTINGS and the word beside it. The keys are made up.
#include "lookout_app.h"
#include "hand_over.h"
#include "name_watchlist.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
using namespace skateboard;
using namespace lookout;
using A=PairingApp;
using K=LookoutApp;
using S=pairing::State;
namespace {
struct Labels final : Painter {
    int cut=0;std::string all;std::vector<Rect> places;                         // Where each word went, whatever it says.
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        all+=label;all+='\n';places.push_back(r);
        const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;std::fprintf(stderr,"cut: %s (%dx%d, scale %d)\n",label,r.w,r.h,scale);}
    }
    bool has(const char* l) const {return ("\n"+all).find(std::string("\n")+l+"\n")!=std::string::npos;}
};
struct Made final : pairing::Host {
    bool has=false,refuse=false;uint8_t key[32]{};uint32_t begun=0;uint8_t switches=0,seed=1;
    bool readKey(uint8_t* k,bool& there) override {there=has;std::memcpy(k,key,32);return true;}
    bool writeKey(const uint8_t* k) override {if(refuse)return false;std::memcpy(key,k,32);return has=true;}
    bool eraseKey() override {if(refuse)return false;has=false;return true;}
    bool readStart(uint32_t& s) override {s=begun;return true;}
    bool writeStart(uint32_t s) override {if(refuse)return false;begun=s;return true;}
    bool readSwitches(uint8_t& s) override {s=switches;return true;}
    bool writeSwitches(uint8_t s) override {if(refuse)return false;switches=s;return true;}
    void random(uint8_t* o,std::size_t n) override {for(std::size_t i=0;i<n;++i)o[i]=static_cast<uint8_t>(seed+7*i);++seed;}
    uint32_t clock() override {return 0;}
    bool lock(const uint8_t*,uint32_t) override {return true;}
    void shut() override {}
    void open() override {}
    uint32_t digits() override {return 4000u+key[0];}
    void say(const char*) override {}
};
Action act(const A& a,A::Row r) {const int at=a.place(r);assert(at>=0);return SectionApp::settingAction(static_cast<std::size_t>(at));}
std::string value(const A& a,A::Row r) {const int at=a.place(r);return at<0?"(none)":a.settingsModel().items[at].value;}
}
int main() {
    for(Size whole:{Size{480,320},Size{320,480},Size{800,480}}) {
        const Size size=navBarContent(whole);Input input;A app(input,size);app.hosted(true);
        assert(app.valid() && app.check());
        const auto painted=[&]{Labels l;app.paint(l,size,app.theme());assert(!l.cut);return l;};
        Made made;pairing::Board board(made,pairing::Kind::Manager);board.start();PairingDesk desk;pairing::Seen seen;uint32_t now=1000;
        const auto turn=[&]{desk.step(board,app,seen,true,now);app.tick(now);assert(app.check());};
        turn();app.open();
        // No key: one row to make it, none to give, forget or hold to.
        assert(value(app,A::Row::Key)=="NONE" && app.place(A::Row::Give)<0 && app.place(A::Row::Forget)<0 && app.place(A::Row::PairedOnly)<0 && app.place(A::Row::Alerts)>=0);painted();
        // The first key is asked first as well: CANCEL and the back arrow make none.
        for(Action no:{Action(SectionApp::No),Action(SectionApp::Navigate)}){app.perform(act(app,A::Row::NewKey));assert(app.route()==A::AskFirst && painted().has("NO BOARD PAIRED YET?"));app.perform(no);turn();assert(app.route()==A::Main && board.state()==S::Open);}
        app.perform(act(app,A::Row::NewKey));turn();assert(board.state()==S::Open);app.perform(SectionApp::Yes);turn();assert(board.locked() && value(app,A::Row::Key)=="004 001");painted();
        assert(app.route()==A::Main && app.place(A::Row::SetUp)<0);              // The 4.3" board has nothing to set up.
        // Paired and open nodes.
        seen.paired=5;turn();assert(value(app,A::Row::Nodes)=="5");seen.open=12;seen.paired=20;turn();assert(value(app,A::Row::Nodes)=="20, 12 OPEN");painted();
        // GIVE KEY: a minute, counted down, and ended by a second tap.
        app.perform(act(app,A::Row::Give));turn();assert(value(app,A::Row::Give)=="60 SEC" && board.givingMs(now));painted();
        now+=18500;turn();assert(value(app,A::Row::Give)=="42 SEC");
        app.perform(act(app,A::Row::Give));turn();assert(value(app,A::Row::Give)=="START" && !board.givingMs(now));
        app.perform(act(app,A::Row::Give));turn();now+=pairing::giveMs;turn();assert(value(app,A::Row::Give)=="START");
        // The switches.
        app.perform(act(app,A::Row::PairedOnly));turn();assert(board.pairedOnly() && app.settingsModel().items[app.place(A::Row::PairedOnly)].on);
        app.perform(act(app,A::Row::Alerts));turn();assert(!board.alerts());
        // Another key near, for half a minute after it was last heard.
        seen.otherKey=3;turn();assert(value(app,A::Row::Near)=="ANOTHER KEY");painted();now+=PairingDesk::nearMs;turn();assert(app.place(A::Row::Near)<0);
        // A new key when there is one, and FORGET, are asked first. CANCEL and the back arrow do nothing.
        const std::string was=value(app,A::Row::Key);
        for(Action no:{Action(SectionApp::No),Action(SectionApp::Navigate)})for(A::Row r:{A::Row::NewKey,A::Row::Forget}) {
            app.perform(act(app,r));assert(app.route()!=A::Main);painted();app.perform(no);turn();assert(app.route()==A::Main && value(app,A::Row::Key)==was);
        }
        app.perform(act(app,A::Row::NewKey));app.perform(SectionApp::Yes);turn();assert(value(app,A::Row::Key)=="004 002");
        // A store that refuses: said, and the key stays.
        made.refuse=true;app.perform(act(app,A::Row::Forget));app.perform(SectionApp::Yes);turn();assert(app.view().failed && board.state()==S::Shut && value(app,A::Row::Key)=="NOT READ");painted();
        made.refuse=false;app.perform(act(app,A::Row::Forget));app.perform(SectionApp::Yes);turn();assert(!app.view().failed && value(app,A::Row::Key)=="NONE");
        // A handheld has no switch for its alerts: it says none.
        desk.step(board,app,seen,false,now);assert(app.place(A::Row::Alerts)<0);
        // The most rows there can be.
        A::View v;v.state=S::Locked;v.digits=999999;v.giving=60;v.given=99;v.manager=v.otherNear=true;v.paired=v.open=32;app.view(v);assert(app.settingsModel().count==8 && value(app,A::Row::Key)=="999 999");painted();
    }
    for(Size whole:{Size{480,320},Size{320,480}}) {      // A handheld with no key beside paired boards, from the hearing to the two switches.
        const Size size=navBarContent(whole);Input input;K app(input,whole,{});A page(input,size);app.pairing(&page);
        Made made;pairing::Board board(made,pairing::Kind::Handheld);board.start();PairingDesk desk;pairing::Seen seen;uint32_t now=1000;
        const auto turn=[&]{now+=1000;desk.step(board,page,seen,false,now);app.pairingState(board.state(),desk.notPaired());app.tick(now);assert(page.check());};
        const auto painted=[&]{Labels l;app.paint(l,whole,app.theme());assert(!l.cut);return l;};
        K::Power power;power.nodesOn=true;power.wifiPasses=power.blePasses=1;app.power(power,now);turn();assert(!app.notPaired());
        // One that passes by is not said; ones that stay are, on Home and on NODES, and by no bar over the page.
        seen.otherKey=1;turn();seen.otherKey=2;turn();assert(!app.notPaired());now+=PairingDesk::nearMs;turn();seen.otherKey=4;turn();assert(!app.notPaired());
        seen.otherKey=5;turn();assert(app.notPaired() && app.notices().empty());
        assert(painted().has("NOT PAIRED") && painted().has("PAIRED BOARDS NEARBY") && !painted().has("TAP TO FIX"));
        app.perform(K::OpenNodes);app.perform(ConnectionsApp::ToggleNodes);assert(app.settings().nodes() && painted().has("NOT PAIRED"));
        app.perform(ConnectionsApp::ToggleNodes);assert(!app.settings().nodes() && !painted().has("NOT PAIRED"));app.perform(exitAction);
        app.perform(SettingsApp::OpenPairing);assert(app.child()==K::Pairing && app.notices().empty());
        // NEW KEY there stops: the others' key is wanted, and one of its own would say PAIRED and hear nobody.
        page.perform(act(page,A::Row::NewKey));assert(page.route()==A::AskFirst && painted().has("PAIRED BOARDS NEARBY") && painted().has("NOT MINE"));
        page.perform(SectionApp::No);turn();assert(board.state()==S::Open);
        // The key by cable: offered the two switches at once, with neither on. NOT NOW leaves the row.
        app.perform(exitAction);assert(!app.settings().nodes() && !app.settings().sharePosition());
        const uint8_t theirs[32]={9,8,7,6,5,4,3,2,1,1,2,3,4,5,6,7,8,9,1,2,3,4,5,6,7,8,9,1,2,3,4,5};
        assert(board.take(theirs,1000));turn();
        assert(!app.notPaired() && page.offered() && app.notices().size()==1 && painted().has("TAP TO SET UP"));
        app.perform(SettingsApp::OpenPairing);assert(app.child()==K::Pairing && page.route()==A::AskSetUp && painted().has("WORK WITH THE OTHERS?"));
        app.perform(SectionApp::No);turn();assert(page.route()==A::Main && !page.offered() && !app.settings().nodes() && value(page,A::Row::SetUp)=="TURN ON");painted();
        const auto rows=page.settingsModel().count;
        app.perform(act(page,A::Row::SetUp));turn();
        assert(app.settings().nodes() && app.settings().sharePosition() && !app.settings().takeAll() && page.place(A::Row::SetUp)<0 && page.settingsModel().count==rows-1);painted();
        // The other key's frames, heard before it was given, are not called another key now.
        assert(page.place(A::Row::Near)<0);
        // A start with the key and a switch off: the row, and no asking.
        A later(input,size);PairingDesk desk2;later.switches(true,false);desk2.step(board,later,seen,false,now);later.open();
        assert(later.route()==A::Main && !later.offered() && later.place(A::Row::SetUp)>=0);
        // A key made on the handheld itself: no asking either, for the others have not got it yet.
        assert(board.forget());A own(input,size);PairingDesk desk3;desk3.step(board,own,seen,false,now);own.open();
        own.perform(act(own,A::Row::NewKey));own.perform(SectionApp::Yes);desk3.step(board,own,seen,false,now);assert(board.locked() && !own.offered() && own.route()==A::Main && own.place(A::Row::SetUp)>=0);
        // The most rows a handheld can have.
        A::View v;v.state=S::Locked;v.digits=999999;v.giving=60;v.given=99;v.otherNear=true;v.paired=v.open=32;own.view(v);assert(own.settingsModel().count==8);
    }
    {   // The 4.3" board, with a handheld near it that has no key: said on Home and on PAIRING. With PAIRED ONLY on as well.
        const Size whole{800,480},size=navBarContent(whole);Input input;K app(input,whole,{});app.managerBoard();A page(input,size);app.pairing(&page);
        Made made;pairing::Board board(made,pairing::Kind::Manager);board.start();assert(board.makeKey());PairingDesk desk;pairing::Seen seen;uint32_t now=1000;
        const auto turn=[&]{now+=1000;desk.step(board,page,seen,true,now);app.pairingState(board.state(),desk.notPaired());app.tick(now);};
        const auto painted=[&]{Labels l;app.paint(l,whole,app.theme());assert(!l.cut);return l;};
        turn();assert(!app.notPaired());
        for(int i=0;i<4;++i){++seen.clearPlaces;turn();}
        assert(app.notPaired() && painted().has("3.5\" HANDHELD NOT PAIRED") && painted().has("IT HAS NO KEY") && painted().has("NOW  3.5\" HANDHELD NOT PAIRED"));
        assert(value(page,A::Row::Near)=="NOT PAIRED" && page.place(A::Row::SetUp)<0);
        app.perform(SettingsApp::OpenPairing);painted();app.perform(exitAction);
        now+=PairingDesk::nearMs;turn();assert(!app.notPaired() && !painted().has("3.5\" HANDHELD NOT PAIRED"));
        assert(board.setPairedOnly(true));for(int i=0;i<4;++i){++seen.clearPlaces;turn();}assert(app.notPaired());       // PAIRED ONLY on: said just the same.
        now+=PairingDesk::nearMs;turn();assert(!app.notPaired());
        // Another set's key near does not make this board one that is not paired.
        now+=PairingDesk::nearMs;turn();assert(board.setPairedOnly(false));for(int i=0;i<4;++i){++seen.otherKey;turn();}
        assert(!app.notPaired());
    }
    int everScale=0,everTile=0,everCount=0;                              // The 4.3" board's Home, the same with one alert or two and at every text size.
    for(Size whole:{Size{800,480},Size{480,320},Size{320,480}})for(unsigned alerts:{1u,2u})for(uint8_t text:{0,1,2}) {      // Alerts have Home's band: NOT PAIRED is over the counts and on a tile, and takes no room of its own.
        const bool manager=whole.width==800;const char* words=manager?"3.5\" HANDHELD NOT PAIRED":"NOT PAIRED";
        Input input;LookoutFeeds feeds{};static const recon::Watchlist list{nullptr,0,nullptr,0,nameWatchShippedEntries,nameWatchShipped};feeds.watchlist=&list;K app(input,whole,feeds);{auto v=app.settings().values();v.textSize=text;app.loadSettings(v);}if(manager)app.managerBoard();A page(input,navBarContent(whole));app.pairing(&page);
        const auto painted=[&]{Labels l;app.paint(l,whole,app.theme());assert(!l.cut);return l;};
        uint32_t now=60000;K::Power power;power.wifiPasses=power.blePasses=1;app.power(power,now);app.tick(now);
        namespace nl=skateboard::core::nodelink;
        for(unsigned i=0;i<alerts;++i){nl::Alert a;a.level=nl::AlertHigh;a.radio=nl::AlertWifi;a.marks=nl::AlertOffList;a.entry=told::DeauthFlood;a.address[0]=2;a.address[5]=uint8_t(i+1);a.signal=-50;a.number=uint16_t(i+1);assert(app.managerTold(a,0,now));}
        app.tick(now+=2000);
        const S state=manager?S::Locked:S::Open;const auto waiting=app.notices().size();app.pairingState(state,true);
        assert(app.notices().size()==waiting);                     // It brings no bar of its own.
        if(manager){power.nodesOn=true;power.nodes=1;app.power(power,now);}                                   // A node's joining brings the bar.
        unsigned bars=0,bare=0;int tileHigh=0,countHigh=0,scale=0;if(manager)for(int i=0;i<30 && !(bars && bare);++i) {                       // Bar or no bar, one alert or two: the 4.3" board's page is whole, and clear of its buttons.
            const OverviewScreen home(app.overviewModel());const auto at=home.layout(FrameScreen(app.frameModel(),home).contentSize(navBarContent(whole)),app.homeScale());
            (app.bannerShown()?bars:bare)++;if(!scale){scale=app.homeScale();tileHigh=at.tile[0].h;countHigh=at.count[0].h;}
            assert(app.homeScale()==scale && at.tile[0].h==tileHigh && at.count[0].h==countHigh);                // And its tiles one size throughout.
            assert(at.tile[0].h>0 && at.tile[0].y+at.tile[0].h<=at.button[0].y && app.homeScale()==3 && (!app.bannerShown() || bannerBounds(whole).y+bannerBounds(whole).h-(navBarContent(whole).height-FrameScreen(app.frameModel(),home).contentSize(navBarContent(whole)).height)-at.band.y<=4) && painted().has("PAIRING"));app.tick(now+=1000);
        }
        assert(!manager || (bars && bare));if(manager){if(!everScale){everScale=scale;everTile=tileHigh;everCount=countHigh;}assert(scale==everScale && tileHigh==everTile && countHigh==everCount);}
        for(int i=0;i<30 && (app.notices().size() || app.bannerShown());++i)app.tick(now+=1000);            // Every notice has had its time: what is left is the page.
        assert(app.notices().empty());
        const auto l=painted();assert(l.has("DEAUTH FLOOD") && l.has((std::string("NOW  ")+words).c_str()));
        // The tiles are on the 4.3" board's page always, and on a handheld's but for two high alerts or its large text: the tile then says it too.
        const bool tiles=[&]{const OverviewScreen home(app.overviewModel());return home.layout(FrameScreen(app.frameModel(),home).contentSize(navBarContent(whole)),app.homeScale()).tile[0].h>0;}();
        assert((tiles || (!manager && (alerts==2 || text==2))) && l.has("PAIRING")==tiles && l.has("DRIVE") && app.overviewModel().tiles[0].action==SettingsApp::OpenPairing && app.overviewModel().secondaryVisible==(alerts==2 && !manager) && (std::strstr(app.overviewModel().detail,"+1 MORE HIGH")!=nullptr)==(alerts==2 && manager));
        if(alerts==1){app.perform(SettingsApp::OpenPairing);assert(app.child()==K::Pairing);app.perform(exitAction);}
        app.pairingState(state,false);app.tick(now+=2000);
        {   // The same page without it: every word where it was. A box is as wide as its word.
            const auto was=painted();assert(was.places.size()==l.places.size() && !was.has("PAIRING"));
            for(std::size_t i=0;i<l.places.size();++i)assert(was.places[i].x==l.places[i].x && was.places[i].y==l.places[i].y && was.places[i].h==l.places[i].h);
        }
        assert(!painted().has(words) && !painted().has((std::string("NOW  ")+words).c_str()));
    }
    for(Size whole:{Size{800,480},Size{480,320},Size{320,480}}) {      // In the application: beside BOARD UPDATE where there is one, and every row under it still its own.
        for(bool update:{false,true}) {
            Input input;K app(input,whole,{});A page(input,navBarContent(whole));BoardUpdateApp board(input,navBarContent(whole));
            const auto nodes=[&]{app.perform(K::OpenMenu);app.perform(K::MenuBase+1);app.perform(SettingsApp::PageBase+SettingsApp::Nodes);};
            nodes();const auto& m=app.settings().listModel();
            for(std::size_t i=0;i<m.count;++i)assert(std::strcmp(m.items[i].label,"PAIRING"));
            app.perform(SettingsApp::OpenPairing);assert(app.child()==K::Settings);
            if(update)app.boardUpdate(&board);
            app.pairing(&page);const std::size_t at=update?3:2;
            assert(m.count==(update?8u:7u) && !std::strcmp(m.items[at].label,"PAIRING") && !std::strcmp(m.items[at].value,"NO KEY"));
            app.pairingState(S::Locked);assert(!std::strcmp(m.items[at].value,"PAIRED") && !std::strcmp(m.items[at+1].hint,"+ SCANS, TO PAIRED BOARDS"));
            {Labels l;app.paint(l,whole,app.theme());assert(!l.cut);}
            const bool passive=app.settings().listenOnly(),share=app.settings().sharePosition();
            app.perform(m.items[at+1].action);assert(app.settings().sharePosition()!=share && app.settings().listenOnly()==passive);
            app.perform(m.items[at+2].action);assert(app.settings().listenOnly()!=passive);
            app.perform(m.items[at+4].action);assert(app.settings().standing()==2);
            app.perform(SettingsApp::OpenPairing);assert(app.child()==K::Pairing);
            {Labels l;app.paint(l,whole,app.theme());assert(!l.cut && l.has("PAIRING"));}
            app.perform(exitAction);assert(app.child()==K::Settings);
        }
        // NODES: an open node is marked so in the roster and on its own page, and none is on a board with no key.
        Input input;ConnectionsApp list(input,navBarContent(whole));NodeDiagnostics d[2];d[0].id[2]=1;d[1].id[2]=2;d[0].askedBluetooth=true;
        using P=NodeDiagnostics::Pair;list.diagnostics(d,2);{Labels l;list.paint(l,navBarContent(whole),list.theme());assert(l.all.find("OPEN")==std::string::npos);}
        d[0].pair=P::Paired;d[1].pair=P::Open;list.diagnostics(d,2);{Labels l;list.paint(l,navBarContent(whole),list.theme());assert(l.all.find("OPEN")!=std::string::npos);}
    }
    {   // A handheld's asking (src/hand_over.h): every two seconds until it is answered, and again when the answers stop.
        handover::Ask ask;assert(ask.due(0) && !ask.due(1999) && ask.due(2000));ask.answered(2100);
        for(uint32_t t=2100;t<2100+handover::Ask::quietMs;t+=100)assert(!ask.due(t));
        assert(ask.due(2100+handover::Ask::quietMs));
        handover::link::LookingNow l;l.standing=handover::link::StandingOff;assert(handover::handheldAsks(l));l.standing=handover::link::StandingOn;assert(!handover::handheldAsks(l));l.standing=handover::link::standingBefore;assert(!handover::handheldAsks(l));
    }
    {   // One green over the whole header when all is well, a handheld whose nodes another board runs included; amber with nobody running any.
        Input input;static const recon::Watchlist list{nullptr,0,nullptr,0,nameWatchShippedEntries,nameWatchShipped};LookoutFeeds feeds{};feeds.watchlist=&list;K app(input,{480,320},feeds);K::Power p;p.battery=90;p.card=1;p.gps=true;p.fix=1;p.satellites=8;p.nodesOn=true;p.managerNear=true;p.wifiPasses=p.blePasses=1;
        app.power(p,1000);
        for(int i:{0,2,3,4})assert(handheld::headerSymbols()[i].role==skateboard::Role::Success);
        // And no page says otherwise: Home's band and tile, NODES, STATUS, on one working for the 4.3" board.
        for(int i=2;i<8;++i){++p.wifiPasses;++p.blePasses;app.power(p,1000u*i);app.tick(1000u*i);}
        const auto painted=[&]{Labels l;app.paint(l,{480,320},app.theme());return l;};
        if(painted().has("WAIT") || painted().has("CHECK SCAN"))std::fprintf(stderr,"Home says:\n%s",painted().all.c_str());
        assert(!painted().has("WAIT") && !painted().has("CHECK SCAN") && painted().has("CLEAR"));
        app.perform(K::OpenNodes);assert(painted().all.find("WAITING")==std::string::npos);app.perform(exitAction);
        p.managerNear=false;app.power(p,9000);app.tick(9000);assert(painted().has("WAIT"));assert(handheld::headerSymbols()[0].role==skateboard::Role::Warning);
        p.nodes=12;p.nodeScan=NodeScanState::Healthy;app.power(p,10000);assert(handheld::headerSymbols()[0].role==skateboard::Role::Success);
        p.nodesOn=false;app.power(p,11000);assert(handheld::headerSymbols()[0].role==skateboard::Role::Muted);
    }
    std::printf("pairing page: made, given for a minute, forgotten and asked first; its row, and an open node's mark; a handheld with no key told so, kept from a key of its own, and set up at one tap\n");
}
