// FIND's beep: one short beep after another, closer together and higher as the hunted thing's level rises
// (the gap and the pitch are Skateboard's, tone.h). Whether one is due now is decided here, for the handheld's
// firmware and for a board with no scan of its own alike: FIND open on something heard (a level of 0 to 100;
// under 0 is FIND closed or its target lost), SOUND on, VOLUME above nothing, no alert or warn told this turn,
// nothing playing, and the gap for this level gone by since the last beep.
#pragma once
#include "skateboard/core/tone.h"
#include <cstdint>
namespace lookout {
class FindBeep {
public:
    struct Now {
        int level=-1;
        uint8_t volume=0;
        bool sound=false,louder=false,playing=false;      // louder: an alert or a warn was told this turn.
        uint32_t nowMs=0;
    };
    // True when a beep is to be played now; the gap is then counted from this moment.
    bool due(const Now& n) {
        if(n.level<0 || !n.sound || !n.volume || n.louder || uint32_t(n.nowMs-lastMs_)<skateboard::core::huntGapMs(n.level) || n.playing)return false;
        lastMs_=n.nowMs;
        return true;
    }
    static constexpr uint16_t hz(int level) {return skateboard::core::huntHz(level);}
    static constexpr uint16_t lengthMs=skateboard::core::huntBeepMs;
private:
    uint32_t lastMs_=0;
};
} // namespace lookout
