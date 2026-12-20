#pragma once
#include <cstdint>

namespace lookout {
// A card that is out makes each mount attempt hold the bus the display shares.
// The writers share one attempt, and each failure makes the next wait longer.
//
// A whole attempt on an empty slot holds the bus for about a second. So after a failure the
// next attempts first ask the slot one short question (the card's reset command, under ten
// milliseconds on an empty slot: card_question.h): no answer counts as a failed mount without the long attempt. Every
// sixth try is the whole attempt regardless, so a card that would mount but does not answer
// the short question is still found; and the first try after a mount is always the whole one.
class MountBackoff {
    uint32_t failedAt_=0,wait_=0;unsigned failures_=0;
public:
    static constexpr uint32_t first=1000,ceiling=5000;
    static constexpr unsigned wholeEvery=6;
    bool due(uint32_t now) const {return !wait_ || now-failedAt_>=wait_;}
    void failed(uint32_t now) {failedAt_=now;wait_=!wait_?first:wait_*2<ceiling?wait_*2:ceiling;++failures_;}
    void mounted() {wait_=0;failures_=0;}
    uint32_t wait() const {return wait_;}
    // Whether this try should ask the short question before the whole attempt.
    bool askFirst() const {return failures_%wholeEvery!=0;}
    // The reply to the reset command, as read off the bus: a card answers "idle" (0x01) within
    // eight bytes. An empty slot reads all ones, or all zeros where nothing holds the line up.
    static bool answered(const uint8_t* reply,unsigned count) {
        for(unsigned i=0;i<count;++i)if(reply[i]==0x01)return true;
        return false;
    }
    // A second short question, for a card that is only half in: noise on a floating line can
    // look like "idle" once, and a whole attempt on such a card waits seconds for it to start.
    // The interface-condition command carries a pattern the card must send back (0x1AA): a
    // card that echoes it within the reply is really talking. One that calls the command
    // illegal (0x05, a card from before the command existed) is talking too.
    static bool echoed(const uint8_t* reply,unsigned count) {
        for(unsigned i=0;i<count;++i) {
            if(reply[i]==0x05)return true;
            if(reply[i]==0x01 && i+4<count)return reply[i+3]==0x01 && reply[i+4]==0xAA;
            if(reply[i]!=0xFF)return false;                  // Neither a reply nor a quiet line.
        }
        return false;
    }
};
}
