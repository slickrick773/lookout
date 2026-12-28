#pragma once
// A watcher's count of what nodes hand to their handheld, from frames it only overhears: for a trial of how
// much a board that is nobody's handheld would miss. A node numbers its reports, so a number never heard is
// a report missed; a frame sent again is the same bytes again, and counted once. A Hello says how many
// networks its handheld has acknowledged, to set beside how many were overheard between the same two Hellos.
// Counts only: no name and no address but a node's own three bytes, to tell one node's frames from another's.
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class Watch {
public:
    static constexpr std::size_t most=24;
    struct Node {
        uint8_t id[3]{};
        uint32_t hellos=0,reports=0,reportRepeats=0,reportsMissed=0,networks=0;   // Reports heard once each; heard again; never heard, by their numbers.
        uint32_t bluetooth=0,bluetoothRepeats=0,devices=0,others=0,bad=0,restarts=0;
        // Between this node's first Hello and its last: what it says its handheld acknowledged, and what was overheard.
        uint32_t saidFirst=0,saidLast=0,networksAtFirst=0,networksAtLast=0;bool said=false;
        uint32_t acknowledged() const {return said?saidLast-saidFirst:0;}
        uint32_t overheard() const {return said?networksAtLast-networksAtFirst:0;}
    private:
        friend class Watch;
        uint16_t lastReport=0;bool reported=false;uint32_t upSeconds=0,lastBluetooth=0;bool blue=false;
    };
    struct Totals {uint32_t nodes=0,hellos=0,reports=0,reportRepeats=0,reportsMissed=0,networks=0,acknowledged=0,overheard=0,bluetooth=0,bluetoothRepeats=0,devices=0,others=0,bad=0,restarts=0;};
    // One frame of the link, from a node. Anything else, and a frame of another network, is left alone.
    void take(const uint8_t* frame,std::size_t length,uint8_t network) {
        namespace link=skateboard::core::nodelink;
        link::Header h;
        if(!link::read(frame,length,network,h) || h.kind==link::Assign || h.kind==link::Update || h.kind==link::Position || h.kind==link::Alerts)return;   // A handheld's own, or a manager's.
        Node* n=find(h.node);
        if(!n){++noRoom_;return;}
        if(h.kind==link::Hello) {
            link::Status s;
            if(!link::readHello(frame,length,s)){++n->bad;return;}
            ++n->hellos;
            if(n->said && s.upSeconds<n->upSeconds){++n->restarts;n->reported=false;n->said=false;}   // It started again: its numbers too.
            n->upSeconds=s.upSeconds;
            if(!n->said){n->said=true;n->saidFirst=s.sent;n->networksAtFirst=n->networks;}
            if(s.sent>=n->saidFirst){n->saidLast=s.sent;n->networksAtLast=n->networks;}
            return;
        }
        if(h.kind==link::Report) {
            link::ReportReader r;
            if(!r.begin(frame,length)){++n->bad;return;}
            uint32_t count=0;link::Network one;
            while(r.next(one))++count;
            if(r.bad()){++n->bad;return;}
            if(n->reported) {
                const uint16_t ahead=static_cast<uint16_t>(r.sequence()-n->lastReport);
                if(!ahead || ahead>=0x8000){++n->reportRepeats;return;}             // The same one again, or one from before.
                n->reportsMissed+=static_cast<uint32_t>(ahead-1);
            }
            n->reported=true;n->lastReport=r.sequence();
            ++n->reports;n->networks+=count;
            return;
        }
        if(h.kind==link::Bluetooth) {
            link::BluetoothReader r;
            if(!r.begin(frame,length)){++n->bad;return;}
            uint32_t count=0;skateboard::core::BleHeard one;
            while(r.next(one))++count;
            if(r.bad()){++n->bad;return;}
            const uint32_t sum=hash(frame,length);                                // It has no number: the same bytes again are the same frame.
            if(n->blue && sum==n->lastBluetooth){++n->bluetoothRepeats;return;}
            n->blue=true;n->lastBluetooth=sum;
            ++n->bluetooth;n->devices+=count;
            return;
        }
        ++n->others;
    }
    std::size_t count() const {return count_;}
    const Node& node(std::size_t i) const {return nodes_[i];}
    uint32_t noRoom() const {return noRoom_;}                                     // Frames of a node past the most kept.
    Totals totals() const {
        Totals t;t.nodes=static_cast<uint32_t>(count_);
        for(std::size_t i=0;i<count_;++i) {
            const Node& n=nodes_[i];
            t.hellos+=n.hellos;t.reports+=n.reports;t.reportRepeats+=n.reportRepeats;t.reportsMissed+=n.reportsMissed;t.networks+=n.networks;
            t.acknowledged+=n.acknowledged();t.overheard+=n.overheard();t.bluetooth+=n.bluetooth;t.bluetoothRepeats+=n.bluetoothRepeats;
            t.devices+=n.devices;t.others+=n.others;t.bad+=n.bad;t.restarts+=n.restarts;
        }
        return t;
    }
private:
    Node* find(const uint8_t id[3]) {
        for(std::size_t i=0;i<count_;++i)if(!std::memcmp(nodes_[i].id,id,3))return &nodes_[i];
        if(count_==most)return nullptr;
        Node& n=nodes_[count_++];n=Node{};std::memcpy(n.id,id,3);
        return &n;
    }
    static uint32_t hash(const uint8_t* p,std::size_t length) {
        uint32_t h=2166136261u;
        for(std::size_t i=0;i<length;++i){h^=p[i];h*=16777619u;}
        return h;
    }
    Node nodes_[most];std::size_t count_=0;uint32_t noRoom_=0;
};
// The same link from the air's side, for a second trial: how often a frame is sent before it is answered.
// One count for each pair of boards, one sending to the other. A frame's every sending is given, and whether
// the radio marked it as its own again; a frame with the bytes of the one before it is that frame again,
// asked for by the radio or, unmarked, by the sender's own code. An acknowledgement names only whom it is
// for, so it is taken as the answer to that board's last sending. Counts only.
class AirWatch {
public:
    static constexpr std::size_t most=40;
    struct Pair {
        uint8_t from[3]{},to[3]{};
        uint32_t frames=0,sendings=0;              // Different frames, and every time one was on the air.
        uint32_t radioAgain=0,codeAgain=0;         // Again by the radio's own mark; again with no mark, asked by the sender's code.
        uint32_t againAnswered=0,againUnanswered=0;   // Sent again though an answer to it was heard here; and with none heard.
        uint32_t answers=0,assigns=0;              // Acknowledgements to the sender; and frames that are a handheld's plan for a node.
        uint32_t times[5]{};                       // Frames on the air once, twice, three times, four, and five or more.
    private:
        friend class AirWatch;
        uint32_t last=0;bool any=false,answered=false;uint32_t count=0;
    };
    // A stretch with no answer to anyone: from the first sending after an answer to the next answer, when
    // three sendings or more went by in it (two can be one answer this board did not hear).
    struct Quiet {
        uint32_t stretches=0,sendings=0,longestMs=0;uint64_t totalMs=0;
        uint32_t by[6]{};                          // Under 10 ms, 30, 100, 300, 1000, and a second or more.
    };
    void sending(const uint8_t from[6],const uint8_t to[6],const uint8_t* body,std::size_t length,bool again,uint32_t nowMs=0) {
        Pair* p=find(from+3,to+3);
        if(!p){++noRoom_;return;}
        if(!sinceAnswer_)firstMs_=nowMs;
        ++sinceAnswer_;
        uint32_t h=2166136261u;
        for(std::size_t i=0;i<length;++i){h^=body[i];h*=16777619u;}
        ++p->sendings;
        if(p->any && h==p->last) {
            ++(again?p->radioAgain:p->codeAgain);++(p->answered?p->againAnswered:p->againUnanswered);++p->count;
        } else {
            close(*p);
            p->any=true;p->last=h;p->count=1;++p->frames;
            if(length>3 && body[0]=='S' && body[1]=='N' && body[3]==skateboard::core::nodelink::Assign)++p->assigns;
        }
        p->answered=false;
    }
    // An acknowledgement for a board: the answer to whatever it last sent, to whomever.
    void answer(const uint8_t to[6],uint32_t nowMs=0) {
        bool known=false;
        for(std::size_t i=0;i<count_;++i)if(!std::memcmp(pairs_[i].from,to+3,3)){++pairs_[i].answers;pairs_[i].answered=true;known=true;}
        if(!known)return;
        if(sinceAnswer_>=3) {
            const uint32_t ms=nowMs-firstMs_;
            ++quiet_.stretches;quiet_.sendings+=sinceAnswer_;quiet_.totalMs+=ms;if(ms>quiet_.longestMs)quiet_.longestMs=ms;
            ++quiet_.by[ms<10?0:ms<30?1:ms<100?2:ms<300?3:ms<1000?4:5];
        }
        sinceAnswer_=0;
    }
    const Quiet& quiet() const {return quiet_;}
    std::size_t count() const {return count_;}
    // A pair as it stands, the frame it is in the middle of counted as far as it has gone.
    Pair pair(std::size_t i) const {Pair p=pairs_[i];close(p);return p;}
    uint32_t noRoom() const {return noRoom_;}
private:
    static void close(Pair& p) {if(p.any && p.count){++p.times[p.count>5?4:p.count-1];p.count=0;}}
    Pair* find(const uint8_t from[3],const uint8_t to[3]) {
        for(std::size_t i=0;i<count_;++i)if(!std::memcmp(pairs_[i].from,from,3) && !std::memcmp(pairs_[i].to,to,3))return &pairs_[i];
        if(count_==most)return nullptr;
        Pair& p=pairs_[count_++];p=Pair{};std::memcpy(p.from,from,3);std::memcpy(p.to,to,3);
        return &p;
    }
    Pair pairs_[most];std::size_t count_=0;uint32_t noRoom_=0;
    Quiet quiet_;uint32_t sinceAnswer_=0,firstMs_=0;
};
} // namespace lookout::manager
