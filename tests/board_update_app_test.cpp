// BOARD UPDATE at the desk (src/board_update_app.h): the page alone, with made-up builds; then inside the
// whole application, where a handheld (no page given) has no row for it and nothing opens it, and a board
// that gives the page has the row beside NODE UPDATE, the taps counted, and the page held while it works.
#include "lookout_app.h"
#include "skateboard/slick.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace skateboard;
using namespace lookout;
using A=BoardUpdateApp;
using K=LookoutApp;
namespace ota=lookout::manager::ota;
namespace {
struct Labels final : Painter {
    int cut=0,count=0;char seen[160][40]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<160)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used){++cut;if(std::getenv("SHOW_CUT"))std::fprintf(stderr,"cut: %s (%d wide, room %d, rect %d,%d %dx%d scale %d used %d)\n",label,static_cast<int>(std::strlen(label))*6*used,r.w,r.x,r.y,r.w,r.h,scale,used);}
    }
    bool has(const char* l) const {for(int i=0;i<count && i<160;++i)if(!std::strcmp(seen[i],l))return true;return false;}
};
ota::Stamp stamp(const char* text) {ota::Stamp s;const bool ok=ota::parseStamp(text,s);assert(ok);(void)ok;return s;}
A::Found good(const char* build,ota::Than than) {A::Found f;f.looked=true;f.stamp=stamp(build);f.than=than;return f;}
A::Found bad(ota::Why why) {A::Found f;f.looked=true;f.why=why;return f;}
}
int main() {
    // ---- The page alone, at the board's size: every word whole. The board's screen is never turned upright, and a
    // handheld's screen is not one the page is ever drawn on (it has no such page): at those a stamp beside its
    // label has no room, and only the models are checked.
    for(Size whole:{Size{480,320},Size{320,480},Size{480,800}}){Input input;A app(input,navBarContent(whole));assert(app.valid() && app.check());}
    for(Size whole:{Size{800,480}}) {
        const Size size=navBarContent(whole);
        Input input;A app(input,size);app.hosted(true);
        assert(app.valid() && app.check());
        auto value=[&](const char* label){
            const auto& m=app.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.rows[i].label,label))return std::string(m.rows[i].value);
            return std::string("(no such row)");
        };
        auto under=[&](const char* label){
            const auto& m=app.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.rows[i].label,label))return std::string(m.rows[i].subtitle?m.rows[i].subtitle:"");
            return std::string("(no such row)");
        };
        auto nowRow=[&]{const auto& m=app.listModel();for(std::size_t i=0;i<m.count;++i)if(m.rows[i].subtitle && !std::strcmp(m.rows[i].subtitle,"NOW"))return std::string(m.rows[i].label);return std::string();};
        auto painted=[&]{Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l;};
        auto counts=[&]{return std::array<uint32_t,4>{app.wantsCard(),app.wantsOnline(),app.wantsUpdate(),app.wantsStop()};};
        using Counts=std::array<uint32_t,4>;

        // Opened: nothing has been looked at, and nothing is asked until a tap.
        app.open();
        A::View view;std::snprintf(view.running,sizeof view.running,"0.3.0-02B441D");app.view(view);
        assert(value("THIS BOARD")=="0.3.0-02B441D" && value("ON THE CARD")=="NOT LOOKED AT" && value("ONLINE")=="NOT LOOKED AT" && nowRow()=="NOTHING ASKED");
        assert(under("ONLINE")=="NODE LINK PAUSES WHILE IT LOOKS");
        {const Labels l=painted();assert(l.has("CHECK CARD") && l.has("CHECK ONLINE") && l.has("UPDATE") && !l.has("STOP"));}
        assert(counts()==(Counts{0,0,0,0}));
        app.perform(SectionApp::RowBase);app.perform(SectionApp::RowBase+1);assert(counts()==(Counts{0,0,0,0}));   // A row is not a button.
        app.perform(SectionApp::Primary);assert(counts()==(Counts{0,0,0,0}));                                       // UPDATE with nothing offered.
        app.perform(A::CheckCard);assert(counts()==(Counts{1,0,0,0}));
        app.perform(A::CheckOnline);assert(counts()==(Counts{1,1,0,0}));
        assert(app.tick(2000) && !app.tick(4000));                                         // Drawn again once for a change, and not after.

        // Checking: only STOP.
        view.now=A::Now::Checking;view.card.checking=true;app.view(view);
        assert(value("ON THE CARD")=="CHECKING" && nowRow()=="CHECKING" && app.inHand());
        {const Labels l=painted();assert(l.has("STOP") && !l.has("CHECK CARD") && !l.has("UPDATE"));}
        app.perform(A::CheckCard);app.perform(A::CheckOnline);assert(counts()==(Counts{1,1,0,0}));
        app.perform(SectionApp::Primary);assert(counts()==(Counts{1,1,0,1}));

        // Each word a look can end in, on its row; and nothing to take.
        const struct {ota::Why why;const char* says;} words[]={{ota::Why::NoCard,"NO CARD"},{ota::Why::NoImage,"NONE"},{ota::Why::BadFile,"BAD FILE"},{ota::Why::NotSigned,"NOT SIGNED"},
            {ota::Why::NotTheSame,"NOT THE SAME"},{ota::Why::NoSlot,"NO SLOT"},{ota::Why::WrongBoard,"NOT THIS BOARD'S"},{ota::Why::TooLarge,"TOO LARGE"},{ota::Why::NoKey,"NO KEY IN THIS BUILD"}};
        for(const auto& w:words) {
            view.now=A::Now::Refused;view.why=w.why;view.card=bad(w.why);app.view(view);
            assert(value("ON THE CARD")==w.says && nowRow()==w.says && !app.canUpdate() && !app.inHand());painted();
            app.perform(SectionApp::Primary);assert(app.wantsUpdate()==0);
        }
        for(const auto& w:{std::pair<ota::Why,const char*>{ota::Why::NoNetwork,"NO NETWORK"},{ota::Why::NotJoined,"NOT JOINED"},{ota::Why::NotFetched,"NOT FETCHED"},{ota::Why::NotSigned,"NOT SIGNED"}}) {
            view.now=A::Now::Refused;view.why=w.first;view.from=ota::Source::Online;view.online=bad(w.first);app.view(view);
            assert(value("ONLINE")==w.second && nowRow()==w.second);painted();
        }
        assert(under("ON THE CARD")=="NOT THIS BUILD'S KEY");                              // The card's row keeps its last word while the other is looked at.

        // The build that is running: said with its stamp, and not offered.
        view.now=A::Now::Refused;view.why=ota::Why::UpToDate;view.from=ota::Source::Card;view.card=bad(ota::Why::UpToDate);view.card.stamp=stamp("0.3.0-02B441D");app.view(view);
        assert(value("ON THE CARD")=="0.3.0-02B441D" && under("ON THE CARD")=="THE BUILD THAT IS RUNNING" && nowRow()=="UP TO DATE" && !app.canUpdate());painted();

        // A later build on the card: offered, and UPDATE is counted once a tap.
        view=A::View{};std::snprintf(view.running,sizeof view.running,"0.3.0-02B441D");
        view.now=A::Now::Offered;view.later=true;view.card=good("0.4.0-0A1B2C3",ota::Than::Later);app.view(view);
        assert(value("ON THE CARD")=="0.4.0-0A1B2C3" && under("ON THE CARD")=="A LATER BUILD" && nowRow()=="READY TO UPDATE" && app.canUpdate());
        {const Labels l=painted();assert(l.has("UPDATE") && l.has("CHECK CARD"));}
        const auto before=counts();
        app.perform(SectionApp::Primary);assert(app.wantsUpdate()==before[2]+1 && app.wantsStop()==before[3]);
        // Not a later build: shown, and UPDATE takes nothing (the cable's own word is the only way).
        view.later=false;view.card=good("0.2.0-576C28D",ota::Than::Earlier);app.view(view);
        assert(under("ON THE CARD")=="AN EARLIER BUILD" && nowRow()=="NOTHING NEWER TO TAKE" && !app.canUpdate());painted();
        app.perform(SectionApp::Primary);assert(app.wantsUpdate()==before[2]+1);
        view.card=good("0.3.0-1111111",ota::Than::Beside);app.view(view);assert(under("ON THE CARD")=="SAME NUMBER, NOT NEWER");
        // While a recording is on nothing is asked, and the page says why.
        view.later=true;view.card=good("0.4.0-0A1B2C3",ota::Than::Later);view.recording=true;app.view(view);
        assert(value("RECORDING")=="STOP IT FIRST" && !app.canUpdate());painted();
        {const auto was=counts();app.perform(SectionApp::Primary);app.perform(A::CheckCard);app.perform(A::CheckOnline);assert(counts()==was);}
        view.recording=false;

        // Fetching, verifying, restarting: only STOP, and at the restart not even that.
        view.now=A::Now::Fetching;view.percent=42;view.from=ota::Source::Online;view.online=good("0.4.0-0A1B2C3",ota::Than::Later);app.view(view);
        assert(nowRow()=="FETCHING 42 %" && app.inHand());{const Labels l=painted();assert(l.has("STOP") && !l.has("UPDATE"));}
        {const auto was=counts();app.perform(SectionApp::Primary);assert(app.wantsStop()==was[3]+1 && app.wantsUpdate()==was[2]);}
        view.now=A::Now::Verifying;view.percent=100;app.view(view);assert(nowRow()=="VERIFYING");painted();
        view.now=A::Now::Restarting;app.view(view);assert(nowRow()=="RESTARTING" && app.inHand());
        {const Labels l=painted();assert(!l.has("STOP") && !l.has("UPDATE") && !l.has("CHECK CARD"));}
        {const auto was=counts();app.perform(SectionApp::Primary);app.perform(A::CheckCard);assert(counts()==was);}

        // After the restart: on trial, then kept.
        view=A::View{};std::snprintf(view.running,sizeof view.running,"0.4.0-0A1B2C3");view.now=A::Now::OnTrial;app.view(view);
        assert(nowRow()=="ON TRIAL" && under("THIS BOARD")=="ON TRIAL: NOT KEPT YET" && !app.inHand());painted();
        view.now=A::Now::Kept;app.view(view);assert(nowRow()=="KEPT" && under("THIS BOARD")=="THE BUILD THAT IS RUNNING");painted();
        // A refusal for what the board is doing.
        view.now=A::Now::Refused;view.why=ota::Why::OnTrial;app.view(view);assert(nowRow()=="ON TRIAL");
        view.why=ota::Why::Stopped;app.view(view);assert(nowRow()=="STOPPED");painted();
        // A build with no way to a network says so and asks nothing.
        view=A::View{};view.network=false;app.view(view);
        assert(value("ONLINE")=="NOT IN THIS BUILD" && value("THIS BOARD")=="UNKNOWN");
        {const auto was=counts();app.perform(A::CheckOnline);assert(counts()==was);}
        // Every word there is fits its row.
        for(unsigned w=0;w<=static_cast<unsigned>(ota::Why::NotFetched);++w){view=A::View{};view.now=A::Now::Refused;view.why=static_cast<ota::Why>(w);view.card=bad(view.why);view.online=bad(view.why);app.view(view);painted();}
        // A stamp as long as one can be.
        {char text[40];ota::Stamp s;s.major=s.minor=s.patch=65535;s.commit=0x0FFFFFFF;A::stampText(text,sizeof text,s);assert(std::strlen(text)==25 && std::strlen(text)<sizeof view.running);
         view=A::View{};view.now=A::Now::Offered;view.card=good("65535.65535.65535-FFFFFFF",ota::Than::Later);std::snprintf(view.running,sizeof view.running,"%s",text);app.view(view);
         assert(value("ON THE CARD")==text);if(whole.width==800)painted();}
    }

    // ---- A handheld's: each look is a start of its own. A build has a row to itself, and every word fits both ways up.
    for(Size whole:{Size{480,320},Size{320,480}}) {
        const Size size=navBarContent(whole);
        Input input;A app(input,size);app.hosted(true);assert(app.valid() && app.check());app.open();
        const auto painted=[&]{Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l;};
        const auto row=[&](std::size_t i){return std::string(app.listModel().rows[i].label);};
        const auto under=[&](std::size_t i){return std::string(app.listModel().rows[i].subtitle);};
        A::View view;view.restarts=true;std::snprintf(view.running,sizeof view.running,"0.5.0-02B441D");app.view(view);
        assert(row(0)=="0.5.0-02B441D" && under(0)=="THIS 3.5\" HANDHELD: RUNNING" && row(1)=="NOT LOOKED AT" && row(3)=="RESTARTS TO LOOK");
        {const Labels l=painted();assert(l.has("CHECK CARD") && l.has("CHECK ONLINE") && !l.has("UPDATE") && !l.has("BACK TO LOOKOUT"));}
        // In Lookout: the two looks are asked for, and nothing else is.
        app.perform(SectionApp::Primary);assert(!app.wantsUpdate() && !app.wantsBack() && !app.wantsStop());
        app.perform(A::CheckCard);app.perform(A::CheckOnline);assert(app.wantsCard()==1 && app.wantsOnline()==1);
        view.recording=true;app.view(view);app.perform(A::CheckCard);assert(app.wantsCard()==1);painted();view.recording=false;
        // In the start of its own: looking, and only STOP.
        view.apart=true;view.now=A::Now::Checking;view.card.checking=true;app.view(view);
        {const Labels l=painted();assert(l.has("STOP") && !l.has("CHECK CARD") && !l.has("BACK TO LOOKOUT"));}
        app.perform(SectionApp::Primary);assert(app.wantsStop()==1 && !app.wantsBack());
        // Nothing there: look again, or back.
        view.now=A::Now::Refused;view.why=ota::Why::NoImage;view.card=bad(ota::Why::NoImage);app.view(view);
        assert(row(1)=="NONE" && under(1)=="CARD: NOTHING FOR A 3.5\" HANDHELD" && row(3)=="NONE" && under(3)=="NOW: SCANNING IS OFF");
        {const Labels l=painted();assert(l.has("BACK TO LOOKOUT") && l.has("CHECK ONLINE") && !l.has("UPDATE"));}
        app.perform(A::CheckOnline);assert(app.wantsOnline()==2);
        app.perform(SectionApp::Primary);assert(app.wantsBack()==1 && !app.wantsUpdate());
        // A later build: UPDATE takes it, and the other button goes back without it.
        view.now=A::Now::Offered;view.later=true;view.card=good("0.6.0-0A1B2C3",ota::Than::Later);app.view(view);
        assert(row(1)=="0.6.0-0A1B2C3" && under(1)=="CARD: A LATER BUILD" && row(3)=="READY TO UPDATE");
        {const Labels l=painted();assert(l.has("UPDATE") && l.has("BACK TO LOOKOUT") && !l.has("CHECK CARD"));}
        app.perform(A::CheckCard);assert(app.wantsBack()==2 && app.wantsCard()==1);
        app.perform(SectionApp::Primary);assert(app.wantsUpdate()==1 && app.wantsBack()==2);
        view.now=A::Now::Fetching;view.percent=45;app.view(view);assert(row(3)=="FETCHING 45 %");painted();
        view.now=A::Now::Restarting;app.view(view);{const Labels l=painted();assert(!l.has("STOP") && !l.has("BACK TO LOOKOUT"));}
        // Every reason there is, and the longest stamp there can be.
        for(unsigned w=0;w<=static_cast<unsigned>(ota::Why::NotFetched);++w)for(const bool apart:{false,true}) {
            view=A::View{};view.restarts=true;view.apart=apart;view.now=A::Now::Refused;view.why=static_cast<ota::Why>(w);view.card=bad(view.why);view.online=bad(view.why);
            std::snprintf(view.running,sizeof view.running,"65535.65535.65535-FFFFFFF");app.view(view);painted();
        }
        view=A::View{};view.restarts=true;view.now=A::Now::OnTrial;app.view(view);assert(row(3)=="ON TRIAL" && under(0)=="THIS 3.5\" HANDHELD: ON TRIAL");painted();
        view.now=A::Now::Kept;app.view(view);assert(row(3)=="KEPT");
    }
    // ---- Inside the application.
    for(Size whole:{Size{800,480},Size{480,320}}) {
        // A host that gives no page. SETTINGS has no row for it, its action does nothing, and nothing shows it.
        {
            Input input;K app(input,whole,{});assert(app.valid());
            app.perform(K::OpenMenu);app.perform(K::MenuBase+1);assert(app.child()==K::Settings);
            app.perform(SettingsApp::PageBase+SettingsApp::Nodes);
            const auto& m=app.settings().listModel();
            assert(m.count==6 && m.items[1].action==SettingsApp::OpenNodeUpdate && !std::strcmp(m.items[2].label,"SHARE POSITION"));
            for(std::size_t i=0;i<m.count;++i)assert(std::strcmp(m.items[i].label,"BOARD UPDATE") && m.items[i].action!=SettingsApp::OpenBoardUpdate);
            Labels l;app.paint(l,whole,app.theme());assert(!l.has("BOARD UPDATE"));
            app.perform(SettingsApp::OpenBoardUpdate);assert(app.child()==K::Settings && !app.onBoardUpdate());
            app.showBoardUpdate();assert(app.child()==K::Settings && !app.onBoardUpdate() && !app.boardUpdate());
            app.holdBoardUpdate(true);app.perform(K::BarHome);assert(app.child()==K::None);                  // Held with no page holds nothing.
            for(uint32_t now=0;now<10000;now+=2000)app.tick(now);                                           // And its clock ticks without one.
            app.resized(whole);
        }
        // The 4.3" board: it gives the page.
        Input input;K app(input,whole,{});assert(app.valid());
        A page(input,navBarContent(whole));assert(page.valid());
        app.boardUpdate(&page);assert(app.boardUpdate()==&page);
        app.perform(K::OpenMenu);app.perform(K::MenuBase+1);app.perform(SettingsApp::PageBase+SettingsApp::Nodes);
        {
            const auto& m=app.settings().listModel();
            assert(m.count==7 && m.items[1].action==SettingsApp::OpenNodeUpdate && m.items[2].action==SettingsApp::OpenBoardUpdate && !std::strcmp(m.items[2].label,"BOARD UPDATE"));
            assert(!std::strcmp(m.items[3].label,"SHARE POSITION") && !std::strcmp(m.items[6].label,"TAKE ALL"));
            Labels l;app.paint(l,whole,app.theme());assert(l.has("BOARD UPDATE") && l.has("NODE UPDATE") && l.cut==0);
            // The rows under it still switch what they name.
            const bool shared=app.settings().sharePosition();
            app.perform(SettingsApp::actionFor(3));assert(app.settings().sharePosition()==!shared);
            app.perform(SettingsApp::actionFor(3));assert(app.settings().sharePosition()==shared);
            const bool passive=app.settings().listenOnly();
            app.perform(SettingsApp::actionFor(4));assert(app.settings().listenOnly()==!passive);app.perform(SettingsApp::actionFor(4));
        }
        // Opened from its row; back leads to SETTINGS; the taps are counted for the firmware.
        app.perform(SettingsApp::OpenBoardUpdate);assert(app.child()==K::BoardUpdate && app.onBoardUpdate());
        {Labels l;app.paint(l,whole,app.theme());assert(l.has("BOARD UPDATE") && l.has("CHECK CARD") && l.has("CHECK ONLINE") && l.has("UPDATE") && l.cut==0);}
        app.perform(A::CheckCard);assert(page.wantsCard()==1);
        app.perform(A::CheckOnline);assert(page.wantsOnline()==1);
        app.perform(skateboard::exitAction);assert(app.child()==K::Settings);
        // From anywhere, when the firmware has something in hand; and any way out is seen.
        app.perform(K::BarHome);assert(!app.onBoardUpdate());app.showBoardUpdate();assert(app.onBoardUpdate());
        app.perform(K::BarHome);assert(!app.onBoardUpdate());app.showBoardUpdate();
        A::View view;view.now=A::Now::Fetching;view.percent=10;page.view(view);
        assert(app.tick(4000000));                                                         // The page's change is the application's to draw.
        // Held: nothing leads away; STOP is still the page's.
        app.holdBoardUpdate(true);
        for(const skateboard::Action away:{skateboard::exitAction,skateboard::Action(K::BarHome),skateboard::Action(K::BarAlerts),skateboard::Action(K::BarNearby),
                                           skateboard::Action(K::BarDrive),skateboard::Action(K::OpenFiles),skateboard::Action(K::OpenStatus),skateboard::Action(K::DismissAlert),
                                           skateboard::Action(SectionApp::Navigate),skateboard::Action(K::OpenMenu)}) {
            app.perform(away);assert(app.onBoardUpdate());
        }
        app.perform(SectionApp::Primary);assert(page.wantsStop()==1 && app.onBoardUpdate());
        app.holdBoardUpdate(false);
        app.perform(K::BarHome);assert(!app.onBoardUpdate() && app.child()==K::None);
        // NODE UPDATE is where it was, and is not this page.
        app.perform(K::OpenMenu);app.perform(K::MenuBase+1);app.perform(SettingsApp::OpenNodeUpdate);assert(app.child()==K::NodeUpdate && !app.onBoardUpdate());
        app.perform(skateboard::exitAction);
        // The page taken away again while it shows: the application is not left on it.
        app.perform(SettingsApp::OpenBoardUpdate);assert(app.onBoardUpdate());
        app.boardUpdate(nullptr);assert(!app.onBoardUpdate() && app.child()==K::None);
        app.tick(4002000);app.resized(whole);
    }
    std::puts("board update page: all desk tests passed");
}
