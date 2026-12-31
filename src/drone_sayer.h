#pragma once
// What drones say of themselves, between the 4.3" board and the handhelds beside it, both ways (Skateboard's Drone frame).
//
// Down. The board says its alerts on to the handhelds (src/told_alerts.h), whose own nodes hand everything to it; a
// drone's alert came there with an empty page. So the board says that drone's own words on as well: only of a drone it
// has told its holder of itself, whoever heard it, and to everyone, as it says its alerts. Nobody answers. A handheld
// is away from the meeting channel for some six and a half to thirteen seconds of each pass of its own, by its SCAN PLAN.
// So each message is said three times, four seconds apart, and then every seven seconds for as long as the drone is heard:
// a handheld that was away for all three, or was switched on since, has it too. A message heard again as it was is not a
// new one. A new place is, so while a drone flies its place goes about every four seconds. Told of again, as when it
// has come back, its words are said three times anew.
//
// An old place is not said. One this board's own radios heard is said for ten seconds. One another board handed over was
// heard some seconds before that, and the frame does not say how many (src/drone_age.h): three are counted for a node's,
// so it is said twice in the seven after it came; seven for a handheld's, so it is said once, in the three after it came.
// Neither takes the place of what may be newer, by the same rule as the page, but that a node's is taken as soon as a
// handheld's is said no more. With a handheld handing over every pass and a node's held off for up to ten seconds after each,
// nothing was said for much of the time, and a handheld that hears nothing itself waited longer for its first place. The
// cost is that on its page the drone may go back now and then. The three and the seven are guesses: a node's may be up to
// ten seconds old when it comes and a handheld's up to fifteen (src/drone_relay.h), so a place may be up to some eighteen
// when it is said. The drone's number and its pilot's do not change, and are said until it has been unheard for half a minute.
//
// Up. A handheld that is this board's node hands on what its own radios heard, by the same class a node does
// (src/drone_relay.h). Its frames wait in DroneInbox for the board's loop, which knows who is a handheld.
//
// It is kept in memory alone and written nowhere. Pure: no radio, no clock, no allocation.
#include "drone_age.h"
namespace lookout {
class DroneSayer {
public:
    static constexpr std::size_t most=8,kinds=DroneRelay::kinds,messageSize=DroneRelay::messageSize,toldMost=16;
    static constexpr uint8_t sayings=3;
    static constexpr uint32_t everyMs=1000,againMs=4000,slowMs=7000,oldMs=DroneRelay::oldMs,stillMs=30000;
    // In whichever task read it: the radios', or the loop with a handheld's. It waits for nothing: what comes while
    // another is at it is dropped, and the drone says it again.
    void heard(const uint8_t address[6],const uint8_t* messages,std::size_t size,uint32_t now,const DroneWho& who=DroneWho()) {
        if(busy_.test_and_set(std::memory_order_acquire)){missed_.fetch_add(1,std::memory_order_relaxed);return;}
        DroneRelay::each(messages,size,[&](const uint8_t* m) {
            const std::size_t kind=DroneRelay::kindOf(m);
            if(kind==kinds)return;
            Drone& d=placeFor(address,now);
            Message& kept=d.said[kind];const bool moves=DroneRelay::moves(kind);
            d.used=true;d.at=now;
            const bool spent=DroneAge::isNode(who.from) && kept.who.from==DroneFrom::Hand && isOld(kept.at,now);   // A handheld's that is said no more does not hold a node's off.
            if(moves && kept.any && !spent && !DroneAge::takes(who,kept.who,now-kept.at-DroneAge::of(kept.who.from)))return;   // There is a newer one.
            if(!kind && kept.any && !isOld(kept.at,now) && kept.bytes[1]>>4==1 && m[1]>>4!=1)return;   // A serial number is not given up for a session number.
            if(!kept.any || std::memcmp(kept.bytes,m,messageSize)){std::memcpy(kept.bytes,m,messageSize);kept.left=sayings;}
            kept.any=true;kept.at=moves?now-DroneAge::of(who.from):now;kept.who=who;
        });
        busy_.clear(std::memory_order_release);
    }
    // The rest is the loop's alone. This address was told to the holder: a drone, if it says of itself what a drone does.
    // `hisAlone`: only his own list has it. Those are kept apart, so that a street of them does not make a drone's address forgotten.
    void told(const uint8_t address[6],bool hisAlone=false) {
        for(Address& a:told_)if(a.used && !std::memcmp(a.bytes,address,6) && (hisAlone || &a<&told_[toldMost])){a.anew=true;return;}
        std::size_t& at=toldAt_[hisAlone];Address& a=told_[at+(hisAlone?toldMost:0)];
        at=(at+1)%toldMost;std::memcpy(a.bytes,address,6);a.used=a.anew=true;
    }
    // The frame to say now, or zero: one a second at most, the drone unsaid longest first.
    std::size_t step(uint8_t* frame,std::size_t room,uint8_t network,const uint8_t self[3],uint32_t now) {
        if((begun_ && now-lastAt_<everyMs) || busy_.test_and_set(std::memory_order_acquire))return 0;
        std::size_t length=0;Drone* chosen=nullptr;
        for(Drone& d:drones_) {
            if(!d.used)continue;
            for(Address& a:told_)if(a.used && (a.anew || !d.told) && !std::memcmp(a.bytes,d.address,6)) {
                d.told=true;
                if(a.anew){a.anew=false;for(Message& m:d.said)m.left=sayings;}
            }
            if(!d.told)continue;
            bool any=false;for(std::size_t k=0;k<kinds;++k)any|=due(d,k,now);
            if(any && (!chosen || (chosen->spoken && (!d.spoken || now-d.spokenAt>now-chosen->spokenAt))))chosen=&d;
        }
        if(chosen) {
            uint8_t messages[kinds*messageSize];std::size_t count=0;
            place_=static_cast<std::size_t>(chosen-drones_.data());inLast_={};
            for(std::size_t k=0;k<kinds;++k) {
                Message& m=chosen->said[k];
                if(!due(*chosen,k,now))continue;
                std::memcpy(messages+count++*messageSize,m.bytes,messageSize);
                if(m.left)--m.left;
                m.spoken=true;m.spokenAt=now;inLast_[k]=true;
            }
            length=skateboard::core::nodelink::writeDrone(frame,room,network,self,chosen->address,messages,count);
            chosen->spoken=true;chosen->spokenAt=now;lastAt_=now;begun_=true;++frames_;
        }
        busy_.clear(std::memory_order_release);
        return length;
    }
    // The radio did not take the frame step() gave last: its messages have not been said.
    void notSent() {
        ++refused_;
        if(place_>=most || busy_.test_and_set(std::memory_order_acquire))return;
        for(std::size_t k=0;k<kinds;++k)if(inLast_[k]){Message& m=drones_[place_].said[k];if(m.left<sayings)++m.left;m.spoken=false;}
        place_=most;
        busy_.clear(std::memory_order_release);
    }
    uint32_t frames() const {return frames_;}
    uint32_t refused() const {return refused_;}
    uint32_t missed() const {return missed_.load(std::memory_order_relaxed);}
private:
    struct Address {uint8_t bytes[6]{};bool used=false,anew=false;};      // `anew`: told since its words were last owed.
    struct Message {uint8_t bytes[messageSize]{};uint8_t left=0;bool any=false,spoken=false;DroneWho who;uint32_t at=0,spokenAt=0;};   // `at`: when it is taken to have been heard.
    struct Drone {uint8_t address[6]{};bool used=false,told=false,spoken=false;uint32_t at=0,spokenAt=0;std::array<Message,kinds> said{};};
    static bool since(uint32_t at,uint32_t now,uint32_t ms) {return DroneAge::past(now-at,ms);}
    static bool isOld(uint32_t at,uint32_t now) {return since(at,now,oldMs);}
    static bool due(const Drone& d,std::size_t kind,uint32_t now) {
        const Message& m=d.said[kind];
        return m.any && !(DroneRelay::moves(kind)?isOld(m.at,now):since(d.at,now,stillMs)) && (!m.spoken || since(m.spokenAt,now,m.left?againMs:slowMs));
    }
    Drone& placeFor(const uint8_t address[6],uint32_t now) {
        Drone* gives=&drones_[0];
        for(Drone& d:drones_) {
            if(d.used && !std::memcmp(d.address,address,6))return d;
            if(gives->used && (!d.used || !DroneAge::past(now-gives->at,now-d.at)))gives=&d;   // An empty place, or the longest unheard's.
        }
        *gives=Drone{};std::memcpy(gives->address,address,6);
        return *gives;
    }
    std::array<Drone,most> drones_{};std::array<Address,2*toldMost> told_{};std::size_t toldAt_[2]{},place_=most;std::array<bool,kinds> inLast_{};
    uint32_t lastAt_=0,frames_=0,refused_=0;bool begun_=false;std::atomic<uint32_t> missed_{0};
    std::atomic_flag busy_=ATOMIC_FLAG_INIT;
};
// Frames of drones' words from boards that are none of this board's nodes, from the radio's task to the loop, which lets
// go of all but a handheld's: another board that manages says such frames to everyone too, and they are not for this one.
// The caller guards it.
class DroneInbox {
public:
    static constexpr std::size_t most=6,frameMost=skateboard::core::nodelink::droneSize(skateboard::core::nodelink::droneMessagesMost);
    struct One {uint8_t from[3]{};uint8_t length=0;uint8_t frame[frameMost]{};};
    bool put(const uint8_t* frame,std::size_t length) {
        if(length<skateboard::core::nodelink::headerSize || length>frameMost || count_==most){++refused_;return false;}
        One& one=ring_[(first_+count_++)%most];
        std::memcpy(one.from,frame+5,3);one.length=static_cast<uint8_t>(length);std::memcpy(one.frame,frame,length);
        return true;
    }
    bool next(One& out) {
        if(!count_)return false;
        out=ring_[first_];first_=(first_+1)%most;--count_;
        return true;
    }
    uint32_t refused() const {return refused_;}
private:
    std::array<One,most> ring_{};std::size_t first_=0,count_=0;uint32_t refused_=0;
};
}
