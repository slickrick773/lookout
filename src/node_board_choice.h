#pragma once
// Which board a node works for, when more than one that manages is in reach.
//
// A node used to work for whoever last sent it an Assign. With two boards in reach it fell to one or the other
// by chance, and one visit its own board missed was enough to move it: it said that Hello to everyone, and
// whoever answered had it (seen on the bench, 2026-12-24 and 25: a handheld with its NODES on took nodes from
// the board managing them, three times in one evening). Now a board says its standing (Skateboard's
// core/node_link.h: off, on, take all) and a node goes by it:
//
//   - with no board it takes the first that speaks to it, as it always has;
//   - with one, it takes no other board's Assign, and another's standing only if that is the higher;
//   - its own board saying off lets it go at once;
//   - every so many visits it looks (a Looking frame): a higher board answers with its standing, and so does
//     its own board if the node has its standing wrong.
//
// A board that never says a standing is one from before this, and is taken to be on. Fifteen visits unanswered
// and the node lets go, as before: that is the firmware's count, and it tells this with lost().
//
// Pure: no radio and no clock. The node's firmware calls it from its loop, one caller at a time.
#include "skateboard/core/node_link.h"
#include <cstdint>
#include <cstring>

namespace lookout::nodeboard {
namespace link=skateboard::core::nodelink;

// A node that works for a board looks every this many visits. Each look is one short frame to everyone, saying
// what it holds its board's standing to be: a higher board answers, and so does its own if the node has it
// wrong. A node whose board takes all looks too: nothing stands higher, but a lowering it did not hear is put
// right only so (a telling is one frame that nobody acknowledges).
constexpr uint8_t lookEvery=8;

class Choice {
public:
    enum class Did : uint8_t {
        Nothing,       // As it was.
        Took,          // It had no board, and has this one now.
        Moved,         // It had a board, and has left it for this one.
        LetGo,         // Its own board is off: it has none now.
    };
    bool has() const {return has_;}
    const uint8_t* board() const {return board_;}
    uint8_t standing() const {return standing_;}
    // The board it kept through a restart (node_kept_handheld.h). Its standing is not kept: it is on until said.
    void kept(const uint8_t address[6]) {take(address,link::standingBefore);}
    // A board has said its standing to this node.
    Did said(const uint8_t from[6],uint8_t standing) {
        const uint8_t weight=link::standingWeight(standing);
        if(has_ && same(from)) {
            if(weight==link::StandingOff){has_=false;visits_=0;return Did::LetGo;}
            standing_=standing;
            return Did::Nothing;
        }
        if(weight==link::StandingOff)return Did::Nothing;          // Another board that manages nothing is nothing to this node.
        if(!has_){take(from,standing);return Did::Took;}
        if(weight>link::standingWeight(standing_)){take(from,standing);return Did::Moved;}
        return Did::Nothing;                                       // Between equals it stays where it is.
    }
    // A board has sent this node an Assign. True if the plan is to be taken: its own board's, or anyone's
    // while it has none. `did` says whether that made the sender its board.
    bool assigned(const uint8_t from[6],Did* did=nullptr) {
        if(did)*did=Did::Nothing;
        if(has_)return same(from);
        take(from,link::standingBefore);
        if(did)*did=Did::Took;
        return true;
    }
    // Its board has been silent too long: it has none now.
    void lost() {has_=false;visits_=0;}
    // Once at each visit. True when this is a visit to look at: it has a board.
    bool looks() {
        if(!has_){visits_=0;return false;}
        if(++visits_<lookEvery)return false;
        visits_=0;
        return true;
    }
private:
    bool same(const uint8_t from[6]) const {return !std::memcmp(from,board_,6);}
    void take(const uint8_t from[6],uint8_t standing) {std::memcpy(board_,from,6);has_=true;standing_=standing;visits_=0;}
    uint8_t board_[6]{};
    bool has_=false;
    uint8_t standing_=link::standingBefore,visits_=0;
};

}
