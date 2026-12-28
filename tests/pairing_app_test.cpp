// PAIRING at the desk (src/pairing_app.h): the page alone at every size it is shown at; its taps put to a board with a
// made-up store; and inside the application, with its row in SETTINGS and the word beside it. The keys are made up.
#include "lookout_app.h"
#include "hand_over.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using namespace skateboard;
using namespace lookout;
using A=PairingApp;
using K=LookoutApp;
using S=pairing::State;
namespace {
struct Labels final : Painter {
    int cut=0;std::string all;
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        all+=label;all+='\n';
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
        app.perform(act(app,A::Row::NewKey));turn();assert(board.locked() && value(app,A::Row::Key)=="004 001");painted();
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
    std::printf("pairing page: made, given for a minute, forgotten and asked first; its row, and an open node's mark\n");
}
