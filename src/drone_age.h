#pragma once
// How old a drone's place is taken to be when it comes from another board, and which of two is the newer. The frame that
// carries it (Skateboard's Drone) does not say when it was heard, so it goes by who sent it. The page of a drone's alert
// (src/drone_facts.h) and what the 4.3" board says on (src/drone_sayer.h) both go by this, but for one thing said there.
//
// A node visits its board between two passes. One that listens for Wi-Fi does so every two seconds or so, one that listens
// for Bluetooth after a pass of three, so what it hands over is under four seconds old. Two may be longer about it. An
// ESP32-S31-Zero makes every third pass an inquiry of five, and then asks what answered for its name (SKIMMER SEARCH, on
// unless switched off); a board knows such a node by the Bluetooth Classic its radio has. And a node that did not find its
// board hands over at the next visit what it had for this one. A handheld is not there to be found while it sweeps the
// channels itself, which with nodes it does where they hear no networks, out in the country; nor either board while FIND
// is on its target's channel.
// No node hands over what is older than ten. A handheld hands over at the end of its own pass, up to thirteen seconds long,
// and what it hands over may be up to fifteen old (src/drone_relay.h). The 4.3" board says on what it counts as under ten.
//
// So one that comes does not take the place of what may be newer. What the board's own radios hear is taken at once. After
// anyone else's, a node's is not taken for four seconds, or for ten if it may have been longer about it; the 4.3" board's
// not for ten, and a handheld's not for fifteen. Too long a wait shows the last place a little longer; too short a one puts
// the drone back where it had been.
//
// Two nodes can hear the same drone, and what one hands over may be older than what the other did a moment before. So a
// node's is taken at once only after its own last one, and another node counts as anyone else: it waits its four seconds,
// or its ten. Which node it was is in the frame. Between two handhelds it is whichever came last.
//
// For saying a place on, it is counted as less old than it can be: three seconds for a node's, which is a Bluetooth pass,
// and seven for a handheld's. Counted as the oldest it can be, there would be no time to say it at all.
//
// Pure.
#include "drone_relay.h"
namespace lookout {
enum class DroneFrom : uint8_t {Own,Node,LateNode,Board,Hand};   // This board's own radios; a node of its own; one that may have been longer about it; the 4.3" board it works for; a handheld that works for it.
// Whose word a place is: what kind of board, and which one, by the three bytes its frames carry. (Without them: this board's
// own radios; and tests, to which all nodes are then one.)
struct DroneWho {
    DroneFrom from;uint8_t board[3]{};
    DroneWho(DroneFrom kind=DroneFrom::Own):from(kind) {}
    DroneWho(DroneFrom kind,const uint8_t* id):from(kind) {std::memcpy(board,id,sizeof board);}
};
struct DroneAge {
    static constexpr uint32_t nodeMs=3000,handMs=7000;      // For saying it on: counted this old when it comes. It may be older.
    static constexpr uint32_t nodeWaitMs=4000,lateWaitMs=DroneRelay::oldMs,boardWaitMs=10000,handWaitMs=DroneRelay::handOldMs;   // Passed over for this long after anyone else's.
    // How far apart a node's last two visits were, by its Hellos: `was` until now, and this one `since` its last. One within a
    // second is of the same visit, said again for want of an answer.
    static constexpr uint32_t apart(uint32_t was,uint32_t since) {return since<1000?was:since;}
    // Which of the two a node is: by what it has said its radio has (its Radio frame), and by how far apart those were.
    static constexpr DroneFrom fromNode(uint8_t radio,uint32_t apartMs) {
        return radio&skateboard::core::nodelink::BluetoothClassic || apartMs>nodeWaitMs?DroneFrom::LateNode:DroneFrom::Node;
    }
    static constexpr bool isNode(DroneFrom from) {return from==DroneFrom::Node || from==DroneFrom::LateNode;}
    static constexpr uint32_t of(DroneFrom from) {return from==DroneFrom::Own?0:isNode(from)?nodeMs:handMs;}
    // Whether one that comes now takes the place of one that came `since` milliseconds ago.
    static bool takes(const DroneWho& who,const DroneWho& kept,uint32_t since) {
        const DroneFrom from=who.from;const bool same=isNode(from)?isNode(kept.from) && !std::memcmp(who.board,kept.board,sizeof who.board):from==kept.from;
        if(from==DroneFrom::Own || same)return true;
        return past(since,from==DroneFrom::Node?nodeWaitMs:from==DroneFrom::LateNode?lateWaitMs:from==DroneFrom::Board?boardWaitMs:handWaitMs);
    }
    static constexpr bool past(uint32_t since,uint32_t ms) {return DroneRelay::past(since,ms);}
};
}
