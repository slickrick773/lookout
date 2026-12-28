#pragma once
// When SPECTRUM's energy readings are taken, on a board whose arbiter gives a guest turns on its radio
// (own_radio.h). One pass of readings to a turn given, and no more: the arbiter goes on saying Turn for the
// whole of a turn's time, and a second pass begun in what is left of it would have the radio away twice as
// long with no rest between. Pure: no radio, no clock. The firmware asks step() at every pass of its loop,
// after the arbiter's, and does what it says.
#include <cstdint>

namespace lookout::manager::energy {
class Taker {
public:
    enum class Do : uint8_t {Nothing,Pass,Down};
    struct Counts {
        uint32_t passes=0;                     // Passes begun: one to a turn.
        uint32_t keptToOne=0;                  // Turns in which a pass was over with time left, and no second begun.
    };
    // `open`: the page is showing. `wanted`: it wants readings (not on HOLD). `granted`: the arbiter said Turn at
    // this pass. `busy`: the task has not finished what it was last given. `up`: the driver is switched on.
    // Pass: begin one pass now. Down: switch the driver off, the page having been left.
    Do step(bool open,bool wanted,bool granted,bool busy,bool up) {
        if(granted && !granted_){used_=false;told_=false;}          // A turn newly given.
        granted_=granted;
        if(!open)return up && !busy?Do::Down:Do::Nothing;
        if(!wanted || !granted)return Do::Nothing;
        if(used_) {
            if(!busy && !told_){told_=true;++counts_.keptToOne;}
            return Do::Nothing;
        }
        if(busy)return Do::Nothing;
        used_=true;++counts_.passes;
        return Do::Pass;
    }
    // Where a pass begins: one place on from the last, so that passes cut short starve no one place.
    static constexpr int first(uint32_t pass,int places) {return static_cast<int>(pass%static_cast<uint32_t>(places));}
    const Counts& counts() const {return counts_;}
private:
    Counts counts_{};bool granted_=false,used_=false,told_=false;
};
}
