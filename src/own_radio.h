#pragma once
// Who has a board's one Wi-Fi radio, for a board that manages nodes. Its radio lives on the node link's
// meeting channel: while it is anywhere else a node's frame to it is not acknowledged and is sent again,
// and a Hello is not answered. Two things take it away. A page that sweeps the band takes short turns,
// each followed by a rest on the meeting channel (SPECTRUM, as the handheld's spectrum_live.h paces its
// own). FIND holds the channel of what is being found for as long as its page is open, as the handheld's
// does. A hold comes before a turn, and neither is given while the radio is not to leave at all (nodes
// fetching an image over it). Last of all, with no node to sweep for it, the board listens on the other
// channels itself (manager_solo.h): one channel at a time, long enough for a beacon, with the same rest after.
//
// The Arbiter says where the radio should be and counts what being away cost; the product moves the radio
// and says at every pass where it is. The Tap is FIND's ear: of the frames heard, the ones the address
// being found sent. Pure, both: no radio, no clock, no lock. One caller at a time; a product that feeds
// the Tap from its radio's task puts its own lock round it.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::ownradio {
enum class Use : uint8_t {Meeting,Turn,Hold,Listen};
struct Limits {
    uint8_t highest=14;                        // The radio's highest Wi-Fi channel: 14 with 2.4 GHz alone, 0 for any.
    uint16_t turnMs=40;                        // A turn at its longest: well under the 90 ms a node goes on trying a frame.
    uint16_t restLeastMs=60,restMostMs=1000;   // On the meeting channel after being away: twice as long as that was, within these.
    uint16_t listenMs=110;                     // One channel listened on: a beacon comes about every 102 ms.
    uint16_t againMs=1000;                     // A channel the radio would not go to is not tried again sooner.
};
struct Ask {
    uint8_t hold=0;                            // FIND: the channel to sit on. 0: nothing to hold, or its channel not known.
    bool turns=false;                          // A sweep wants its short turns.
    uint8_t listen=0;                          // The board's own scan: the next channel to listen on. 0: no such scan now.
    bool kept=false;                           // The radio is not to leave at all.
};
// Where the radio should be now. For a Turn the channel is 0: the guest tunes the radio itself, and the
// product says 0 for where it is until the guest has given it back.
struct Want {Use use=Use::Meeting;uint8_t channel=0;};
struct Counts {
    uint32_t turns=0,holds=0,listens=0;        // Times the radio left the meeting channel, for each.
    uint32_t awayMs=0,longestMs=0;             // Off the meeting channel: in all, and the longest stretch.
    uint32_t setAside=0;                       // Times something asked was not given because the radio was kept.
    uint32_t beyond=0;                         // Holds asked on a channel this radio has not got.
    uint32_t notReached=0,notBack=0;           // The radio would not go, or would not come back.
};

class Arbiter {
public:
    explicit Arbiter(uint8_t meeting,Limits limits={}):meeting_(meeting),limits_(limits) {}
    bool reaches(uint8_t channel) const {return channel && (!limits_.highest || channel<=limits_.highest);}
    // Every pass of the product's loop. `where` is the channel the radio is on now, 0 while a guest has it.
    Want step(const Ask& ask,uint32_t now,uint8_t where) {
        const bool away=where!=meeting_;
        if(began_ && away_) {const uint32_t gone=now-last_;counts_.awayMs+=gone;stretch_+=gone;}
        if(away && !away_){stretch_=0;++(state_==Use::Turn?counts_.turns:state_==Use::Listen?counts_.listens:counts_.holds);}     // Counted when it has left, not when it was told to.
        if(!away && away_) {
            counts_.longestMs=std::max(counts_.longestMs,stretch_);
            backAt_=now;rested_=false;
            rest_=std::clamp<uint32_t>(2*std::min<uint32_t>(stretch_,limits_.restMostMs),limits_.restLeastMs,limits_.restMostMs);
        }
        away_=away;last_=now;began_=true;

        const Want meeting{Use::Meeting,meeting_};
        const bool hold=ask.hold && ask.hold!=meeting_;      // What is on the meeting channel is found from where the radio is.
        if(ask.kept) {
            if((hold || ask.turns) && !aside_){++counts_.setAside;aside_=true;}
            state_=Use::Meeting;return meeting;
        }
        aside_=false;
        if(hold) {
            if(!reaches(ask.hold)) {
                if(beyond_!=ask.hold){++counts_.beyond;beyond_=ask.hold;}
                state_=Use::Meeting;return meeting;
            }
            if(refused_==ask.hold && now-refusedAt_<limits_.againMs){state_=Use::Meeting;return meeting;}
            state_=Use::Hold;held_=ask.hold;
            return {Use::Hold,ask.hold};
        }
        beyond_=0;
        if(state_==Use::Hold)state_=Use::Meeting;
        if(!ask.turns) {
            const bool listen=ask.listen && ask.listen!=meeting_ && reaches(ask.listen);
            if(!listen){state_=Use::Meeting;return meeting;}
            if(state_==Use::Listen) {                        // The channel given, whatever is asked for next, until its time is up.
                if(now-turnFrom_<limits_.listenMs)return {Use::Listen,held_};
                state_=Use::Meeting;return meeting;
            }
            state_=Use::Meeting;
            if(away || (!rested_ && now-backAt_<rest_))return meeting;
            rested_=true;state_=Use::Listen;turnFrom_=now;held_=ask.listen;
            return {Use::Listen,held_};
        }
        if(state_==Use::Listen)state_=Use::Meeting;          // A sweep comes before the board's own scan.
        if(state_==Use::Turn) {
            if(now-turnFrom_<limits_.turnMs)return {Use::Turn,0};
            state_=Use::Meeting;return meeting;              // Its time is up: back, whatever the guest was at.
        }
        if(away || (!rested_ && now-backAt_<rest_))return meeting;
        rested_=true;state_=Use::Turn;turnFrom_=now;
        return {Use::Turn,0};
    }
    // The radio would not go to the channel step() last said to hold, or to listen on.
    void refused(uint32_t now) {
        if(state_==Use::Listen){++counts_.notReached;state_=Use::Meeting;return;}   // Its scan leaves that channel out.
        if(state_!=Use::Hold)return;
        ++counts_.notReached;refused_=held_;refusedAt_=now;state_=Use::Meeting;
    }
    // It would not come back to the meeting channel. step() goes on saying Meeting; the product tries again.
    void notBack() {++counts_.notBack;}
    bool away() const {return away_;}                        // As last said to step().
    Use use() const {return state_;}
    uint8_t meeting() const {return meeting_;}
    const Counts& counts() const {return counts_;}
private:
    uint8_t meeting_;Limits limits_;Counts counts_{};
    Use state_=Use::Meeting;bool began_=false,away_=false,aside_=false,rested_=true;
    uint32_t last_=0,stretch_=0,backAt_=0,rest_=0,turnFrom_=0,refusedAt_=0;
    uint8_t held_=0,beyond_=0,refused_=0;
};

// FIND's ear. Each frame the one address being found sent, with its strength and when, in a small ring
// from the radio's task to the page's.
class Tap {
public:
    struct Heard {int8_t dbm;uint32_t at;bool steady;};      // `steady`: a beacon or an answer to a probe, sent at one strength.
    static constexpr std::size_t room=64;
    // A new address empties the ring; the same one again changes nothing.
    void follow(const uint8_t address[6]) {
        if(!on_ || std::memcmp(target_,address,6)){std::memcpy(target_,address,6);head_=tail_=0;}
        on_=true;
    }
    bool stop() {const bool was=on_;on_=false;return was;}
    bool on() const {return on_;}
    // A frame as the radio heard it, from its first byte, at least its 24 of header. True if the target sent it.
    bool frame(const uint8_t* frame,std::size_t length,int8_t dbm,uint32_t at) {
        if(!on_ || !frame || length<24)return false;
        const uint8_t kind=frame[0]&0x0C;
        if(kind!=0x00 && kind!=0x08)return false;            // Management and data: a control frame has no sender in that place.
        if(std::memcmp(frame+10,target_,6))return false;     // Address 2: who sent it.
        if(head_-tail_>=room){++dropped_;return true;}
        ring_[head_%room]={dbm,at,frame[0]==0x80 || frame[0]==0x50};++head_;++frames_;
        return true;
    }
    bool next(Heard& out) {
        if(tail_==head_)return false;
        out=ring_[tail_%room];++tail_;return true;
    }
    uint32_t frames() const {return frames_;}
    uint32_t dropped() const {return dropped_;}
private:
    Heard ring_[room]{};uint32_t head_=0,tail_=0,frames_=0,dropped_=0;
    uint8_t target_[6]{};bool on_=false;
};
}
