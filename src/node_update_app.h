#pragma once
#include "node_update_plan.h"
#include "section_app.h"
namespace lookout {
// SETTINGS > NODE UPDATE: the radio nodes given a new image over the air (docs/NODE_UPDATES.md).
//
// From SETTINGS the page says what it is about and offers START, which restarts the handheld
// to do only this: no scan, no Bluetooth, nothing recorded. Started that way the page shows
// the images found on the card, how many nodes are heard and what has become of each, and
// what is happening now; STOP goes back to Lookout.
//
// The page holds counts and builds only. The firmware does the work (the card, the access
// point, the node link) and hands over a View when something changes.
class NodeUpdateApp final : public SectionApp {
public:
    enum Page : uint32_t {Summary=1};
    // An image on the card, as found.
    enum class Image : uint8_t {
        Checking,
        None,            // No description for this board on the card.
        BadFile,         // A description that does not read as one, or no image beside it.
        NotTheSame,      // The image is not the size or the SHA-256 its description says.
        NotSigned,       // The signature is not this build's key's.
        Good,
    };
    enum class Now : uint8_t {Starting,NoCard,NoImages,NoRadio,Waiting,Offering,Fetching,Restarting,OnTrial,AllDone};
    struct View {
        bool running=false;                        // Started to update: false on the page SETTINGS opens.
        bool recording=false;                      // A recording is on: START says to stop it first.
        Image image[nodeupdate::boardCount]{};uint16_t build[nodeupdate::boardCount]{};
        nodeupdate::Run::Counts counts;
        Now now=Now::Starting;
        uint8_t percent=0;                         // Of the image, for the node fetching now.
        uint8_t lastFailure=0;                     // A link::UpdateStep, or Run::NoAnswer or NoWord; 0 for none.
    };

    NodeUpdateApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void open() {scroll()=0;rebuild();}
    // --- The firmware's side. START and STOP are counted; it acts when a count moves.
    uint32_t wantsStart() const {return startAsked_;}
    uint32_t wantsStop() const {return stopAsked_;}
    void view(const View& now) {view_=now;moved_=true;rebuild();}
    const View& view() const {return view_;}

    static const char* failureText(uint8_t why) {
        namespace link=nodeupdate::link;
        switch(why) {
        case link::WentBack: return "WENT BACK";
        case link::BadSignature: return "NOT SIGNED";
        case link::TooLarge: return "TOO LARGE";
        case link::NotJoined: return "NOT JOINED";
        case link::NotFetched: return "NOT FETCHED";
        case link::NotTheSame: return "NOT THE SAME";
        case link::NotWritten: return "NOT WRITTEN";
        case nodeupdate::Run::NoAnswer: return "NO ANSWER";
        case nodeupdate::Run::NoWord: return "WENT QUIET";
        default: return "";
        }
    }

protected:
    uint32_t pageId() const override {return Summary;}
    bool first() const override {return true;}
    Kind kind() const override {return Kind::List;}
    void build() override {
        title("UPDATE");rowLines(skateboard::denseListRows);
        if(!view_.running) {
            small(row("NODES",text("BUILD %u AND UP",nodeupdate::firstBuild)),"OLDER ONES BY USB");
            small(row("IMAGES","ON THE CARD"),"SIGNED, IN THE TOP FOLDER");
            small(row("MEANWHILE","NO SCANNING"),"THE HANDHELD RESTARTS");
            if(view_.recording)row("RECORDING","STOP IT FIRST");
            primary("START",R::Bright,skateboard::Glyph::None,!view_.recording);
            return;
        }
        static constexpr const char* boards[nodeupdate::boardCount]={"XIAO IMAGE","DONGLE IMAGE"};
        for(std::size_t b=0;b<nodeupdate::boardCount;++b)row(boards[b],imageText(b));
        const auto& c=view_.counts;
        small(row(nowText()),"NOW");          // The state has the whole width, so it is never drawn small.
        row("NODES HEARD",text("%u",c.heard));
        row("UPDATED",text("%u",c.kept));
        row("UP TO DATE",text("%u",c.current));
        row("TO DO",text("%u",c.toDo));
        if(c.tooOld)small(row("NEED USB",text("%u",c.tooOld)),text("OLDER THAN BUILD %u",nodeupdate::firstBuild));
        if(c.noImage)small(row("NO IMAGE",text("%u",c.noImage)),"NONE FOR THEIR BOARD");
        if(c.failed)row("FAILED",text("%u",c.failed));
        if(view_.lastFailure)row("LAST FAILURE",failureText(view_.lastFailure));
        primary("STOP",R::Bright,skateboard::Glyph::None);
    }
    bool on(skateboard::Action action) override {
        if(action==Primary) {
            if(view_.running)++stopAsked_;
            else if(!view_.recording)++startAsked_;
            return false;
        }
        return true;
    }
    bool ticked(uint32_t) override {const bool moved=moved_;moved_=false;return moved;}

private:
    // A second line in the small text, as on NEARBY's rows.
    static void small(skateboard::ListRow& r,const char* line) {r.subtitle=line;r.smallerSecondary=true;}
    const char* imageText(std::size_t board) {
        switch(view_.image[board]) {
        case Image::Checking: return "CHECKING";
        case Image::None: return "NONE";
        case Image::BadFile: return "BAD FILE";
        case Image::NotTheSame: return "NOT THE SAME";
        case Image::NotSigned: return "NOT SIGNED";
        default: return text("BUILD %u",view_.build[board]);
        }
    }
    const char* nowText() {
        switch(view_.now) {
        case Now::Starting: return "STARTING";
        case Now::NoCard: return "NO CARD";
        case Now::NoImages: return "NO GOOD IMAGE";
        case Now::NoRadio: return "RADIO FAILED";
        case Now::Waiting: return "WAITING";
        case Now::Offering: return "OFFERING";
        case Now::Fetching: return text("FETCHING %u %%",view_.percent);
        case Now::Restarting: return "RESTARTING";
        case Now::OnTrial: return "ON TRIAL";
        default: return "ALL DONE";
        }
    }
    View view_{};
    uint32_t startAsked_=0,stopAsked_=0;
    bool moved_=false;
};
}
