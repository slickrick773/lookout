#pragma once
// Whether another board is managing the nodes near this one, for the header's nodes symbol: with NODES on and
// no node of its own, a handheld beside a board that holds the fleet is as it should be, and one beside
// nobody is not.
//
// A handheld is told nothing of this, so it goes by what it overhears where the nodes meet. Every frame a
// board sends there is to everyone, and a board never hears its own: an Assign heard is another board dealing
// a node. Drive and Alerts frames are left out: the 4.3" board sends them with its NODES off too. The firmware counts Assigns in the
// radio's task, and the loop hands the count here.
//
// Quiet for `quietMs` and the board is taken to be gone. Thirty seconds: a handheld is away from the meeting
// channel for about half of each pass of its own, six to seven seconds of every twelve and a half, and a
// manager speaks only when a node visits it, so one pass can go by with nothing heard. Thirty seconds is two
// passes and room over, and still tells the holder within half a minute that the fleet has nobody.
//
// The time is kept as an age and let go once it is old, so the clock's wrap at 49.7 days does not bring a
// board long gone back. Pure: no radio and no clock. One caller.
#include <cstdint>
namespace lookout::managernear {
class Heard {
public:
    static constexpr uint32_t quietMs=30000;
    // Once a turn of the loop. `frames`: how many of another board's frames have been heard since the start,
    // a count that only grows (and may wrap). True while a board has been heard within quietMs.
    bool step(uint32_t frames,uint32_t nowMs) {
        if(frames!=frames_){frames_=frames;any_=true;last_=nowMs;++times_;}
        else if(any_ && nowMs-last_>=quietMs)any_=false;
        return any_;
    }
    bool near() const {return any_;}
    uint32_t times() const {return times_;}     // Turns of the loop in which something new had been heard.
private:
    uint32_t frames_=0,last_=0,times_=0;bool any_=false;
};
}
