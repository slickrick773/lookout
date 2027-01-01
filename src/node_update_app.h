#pragma once
#include "board_names.h"
#include "card_holds.h"
#include "node_pack.h"
#include "node_update_plan.h"
#include "section_app.h"
#include <cstdio>
namespace lookout {
// SETTINGS > NODE UPDATE: the radio nodes given a new image over the air (docs/NODE_UPDATES.md).
//
// From SETTINGS the page says what it is about and offers START, which restarts the handheld
// to do only this: no scan, no Bluetooth, nothing recorded. Started that way the page shows
// the image for each board and whether it is the firmware's own or the card's (src/node_pack.h),
// how many nodes are heard and what has become of each, and what is happening now; STOP goes
// back to Lookout.
//
// Before START, a product that has looked at its card (card_holds.h) and hears its nodes has
// the page say so: the live nodes' builds, how many are older than the card's image, and each
// image's build as its description gives it. "12 ON 20" over "BUILD 21" is plain before the
// handheld restarts. Without that the page is as it was.
//
// The page holds counts and builds only. The firmware does the work (the card, the access
// point, the node link) and hands over a View when something changes.
class NodeUpdateApp final : public SectionApp {
public:
    enum Page : uint32_t {Summary=1};
    // An image, in the firmware or on the card, as found.
    enum class Image : uint8_t {
        Checking,
        None,            // No description for this board there.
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
        // Which of the two `image` is of, and what the other one holds (Checking or None: nothing to say of it).
        nodepack::From from[nodeupdate::boardCount]{};
        Image other[nodeupdate::boardCount]{};uint16_t otherBuild[nodeupdate::boardCount]{};
        nodeupdate::Run::Counts counts;
        Now now=Now::Starting;
        uint8_t percent=0;                         // Of the image, for the node fetching now.
        uint8_t lastFailure=0;                     // A link::UpdateStep, or Run::NoAnswer or NoWord; 0 for none.
        // A board that updates where it stands and goes back to its work by itself: the 4.3 inch manager
        // (src/manager_update.h). A handheld restarts to update, and both of these stay false on one.
        bool stays=false;
        bool over=false;                           // With `stays`: the run has ended and the board is back at its work. What came of it is shown until OK.
    };

    NodeUpdateApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}
    void open() {scroll()=0;rebuild();}
    // --- The firmware's side. START and STOP are counted; it acts when a count moves.
    uint32_t wantsStart() const {return startAsked_;}
    uint32_t wantsStop() const {return stopAsked_;}
    void view(const View& now) {view_=now;moved_=true;rebuild();}
    // What the card holds, as the product read it; and the builds of the nodes that are live now.
    static constexpr std::size_t mostLive=32;      // As many as a handheld takes (lookout::mostNodes).
    void card(const cardholds::Holds& now) {if(now==holds_)return;holds_=now;moved_=true;rebuild();}
    void live(const uint16_t* builds,std::size_t count) {
        count=count<mostLive?count:mostLive;
        if(count==liveCount_ && (!count || !std::memcmp(live_,builds,count*sizeof live_[0])))return;
        liveCount_=count;if(count)std::memcpy(live_,builds,count*sizeof live_[0]);
        moved_=true;rebuild();
    }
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
            const cardholds::Fleet nodes=cardholds::fleet(live_,liveCount_,holds_.newest(),holds_.s31());
            if(holds_.looked && nodes.nodes) {
                // The nodes that are live, by build, and under it how they stand against the card's image.
                cardholds::fleetText(liveText_,sizeof liveText_,nodes);cardholds::olderText(underText_,sizeof underText_,nodes,holds_.newest(),holds_.s31());
                small(row("NODES",liveText_),underText_);
            } else small(row("NODES",text("BUILD %u AND UP",nodeupdate::firstBuild)),"OLDER ONES BY USB");
            if(!holds_.looked)small(row("IMAGES","FIRMWARE OR CARD"),"THE LATER BUILD OF EACH");
            else if(!holds_.card)small(row("IMAGES","NO CARD"),"SIGNED, IN THE TOP FOLDER");
            else for(std::size_t b=0;b<nodeupdate::boardCount;++b) {
                if(!cardholds::shown(holds_,b))continue;
                cardholds::imageText(imageText_[b],sizeof imageText_[b],holds_,b);
                const auto state=holds_.image[b].state;
                small(row(boards[b],imageText_[b]),state==cardholds::File::There?"ON THE CARD":state==cardholds::File::NotTheSame?"NO IMAGE OF THAT SIZE BESIDE IT":
                                                     state==cardholds::File::None?"NONE ON THE CARD":"ON THE CARD");
            }
            if(view_.stays)small(row("MEANWHILE","NO MANAGING"),"NOTHING IS RECORDED");
            else small(row("MEANWHILE","NO SCANNING"),"THIS " LOOKOUT_SMALL " HANDHELD RESTARTS");
            if(view_.recording)row("RECORDING","STOP IT FIRST");
            primary("START",R::Bright,skateboard::Glyph::None,!view_.recording);
            return;
        }
        // The S31's row is there only when the card holds something for it: it is groundwork, not yet a node.
        for(std::size_t b=0;b<nodeupdate::boardCount;++b) {
            const bool nothing=view_.image[b]==Image::Checking || view_.image[b]==Image::None;
            if(b+1==nodeupdate::boardS31 && nothing)continue;
            auto& r=row(boards[b],imageText(view_.image[b],view_.build[b]));
            if(const char* where=fromText(b))small(r,where);
        }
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
        primary(view_.over?"OK":"STOP",R::Bright,skateboard::Glyph::None);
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
    static constexpr const char* boards[nodeupdate::boardCount]={"XIAO IMAGE","DONGLE IMAGE","S31 IMAGE"};
    // A second line in the small text, as on NEARBY's rows.
    static void small(skateboard::ListRow& r,const char* line) {r.subtitle=line;r.smallerSecondary=true;}
    const char* imageText(Image image,uint16_t build) {
        switch(image) {
        case Image::Checking: return "CHECKING";
        case Image::None: return "NONE";
        case Image::BadFile: return "BAD FILE";
        case Image::NotTheSame: return "NOT THE SAME";
        case Image::NotSigned: return "NOT SIGNED";
        default: return text("BUILD %u",build);
        }
    }
    // Under a board's image: which of the two it is, and what the other holds if it holds anything.
    const char* fromText(std::size_t board) {
        const nodepack::From from=view_.from[board];
        if(from==nodepack::From::Nowhere)return nullptr;
        const bool firmware=from==nodepack::From::Firmware;
        const char* here=firmware?"IN THE FIRMWARE":"ON THE CARD";
        const Image other=view_.other[board];
        if(other==Image::Checking || other==Image::None)return here;
        // Longer than the page's own short texts hold: kept here.
        std::snprintf(where_[board],sizeof where_[board],"%s. %s: %s",here,firmware?"CARD":"FIRMWARE",imageText(other,view_.otherBuild[board]));
        return where_[board];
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
    cardholds::Holds holds_{};uint16_t live_[mostLive]{};std::size_t liveCount_=0;
    char liveText_[28]{},underText_[40]{},imageText_[nodeupdate::boardCount][20]{};    // The rows' own words: longer than the page's shared ones.
    char where_[nodeupdate::boardCount][40]{};
    uint32_t startAsked_=0,stopAsked_=0;
    bool moved_=false;
};
}
