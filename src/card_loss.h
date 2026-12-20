#pragma once

namespace lookout {
// One card, several writers. When the card stops answering, every command a writer sends it
// fails only after holding the bus the display shares, and five writers each finding that out
// for themselves held the screen for seconds. So the first failed write or sync from any
// writer marks the card lost for all of them: until the card's task has given the mount up,
// no writer sends the card anything. Used only from the card's task.
class CardLoss {
    bool lost_=false;unsigned by_=0,stage_=0;int error_=0;
public:
    // A writer's write or sync failed on a mounted card. The first to say so is remembered,
    // with the step that refused and the system's error number: the one cause there is, since
    // the other writers are let go without ever asking the card. Numbers only.
    void failed(unsigned writer,unsigned stage,int error) {if(!lost_){lost_=true;by_=writer;stage_=stage;error_=error;}}
    // While true a writer refuses at once, without touching the card.
    bool lost() const {return lost_;}
    unsigned by() const {return by_;}
    unsigned stage() const {return stage_;}
    int error() const {return error_;}
    // Stage and error as one number, for the offset field of the other writers' stage-14 record:
    // the stage times a thousand, plus the error number.
    unsigned cause() const {return stage_*1000u+static_cast<unsigned>(error_<0?0:error_>999?999:error_);}
    // The mount has been given up: writers go back to asking for a mount.
    void givenUp() {lost_=false;}
};
}
