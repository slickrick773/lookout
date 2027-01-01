#pragma once
#include "board_names.h"
#include "manager_ota.h"
#include "section_app.h"
#include <cstdio>
namespace lookout {
// SETTINGS > NODES + PHONE > BOARD UPDATE, beside NODE UPDATE: a board that takes a new image of its own
// firmware without the cable (src/manager_ota.h). A host that is given no page (LookoutApp::boardUpdate) has no
// row for it in SETTINGS.
//
// The 4.3" board looks and writes in place. A handheld has not the memory for that beside its scans, so it
// restarts into a start that does only this (View::restarts, and in that start View::apart): there the page is
// held, and BACK TO LOOKOUT is the way out.
//
// The page says which build is running, what the card holds and what the release page holds, each as it was
// last looked at, and what is happening now. CHECK CARD and CHECK ONLINE look; UPDATE takes what the last look
// found, if it is a later build; STOP ends whatever is in hand short of the restart. Nothing is looked for
// and nothing is fetched except at a tap.
//
// The page holds builds, counts and words only. The firmware does the work and hands over a View when
// something changes; it reads the four counts and acts when one moves.
class BoardUpdateApp final : public SectionApp {
public:
    enum Page : uint32_t {Summary=1};
    enum : skateboard::Action {CheckCard=TabBase,CheckOnline=TabBase+1};
    using Why=manager::ota::Why;
    using Than=manager::ota::Than;
    using Stamp=manager::ota::Stamp;
    using Source=manager::ota::Source;
    // One place an image is looked for, as last looked at.
    struct Found {
        bool looked=false,checking=false;
        Why why=Why::None;                         // None with `looked`: a good image, `stamp`, and `than` beside the running build.
        Stamp stamp{};Than than=Than::Unsure;
        bool operator==(const Found& o) const {return looked==o.looked && checking==o.checking && why==o.why && stamp==o.stamp && than==o.than;}
    };
    enum class Now : uint8_t {
        Idle,            // Nothing asked yet.
        Checking,Offered,Fetching,Verifying,Restarting,
        OnTrial,         // The running image has not been kept yet.
        Kept,            // It has, since this start.
        Refused,         // Not this time: `why` says.
    };
    struct View {
        char running[28]{};                        // The running build's own stamp, as ABOUT says it.
        Found card,online;
        Now now=Now::Idle;
        Why why=Why::None;                         // With Refused.
        Source from=Source::Card;                  // Which of the two the work in hand, or the offer, is of.
        uint8_t percent=0;
        bool later=false;                          // With Offered: a later build, which UPDATE takes.
        bool recording=false;                      // A recording is on: nothing begins.
        bool restarts=false;                       // A handheld: each look is made in a start of its own.
        bool apart=false;                          // This is that start: the page is all there is, and BACK leaves it.
        bool network=true;                         // This build can fetch. False: CHECK ONLINE says so and asks nothing.
        bool operator==(const View& o) const {
            return !std::strcmp(running,o.running) && card==o.card && online==o.online && now==o.now && why==o.why && from==o.from && percent==o.percent &&
                   later==o.later && recording==o.recording && network==o.network &&
                   restarts==o.restarts && apart==o.apart;
        }
    };

    BoardUpdateApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void open() {scroll()=0;rebuild();}
    // --- The firmware's side. Each tap is counted; it acts when a count moves.
    uint32_t wantsCard() const {return cardAsked_;}
    uint32_t wantsOnline() const {return onlineAsked_;}
    uint32_t wantsUpdate() const {return updateAsked_;}
    uint32_t wantsStop() const {return stopAsked_;}
    uint32_t wantsBack() const {return backAsked_;}
    void view(const View& now) {if(now==view_)return;view_=now;moved_=true;rebuild();}
    const View& view() const {return view_;}
    // Work is in hand that a tap elsewhere must not cut across: the host holds the page meanwhile.
    static bool inHand(Now now) {return now==Now::Checking || now==Now::Fetching || now==Now::Verifying || now==Now::Restarting;}
    bool inHand() const {return inHand(view_.now);}
    // UPDATE has something to take.
    bool canUpdate() const {return view_.now==Now::Offered && view_.later && !view_.recording;}

    // One word for why not, as the page says it.
    static const char* whyText(Why why) {
        switch(why) {
        case Why::NoCard: return "NO CARD";
        case Why::NoImage: return "NONE";
        case Why::BadFile: return "BAD FILE";
        case Why::WrongBoard: return "NOT THIS BOARD'S";
        case Why::NoSlot: return "NO SLOT";
        case Why::TooLarge: return "TOO LARGE";
        case Why::NoKey: return "NO KEY IN THIS BUILD";
        case Why::NotSigned: return "NOT SIGNED";
        case Why::NotTheSame: return "NOT THE SAME";
        case Why::UpToDate: return "UP TO DATE";
        case Why::NotLater: return "NOT A LATER BUILD";
        case Why::Recording: return "RECORDING";
        case Why::NodesUpdating: return "NODES UPDATING";
        case Why::Sending: return "SENDING A DRIVE";
        case Why::OnTrial: return "ON TRIAL";
        case Why::NotWritten: return "NOT WRITTEN";
        case Why::NotReadBack: return "NOT READ BACK";
        case Why::NotSet: return "NOT SET TO START";
        case Why::CardLost: return "CARD LOST";
        case Why::Stopped: return "STOPPED";
        case Why::NoMemory: return "NO MEMORY";
        case Why::NoNetwork: return "NO NETWORK";
        case Why::NotJoined: return "NOT JOINED";
        case Why::NotFetched: return "NOT FETCHED";
        default: return "";
        }
    }
    static void stampText(char* out,std::size_t room,const Stamp& s) {
        std::snprintf(out,room,"%u.%u.%u-%07lX",static_cast<unsigned>(s.major),static_cast<unsigned>(s.minor),static_cast<unsigned>(s.patch),static_cast<unsigned long>(s.commit&0x0FFFFFFFu));
    }

protected:
    uint32_t pageId() const override {return Summary;}
    bool first() const override {return true;}
    Kind kind() const override {return Kind::List;}
    void build() override {
        title("BOARD UPDATE");rowLines(skateboard::denseListRows);
        const Now now=view_.now;
        if(view_.restarts){handheld();return;}
        small(row("THIS BOARD",view_.running[0]?view_.running:"UNKNOWN"),now==Now::OnTrial?"ON TRIAL: NOT KEPT YET":"THE BUILD THAT IS RUNNING");
        found(row("ON THE CARD",foundText(view_.card,cardText_,sizeof cardText_)),view_.card,"TWO FILES, IN THE TOP FOLDER");
        if(!view_.network)small(row("ONLINE","NOT IN THIS BUILD"),"BY CARD OR CABLE");
        else found(row("ONLINE",foundText(view_.online,onlineText_,sizeof onlineText_)),view_.online,"NODE LINK PAUSES WHILE IT LOOKS");
        small(row(nowText()),"NOW");               // The state has the whole width, so it is never drawn small.
        if(view_.recording)row("RECORDING","STOP IT FIRST");
        if(inHand()) {
            // Only STOP while it works; and nothing at all once the new place is the one to start from.
            if(now!=Now::Restarting)primary("STOP",R::Bright,skateboard::Glyph::None);
            return;
        }
        buttons({"CHECK CARD","CHECK ONLINE"});
        primary("UPDATE",R::Bright,skateboard::Glyph::None,canUpdate());
    }
    bool on(skateboard::Action action) override {
        if(inHand()) {
            if(action==Primary && view_.now!=Now::Restarting)++stopAsked_;
            return false;
        }
        if(view_.restarts && !view_.apart && action==Primary)return false;
        if(view_.apart && (action==Primary?!canUpdate():action==CheckCard && canUpdate())){++backAsked_;return false;}
        if(action==CheckCard && !view_.recording)++cardAsked_;
        else if(action==CheckOnline && !view_.recording && view_.network)++onlineAsked_;
        else if(action==Primary && canUpdate())++updateAsked_;
        return false;
    }
    bool ticked(uint32_t) override {const bool moved=moved_;moved_=false;return moved;}

private:
    // A handheld's screen is a third as wide: a build has a row to itself, and what it is of is said under it.
    void handheld() {
        const Now now=view_.now;
        under(0,view_.running[0]?view_.running:"UNKNOWN","THIS " LOOKOUT_SMALL " HANDHELD",now==Now::OnTrial?"ON TRIAL":"RUNNING");
        under(1,foundText(view_.card,cardText_,sizeof cardText_),"CARD",foundLine(view_.card,"TWO FILES, TOP FOLDER"));
        under(2,foundText(view_.online,onlineText_,sizeof onlineText_),"ONLINE",foundLine(view_.online,"THE LATEST RELEASE"));
        small(row(view_.apart || now==Now::OnTrial || now==Now::Kept?nowText():"RESTARTS TO LOOK"),view_.apart?"NOW: SCANNING IS OFF":"NOW");
        if(view_.recording)small(row("STOP RECORDING FIRST"),"RECORDING");
        if(inHand()) {
            if(now!=Now::Restarting)primary("STOP",R::Bright,skateboard::Glyph::None);
            return;
        }
        if(canUpdate()){buttons({"BACK TO LOOKOUT"});primary("UPDATE",R::Bright,skateboard::Glyph::None);return;}
        buttons({"CHECK CARD","CHECK ONLINE"});
        if(view_.apart)primary("BACK TO LOOKOUT",R::Bright,skateboard::Glyph::None);
    }
    void under(std::size_t i,const char* value,const char* of,const char* line) {
        std::snprintf(lines_[i],sizeof lines_[i],"%s: %s",of,line);small(row(value),lines_[i]);
    }
    static const char* foundLine(const Found& f,const char* unasked) {
        using manager::ota::Than;
        if(f.checking || !f.looked)return unasked;
        if(f.why==Why::UpToDate)return "THE BUILD THAT IS RUNNING";
        if(f.why==Why::None)return f.than==Than::Later?"A LATER BUILD":f.than==Than::Earlier?"AN EARLIER BUILD":"SAME NUMBER, NOT NEWER";
        return f.why==Why::NoImage?"NOTHING FOR A " LOOKOUT_SMALL " HANDHELD":f.why==Why::NoSlot?"BY CABLE ONCE FIRST":f.why==Why::NoNetwork?"WI-FI + KEYS, ON THE CARD":
               f.why==Why::NotSigned || f.why==Why::NoKey?"NOT THIS BUILD'S KEY":"NOTHING IS WRITTEN";
    }
    // A second line in the small text, as on NODE UPDATE's rows.
    static void small(skateboard::ListRow& r,const char* line) {r.subtitle=line;r.smallerSecondary=true;}
    static const char* foundText(const Found& f,char* held,std::size_t room) {
        if(f.checking)return "CHECKING";
        if(!f.looked)return "NOT LOOKED AT";
        if(f.why==Why::None || f.why==Why::UpToDate){stampText(held,room,f.stamp);return held;}
        return whyText(f.why);
    }
    void found(skateboard::ListRow& r,const Found& f,const char* unasked) {
        using manager::ota::Than;
        if(f.checking || !f.looked){small(r,unasked);return;}
        if(f.why==Why::UpToDate){small(r,"THE BUILD THAT IS RUNNING");return;}
        if(f.why==Why::None){small(r,f.than==Than::Later?"A LATER BUILD":f.than==Than::Earlier?"AN EARLIER BUILD":"SAME NUMBER, NOT NEWER");return;}
        small(r,f.why==Why::NoImage?"NOTHING FOR THIS BOARD THERE":f.why==Why::NoSlot?"BY CABLE ONCE, FOR A SECOND PLACE":f.why==Why::NoNetwork?"WI-FI + KEYS, ON THE CARD":
                f.why==Why::NotSigned || f.why==Why::NoKey?"NOT THIS BUILD'S KEY":"NOTHING IS WRITTEN");
    }
    const char* nowText() {
        switch(view_.now) {
        case Now::Checking: return "CHECKING";
        case Now::Offered: return view_.later?"READY TO UPDATE":"NOTHING NEWER TO TAKE";
        case Now::Fetching: return text("FETCHING %u %%",view_.percent);
        case Now::Verifying: return "VERIFYING";
        case Now::Restarting: return "RESTARTING";
        case Now::OnTrial: return "ON TRIAL";
        case Now::Kept: return "KEPT";
        case Now::Refused: return whyText(view_.why)[0]?whyText(view_.why):"NOT THIS TIME";
        default: return "NOTHING ASKED";
        }
    }
    View view_{};
    char cardText_[28]{},onlineText_[28]{};       // A stamp is longer than the page's shared texts hold.
    char lines_[3][48]{};
    uint32_t cardAsked_=0,onlineAsked_=0,updateAsked_=0,stopAsked_=0,backAsked_=0;
    bool moved_=false;
};
}
