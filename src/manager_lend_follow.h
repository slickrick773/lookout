#pragma once
// FIND through a lent node, for a board whose own radio cannot be on the target's channel: what to ask of
// manager_lend.h's Manager at each pass of the loop, what the page is to say, and the readings on their way
// from the radio's task to the page.
//
// While the page shows a target the board's radio cannot follow, a node is asked for (lend::Manager::want).
// A node that will not or does not answer is passed over once and another asked, a second apart; with none
// to lend the asking is tried again every two seconds, since a node may come live or come off an update. One
// FIND keeps a node for ten minutes at the most, counted from its first asking and through any change of
// node: after that the node is given back and the page says so, until it is left or shows something else.
// Leaving the page gives the node back.
//
// Pure: no radio and no clock. One caller at a time: a board whose radio task takes the readings guards it,
// and the Manager it is given, with one lock.
#include "manager_lend.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::lend {
class Follow {
public:
    // What the page is to say of the node.
    enum class Say : uint8_t {
        Nothing,       // No target that wants a node.
        Asking,        // A node is being asked and has not answered.
        Sitting,       // A node is on the channel: the page is as with a radio of its own there.
        NoNode,        // None can be lent now.
        GivenBack,     // This FIND has had a node for as long as one is kept.
    };
    struct Counts {
        uint32_t wanted=0;                         // Targets a node was wanted for.
        uint32_t lent=0,stale=0;                   // Times a node came to sit; times one went quiet for a while.
        uint32_t ends[8]{};                        // How each asking ended, by lend::End.
        uint32_t reasked=0;                        // A node being given back and asked again before it had said so.
        uint32_t capped=0;                         // FINDs that had a node for as long as one is kept.
        uint32_t noNode=0;                         // Askings that found none to lend.
        uint32_t passedOver=0;                     // Readings let go: the page did not take them in time.
    };
    struct Heard {int8_t dbm=0;uint32_t at=0;bool steady=false;};
    static constexpr uint32_t againMs=1000,noNodeMs=2000;
    static constexpr std::size_t room=96;          // More than one frame's readings.

    explicit Follow(uint32_t mostMs=600000):mostMs_(mostMs) {}

    // Every pass of the loop. `wanted`: the page shows a target for a node, which is `want`; `kept`: no node
    // is to be asked now (nodes are being updated, or the link is put aside). `nodes`: the fleet as it stands.
    Say step(Manager& manager,bool wanted,const Want& want,const Candidate* nodes,std::size_t count,uint32_t now,bool kept=false) {
        manager.step(now);
        watch(manager,now);
        said_=pass(manager,wanted,want,nodes,count,now,kept);
        was_=manager.state();                      // As this pass left it: what the radio's task does to it since is seen at the next.
        return said_;
    }
    Say said() const {return said_;}
    // In the radio's task, from Manager::readings(): one reading, on the board's clock.
    void reading(int8_t dbm,uint32_t at,bool steady) {
        if(held_==room){first_=(first_+1)%room;--held_;++counts_.passedOver;}
        ring_[(first_+held_)%room]={dbm,at,steady};++held_;
    }
    // In the loop: the next reading for the page, oldest first.
    bool next(Heard& out) {
        if(!held_)return false;
        out=ring_[first_];first_=(first_+1)%room;--held_;
        return true;
    }
    const Counts& counts() const {return counts_;}
    // Whether there is anything to tell the cable: a lend in hand, or one that ended within `forMs`.
    bool telling(const Manager& manager,uint32_t now,uint32_t forMs=10000) const {
        return manager.state()!=State::Idle || following_ || (endedAny_ && now-endedAt_<forMs);
    }
private:
    Say pass(Manager& manager,bool wanted,const Want& want,const Candidate* nodes,std::size_t count,uint32_t now,bool kept) {
        if(!wanted) {
            if(following_){following_=false;manager.leave(now);clear();}
            return Say::Nothing;
        }
        const bool same=following_ && want.purpose==want_.purpose && want.channel==want_.channel && !std::memcmp(want.target,want_.target,6);
        if(!same) {                                // Another target, or the first: its own ten minutes.
            if(following_)manager.leave(now);
            following_=true;want_=want;capped_=false;began_=false;skipping_=false;tried_=false;clear();++counts_.wanted;
        }
        if(capped_)return Say::GivenBack;
        // A band's sweep is watched for as long as its page is open (the owner's word, 2026-12-28): at the
        // limit the node is given back, that it has a turn at its round, and one is asked for again.
        const bool goesOn=want_.purpose==link::LendSpectrum;
        if(began_ && mostMs_ && now-beganAt_>=mostMs_) {
            ++counts_.capped;manager.leave(now);clear();
            if(goesOn){began_=false;tried_=false;return Say::Asking;}
            capped_=true;
            return Say::GivenBack;
        }
        if(kept){manager.leave(now);tried_=false;return Say::NoNode;}   // Asked for again the moment it is over.
        const State state=manager.state();
        const bool mine=state!=State::Idle && state!=State::GivingBack && sameWant(manager.wanted());
        if(mine)return state==State::Asking?Say::Asking:Say::Sitting;
        if(manager.giving()==End::TimedOut && !goesOn){capped_=true;++counts_.capped;clear();return Say::GivenBack;}   // The Manager's own limit.
        // Nothing in hand for this target: ask, but not at every pass.
        if(tried_ && now-triedAt_<(said_==Say::NoNode?noNodeMs:againMs))return said_==Say::NoNode?Say::NoNode:Say::Asking;
        tried_=true;triedAt_=now;
        if(state==State::GivingBack)++counts_.reasked;
        if(manager.want(want_,nodes,count,now,skipping_?skip_:nullptr)) {
            skipping_=false;
            if(!began_){began_=true;beganAt_=now;}
            return Say::Asking;
        }
        // None but the one passed over, perhaps: it is asked again the next time.
        skipping_=false;++counts_.noNode;
        return Say::NoNode;
    }
    bool sameWant(const Want& w) const {return w.purpose==want_.purpose && w.channel==want_.channel && !std::memcmp(w.target,want_.target,6);}
    void clear() {first_=held_=0;}
    // The Manager's state since the last pass: an end is counted once, and a node that would not is passed over.
    void watch(const Manager& manager,uint32_t now) {
        const State state=manager.state();
        if(state==State::Lent && was_!=State::Lent && was_!=State::Stale)++counts_.lent;
        if(state==State::Stale && was_!=State::Stale)++counts_.stale;
        if(state==State::Idle && was_!=State::Idle) {
            const End why=manager.ended();
            ++counts_.ends[static_cast<std::size_t>(why)&7];endedAny_=true;endedAt_=now;
            if(why==End::Refused || why==End::NodeSilent || why==End::NodeEnded){skipping_=true;std::memcpy(skip_,manager.node(),3);tried_=false;}
        }
        was_=state;
    }
    uint32_t mostMs_;Want want_{};Counts counts_{};
    bool following_=false,capped_=false,began_=false,skipping_=false,tried_=false,endedAny_=false;
    uint32_t beganAt_=0,triedAt_=0,endedAt_=0;uint8_t skip_[3]{};
    State was_=State::Idle;Say said_=Say::Nothing;
    Heard ring_[room]{};std::size_t first_=0,held_=0;
};
}
