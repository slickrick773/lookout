#pragma once
#include "board_names.h"
#include "pairing.h"
#include "section_app.h"
namespace lookout {
// SETTINGS > NODES + PHONE > PAIRING: the owner's key, on a board with a screen (src/pairing.h). The page says whether this
// board has one and the six digits that stand for it, gives it by cable for a minute, forgets it, and makes a new one;
// how many nodes are paired and how many are still open; and the switches that go with it.
//
// Nothing of the key itself is ever here. The page holds counts and words; PairingDesk, below, is what acts on the taps.
class PairingApp final : public SectionApp {
public:
    enum Page : uint32_t {Main=1,AskNew,AskForget,AskFirst,AskSetUp};
    enum class Row : uint8_t {Key,Give,SetUp,Nodes,PairedOnly,Alerts,NewKey,Forget,Near};
    struct View {
        pairing::State state=pairing::State::Open;
        uint32_t digits=0;
        uint8_t giving=0;                          // Seconds left of the minute, or nought.
        uint8_t given=0;                           // Boards given it since GIVE KEY was pressed.
        bool pairedOnly=false;
        bool manager=false,alerts=true;            // The 4.3" board: whether it says its alerts to the handhelds near it.
        uint8_t paired=0,open=0;                   // Nodes here now: with this key, and without.
        bool otherNear=false;                      // Boards of another key heard lately.
        bool clearNear=false;                      // With a key: a board with none is near, and is not taken.
        bool failed=false;                         // The last thing asked was not saved.
        bool operator==(const View& o) const {
            return state==o.state && digits==o.digits && giving==o.giving && given==o.given && pairedOnly==o.pairedOnly && manager==o.manager && alerts==o.alerts &&
                   paired==o.paired && open==o.open && otherNear==o.otherNear && clearNear==o.clearNear && failed==o.failed;
        }
    };
    PairingApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void open() {page_=offer_ && canSetUp()?AskSetUp:Main;scroll()=0;rebuild();}
    void view(const View& now) {
        if(known_ && now==view_)return;
        // Given its key by cable, a handheld that is not set to work with the others is offered it once. Not for a key
        // made here: the others have not got that one yet.
        const bool given=known_ && !now.manager && now.state==pairing::State::Locked && view_.state==pairing::State::Open && !madeHere_;
        if(now.state==pairing::State::Locked || now.failed)madeHere_=false;
        known_=true;view_=now;moved_=true;
        if(given){offer_=true;if(canSetUp())page_=AskSetUp;}
        rebuild();
    }
    // NODES and SHARE POSITION as they are set, which are the application's: what SET UP is to switch on.
    void switches(bool nodes,bool share) {if(nodes==nodes_ && share==share_)return;nodes_=nodes;share_=share;if(page_==AskSetUp && !canSetUp())page_=Main;moved_=true;rebuild();}
    // SET UP waits to be answered: said by the application when another page is open.
    bool offered() const {return offer_ && canSetUp();}
    // Whether this is a paired handheld with either still off: the 4.3" board has nothing of the kind to switch on.
    bool canSetUp() const {return !view_.manager && view_.state==pairing::State::Locked && (!nodes_ || !share_);}
    const View& view() const {return view_;}
    // Each tap is counted; the board acts when a count moves.
    struct Wants {
        uint32_t newKey=0,give=0,forget=0,pairedOnly=0,alerts=0,setUp=0;
    };
    const Wants& wants() const {return wants_;}
    // Where a row is now, for the desk: its place among those shown, or -1.
    int place(Row row) const {for(std::size_t i=0;i<shown_;++i)if(rowsShown_[i]==row)return static_cast<int>(i);return -1;}
    // The word beside PAIRING in SETTINGS.
    static const char* word(pairing::State state) {return state==pairing::State::Locked?"PAIRED":state==pairing::State::Shut?"NO LINK":"NO KEY";}

protected:
    uint32_t pageId() const override {return page_;}
    bool first() const override {return page_==Main;}
    Kind kind() const override {return page_==Main?Kind::Settings:Kind::Dialog;}
    void build() override {
        using K=skateboard::SettingKind;using S=pairing::State;
        if(page_==AskNew){title("NEW KEY");ask("MAKE A NEW KEY?","EVERY OTHER BOARD IS THEN PAIRED AGAIN","NEW KEY");return;}
        // The first key of a set. A second handheld given one of its own here says PAIRED, and hears none of the others: so it is
        // asked, and the way to do it is said. With boards of a key heard near, NO is the answer unless they are somebody else's.
        if(page_==AskFirst){title("NEW KEY");if(view_.otherNear)ask("PAIRED BOARDS NEARBY","YOURS? USE GIVE KEY ON ONE","NOT MINE");else ask("NO BOARD PAIRED YET?","IF ONE IS: GIVE KEY ON IT","NEW KEY");return;}
        if(page_==AskSetUp){title("PAIRED");ask("WORK WITH THE OTHERS?","NODES AND SHARE POSITION GO ON","TURN ON","NOT NOW");return;}
        if(page_==AskForget){title("FORGET KEY");ask("FORGET THE KEY?","THIS BOARD THEN TALKS UNLOCKED","FORGET");return;}
        title("PAIRING");shown_=0;
        const bool locked=view_.state==S::Locked;
        if(locked)add(Row::Key,"KEY",K::Info,text("%03lu %03lu",static_cast<unsigned long>(view_.digits/1000%1000),static_cast<unsigned long>(view_.digits%1000)),
                      view_.failed?"NOT SAVED, TRY AGAIN":"THE SAME ON EVERY BOARD");
        else if(view_.state==S::Shut)add(Row::Key,"KEY",K::Info,"NOT READ","NOTHING IS SENT OR TAKEN",false,R::Danger);
        else add(Row::Key,"KEY",K::Info,"NONE",view_.failed?"NOT SAVED, TRY AGAIN":"THE BOARDS TALK UNLOCKED",false,R::Warning);
        if(locked) {
            if(view_.giving)add(Row::Give,"GIVE KEY",K::Command,text("%u SEC",static_cast<unsigned>(view_.giving)),view_.given?text("GIVEN %u TIME%s",static_cast<unsigned>(view_.given),view_.given==1?"":"S"):"RUN THE PAIRING TOOL NOW",true);
            else add(Row::Give,"GIVE KEY",K::Command,"START","BY CABLE, FOR ONE MINUTE");
            if(canSetUp())add(Row::SetUp,"SET UP",K::Command,"TURN ON",nodes_?"SHARE POSITION IS OFF":share_?"NODES IS OFF":"NODES + SHARE POSITION",false,R::Warning);
            add(Row::Nodes,"NODES HERE",K::Info,view_.open?text("%u, %u OPEN",static_cast<unsigned>(view_.paired),static_cast<unsigned>(view_.open)):text("%u",static_cast<unsigned>(view_.paired)),
                view_.open?"OPEN ONES HAVE NO KEY":"PAIRED WITH THIS KEY",false,view_.open?R::Warning:R::Count);
            add(Row::PairedOnly,"PAIRED ONLY",K::Toggle,"","NO NODE WITHOUT THE KEY",view_.pairedOnly);
        }
        if(view_.manager)add(Row::Alerts,"SEND ALERTS",K::Toggle,"","TO " LOOKOUT_SMALL " HANDHELDS NEAR IT",view_.alerts);
        add(Row::NewKey,"NEW KEY",K::Command,"MAKE",view_.state==S::Open?"MADE ON THIS BOARD":"THEN PAIR ALL AGAIN");
        if(view_.state!=S::Open)add(Row::Forget,"FORGET KEY",K::Command,"FORGET","BACK TO UNLOCKED");
        if(view_.clearNear)add(Row::Near,"NEARBY",K::Info,"NOT PAIRED","A " LOOKOUT_SMALL " HANDHELD WITH NO KEY",false,R::Warning);
        else if(view_.otherNear)add(Row::Near,"NEARBY",K::Info,"ANOTHER KEY",locked?"BOARDS NOT YOURS":"PAIRED BOARDS, NOT THIS",false,R::Warning);
    }
    bool on(skateboard::Action action) override {
        if(page_!=Main) {
            if(action==Yes) {
                if(page_==AskNew || page_==AskFirst){++wants_.newKey;madeHere_=view_.state!=pairing::State::Locked;}
                else if(page_==AskSetUp)++wants_.setUp;
                else ++wants_.forget;
            }
            if(page_==AskSetUp && (action==Yes || action==No || action==Navigate))offer_=false;
            if(action==Yes || action==No || action==Navigate)page_=Main;
            return false;
        }
        if(action<SettingBase || (action-SettingBase)/2>=shown_)return false;
        switch(rowsShown_[(action-SettingBase)/2]) {
        case Row::Give: ++wants_.give;break;
        case Row::PairedOnly: ++wants_.pairedOnly;break;
        case Row::Alerts: ++wants_.alerts;break;
        case Row::NewKey: page_=view_.state==pairing::State::Open?AskFirst:AskNew;break;       // Asked first, always.
        case Row::SetUp: ++wants_.setUp;offer_=false;break;
        case Row::Forget: page_=AskForget;break;
        default: break;
        }
        return false;
    }
    bool ticked(uint32_t) override {const bool moved=moved_;moved_=false;return moved;}

private:
    void add(Row row,const char* label,skateboard::SettingKind kind,const char* value,const char* hint,bool on=false,R role=R::Count) {
        if(shown_>=maxItems)return;
        rowsShown_[shown_++]=row;setting(label,kind,value,on,role,hint);
    }
    View view_{};Wants wants_{};uint32_t page_=Main;
    Row rowsShown_[maxItems]{};std::size_t shown_=0;bool moved_=false;
    bool known_=false,madeHere_=false,offer_=false,nodes_=false,share_=false;   // known_: a first view has come, so a change is a change.
};

// The page's taps put to the board, and the board's state to the page: one step a turn of the loop, the same on both.
class PairingDesk {
public:
    static constexpr uint32_t nearMs=30000;                    // How long another key is said to be near after it was last heard.
    static constexpr uint32_t enough=3;                        // Frames, each within that of the last, before a board is called NOT PAIRED: not for one that passes by.
    // This board has no key and paired boards are near; or it is the 4.3" board, and a handheld near it has none. For Home and NODES.
    bool notPaired() const {return notPaired_;}
    void step(pairing::Board& board,PairingApp& page,const pairing::Seen& seen,bool manager,uint32_t now) {
        const auto& w=page.wants();
        if(w.newKey!=had_.newKey)failed_=!board.makeKey();
        if(w.forget!=had_.forget)failed_=!board.forget();
        if(w.pairedOnly!=had_.pairedOnly)failed_=!board.setPairedOnly(!board.pairedOnly());
        if(w.alerts!=had_.alerts)failed_=!board.setAlerts(!board.alerts());
        if(w.give!=had_.give){if(board.givingMs(now))board.stopGiving();else board.give(now);}
        had_=w;
        if(board.state()!=was_){was_=board.state();other_.any=clear_.any=false;other_.run=clear_.run=0;}      // What was heard before was judged by another key, or none.
        const bool other=other_.step(seen.otherKey,now),clear=clear_.step(seen.clearPlaces,now);
        const bool hand=manager && clear && clear_.many();          // PAIRED ONLY on or off: it is about nodes, and an owner who has it on is who adds a handheld later.
        notPaired_=board.state()==pairing::State::Open?!manager && other && other_.many():board.locked() && hand;
        PairingApp::View v;
        v.state=board.state();v.digits=board.digits();
        const uint32_t left=board.givingMs(now);v.giving=static_cast<uint8_t>((left+999)/1000);v.given=static_cast<uint8_t>(board.given()>99?99:board.given());
        v.pairedOnly=board.pairedOnly();v.manager=manager;v.alerts=board.alerts();
        v.paired=board.locked()?seen.paired:0;v.open=board.locked()?seen.open:0;v.otherNear=other;v.clearNear=board.locked() && hand;v.failed=failed_;
        page.view(v);
    }
private:
    // A count of frames, followed: whether one has come lately, and whether several have.
    struct Near {
        uint32_t seen=0,at=0,run=0;bool any=false;
        bool step(uint32_t count,uint32_t now) {
            if(any && now-at>=nearMs){any=false;run=0;}
            if(count!=seen){run+=count-seen;seen=count;at=now;any=true;}
            return any;
        }
        bool many() const {return run>=enough;}
    };
    PairingApp::Wants had_{};Near other_,clear_;pairing::State was_=pairing::State::Open;bool failed_=false,notPaired_=false;
};
}
