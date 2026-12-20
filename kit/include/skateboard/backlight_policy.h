#pragma once
#include "skateboard/core.h"
#include <cstdint>
// When the backlight is turned down to save the battery, and what brings it
// back. It goes down after a set time with no touch, to a level that still
// shows the screen is alive. A touch brings it back, and that touch does
// nothing else: nobody means to press what they cannot see. Something worth
// looking at, a new notice say, brings it back too. The firmware asks for the
// level each pass and sets the lamp; this class knows no board.
namespace skateboard {
class BacklightPolicy {
public:
    static constexpr uint8_t dimPercent=4;
    // How long without a touch before it goes down. Zero: never.
    void after(uint32_t ms) {afterMs_=ms;}
    bool dimmed(uint32_t nowMs) const {return afterMs_ && nowMs-activeMs_>=afterMs_;}
    void wake(uint32_t nowMs) {activeMs_=nowMs;}
    // Every pointer event comes through here first. True: it only woke the screen, and the
    // application must not see it, nor the rest of that contact.
    bool pointer(PointerPhase phase,uint32_t nowMs) {
        if(phase==PointerPhase::Down)waking_=dimmed(nowMs);
        activeMs_=nowMs;
        const bool swallow=waking_;
        if(phase==PointerPhase::Up || phase==PointerPhase::Cancel)waking_=false;
        return swallow;
    }
    // The level to set now, given the level the person chose.
    uint8_t level(uint32_t nowMs,uint8_t chosenPercent) const {
        return dimmed(nowMs) && chosenPercent>dimPercent?dimPercent:chosenPercent;
    }
private:
    uint32_t afterMs_=0,activeMs_=0;bool waking_=false;
};
}
