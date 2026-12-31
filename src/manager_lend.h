#pragma once
// A node lent to a board that manages: the board's side.
//
// The board's one radio lives on the meeting channel, and some boards have no 5 GHz. For FIND on a channel
// its own radio cannot be on, the board asks one node to leave the round and sit there, and takes that
// node's readings as if its own radio had heard them (Skateboard's core/node_link.h: Lend, Lent, Readings;
// the node's side is node_lend.h). The board's radio never leaves the meeting channel for it.
//
// A node hears its board only while it visits, so everything here is said in answer to a Hello and takes a
// visit to take effect. One node at a time. From the asking to the giving back:
//
//   Idle        nothing lent.
//   Asking      a node is chosen and told at each of its Hellos; it has not answered yet.
//   Lent        it says it is sitting, or its readings have come.
//   Stale       lent, and nothing from it for a few seconds: the page should say so. Still told at each Hello.
//   GivingBack  told to stop at each Hello, until it says it has, or until its lease has run out by itself.
//
// And how it ended: given back, refused (and why), the node silent, the node ended it itself (its lease ran
// out: it had stopped hearing this board), or this board's own limit on how long one node is kept.
//
// What the fleet is without meanwhile is one node's share of the round: dealing is to leave a lent node out
// (lentTo()), as it leaves out a node that listens for Bluetooth.
//
// Pure: no radio and no clock; one caller at a time.
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::lend {
namespace link=skateboard::core::nodelink;

// The first node build that takes a Lend (firmware/xiao_c5_node).
constexpr uint16_t firstBuild=27;
// And the first that sweeps a band for its board (LendSpectrum).
constexpr uint16_t firstSweepBuild=28;

// A node as the board's dealing knows it, for choosing which to lend.
struct Candidate {
    uint8_t id[3]{};
    uint16_t build=0;
    uint8_t radio=link::radioBefore;           // What its Radio frame said, or what a node that never sent one has.
    bool live=false;
    bool bluetooth=false;                      // It has the Bluetooth role: never lent.
    bool busy=false;                           // An image is on offer to it or being fetched: never lent.
    bool stranger=false;                       // This board has a key and that node has not said it: not told what is being found.
    bool heardTarget=false;                    // It was the one that last handed over what is being found: it is in reach of it.
    int8_t signal=0;                           // Its last Hello as the board heard it; 0: not known.
    bool handheld=false;                       // A handheld working as a node (hand_over.h): asked only when no node can be, and none need be left sweeping for it.
};
constexpr std::size_t none=static_cast<std::size_t>(-1);
// Which node to lend for a channel, or `none`. One that is live, knows the frame, has the channel, is not
// listening for Bluetooth and is not being updated; and only if `leastLeft` other live nodes are left
// sweeping Wi-Fi. Of those, one that heard the target before another, then the one this board hears loudest,
// then the lowest place. `skip`: a node that has just failed to answer, to be passed over.
inline std::size_t pick(const Candidate* nodes,std::size_t count,uint8_t channel,std::size_t leastLeft=1,const uint8_t* skip=nullptr,uint16_t build=firstBuild) {
    std::size_t sweeping=0,best=none;
    for(std::size_t i=0;i<count;++i)sweeping+=nodes[i].live && !nodes[i].bluetooth && !nodes[i].handheld;
    const bool spare=sweeping>=leastLeft+1;
    const auto loud=[](int8_t s){return s<0?int(s):-128;};
    for(std::size_t i=0;i<count;++i) {
        const Candidate& n=nodes[i];
        if(!n.live || n.bluetooth || n.busy || n.stranger || n.build<build || !link::radioCovers(n.radio,channel))continue;
        if(skip && !std::memcmp(n.id,skip,3))continue;
        if(!n.handheld && !spare)continue;
        if(best!=none && n.handheld!=nodes[best].handheld){if(!n.handheld)best=i;continue;}
        if(best==none || (n.heardTarget && !nodes[best].heardTarget) || (n.heardTarget==nodes[best].heardTarget && loud(n.signal)>loud(nodes[best].signal)))best=i;
    }
    return best;
}

struct Limits {
    uint16_t sitMs=500;                        // Asked of the node: away from the meeting channel between two visits.
    uint16_t sweepMs=800;                      // The same for a band's sweep: two rows' worth on 5 GHz, as measured on a node alone.
    uint8_t leaseSeconds=10;                   // Asked of the node: with this board silent, the longest it stays lent.
    uint32_t askMs=5000;                       // Asked and not answered for this long: that node is given up.
    uint32_t staleMs=3000;                     // Lent and nothing from it for this long: stale. FIND calls a target lost after as long.
    uint32_t silentMs=8000;                    // And for this long: the lend is over. Under the lease, so the node is still sitting when it is given up.
    uint32_t mostMs=600000;                    // The longest one node is kept from the round for one asking; 0: no limit.
    uint8_t leastLeft=1;                       // Nodes that must be left sweeping Wi-Fi.
};
enum class State : uint8_t {Idle,Asking,Lent,Stale,GivingBack};
enum class End : uint8_t {
    None,              // Nothing has ended yet.
    GivenBack,         // Told to stop, and it said it had.
    NotConfirmed,      // Told to stop and never heard to say so: its lease has run out by now, by its own clock.
    Refused,           // The node would not: refusal() says why.
    NodeSilent,        // Asked and never answered, or lent and then not heard.
    NodeEnded,         // The node said it was over, unasked: its lease ran out, so it had stopped hearing this board.
    TimedOut,          // This board's own limit on how long a node is kept.
    NoNode,            // No node could be lent for that channel.
};
struct Want {
    uint8_t purpose=link::LendFind;
    uint8_t channel=0;
    uint8_t target[6]{};
};
struct Counts {
    uint32_t askings=0,sayings=0,stops=0;      // Askings begun; Lends said for them; stops said.
    uint32_t frames=0,readings=0;              // Readings frames taken; readings in them.
    uint32_t again=0,missed=0;                 // Frames heard twice (a retry whose first try had arrived); frames missed, by their numbers.
    uint32_t heard=0,listenedMs=0;             // As the node counted: the target's frames, and the time it listened.
    uint32_t strays=0;                         // A node found sitting for an asking this board does not hold: told to stop.
    uint32_t rows=0;                           // Rows frames taken: a band's sweeps from a node lent for them.
};

class Manager {
public:
    explicit Manager(Limits limits={},uint16_t firstAsking=0):limits_(limits),asking_(firstAsking) {}

    // The page wants a node on a channel. True if one is being asked or is lent for exactly this already, or
    // one was chosen now. False with ended()==NoNode when none can be lent. While another want is in hand
    // the same node is asked the new thing if its radio has the channel; otherwise false, and the caller
    // leaves and asks again once idle.
    bool want(const Want& w,const Candidate* nodes,std::size_t count,uint32_t now,const uint8_t* skip=nullptr) {
        if(state_!=State::Idle) {
            const bool same=w.purpose==want_.purpose && w.channel==want_.channel && !std::memcmp(w.target,want_.target,6);
            if(same && state_!=State::GivingBack)return true;
            if(!link::radioCovers(radio_,w.channel))return false;
            begin(w,now);
            return true;
        }
        const std::size_t at=pick(nodes,count,w.channel,limits_.leastLeft,skip,w.purpose==link::LendSpectrum?firstSweepBuild:firstBuild);
        if(at==none){end_=End::NoNode;return false;}
        std::memcpy(node_,nodes[at].id,3);radio_=nodes[at].radio;
        begin(w,now);
        return true;
    }
    // The page no longer wants it: the node is told to stop at its next Hello.
    void leave(uint32_t now) {
        if(state_==State::Asking || state_==State::Lent || state_==State::Stale)back(now,End::GivenBack);
    }
    // A node's Hello, after its Assign: whether a Lend is to be said to it now, and what.
    bool hello(const uint8_t id[3],uint32_t now,link::LendAsk& say) {
        step(now);
        if(state_!=State::Idle && !std::memcmp(id,node_,3)) {
            say=link::LendAsk{};say.asking=asking_;
            if(state_==State::GivingBack){say.purpose=link::LendStop;++counts_.stops;return true;}
            say.purpose=want_.purpose;say.channel=want_.channel;say.sitMs=want_.purpose==link::LendSpectrum?limits_.sweepMs:limits_.sitMs;say.leaseSeconds=limits_.leaseSeconds;std::memcpy(say.target,want_.target,6);
            ++counts_.sayings;
            return true;
        }
        if(stray_ && !std::memcmp(id,strayNode_,3)) {            // Sitting for an asking this board does not hold: stopped.
            say=link::LendAsk{};say.asking=strayAsking_;say.purpose=link::LendStop;stray_=false;++counts_.stops;
            return true;
        }
        return false;
    }
    // A node's Lent.
    void lent(const uint8_t id[3],const link::LentNow& l,uint32_t now) {
        if(state_==State::Idle || std::memcmp(id,node_,3) || l.asking!=asking_) {
            if(l.state==link::LentSitting)stray(id,l.asking);
            return;
        }
        if(l.state==link::LentSitting) {
            if(state_==State::Asking || state_==State::Stale)state_=State::Lent;
            if(state_==State::Lent)heardAt_=now;
            return;
        }
        // Over, by the node's word.
        if(state_==State::GivingBack){finish(pendingEnd_);confirmed_=true;return;}
        if(l.state>=link::LentNotKnown && l.state<=link::LentBusy){refusal_=l.state;finish(End::Refused);return;}
        finish(End::NodeEnded);
    }
    // A node's Readings, already begun on the frame. Each reading goes to take(dbm, at, steady) with `at` on
    // this board's clock. False if the frame is not for what is lent now, or was heard before.
    template<class Take> bool readings(const uint8_t id[3],link::ReadingsReader& reader,uint32_t now,Take take) {
        const link::ReadingsHead& head=reader.head();
        if(state_==State::Idle || std::memcmp(id,node_,3) || head.asking!=asking_){stray(id,head.asking);return false;}
        if(state_==State::GivingBack)return false;
        if(heardAny_ && head.sequence==sequence_){++counts_.again;return false;}
        // A frame numbered before the last one came late (a retry that lost its place): its readings are
        // taken, and it neither counts as thousands missed nor moves the number back. Without this
        // missed once went from 1 to 65,355 in one step.
        const bool late=heardAny_ && static_cast<uint16_t>(head.sequence-sequence_)>=0x8000u;
        if(late)++counts_.again;
        else {
            if(heardAny_)counts_.missed+=link::readingsMissed(sequence_,head.sequence);
            sequence_=head.sequence;
        }
        heardAny_=true;
        state_=State::Lent;heardAt_=now;
        ++counts_.frames;counts_.heard+=head.heard;counts_.listenedMs+=head.listenedMs;
        link::Reading r;
        while(reader.next(r)) {
            if(r.ageMs>=link::readingAgeMost)continue;           // That old or more: when is not known.
            take(r.dbm,now-r.ageMs,r.steady);++counts_.readings;
        }
        return true;
    }
    // A node's Rows, read by the kit: one sweep of a band, given to take(head, levels). False if it is not for
    // what is lent now, was heard before, or came late (a sweep older than the one last drawn is not drawn).
    template<class Take> bool rows(const uint8_t id[3],const link::RowHead& head,const uint8_t* levels,uint32_t now,Take take) {
        if(state_==State::Idle || std::memcmp(id,node_,3) || head.asking!=asking_){stray(id,head.asking);return false;}
        if(state_==State::GivingBack || want_.purpose!=link::LendSpectrum)return false;
        if(heardAny_ && head.sequence==sequence_){++counts_.again;return false;}
        if(heardAny_ && static_cast<uint16_t>(head.sequence-sequence_)>=0x8000u){++counts_.again;return false;}
        if(heardAny_)counts_.missed+=link::readingsMissed(sequence_,head.sequence);
        sequence_=head.sequence;heardAny_=true;
        state_=State::Lent;heardAt_=now;
        ++counts_.rows;
        take(head,levels);
        return true;
    }
    // Every pass of the board's loop.
    void step(uint32_t now) {
        if(state_==State::Idle)return;
        if(state_==State::GivingBack) {
            // Its lease has run out by its own clock by now, heard or not.
            if(age(now,backAt_)>=limits_.leaseSeconds*1000u+2000u)finish(pendingEnd_==End::GivenBack?End::NotConfirmed:pendingEnd_);
            return;
        }
        if(limits_.mostMs && age(now,wantedAt_)>=limits_.mostMs){back(now,End::TimedOut);return;}
        if(state_==State::Asking){if(age(now,askedAt_)>=limits_.askMs)finish(End::NodeSilent);return;}
        // The node's words are stamped in the radio's task and this is asked from the loop, with a time read a
        // moment earlier: a word heard since then is not four thousand million milliseconds old. (Without this
        // a node handing rows over twice a second was called silent, and another asked.)
        const uint32_t quiet=age(now,heardAt_);
        if(quiet>=limits_.silentMs){finish(End::NodeSilent);return;}
        if(state_==State::Lent && quiet>=limits_.staleMs)state_=State::Stale;
    }
    State state() const {return state_;}
    End giving() const {return state_==State::GivingBack?pendingEnd_:End::None;}   // While it is being given back: why.
    End ended() const {return end_;}                             // How the last one ended.
    bool confirmed() const {return confirmed_;}                  // The node itself said it was over.
    uint8_t refusal() const {return refusal_;}                   // A LentState, after End::Refused.
    // Whether this node is out of the round for this board: dealing leaves it out.
    bool lentTo(const uint8_t id[3]) const {return state_!=State::Idle && !std::memcmp(id,node_,3);}
    const uint8_t* node() const {return node_;}                  // The node asked or lent, and after an end the one it was.
    uint16_t asking() const {return asking_;}
    const Want& wanted() const {return want_;}
    const Counts& counts() const {return counts_;}
    const Limits& limits() const {return limits_;}
    // How many nodes must be left sweeping Wi-Fi: a bench with one node alone asks for none.
    void leastLeft(uint8_t nodes) {limits_.leastLeft=nodes;}
private:
    void begin(const Want& w,uint32_t now) {
        want_=w;++asking_;state_=State::Asking;askedAt_=wantedAt_=now;heardAny_=false;confirmed_=false;refusal_=0;end_=End::None;
        ++counts_.askings;
    }
    void back(uint32_t now,End why) {state_=State::GivingBack;backAt_=now;pendingEnd_=why;}
    void finish(End why) {state_=State::Idle;end_=why;confirmed_=false;}
    // How long since `then`, by a `now` that may have been read a moment before it: never the long way round.
    static uint32_t age(uint32_t now,uint32_t then) {return static_cast<int32_t>(now-then)<0?0:now-then;}
    void stray(const uint8_t id[3],uint16_t asking) {
        if(state_!=State::Idle && !std::memcmp(id,node_,3))return;   // The node in hand: a word of an asking before this one, late.
        if(!stray_)++counts_.strays;
        stray_=true;std::memcpy(strayNode_,id,3);strayAsking_=asking;
    }
    Limits limits_;Want want_{};Counts counts_{};
    State state_=State::Idle;End end_=End::None,pendingEnd_=End::GivenBack;
    uint8_t node_[3]{},radio_=0,refusal_=0;
    uint16_t asking_=0,sequence_=0;bool heardAny_=false,confirmed_=false;
    uint32_t askedAt_=0,wantedAt_=0,heardAt_=0,backAt_=0;
    bool stray_=false;uint8_t strayNode_[3]{};uint16_t strayAsking_=0;
};
}
