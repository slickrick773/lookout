#pragma once
// A managing board's own Wi-Fi scan, for as long as it holds no node that sweeps Wi-Fi. Its list of networks is otherwise the
// nodes' alone, so a board carried by itself showed none and recorded none. Its one radio is where nodes and
// handhelds are met, so the scan is made of short stays: one channel, long enough for a beacon, then back on
// the meeting channel for twice as long (own_radio.h, Use::Listen), where a node's Hello is answered and a
// handheld's position heard. It listens and asks nothing. 2.4 GHz alone: the radio has no other band.
//
// A handheld says its place once a second, and three stays with their rests take about a second too: left to
// themselves the two fall into step, and the board is away at every word for as long as they stay so (seen on
// the board, 2026-12-27: forty seconds without one). So the board is home whenever the next word is due, going by
// the last one heard; and with none heard its stays begin unevenly, so that no beat of theirs can hide a handheld.
//
// Solo says when to scan and which channel is next. SoloList keeps what one stay heard, each network once, and
// writes it as the Report frames a node would hand over, so that the lists, the phone, the open-copy rule and
// the card's rows take the board's own networks by the path they take a node's.
// Pure, both: no radio, no clock, no lock. One caller.
#include "skateboard/core/beacon_frame.h"
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class Solo {
public:
    static constexpr uint8_t first=2,last=13;             // The meeting channel, 1, is heard between the stays.
    static constexpr uint32_t aloneMs=10000;              // With no node this long before it begins: one calling in is met first.
    static constexpr uint32_t wordEveryMs=1000,wordSlowMs=1100;   // SHARE POSITION's second, and the most a busy handheld's loop is taken to make of it.
    static constexpr uint32_t wordGoodMs=30000;           // Silent this long, and when it speaks is no longer known.
    static constexpr uint32_t afterMs=60,driftMs=15,driftMost=150;    // A word can be this late, and this much more, either way, for each second since the last.
    static constexpr uint32_t stayMs=170;                 // A stay and the way there and back, with room for a slow turn of the loop.
    static constexpr uint32_t beforeMs=30;                // And home this long before the word.
    // Kept to a handheld's beat, the stays fall at the same moments of every second, and a node that calls every two
    // seconds could be missed for good. So for more than one whole second in seven there is no stay at all.
    static constexpr uint32_t homeEveryMs=7000,homeFromMs=5800;
    static constexpr uint32_t unevenMs=256;               // With no word known: up to this much more rest, a different part of it each time.
    struct Counts {uint32_t rounds=0,stays=0,refused=0,begun=0;};
    // The handheld followed said its place, at `at`, and the number it gave that word: how far apart its words
    // really come is learned from the two.
    void word(uint32_t at,uint16_t sequence) {
        const uint16_t steps=static_cast<uint16_t>(sequence-sequence_);const uint32_t took=at-word_;
        if(worded_ && steps && steps<=30 && took>=steps*(wordEveryMs-20) && took<=steps*wordSlowMs)everySixteenths_+=(static_cast<int32_t>(took*16/steps)-static_cast<int32_t>(everySixteenths_))/(steps>=4?2:8);   // A longer stretch says it better.
        word_=at;sequence_=sequence;worded_=true;
    }
    // Every pass. `nodes`: nodes held now that sweep Wi-Fi (Deal::sweeping): one that listens for Bluetooth finds no network. `may`: nothing else wants the radio or needs it home. What to ask the
    // arbiter to listen on, or 0. `out`: it is on a channel of this scan's now, whose stay is let run.
    uint8_t step(unsigned nodes,bool may,uint32_t now,bool out=false) {
        if(nodes || !timed_){timed_=true;since_=now;on_=false;}
        if(nodes)return 0;
        if(!on_ && now-since_>=aloneMs) {on_=true;channel_=first;left_=0;++counts_.begun;}
        if(!on_ || !may)return 0;
        if(out){home_=now;return channel_;}
        return mayLeave(now)?channel_:0;
    }
    // Scanning for itself now, between stays and while something else has the radio too.
    bool on() const {return on_;}
    // A stay is over, or the radio would not go to that channel, which is then left out until the scan begins
    // anew. True when that was the last channel of a round.
    bool stayed() {++counts_.stays;return next();}
    bool refused() {++counts_.refused;left_|=static_cast<uint16_t>(1u<<channel_);return next();}
    const Counts& counts() const {return counts_;}
private:
    // Whether a stay begun now is over before the handheld's next word is due, and its last one is past.
    bool mayLeave(uint32_t now) {
        const uint32_t since=now-word_;
        if(worded_ && static_cast<int32_t>(since)>=0 && since>=wordGoodMs)worded_=false;
        if(!worded_)return now-home_>=uneven_;               // The arbiter's own rest is within this or beyond it.
        if(static_cast<int32_t>(since)<0)return false;       // Stamped in the radio's task a moment ahead of this clock.
        if(now%homeEveryMs>=homeFromMs)return false;
        const uint32_t words=(since*16+everySixteenths_/2)/everySixteenths_,due=words*everySixteenths_/16;   // The word nearest to now, and when.
        const uint32_t slack=since/1000*driftMs<driftMost?since/1000*driftMs:driftMost,next=(words+1)*everySixteenths_/16;
        const bool past=!words || since>=due+afterMs+slack;
        const uint32_t ahead=since<due?due:next;            // Before the nearest, that is the one to be home for.
        return (past || since<due) && since+stayMs+beforeMs+slack<=ahead;
    }
    bool next() {
        chance_=chance_*1103515245u+12345u;uneven_=restMs+(chance_>>16)%unevenMs;
        bool round=false;
        for(int i=first;i<=last;++i) {
            if(++channel_>last){channel_=first;round=true;}
            if(!(left_&(1u<<channel_)))break;
        }
        if(round)++counts_.rounds;
        return round;
    }
    static constexpr uint32_t restMs=220;                 // The arbiter's rest after such a stay.
    uint32_t since_=0,word_=0,home_=0,uneven_=0,chance_=1;uint32_t everySixteenths_=wordEveryMs*16;uint16_t sequence_=0;bool worded_=false,timed_=false,on_=false;uint8_t channel_=first;uint16_t left_=0;Counts counts_;
};
// What the board keeps of one management frame it heard itself. While it scans, every network's beacon. A drone's
// broadcast always, wherever the radio is: `drone` is what remoteid::advertised says of the frame, and the row is
// marked with it, so that the list tells of the drone as it does of one a node handed over. One that broadcasts
// without a network (Wi-Fi Aware) is a row with its address, its channel and nothing else, as a node makes it.
inline bool ownRow(const uint8_t* frame,std::size_t length,uint8_t channel,int8_t signal,bool scanning,bool drone,skateboard::core::BeaconNetwork& out) {
    if(!scanning && !drone)return false;
    const bool beacon=skateboard::core::beaconNetwork(frame,length,channel,signal,out);
    if(!drone)return beacon;
    if(!beacon){out=skateboard::core::BeaconNetwork{};out.channel=channel;out.signal=signal;}
    std::memcpy(out.bssid,frame+10,6);                       // Who sent it: the address what it says of itself is kept under.
    out.flags|=skateboard::core::networkRemoteId;
    return true;
}
class SoloList {
public:
    static constexpr std::size_t most=256,slots=512;
    // The caller's memory, `most` rows and `slots` places.
    void attach(skateboard::core::BeaconNetwork* rows,uint16_t* places) {index_.attach(rows,most,places,slots);}
    bool ready() const {return index_.ready();}
    void heard(const skateboard::core::BeaconNetwork& one) {if(index_.ready())index_.add(one);}
    std::size_t count() const {return index_.count();}
    uint32_t over() const {return over_+index_.over();}   // Networks there was no room for, since the start.
    // What was heard, as Report frames of `node`, each to `to(frame,length)`; the list is then empty. How many networks.
    template<class To> std::size_t give(uint8_t network,const uint8_t node[3],To to) {
        namespace link=skateboard::core::nodelink;
        const std::size_t count=index_.count();
        uint8_t frame[link::maxFrame];link::ReportWriter writer(frame,sizeof frame);
        for(std::size_t at=0;at<count;) {
            if(!writer.begin(network,node,sequence_++))break;
            while(at<count && writer.add(described(index_.rows()[at])))++at;
            if(!writer.count())break;                     // One that will not fit an empty frame: never.
            to(static_cast<const uint8_t*>(frame),writer.size());
        }
        over_+=index_.over();index_.clear();
        return count;
    }
private:
    static skateboard::core::nodelink::Network described(const skateboard::core::BeaconNetwork& b) {
        skateboard::core::nodelink::Network n;
        std::memcpy(n.bssid,b.bssid,6);std::memcpy(n.name,b.name,sizeof n.name);
        n.channel=b.channel;n.widthMhz=b.widthMhz;n.security=b.security;n.cipher=b.cipher;n.flags=b.flags;n.signal=b.signal;
        n.country[0]=b.country[0];n.country[1]=b.country[1];
        return n;
    }
    skateboard::core::BeaconIndex index_;uint32_t over_=0;uint16_t sequence_=0;
};
}
