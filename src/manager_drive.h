#pragma once
// START and STOP on a board that does not record a drive itself: it asks a handheld to, by the node link's
// Drive frame, and its page then shows what that handheld says it is doing. An asking is said again every
// `againMs` until the handheld's own word agrees, or given up after `giveUpMs`; the page is then put back to
// what the handheld is doing. A handheld that starts or stops by its own button is followed the same way.
// One caller. Nothing here touches a radio or a page: step() says what to do.
#include "skateboard/core/node_link.h"
#include <cstdint>
namespace lookout::manager {
class DriveAsker {
public:
    static constexpr uint32_t againMs=250,giveUpMs=8000;
    struct Step {
        bool say=false;skateboard::core::nodelink::DriveAsk ask;   // Send this to the handheld now.
        bool follow=false,recording=false;                         // Set the page to this.
    };
    explicit DriveAsker(uint16_t first=0):asking_(first) {}
    // `wanted`: what this board's page asks for now. `heard`: a handheld is being heard; `recording`: it says it records.
    Step step(bool wanted,bool heard,bool recording,uint32_t nowMs) {
        namespace link=skateboard::core::nodelink;
        Step out;
        const bool is=heard && recording;
        if(wanted!=wantedBefore_) {                                // A tap here: a new asking.
            wantedBefore_=wanted;
            if(wanted!=is){pending_=true;++asking_;since_=nowMs;said_=nowMs-againMs;++askings_;}
            else pending_=false;
        }
        if(!pending_) {
            if(is!=wanted){out.follow=true;out.recording=is;wantedBefore_=is;}   // The handheld's own doing.
            return out;
        }
        if(is==wanted || nowMs-since_>=giveUpMs) {
            if(is!=wanted)++givenUp_;
            pending_=false;out.follow=true;out.recording=is;wantedBefore_=is;
            return out;
        }
        if(heard && nowMs-said_>=againMs) {
            said_=nowMs;out.say=true;out.ask.want=wanted?link::DriveRecord:link::DriveStop;out.ask.asking=asking_;++said;
        }
        return out;
    }
    bool pending() const {return pending_;}
    bool pendingRecord() const {return pending_ && wantedBefore_;}
    uint32_t askings() const {return askings_;}
    uint32_t givenUp() const {return givenUp_;}
    uint32_t said=0;                                               // Frames said, every repeat counted.
private:
    bool wantedBefore_=false,pending_=false;uint16_t asking_;uint32_t since_=0,said_=0,askings_=0,givenUp_=0;
};
// The handheld's side: one asking is acted on once, however often it is said.
class DriveHeard {
public:
    // True if this is an asking not acted on yet; `record` is then what it wants. A want with no meaning is left alone.
    bool take(const skateboard::core::nodelink::DriveAsk& ask,bool& record) {
        namespace link=skateboard::core::nodelink;
        if(ask.want!=link::DriveRecord && ask.want!=link::DriveStop)return false;
        if(any_ && ask.asking==last_)return false;
        any_=true;last_=ask.asking;record=ask.want==link::DriveRecord;
        return true;
    }
private:
    bool any_=false;uint16_t last_=0;
};
}
