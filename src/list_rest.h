#pragma once
#include "skateboard/core.h"
#include <cstdint>

namespace lookout {
// A list that is put in order again under a finger gives the tap to another row. So it rests while it is touched, and
// for a moment after it has been scrolled: long enough to read the row wanted and tap it.
class ListRest {
public:
    static constexpr uint32_t afterMs=1500;      // From the finger leaving, after a scroll.
    static constexpr uint32_t longestMs=10000;   // A touch whose end never came holds no list longer than this.
    // Every touch on the list. `scrolling`: it moved the list.
    void touch(skateboard::PointerPhase phase,bool scrolling,uint32_t now) {
        using P=skateboard::PointerPhase;
        if(phase==P::Down){down_=true;scrolled_=false;}
        scrolled_=scrolled_ || scrolling;at_=now;
        if(phase==P::Up || phase==P::Cancel){down_=false;after_=scrolled_;scrolled_=false;}
    }
    bool resting(uint32_t now) const {return down_?now-at_<longestMs:after_ && now-at_<afterMs;}
    void clear() {down_=after_=scrolled_=false;}
private:
    uint32_t at_=0;bool down_=false,scrolled_=false,after_=false;
};
}
