#pragma once
// A board that manages, and when it says its standing to a node.
//
// The standing is the owner's setting: off (it manages nothing), on (it takes a node that has no one), or take
// all (it takes a node from a board that is only on). A node goes by it (node_board_choice.h). Saying it costs
// a frame on the channel every node shares, so a board says it only when a node does not have it right:
//
//   - a node takes a board for on until told, so a board that is on says nothing at all to a new node, and a
//     handheld of today is no louder than it was;
//   - a board that takes all tells each node once, with the Assign that answers its Hello, and again after the
//     node has restarted (a node keeps no standing through a restart);
//   - a change of the setting is told to each node at its next Hello;
//   - a node that looks is answered if this board stands higher than the one it works for, or if it is this
//     board's own and has it wrong. A frame to everyone is not acknowledged; a node that missed its telling,
//     a raising or a lowering, looks again within a few visits (it looks whatever it holds its board to be),
//     and is put right then.
//
// A board that is off and is still sent a Hello answers it with its standing alone and no Assign, at every Hello,
// so its nodes let go at once and do not wait out their fifteen visits. The 4.3" board does that; a handheld
// with NODES off takes no frame from a node at all, and its nodes let go after fifteen visits.
//
// A board that takes all must have a place for a node before it says so to it: the firmware asks its own table
// first, and says nothing to a node it could not deal.
//
// The setting is taken up through Switch: to take all, or to go off, only once the switch has rested three
// seconds, so that a slip taken back at once neither takes another board's nodes nor lets this board's go. From
// take all to on is at once (it takes and drops nobody), and the way back up waits the three seconds again.
// Pure: no radio and no clock.
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::standing {
namespace link=skateboard::core::nodelink;
// The NODES switch's three places, as the settings count them (SettingsApp::standing()), are the link's own numbers.
static_assert(link::StandingOff==0 && link::StandingOn==1 && link::StandingTakeAll==2,"settings_app.h counts a standing as the node link does");

class Says {
public:
    static constexpr std::size_t most=48;      // More nodes than either board manages. Past it the oldest telling is forgotten, and told again.
    void set(uint8_t standing) {standing_=standing;}
    uint8_t now() const {return standing_;}
    bool manages() const {return link::standingWeight(standing_)!=link::StandingOff;}
    // A node has said Hello to this board, having been up for `upSeconds`. True if the standing is to be said
    // with the answer: the node does not have it, or has started again since it was told.
    // `byAddress`: the Hello was sent to this board and no other, so the node takes this board for its own.
    bool hello(const uint8_t node[3],uint32_t upSeconds,bool byAddress=true) {
        Told& t=find(node);
        if(upSeconds+restartSlack<t.up)t.has=link::standingBefore;
        t.up=upSeconds;
        if(link::standingWeight(standing_)==link::StandingOff) {     // Off is said to every Hello sent to this board: a node that missed it comes again.
            const bool tell=byAddress || link::standingWeight(t.has)!=link::StandingOff;
            t.has=standing_;return tell;
        }
        if(link::standingWeight(t.has)==link::standingWeight(standing_))return false;
        t.has=standing_;
        return true;
    }
    // A node is looking, working for a board of standing `theirs`; `own` if that board is this one. True if
    // this board answers with its standing.
    bool looking(const uint8_t node[3],uint8_t theirs,bool own) {
        if(!link::answersLooking(standing_,theirs,own))return false;
        find(node).has=standing_;
        return true;
    }
    // How many nodes are held as told what this board's standing is now.
    std::size_t told() const {
        std::size_t n=0;
        for(const Told& t:told_)n+=t.used && link::standingWeight(t.has)==link::standingWeight(standing_);
        return n;
    }
private:
    static constexpr uint32_t restartSlack=5;  // Seconds a node's own count of its time up may fall back without its having restarted.
    struct Told {uint8_t node[3]{};bool used=false;uint8_t has=link::standingBefore;uint32_t up=0;};
    Told& find(const uint8_t node[3]) {
        for(Told& t:told_)if(t.used && !std::memcmp(t.node,node,3))return t;
        std::size_t at=0;
        while(at<most && told_[at].used)++at;
        if(at==most){at=next_;next_=(next_+1)%most;}
        told_[at]=Told{};std::memcpy(told_[at].node,node,3);told_[at].used=true;
        return told_[at];
    }
    Told told_[most];
    std::size_t next_=0;
    uint8_t standing_=link::StandingOn;
};

// The owner's setting, taken up. The first is taken as it is (a board starts as it was left). After that, to on
// at once; to take all or to off only when the switch has stood there for restMs.
class Switch {
public:
    static constexpr uint32_t restMs=3000;
    // Once a turn of the loop, under whatever guards `says`. True when the standing in force has just changed.
    bool step(uint8_t wanted,uint32_t nowMs,Says& says) {
        if(!begun_){begun_=true;seen_=wanted;since_=nowMs;const bool changed=says.now()!=wanted;says.set(wanted);return changed;}
        if(wanted!=seen_){seen_=wanted;since_=nowMs;}
        if(wanted==says.now())return false;
        if(link::standingWeight(wanted)!=link::StandingOn && nowMs-since_<restMs)return false;
        says.set(wanted);
        return true;
    }
    bool begun() const {return begun_;}
private:
    bool begun_=false;uint8_t seen_=link::StandingOn;uint32_t since_=0;
};

}
