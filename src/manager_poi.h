#pragma once
// A point of interest on a manager: the DRIVE page's POI button. The handheld writes one row to its match log
// for each (radio POI, list MARK, tier POI, the mark's number where a name goes, how many networks and
// Bluetooth devices its lists hold, and its place) and nothing to its track; this is that row, to the board's
// own match log, with the place and no more.
//
// Where it differs from the handheld, on purpose. The handheld writes the row with its two last columns empty
// when it has no fix. A POI is a place, and this board has none of its own: without a place a handheld has
// said lately enough (manager_record.h, stamp) no row is written and the page is told the POI failed.
//
// The work is in two halves, as the page's task may not wait for the card:
//   Marks, in the page's task: each new mark the page counts is asked of the card's task once, and the page
//     is told once how it went.
//   row(), in the card's task: the text, or nothing without a place.
// Pure: no card, no clock, no queue. Counts only.
#include "skateboard/core/wigle.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
namespace lookout::manager::poi {
inline constexpr std::size_t rowRoom=96;                       // The handheld's own room for it.
// What the page's task asks: the board's uptime at the tap, the mark's number and what the lists hold.
struct Ask {uint32_t ms=0,number=0;uint32_t networks=0,devices=0;};
enum class Answer : uint8_t {Saved,NoPlace,NotWritten};
// The row with its line end; 0 without a place, or when it does not fit.
inline std::size_t row(char* out,std::size_t room,const Ask& ask,const skateboard::core::wigle::Stamp* at) {
    if(!at)return 0;
    const int length=std::snprintf(out,room,"%lu,POI,MARK,POI,,%lu,W%u B%u,,%.6f,%.6f\n",static_cast<unsigned long>(ask.ms),static_cast<unsigned long>(ask.number),
                                   static_cast<unsigned>(ask.networks),static_cast<unsigned>(ask.devices),at->latitude,at->longitude);
    return length>0 && static_cast<std::size_t>(length)<room?static_cast<std::size_t>(length):0;
}
class Marks {
public:
    // Marks asked of the card's task; of them saved, refused for want of a place, not written by the card,
    // and not asked at all because there was no room to ask.
    struct Counts {uint32_t asked=0,saved=0,noPlace=0,notWritten=0,noRoom=0;};
    enum class Tell : uint8_t {Nothing,Saved,Failed};
    // Once a turn of the page's loop. `marks` is the page's count of them; `offer(ask)` hands one to the card's
    // task and says whether there was room. What the page is to be told now, if anything.
    template<class Offer> Tell step(uint32_t marks,uint32_t nowMs,uint32_t networks,uint32_t devices,Offer offer) {
        if(marks==seen_ || waiting_)return Tell::Nothing;
        seen_=marks;                                           // Several taps before the first is answered are one mark: the page takes no second while one waits.
        Ask ask;ask.ms=nowMs;ask.number=marks;ask.networks=networks;ask.devices=devices;
        if(!offer(ask)){++counts_.noRoom;return Tell::Failed;}
        ++counts_.asked;waiting_=true;
        return Tell::Nothing;
    }
    // The card's task has answered the one that waits.
    Tell answered(Answer how) {
        if(!waiting_)return Tell::Nothing;
        waiting_=false;
        if(how==Answer::Saved){++counts_.saved;return Tell::Saved;}
        ++(how==Answer::NoPlace?counts_.noPlace:counts_.notWritten);
        return Tell::Failed;
    }
    bool waiting() const {return waiting_;}
    const Counts& counts() const {return counts_;}
private:
    uint32_t seen_=0;bool waiting_=false;Counts counts_;
};
}
