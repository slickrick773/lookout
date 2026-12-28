#pragma once
// With a 4.3" board on, a handheld with NODES and SHARE POSITION on works as its node (the owner's rule, 2026-12-27).
//
// How each knows of the other: the handheld says its place once a second, and the board answers one in every two
// seconds with its standing (Skateboard's Standing frame, with the handheld's own number). While that is heard the handheld
//   - hands over what its own Wi-Fi sweeps hear, both bands, as Report frames to everyone where the nodes meet. The board
//     takes them as it takes a node's, so its lists, alerts and card have 5 GHz with no other node on. Nobody acknowledges
//     them: what is missed comes with the next sweep;
//   - hands over the Wi-Fi devices of a sweep with it, those on a network and those asking for one, as Devices frames;
//   - hands over its Bluetooth the same way, as Bluetooth frames: each pass's devices wait here (Waiting) for the radio
//     to be where the nodes meet, at the end of each Wi-Fi pass;
//   - can be lent, as a node can, for SPECTRUM and FIND (node_lend.h; the board asks a true node first);
//   - manages no node: one that says Hello to it is told it is off, and goes to the board.
// Its own SCAN PLAN, pages and recording stay its own. TAKE ALL on the handheld says it is to have the nodes: then it is none.
// With the link locked (pairing.h) each of the two must hear the other once, since it was switched on, before it takes
// anything but a question (Skateboard's core/node_lock.h). So a handheld with a key asks: a Looking that holds nobody's
// standing (Off, which no node ever says: a node whose board is off has none), and the board that manages answers it with
// its own whatever that is. Other handhelds leave it alone. Ask says when.
// Pure: no radio and no clock.
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/client_link.h"
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::handover {
namespace link=skateboard::core::nodelink;
struct Sent {uint32_t networks=0,frames=0,refused=0;};
// Whether a pass was a sweep: a pass kept to the meeting channel, between two sweeps, has nothing that board does not hear.
template<class Row> bool swept(const Row* rows,std::size_t count) {
    for(std::size_t i=0;i<count;++i)if(rows[i].channel && rows[i].channel!=link::reportChannel)return true;
    return false;
}
// One pass's networks, each frame to `send(frame,length)`, which says whether the radio took it. `frame`: maxFrame bytes
// of the caller's, for the scan's task has little stack.
template<class Row,class Send> Sent give(const Row* rows,std::size_t count,uint8_t network,const uint8_t self[3],uint16_t& sequence,uint8_t* frame,Send send) {
    Sent out;link::ReportWriter writer(frame,link::maxFrame);
    for(std::size_t at=0;at<count;) {
        if(!writer.begin(network,self,sequence++))break;
        for(;at<count;++at) {
            const Row& r=rows[at];link::Network n;
            std::memcpy(n.bssid,r.bssid,6);if(r.name)std::strncpy(n.name,r.name,sizeof n.name-1);
            n.channel=static_cast<uint8_t>(r.channel);n.widthMhz=static_cast<uint8_t>(r.widthMhz>160?160:r.widthMhz);n.security=r.security;n.cipher=r.cipher;n.modes=r.modes;n.flags=r.flags;
            n.signal=r.signal;n.country[0]=r.country[0];n.country[1]=r.country[1];
            if(!writer.add(n))break;
        }
        if(!writer.count())break;                             // One that will not fit an empty frame: never.
        if(send(static_cast<const uint8_t*>(frame),writer.size())){++out.frames;out.networks+=writer.count();}else ++out.refused;
    }
    return out;
}
// The Wi-Fi devices the pass just over heard, from the list it published: `probes` for those asking, else those on a
// network, whose row has the network's address for a name (core/client_link.h).
template<class Row,class Send> Sent giveClients(const Row* rows,std::size_t count,bool probes,uint8_t network,const uint8_t self[3],uint8_t* frame,Send send) {
    Sent out;link::DevicesWriter writer(frame,link::maxFrame);bool open=false;
    const auto go=[&]{if(open && writer.count()){if(send(static_cast<const uint8_t*>(frame),writer.size())){++out.frames;out.networks+=writer.count();}else ++out.refused;}open=false;};
    for(std::size_t at=0;at<count;++at) {
        const Row& r=rows[at];
        if(r.lastSeconds)continue;                            // From an earlier pass.
        skateboard::core::HeardDevice d;d.probe=probes;std::memcpy(d.address,r.address,6);d.signal=r.signal;
        if(probes)std::strncpy(d.asked,r.name,sizeof d.asked-1);
        else {d.channel=static_cast<uint8_t>(r.service);if(!skateboard::core::clientNetworkOf(r.name,d.network))continue;}
        if(open && writer.add(d))continue;
        go();
        if(!writer.begin(network,self))break;
        open=true;writer.add(d);
    }
    go();
    return out;
}
// Bluetooth devices heard and not handed over yet, each once: its last word, the strongest level, and a name once heard.
// Put in by the Bluetooth scan's task and taken by the Wi-Fi scan's: the caller guards both.
class Waiting {
public:
    using Heard=skateboard::core::BleHeard;
    static constexpr std::size_t most=128;
    bool put(const Heard& d) {
        std::size_t at=0;while(at<count_ && std::memcmp(rows_[at].address,d.address,6))++at;
        if(at==most){++noRoom_;return false;}
        if(at==count_){rows_[count_++]=d;return true;}
        Heard& w=rows_[at];const Heard was=w;w=d;
        if(!skateboard::core::bleSignalAvailable(d.signal) || (skateboard::core::bleSignalAvailable(was.signal) && was.signal>d.signal))w.signal=was.signal;
        if(!d.name[0]){std::memcpy(w.name,was.name,sizeof w.name);w.shortenedName=was.shortenedName;}
        return true;
    }
    // One frame of them, taken out of here; zero with none waiting.
    std::size_t write(uint8_t* frame,std::size_t room,uint8_t network,const uint8_t self[3],uint8_t& devices) {
        devices=0;link::BluetoothWriter writer(frame,room);
        if(!count_ || !writer.begin(network,self))return 0;
        while(count_ && writer.add(rows_[count_-1]))--count_;
        devices=writer.count();
        return devices?writer.size():0;
    }
    void clear() {count_=0;}
    std::size_t count() const {return count_;}
    uint32_t noRoom() const {return noRoom_;}
private:
    Heard rows_[most];std::size_t count_=0;uint32_t noRoom_=0;
};
// The handheld's side: whether a board that manages has it as a node now.
class Role {
public:
    static constexpr uint32_t quietMs=30000;                  // Two of its sweeps and room over, as manager_near.h.
    void told(uint8_t standing,uint32_t now) {any_=link::standingWeight(standing)!=link::StandingOff;at_=now;}
    bool on(uint32_t now) {if(any_ && static_cast<int32_t>(now-at_)>0 && now-at_>=quietMs)any_=false;return any_;}
private:
    uint32_t at_=0;bool any_=false;
};
// Whether a Looking is a handheld's asking a board that manages, and not a node's.
inline bool handheldAsks(const link::LookingNow& looking) {return link::standingWeight(looking.standing)==link::StandingOff;}
// The handheld's side: when to ask. While that board's word is heard it has no need; one that starts again falls silent, and is asked.
class Ask {
public:
    static constexpr uint32_t everyMs=2000,quietMs=7000;       // The board answers one place in every two seconds: three missed.
    void answered(uint32_t now) {any_=true;heard_=now;}
    bool due(uint32_t now) {
        if(any_ && static_cast<int32_t>(now-heard_)>=0 && now-heard_>=quietMs)any_=false;
        if(any_ || (asked_ && now-at_<everyMs))return false;
        asked_=true;at_=now;return true;
    }
private:
    uint32_t heard_=0,at_=0;bool any_=false,asked_=false;
};
// The board's side of the same: whether to answer a handheld's word of its place with this board's standing now.
class Word {
public:
    static constexpr uint32_t everyMs=2000;static constexpr uint8_t offTimes=3;
    bool due(const uint8_t from[3],uint8_t standing,uint32_t now) {
        One* one=nullptr;
        for(One& o:said_)if(o.used && !std::memcmp(o.id,from,3))one=&o;
        const bool off=link::standingWeight(standing)==link::StandingOff;
        if(!one) {
            if(off)return false;                              // It never took this board for one that manages.
            one=&said_[next_];next_=(next_+1)%most;*one=One{};one->used=true;std::memcpy(one->id,from,3);
        } else if(off) {
            if(one->offs>=offTimes)return false;
            ++one->offs;one->at=now;return true;
        } else if(!one->offs && now-one->at<everyMs)return false;
        one->offs=0;one->at=now;return true;
    }
private:
    static constexpr std::size_t most=4;
    struct One {uint8_t id[3]{};bool used=false;uint8_t offs=0;uint32_t at=0;};
    One said_[most];std::size_t next_=0;
};
// The 4.3" board's side: whether a board that is none of its nodes is handing it a sweep. While one is, this board
// has no need of its own scan and stays where the nodes meet, to hear all of it.
class Helped {
public:
    // A handheld with no node sweeps, waits five seconds for one, and sweeps again: 12 to 20 s round. One may be missed.
    static constexpr uint32_t quietMs=30000;
    void heard(uint32_t now) {at_=now;any_=true;++frames_;}
    void lent(uint32_t now) {at_=now;any_=true;}               // It is lent to this board, and sweeps nothing meanwhile.
    bool on(uint32_t now) {if(any_ && now-at_>=quietMs)any_=false;return any_;}
    uint32_t frames() const {return frames_;}
private:
    uint32_t at_=0,frames_=0;bool any_=false;
};
}
