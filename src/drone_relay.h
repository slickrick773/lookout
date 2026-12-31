#pragma once
// What drones say of themselves, kept by a board that works for another until it can hand it on: Skateboard's Drone
// frame. A node's other frames carry a drone's address and a mark that it is one; its place, its height, its serial
// number and where its pilot stands were heard by the node and went no further, so the board's alert had an empty page.
//
// Of each drone the newest message of each kind the page is made from (its number, its place, its pilot's, the
// pilot's own registration), as it came and unread. By Bluetooth a drone sends them one at a time; by Wi-Fi all together.
//
// The radios' tasks put in and the loop takes out. Neither waits for the other: what comes while the other is at it is
// dropped and counted, and the drone says it again within seconds. What was heard more than ten seconds ago is not
// handed on: the board shows a drone's words with no age beside them, so an old place would read as where it is now.
// A handheld that works for a 4.3" board hands over at the end of its own pass, up to some thirteen seconds long (SCAN
// PLAN, LINGER), so its limit is fifteen: with ten, what it heard early in such a pass was never handed on.
//
// Where a pilot stands is in here. It is kept in memory alone, about a kilobyte, and written nowhere.
//
// Pure: no radio, no clock, no allocation. A node's is made in external memory, and without that there is none.
#include "skateboard/core/node_link.h"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout {
class DroneRelay {
public:
    static constexpr std::size_t most=8,kinds=4,messageSize=skateboard::core::nodelink::droneMessage;
    static constexpr uint32_t oldMs=10000,handOldMs=15000;                  // A node's limit, and a handheld's.
    explicit DroneRelay(uint32_t limit=oldMs):limit_(limit) {}
    // A frame that went out, for sent(): which drone, and which hearings of it were in it.
    struct Frame {std::size_t place=most;std::array<uint32_t,kinds> turns{};};
    // Which of the four a message is; `kinds` for any other, and for a number that says it is of no sort.
    static std::size_t kindOf(const uint8_t* m) {
        switch(m[0]>>4) {
        case 0:return m[1]>>4?0:kinds;
        case 1:return 1;
        case 4:return 2;
        case 5:return 3;
        default:return kinds;
        }
    }
    // Whether `ms` have gone by since something, which was `since` ago by the clock. A radio goes on listening after the
    // clock was read, so what it heard may be a moment ahead of it: up to a second below nothing is no time at all. No more
    // than that: read as a signed number, all from over 24.8 days ago would be ahead. A drone's serial number would then keep
    // out the session number it sends now, and on a board's page no other board's place would take the place of an old one.
    static constexpr bool past(uint32_t since,uint32_t ms) {return since+1000>=ms+1000;}
    // Of the four, those that can be another a moment later: where it is, and where its pilot is. The numbers stay as they are.
    static bool moves(std::size_t kind) {return kind==1 || kind==2;}
    // Each message in one message or a pack of them, as RemoteId::read takes them.
    template<class To> static void each(const uint8_t* m,std::size_t size,To to) {
        if(!m || size<messageSize)return;
        if(m[0]>>4!=0xF){to(m);return;}
        if(m[1]!=messageSize || !m[2] || m[2]>9)return;
        for(std::size_t i=0;i<m[2] && 3+(i+1)*messageSize<=size;++i)to(m+3+i*messageSize);
    }
    // On the radio's task that heard it.
    void heard(const uint8_t address[6],const uint8_t* messages,std::size_t size,uint32_t now) {
        if(busy_.test_and_set(std::memory_order_acquire)){missed_.fetch_add(1,std::memory_order_relaxed);return;}
        each(messages,size,[&](const uint8_t* m) {
            const std::size_t kind=kindOf(m);
            if(kind==kinds)return;
            Drone& d=placeFor(address);
            Message& kept=d.said[kind];
            // Some send a session number beside their serial number: the serial number is the one to hand on.
            if(!kind && kept.turn && !isOld(kept.at,now) && kept.bytes[1]>>4==1 && m[1]>>4!=1)return;
            std::memcpy(kept.bytes,m,messageSize);kept.at=now;kept.turn=nextTurn();kept.waits=true;d.turn=kept.turn;
            heard_.fetch_add(1,std::memory_order_relaxed);
        });
        busy_.clear(std::memory_order_release);
    }
    // The next drone with something not handed on yet, as a frame: its length, or zero with none. It waits still until
    // sent() says it went, so a frame that was not taken is written again at the next visit, if it is not too old by then.
    std::size_t write(uint8_t* frame,std::size_t room,uint8_t network,const uint8_t self[3],uint32_t now,Frame& out) {
        out=Frame{};
        if(busy_.test_and_set(std::memory_order_acquire))return 0;
        std::size_t length=0;uint32_t oldest=0;
        for(std::size_t i=0;i<most;++i) {
            Drone& d=drones_[i];uint32_t first=0;
            for(Message& m:d.said) {
                if(m.waits && isOld(m.at,now)){m.waits=false;old_.fetch_add(1,std::memory_order_relaxed);}
                if(m.waits && (!first || int32_t(m.turn-first)<0))first=m.turn;
            }
            if(first && (out.place==most || int32_t(first-oldest)<0)){out.place=i;oldest=first;}   // The one that has waited longest.
        }
        if(out.place!=most) {
            const Drone& d=drones_[out.place];std::size_t count=0;
            uint8_t messages[kinds*messageSize];
            for(std::size_t k=0;k<kinds;++k)if(d.said[k].waits){std::memcpy(messages+count++*messageSize,d.said[k].bytes,messageSize);out.turns[k]=d.said[k].turn;}
            length=skateboard::core::nodelink::writeDrone(frame,room,network,self,d.address,messages,count);
        }
        busy_.clear(std::memory_order_release);
        return length;
    }
    // Whether a visit now would have something to hand on.
    bool waiting(uint32_t now) {
        if(busy_.test_and_set(std::memory_order_acquire))return false;
        bool any=false;for(const Drone& d:drones_)for(const Message& m:d.said)any|=m.waits && !isOld(m.at,now);
        busy_.clear(std::memory_order_release);
        return any;
    }
    // That frame arrived: what was in it waits no more, unless it has been heard anew since.
    void sent(const Frame& frame) {
        if(frame.place>=most || busy_.test_and_set(std::memory_order_acquire))return;   // Said once more, then: no harm.
        for(std::size_t k=0;k<kinds;++k) {
            Message& m=drones_[frame.place].said[k];
            if(frame.turns[k] && m.turn==frame.turns[k])m.waits=false;
        }
        busy_.clear(std::memory_order_release);
    }
    // One visit: a frame a drone, to `deliver(frame,length)`, which says whether it arrived. It ends at the first that
    // did not, since the next would not either and the visit has other things to hand over.
    template<class Deliver> void visit(uint8_t* frame,std::size_t room,uint8_t network,const uint8_t self[3],uint32_t now,Deliver deliver) {
        for(std::size_t i=0;i<most;++i) {
            Frame out;const std::size_t length=write(frame,room,network,self,now,out);
            if(!length)return;
            if(!deliver(static_cast<const uint8_t*>(frame),length)){lost_.fetch_add(1,std::memory_order_relaxed);return;}
            handed_.fetch_add(1,std::memory_order_relaxed);sent(out);
        }
    }
    // There is no board to hand it to.
    void clear() {
        if(busy_.test_and_set(std::memory_order_acquire))return;
        for(Drone& d:drones_)d=Drone{};
        busy_.clear(std::memory_order_release);
    }
    // Counts since the start: messages kept, messages let go because they grew old waiting, frames that arrived and did
    // not, and hearings dropped because the other task was at it.
    uint32_t messages() const {return heard_.load(std::memory_order_relaxed);}
    uint32_t old() const {return old_.load(std::memory_order_relaxed);}
    uint32_t handed() const {return handed_.load(std::memory_order_relaxed);}
    uint32_t lost() const {return lost_.load(std::memory_order_relaxed);}
    uint32_t missed() const {return missed_.load(std::memory_order_relaxed);}
private:
    struct Message {uint8_t bytes[messageSize]{};bool waits=false;uint32_t at=0,turn=0;};
    struct Drone {uint8_t address[6]{};uint32_t turn=0;std::array<Message,kinds> said{};};   // `turn`: its last hearing; 0 is an empty place.
    bool isOld(uint32_t at,uint32_t now) const {return past(now-at,limit_);}
    uint32_t nextTurn() {if(!++turn_)++turn_;return turn_;}
    Drone& placeFor(const uint8_t address[6]) {
        Drone* gives=&drones_[0];
        for(Drone& d:drones_) {
            if(d.turn && !std::memcmp(d.address,address,6))return d;
            if(gives->turn && (!d.turn || int32_t(d.turn-gives->turn)<0))gives=&d;   // An empty place, or the longest unheard's.
        }
        *gives=Drone{};std::memcpy(gives->address,address,6);
        return *gives;
    }
    const uint32_t limit_;std::array<Drone,most> drones_{};uint32_t turn_=0;
    std::atomic<uint32_t> heard_{0},old_{0},handed_{0},lost_{0},missed_{0};
    std::atomic_flag busy_=ATOMIC_FLAG_INIT;
};
}
