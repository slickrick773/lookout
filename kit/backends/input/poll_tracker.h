#pragma once
#include "skateboard/core.h"
namespace skateboard::input {
// Turns a plain "is there a contact, and where" poll into pointer events, for
// boards whose touch driver does not classify samples. Release reports the
// last contact point. Single caller.
class PollTracker {
public:
    bool update(bool contact, Point point, uint32_t generation, PointerEvent& out) {
        const bool wasDown = down_;
        down_ = contact;
        if (contact) {
            out = {wasDown ? PointerPhase::Move : PointerPhase::Down, point, generation};
            last_ = point;
            return true;
        }
        if (!wasDown) return false;
        out = {PointerPhase::Up, last_, generation};
        return true;
    }
private:
    bool down_ = false;
    Point last_{};
};
}
