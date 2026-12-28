#pragma once
// A node lent to the board it works for: the node's side.
//
// A board that manages nodes has one radio and keeps it on the meeting channel; some have no 5 GHz at all. So
// for FIND on a channel its own radio cannot be on, it asks one node to leave the round and sit there
// (Skateboard's core/node_link.h: Lend, Lent, Readings). While lent the node does three things in turn:
//
//   sit     on the channel asked, for as long as asked (half a second, say), keeping each frame the address
//           being found sends, with its strength and when;
//   visit   the meeting channel, as it always has: its Hello, then what came of the asking (Lent) and what it
//           heard (Readings), then the moment's wait for the board's word;
//   again   until the board says stop, or says nothing for as long as its last saying held. That last is the
//           node's own clock and needs no board: a board that goes silent gets its node back to the round by
//           itself, in the lease's seconds at the most.
//
// A node hears its board only during a visit, so a stop takes effect at the next one. The board says its
// asking again at every visit; the same number again only renews the lease.
//
// Pure: no radio and no clock. The node's firmware says what the time is, moves the radio where step() says,
// and hands frames in. frame() is for the radio's task and the rest for the loop: a firmware that calls from
// both puts its own lock round them.
#include "skateboard/core/node_link.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::lend {
namespace link=skateboard::core::nodelink;

// What the firmware knows of itself when an asking comes.
struct Has {
    uint8_t radio=link::radioBefore;           // RadioMark, added up: what a Radio frame from this node says.
    bool busy=false;                           // Taking an image, or one it took is on trial: not now.
    bool sweeps=false;                         // It can sweep a band and hand over rows (LendSpectrum).
};
// A sweep's row as the node holds it until a visit.
struct Row {
    uint8_t band=0,count=0,gain=0,bursts=0,clipped=0;int16_t quietTenths=0;
    uint8_t levels[link::rowPlacesMost]{};
};

class Sitter {
public:
    enum class Do : uint8_t {
        Round,         // Not lent: the plan, as ever.
        Sit,           // Be on `channel` and listen, for `leftMs` more at the most.
        Sweep,         // Sweep the band `channel` lies in, for `leftMs` more at the most, handing each row to row().
        Visit,         // Go to the meeting channel and visit; then visited().
    };
    struct Now {Do what=Do::Round;uint8_t channel=0;uint16_t leftMs=0;};
    struct Counts {
        uint32_t taken=0,renewed=0;            // Askings taken up; sayings of one already held.
        uint32_t stopped=0,expired=0;          // Ended by the board's word; by this node's own clock.
        uint32_t refused=0;                    // Askings not taken.
        uint32_t heard=0,thinned=0;            // The address's frames heard; those let go to keep a frame's worth spread over the sit.
        uint32_t frames=0;                     // Readings frames written.
        uint32_t rows=0,rowsLetGo=0,rowFrames=0;   // Sweeps finished; those let go unsent, a newer one wanting the room; Rows frames written.
    };

    // A Lend from the board this node works for. Whose frame it is, is the firmware's to know: another
    // board's is never passed in.
    void asked(const link::LendAsk& a,const Has& has,uint32_t now) {
        if(a.purpose==link::LendStop) {
            // A stop is for one asking. For the one held: over. With nothing held: said so, that the board may
            // stop asking. For another than the one held: a word that came late, and nothing.
            if(lent_ && a.asking==ask_.asking){++counts_.stopped;over(link::LentStopped);}
            else if(!lent_)say(a.asking,link::LentStopped,a.purpose,a.channel);
            return;
        }
        if(lent_ && a.asking==ask_.asking){saidAt_=now;++counts_.renewed;return;}
        // Another asking takes the place of the one held, taken or not: the board no longer wants that one.
        lent_=false;
        const bool known=a.purpose==link::LendFind || (a.purpose==link::LendSpectrum && has.sweeps);
        const uint8_t why=has.busy?link::LentBusy:!known?link::LentNotKnown:!link::radioCovers(has.radio,a.channel)?link::LentNoChannel:uint8_t(0);
        if(why){++counts_.refused;say(a.asking,why,a.purpose,a.channel);return;}
        ask_=a;lent_=true;saidAt_=sitFrom_=now;pending_=false;
        clear();rowsHeld_=0;++counts_.taken;
    }
    // Every pass of the loop: what to do now.
    Now step(uint32_t now) {
        if(!lent_)return {};
        const uint32_t lease=ask_.leaseSeconds*1000u,held=now-saidAt_;
        if(held>=lease){++counts_.expired;over(link::LentExpired);return {};}
        const uint32_t sat=now-sitFrom_;
        if(sat>=ask_.sitMs)return {Do::Visit,link::reportChannel,0};
        return {ask_.purpose==link::LendSpectrum?Do::Sweep:Do::Sit,ask_.channel,static_cast<uint16_t>(std::min<uint32_t>(ask_.sitMs-sat,lease-held))};
    }
    // The visit is over: the next sit begins.
    void visited(uint32_t now) {sitFrom_=now;}
    // The node has let go of its board: nothing is owed to anyone.
    void lost() {lent_=false;pending_=false;clear();rowsHeld_=0;}
    // Taken, and then it turned out it cannot after all: the radio would not go to the channel (LentNoChannel),
    // or the node was given other work meanwhile (LentBusy). Over, and said as a refusal.
    void cannot(uint8_t why) {if(lent_){++counts_.refused;over(why);}}
    bool lent() const {return lent_;}
    const link::LendAsk& asking() const {return ask_;}

    // At a visit: what to say of the asking, if anything. An ending or a refusal is said until it has
    // arrived, three visits at the most; while lent, that it is sitting, every visit.
    bool toSay(link::LentNow& out) const {
        if(pending_){out=end_;return true;}
        if(!lent_)return false;
        out.asking=ask_.asking;out.state=link::LentSitting;out.purpose=ask_.purpose;out.channel=ask_.channel;
        return true;
    }
    void said(bool arrived) {if(pending_ && (arrived || ++endTries_>=3))pending_=false;}

    // A frame as the radio heard it while sitting, from its first byte. True if the address being found sent it.
    bool frame(const uint8_t* frame,std::size_t length,int8_t dbm,uint32_t now) {
        if(!lent_ || ask_.purpose!=link::LendFind || !frame || length<24 || dbm>=0)return false;
        const uint8_t kind=frame[0]&0x0C;
        if(kind!=0x00 && kind!=0x08)return false;              // Management and data: a control frame has no sender in that place.
        if(std::memcmp(frame+10,ask_.target,6))return false;   // Address 2: who sent it.
        ++counts_.heard;if(heard_<0xFFFF)++heard_;
        // More than a frame holds: every other one kept is let go and from here on one in twice as many is
        // kept, so that what is handed over is spread across the sit and not its last moments.
        if(seen_++%stride_){++counts_.thinned;return true;}
        if(kept_==link::readingsMost) {
            std::size_t to=0;
            for(std::size_t i=0;i<kept_;i+=2)ring_[to++]=ring_[i];
            counts_.thinned+=static_cast<uint32_t>(kept_-to);kept_=to;stride_*=2;
        }
        ring_[kept_++]={now,dbm,frame[0]==0x80 || frame[0]==0x50};
        return true;
    }
    // A sweep finished while lent for one. Two are held for the visit; a third takes the older one's place:
    // a row is of its moment, as a reading is.
    void row(const Row& r) {
        if(!lent_ || ask_.purpose!=link::LendSpectrum)return;
        ++counts_.rows;
        if(rowsHeld_==rowsMost){rows_[0]=rows_[1];--rowsHeld_;++counts_.rowsLetGo;}
        rows_[rowsHeld_++]=r;
    }
    // At a visit while lent for a sweep: the next Rows frame, oldest first, let go whether or not it arrives.
    // Zero when there is none, when not lent for one, or with no room.
    std::size_t writeRow(uint8_t* out,std::size_t room,uint8_t network,const uint8_t node[3]) {
        if(!lent_ || ask_.purpose!=link::LendSpectrum || !rowsHeld_)return 0;
        const Row& r=rows_[0];
        link::RowHead head;
        head.asking=ask_.asking;head.sequence=sequence_;head.band=r.band;head.first=0;head.count=r.count;
        head.quietTenths=r.quietTenths;head.gain=r.gain;head.bursts=r.bursts;head.clipped=r.clipped;
        const std::size_t size=link::writeRows(out,room,network,node,head,r.levels);
        rows_[0]=rows_[1];--rowsHeld_;
        if(!size)return 0;
        ++sequence_;++counts_.rowFrames;
        return size;
    }
    // How long it has just listened on the channel.
    void listened(uint32_t ms) {listenedMs_=std::min<uint32_t>(listenedMs_+ms,0xFFFF);}
    // At a visit while lent: the Readings frame for what was heard since the last one, empty or not. What is
    // written is let go whether or not it arrives: a reading is worth nothing a second later. Zero when not
    // lent or with no room.
    std::size_t write(uint8_t* out,std::size_t room,uint8_t network,const uint8_t node[3],uint32_t now) {
        if(!lent_ || ask_.purpose!=link::LendFind)return 0;
        link::ReadingsWriter writer(out,room);
        link::ReadingsHead head;
        head.asking=ask_.asking;head.sequence=sequence_;head.channel=ask_.channel;
        head.listenedMs=static_cast<uint16_t>(listenedMs_);head.heard=static_cast<uint16_t>(heard_);
        if(!writer.begin(network,node,head))return 0;
        for(std::size_t i=0;i<kept_;++i) {
            link::Reading r;
            const uint32_t age=now-ring_[i].at;
            if(age>=link::readingAgeMost)continue;             // Too old to say how old.
            r.ageMs=static_cast<uint16_t>(age);r.dbm=ring_[i].dbm;r.steady=ring_[i].steady;
            if(!writer.add(r))break;
        }
        ++sequence_;++counts_.frames;clear();
        return writer.size();
    }
    const Counts& counts() const {return counts_;}
private:
    struct Kept {uint32_t at;int8_t dbm;bool steady;};
    void clear() {kept_=0;seen_=0;stride_=1;heard_=0;listenedMs_=0;}
    static constexpr std::size_t rowsMost=2;
    Row rows_[rowsMost]{};std::size_t rowsHeld_=0;
    void say(uint16_t asking,uint8_t state,uint8_t purpose,uint8_t channel) {
        end_.asking=asking;end_.state=state;end_.purpose=purpose;end_.channel=channel;pending_=true;endTries_=0;
    }
    void over(uint8_t state) {lent_=false;say(ask_.asking,state,ask_.purpose,ask_.channel);clear();rowsHeld_=0;}
    link::LendAsk ask_{};link::LentNow end_{};
    bool lent_=false,pending_=false;uint8_t endTries_=0;
    uint32_t saidAt_=0,sitFrom_=0;
    Kept ring_[link::readingsMost]{};std::size_t kept_=0;uint32_t seen_=0,stride_=1,heard_=0,listenedMs_=0;
    uint16_t sequence_=0;
    Counts counts_{};
};
}
