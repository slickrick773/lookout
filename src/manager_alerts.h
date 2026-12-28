#pragma once
// Alerts on the board that manages the nodes (firmware/s31_43c_manager), as the handheld's firmware has them.
// The pages, the lists and what a match means are the same code on both boards; what differs is what each
// board's firmware gives them. This is that part for the manager, apart from its radio and its store, so that
// the desk can run it:
//
//   againMinutes  a thing on an alert entry heard after so long unheard is told again;
//   MineKeep      THIS IS MINE kept through a restart: the handheld's rules for its store, the store itself
//                 behind two calls;
//   placeOf       where the board is, for counting the places a tag on the list has been heard in
//                 (tag_places.h): it has no GPS, so that is where the handheld it follows last said it was;
//   NoticeWake    a new notice lights a dimmed screen;
//   droneFrame    what a drone says of itself (drone_facts.h), from a frame this board's own radio heard whole.
//
// Pure: no radio, no store, no clock of its own.
#include "air_alerts.h"
#include "drone_facts.h"
#include "manager_page.h"
#include "mine_list.h"
#include "tag_places.h"
#include "skateboard/core/node_link.h"
#include "skateboard/core/remote_id.h"
#if __has_include("esp32-c5/wifi_remote_id.h")
#include "esp32-c5/wifi_remote_id.h"                   // Named for the chip it was written on; it reads bytes and knows no radio.
#else
#include "../kit/platform/esp32-c5/wifi_remote_id.h"
#endif
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager::alerts {
// A thing on an alert entry that is heard again after this many minutes unheard alerts again: the second pass
// by the same car. The handheld's own number (LOOKOUT_ALERT_AGAIN_MINUTES in its firmware); a desk test holds
// the two together. A pass here is two seconds of what nodes handed over, so "unheard" is no node and not
// this board's own radio hearing it in that time.
inline constexpr uint16_t againMinutes=2;

// The kept list of the holder's own devices. Saved when one is added or taken off, which is seldom, and at
// once: a tap on MINE is one change, not a value stepped up and up. A write the store refused is tried again
// ten seconds on and the list is not called saved meanwhile. A store that could not be read is never written
// over: it is asked again when there is something to save, and what it then holds is joined to what the
// screen holds. A record of the wrong size or layout is replaced at the next change, as an empty store is.
class MineKeep {
public:
    enum class Record : uint8_t {Nothing,Unreadable,Damaged,Loaded};
    // What the store answered when asked for the list: its bytes, where it had any.
    struct Kept {Record state=Record::Unreadable;MineList::Saved data{};std::size_t bytes=0;};
    static constexpr uint32_t retryMs=10000;
    // At a start, before the first paint.
    void load(MineList& list,const Kept& kept) {state_=recover(list,kept);saved_=list.revision();}
    // Every turn of the board's loop. `read()` gives a Kept and is asked only when the store could not be read
    // before and there is something to save; `write(saved)` says whether the store took the list. True when
    // a write was tried, taken or not.
    template<class Read,class Write> bool step(MineList& list,uint32_t nowMs,Read&& read,Write&& write) {
        note(list);
        if(list.revision()==saved_ || (failed_ && nowMs-triedAt_<retryMs))return false;
        const uint32_t revision=list.revision();
        if(state_==Record::Unreadable)state_=recover(list,read());
        const bool ok=state_!=Record::Unreadable && write(list.saved());
        failed_=!ok;triedAt_=nowMs;
        if(ok){saved_=revision;state_=Record::Loaded;++writes_;}else ++refused_;
        return true;
    }
    Record state() const {return state_;}
    bool loaded() const {return state_==Record::Loaded;}
    bool saved(const MineList& list) const {return list.revision()==saved_;}
    uint32_t writes() const {return writes_;}
    uint32_t refused() const {return refused_;}
    uint32_t dropped() const {return dropped_;}          // Added on the screen while the kept list could not be read, and no room for them beside it.
private:
    // What the holder took off the list while the kept list could not be read. One of these may be in the kept
    // list, unseen: it is taken out of that too when it reads, or NOT MINE would be undone behind the
    // holder's back and the device would go quiet again.
    void note(const MineList& list) {
        if(list.revision()==seen_)return;
        seen_=list.revision();
        if(state_==Record::Unreadable) {
            const auto& was=last_.saved();
            for(std::size_t i=0;i<was.count;++i) {
                if(list.has(was.address[i]))continue;
                std::size_t at=0;while(at<takenOffCount_ && std::memcmp(takenOff_[at],was.address[i],6))++at;
                if(at==takenOffCount_ && takenOffCount_<MineList::most)std::memcpy(takenOff_[takenOffCount_++],was.address[i],6);
            }
            // Put back on since: no longer taken off.
            for(std::size_t at=0;at<takenOffCount_;)if(list.has(takenOff_[at]))std::memcpy(takenOff_[at],takenOff_[--takenOffCount_],6);else ++at;
        }
        last_=list;
    }
    // What was kept comes first and stays whole. What was added on the screen while it could not be read goes
    // after it, as far as there is room; the rest is dropped, and counted. The screen then holds the kept
    // list, so the holder sees it is full (LIST FULL on the detail page) and can take one off.
    Record recover(MineList& list,const Kept& kept) {
        if(kept.state!=Record::Loaded)return kept.state;
        MineList all;
        if(!all.load(&kept.data,kept.bytes))return Record::Damaged;
        for(std::size_t i=0;i<takenOffCount_;++i)all.remove(takenOff_[i]);
        for(std::size_t i=0;i<list.count();++i)if(!all.add(list.saved().address[i]))++dropped_;
        if(!list.load(&all.saved(),sizeof all.saved()))return Record::Unreadable;
        takenOffCount_=0;
        return Record::Loaded;
    }
    Record state_=Record::Unreadable;
    uint32_t saved_=0,seen_=0,triedAt_=0,writes_=0,refused_=0,dropped_=0;bool failed_=false;
    MineList last_{};uint8_t takenOff_[MineList::most][6]{};std::size_t takenOffCount_=0;
};

// Where the board is now: the place the handheld it follows last said, while that handheld is heard and has a
// fix. The same rule the header's GPS symbol and the GPS page go by (Heard::otherFreshMs): a handheld away
// from the meeting channel for most of a pass of its own is still followed, so the place is up to ten
// seconds old. No handheld, a silent one or one with no fix: no place, and a tag's stay is then counted by
// the clock alone, as on a handheld with no fix.
struct Place {bool fix=false;double latitude=0,longitude=0;};
inline Place placeOf(const Heard& hand,uint32_t nowMs) {
    Place p;
    if(!hand.any() || hand.sinceMs(nowMs)>=Heard::otherFreshMs || !(hand.last().marks&link::HasFix))return p;
    p.fix=true;p.latitude=link::degreesOf(hand.last().latitudeE7);p.longitude=link::degreesOf(hand.last().longitudeE7);
    return p;
}
// That place for what is told from the air (air_alerts.h), which finds a flood in the radio's task and a twin
// in the scan's while the handheld's words are the loop's: the loop sets it every turn, the others read it. In
// one piece, so a reader never has the latitude of one place and the longitude of another.
class AirPlace {
public:
    void set(const Place& p) {
        at_.store(p.fix?(static_cast<uint64_t>(static_cast<uint32_t>(std::lround(p.latitude*1e6)))<<32)|static_cast<uint32_t>(std::lround(p.longitude*1e6)):nowhere,std::memory_order_relaxed);
    }
    airalert::Location now() const {
        const uint64_t v=at_.load(std::memory_order_relaxed);airalert::Location l;
        if(v!=nowhere){l.latitudeE6=static_cast<int32_t>(static_cast<uint32_t>(v>>32));l.longitudeE6=static_cast<int32_t>(static_cast<uint32_t>(v));l.fixed=true;}
        return l;
    }
private:
    static constexpr uint64_t nowhere=0x8000000080000000ull;   // No latitude is that.
    std::atomic<uint64_t> at_{nowhere};
};
// A tag on the list heard in a pass, before its minutes are up (the tracker's onStaying): counted in the place
// the board is in. True once it has been heard in enough places far apart: it has come along.
inline bool cameAlong(TagPlaces& places,const Heard& hand,const uint8_t address[6],uint32_t nowMs) {
    const Place here=placeOf(hand,nowMs);
    return places.heard(address,nowMs,here.fix,here.latitude,here.longitude);
}

// A new notice lights a dimmed screen, as on the handheld: true once for each time more have been posted,
// however many came together. Given the pages' count of notices posted, every turn of the loop.
class NoticeWake {
public:
    bool step(uint32_t posted) {
        if(posted==seen_)return false;
        seen_=posted;++wakes_;return true;
    }
    uint32_t wakes() const {return wakes_;}
private:
    uint32_t seen_=0,wakes_=0;
};

// A management frame this board's own radio heard whole, without its check bytes: when it is a drone's
// broadcast (a beacon's Remote ID field, or the Wi-Fi Aware service for it), what it says goes to whoever
// reads such (core/remote_id.h, remoteIdHeard), under the sender's address. True when it was one. The board is
// on the meeting channel only, so only a drone broadcasting there is read this way.
inline bool droneFrame(const uint8_t* frame,std::size_t length) {return skateboard::platform::esp32c5::remoteid::heard(frame,length);}
} // namespace lookout::manager::alerts
