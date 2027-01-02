#pragma once
// Platform, both chips: the one door the node link's frames go through, where they are locked and opened
// (core/node_lock.h). With no key it is not there: a frame goes out and comes in as it always has, and nothing is
// copied. platform/<chip>/node_radio.h has one and says how to wait and how to keep others out (Port):
//
//   Port::Turn      a lock a task may wait at, begin() and end(). Never taken where a frame is heard.
//   Port::Moment    a few instructions alone, on both cores, enter() and leave(). Also in the radio's own task.
//   Port::rest()    let the others run a moment.
//
// Several tasks send, one task hears. What they are to use is the product's and is given at begin(): it may lie in
// external memory, and is where the frames are made up, so that no task's stack has to hold them.
#include "skateboard/core/node_lock.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
namespace skateboard::platform {
template<class Port> class NodeDoor {
    using Lock=core::nodelink::NodeLock;using Heard=core::nodelink::Heard;using Say=core::nodelink::Say;using Peer=core::nodelink::LockPeer;
    enum Mode : uint8_t {Clear,Keyed,Closed};
public:
    // What to give begin() to know so many boards: a manager its nodes and the handhelds beside it, a node a few.
    static constexpr size_t room(size_t boards) {return core::nodelink::lockedMost+core::nodelink::maxFrame+4+boards*sizeof(Peer);}
    // The key, this board's address and its start number (nextStart(), already written down), and room of at least room(1), on
    // four bytes. The old key, if there was one, is gone from here. One task gives and takes keys, and not the one that hears. False: no key, and everything goes in the clear.
    bool begin(const uint8_t key[32],const uint8_t own[6],uint32_t start,uint8_t* place,size_t size) {
        shut(isClosed()?Closed:Clear);
        turn.begin();
        forget();
        bool ok=place && size>=room(1) && !(reinterpret_cast<uintptr_t>(place)%4);
        if(ok) {
            Peer* peers=reinterpret_cast<Peer*>(place);
            const size_t boards=(size-core::nodelink::lockedMost-core::nodelink::maxFrame)/sizeof(Peer);
            out=place+boards*sizeof(Peer);in=out+core::nodelink::lockedMost;
            ok=lock.begin(key,own,start,peers,boards);
        }
        if(ok)mode.store(Keyed,std::memory_order_seq_cst);
        turn.end();
        return ok;
    }
    // No key, and in the clear from here on.
    void end() {shut(Clear);turn.begin();forget();turn.end();}
    // No frame goes out and none is taken, until begin() has a key that holds, or end(). For a board that is to have a key and
    // cannot use it, and before a key is changed: between the old and the new nothing is then said in the clear.
    void close() {shut(Closed);turn.begin();forget();turn.end();}
    bool isClosed() const {return mode.load(std::memory_order_acquire)==Closed;}
    bool hasKey() const {return mode.load(std::memory_order_acquire)==Keyed;}
    uint32_t digits() {turn.begin();const uint32_t n=hasKey()?lock.digits():0;turn.end();return n;}
    // Whether boards with no key are still dealt with, for one that manages. And the board this one works for, or null.
    void takeOpen(bool yes) {turn.begin();moment.enter();lock.takeOpen(yes);moment.leave();turn.end();}
    void worksFor(const uint8_t* board) {turn.begin();moment.enter();lock.worksFor(board);moment.leave();turn.end();}
    size_t boards() {turn.begin();moment.enter();const size_t n=hasKey()?lock.boards():0;moment.leave();turn.end();return n;}
    bool knowsNode(const uint8_t node[3]) {turn.begin();moment.enter();const bool is=hasKey() && lock.knowsNode(node);moment.leave();turn.end();return is;}
    // A node that has spoken with the key and not yet to this board as it is now: its Hello may be a recording.
    bool heldUnproven(const uint8_t node[3]) {turn.begin();moment.enter();const bool is=hasKey() && lock.heldUnproven(node);moment.leave();turn.end();return is;}
    bool knows(const uint8_t address[6]) {turn.begin();moment.enter();const bool is=hasKey() && lock.knows(address);moment.leave();turn.end();return is;}

    // A frame to `to`. `air(bytes,length)` hands it to the radio, which keeps its own copy, and says whether it took it.
    template<class Air> bool send(const uint8_t to[6],const uint8_t* frame,size_t length,Air air) {
        if(mode.load(std::memory_order_seq_cst)==Clear)return air(frame,length);
        turn.begin();                                                // Held until the radio has it: frames go out in the order they were numbered.
        bool ok=false;
        const Mode is=mode.load(std::memory_order_seq_cst);
        if(is==Closed)unsaid.fetch_add(1,std::memory_order_relaxed);
        else if(is==Clear)ok=air(frame,length);
        else {
            core::nodelink::LockTicket t;
            moment.enter();const Say how=lock.ticket(to,frame,length,t);moment.leave();
            if(how==Say::Plain)ok=air(frame,length);
            else if(how==Say::Locked) {
                const size_t n=lock.seal(t,to,frame,length,out,core::nodelink::lockedMost);
                ok=n && air(out,n);
            }
            if(how==Say::No)unsaid.fetch_add(1,std::memory_order_relaxed);
        }
        turn.end();
        return ok;
    }
    // A frame heard, in the one task that hears. `give(bytes,length)` gets it opened, if it may be used.
    template<class Give> void hear(const uint8_t* frame,size_t length,const uint8_t from[6],const uint8_t to[6],Give give) {
        inside.store(true,std::memory_order_seq_cst);
        const Mode now=mode.load(std::memory_order_seq_cst);
        if(now!=Keyed) {
            inside.store(false,std::memory_order_release);
            if(now==Closed)return;
            const bool locked=length>=3 && frame[0]=='S' && frame[1]=='N' && frame[2]==core::nodelink::lockedVersion;
            count(locked?Heard::OtherKey:Heard::Plain);
            if(!locked)give(frame,length);
            return;
        }
        size_t n=0;core::nodelink::LockTicket t;
        const Heard opened=lock.open(frame,length,from,to,in,n,t);
        moment.enter();const Heard is=lock.judge(opened,from,t,n>3?in[3]:0,n>7?in+5:nullptr);moment.leave();
        count(is);
        if(opened==Heard::InTheClear && frame[3]==core::nodelink::Position)places.fetch_add(1,std::memory_order_relaxed);
        if(is==Heard::Taken || is==Heard::Plain)give(static_cast<const uint8_t*>(in),n);
        inside.store(false,std::memory_order_release);
    }
    // How many frames came to each end since the board started, and how many were not sent for want of a number.
    uint32_t heard(Heard what) const {return counts[static_cast<size_t>(what)].load(std::memory_order_relaxed);}
    // With a key: places said in the clear and so not taken. Only a handheld says one, once a second: one with no key is near.
    uint32_t clearPlaces() const {return places.load(std::memory_order_relaxed);}
    uint32_t notSaid() const {return unsaid.load(std::memory_order_relaxed);}

private:
    // No key from here on, and nobody left inside who was using the old one. Waited for without the turn: what was
    // just heard may be being answered, and the answer wants the turn.
    void shut(Mode to) {
        mode.store(to,std::memory_order_seq_cst);
        while(inside.load(std::memory_order_seq_cst))Port::rest();
    }
    void forget() {lock.end();out=in=nullptr;}
    void count(Heard what) {counts[static_cast<size_t>(what)].fetch_add(1,std::memory_order_relaxed);}
    Lock lock;typename Port::Turn turn;typename Port::Moment moment;
    uint8_t* out=nullptr;uint8_t* in=nullptr;
    std::atomic<Mode> mode{Clear};std::atomic<bool> inside{false};     // One word, so that a change from a key to another is never seen as none.
    std::atomic<uint32_t> counts[static_cast<size_t>(Heard::last)+1]{},unsaid{0},places{0};
};
} // namespace skateboard::platform
