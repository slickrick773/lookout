#pragma once
// EVIL TWIN: an open network wearing the name of a locked one, found across channels. Plain C++, so the desk can run it.
// Findings (air_alerts.h) gives it each pass's networks and tells what it says to tell.
//
// The two are seldom heard together: on BALANCE many pairs of channels never share a pass, and a node brings one
// channel at a time. So what is open is remembered, name by name, and a locked one of a remembered name makes the pair
// whenever it comes, on whatever channel. Locked names are not remembered: nearly every network is one, and a locked
// one still there is heard again.
//
// A pair is an open and a locked network of one name, at two addresses, both heard within a minute. It is told when
// the open one is heard again half a minute or more after the pair was found, and only if
//   - it stayed: with either unheard for more than a minute the pair is over, and the next is a new one. One that was
//     only driven past is not told;
//   - no second open network had the name within ten minutes, which is a provider's hotspots or a chain's guest network;
//   - no locked one of the name is by the open one's maker, which is one household's or one shop's own two.
// A name once told is not told again until an hour has gone by without it.
//
// None of it proves an attack: one shop's guest network from another maker's box is told too. And an attacker who copies the
// maker's part of the address, or sends the name on two radios, is not.
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::airalert {
// One network of a pass, as much as the twin rule needs.
struct Net {const char* name;const uint8_t* address;bool open;};
// A fix copied when an air episode begins. Keeping six decimal places as integers avoids formatting a
// location in the radio callback; the card writer can run much later, after the handheld has moved.
struct Location {int32_t latitudeE6=0,longitudeE6=0;bool fixed=false;};
// How long ago a stamp was, by a clock read on another task. A frame is stamped on the radio's task with the
// time of that moment; the pages ask with a clock they read at the start of their tick, which can be the older
// of the two. Taken away unsigned, a stamp a few milliseconds ahead read as forty-nine days old, and a flood
// still running left the list for a tick. A stamp ahead of the clock is no age at all. Only by up to a minute,
// though: further than that it is a stamp from more than forty-eight days back, and stays old.
inline constexpr uint32_t aheadMs=60000;
inline constexpr uint32_t since(uint32_t now,uint32_t stamp) {return stamp-now<=aheadMs?0:now-stamp;}
// One maker's: the first three bytes the same. But for the bit that says an address was made up on the spot, which is how
// a router often makes its second network's address from its own.
inline bool sameMaker(const uint8_t* a,const uint8_t* b) {return !((a[0]^b[0])&0xFD) && a[1]==b[1] && a[2]==b[2];}

// All of it on the task that brings the passes, but for the counts, which any may read. It holds no memory of its own: the
// board gives it a Room, and without one nothing is watched and nothing told.
class TwinWatch {
public:
    using LocationSource=Location(*)();
    static constexpr std::size_t places=256,nameMost=32;
    static constexpr uint32_t pairMs=60000;                  // Both heard within this. A channel BALANCE comes back to every 26 s can be missed once.
    static constexpr uint32_t holdMs=30000;                  // And the open one still there this long after.
    static constexpr uint32_t commonMs=600000;               // Open from two boxes within this: a common name, for as long again.
    static constexpr uint32_t quietMs=3600000;               // A name told is left alone until it has been away this long.
    static constexpr uint32_t gapMs=10000;                   // One told at a time, this far apart: the page has one place for them.
    enum State : uint8_t {Alone,Paired,Ripe,Shared,Told};    // Ripe: to be told, and waiting its turn.
    enum Mark : uint8_t {Locked=1,SameMaker=2,Fixed=4,Twice=8};   // A locked one heard; one by its maker; found with a fix; told, and a second open one since.
    // `since` is when the pair was found, when the name last went from one open box to another, or when the one told was
    // heard: by its state. `address` and `openAt` are the open one heard last, whichever it was; of a name told, the one
    // told. A name told has no use for its locked one, and there `lockedAt` is when another open one was last heard.
    struct Entry {
        uint32_t openAt,lockedAt,since;int32_t latitudeE6,longitudeE6;
        char name[nameMost];                                 // Whole, and nought after it. All 32 may be letters.
        uint8_t address[6];int8_t signal;uint8_t channel,state,marks;
    };
    static_assert(sizeof(Entry)==64);
    // Zeroed memory is an empty one. The keys stand apart and are read first: a pass asks after every network it has, and
    // nearly none is here.
    struct Room {uint16_t key[places];Entry entry[places];};   // 16,896 bytes.
    // One to tell, as it was when the pair was found, but for its signal and channel: those are its last.
    struct Found {char name[nameMost+1];uint8_t address[6];int8_t signal;uint8_t channel;uint32_t foundAt;Location where;};
    struct Heard {bool told=false,again=false;int8_t signal=-127;uint8_t channel=0;};   // `again`: the one last told, heard in this pass, and its readings.

    // The memory, zeroed, the caller's. Once, before the first pass.
    void room(Room* room) {room_.store(room,std::memory_order_release);}
    bool ready() const {return room_.load(std::memory_order_acquire)!=nullptr;}
    uint32_t held() const {return held_.load(std::memory_order_relaxed);}            // Pairs found.
    uint32_t dropped() const {return dropped_.load(std::memory_order_relaxed);}      // Of those, the ones that will not be told: gone, common, or one maker's.
    uint32_t pushedOut() const {return pushedOut_.load(std::memory_order_relaxed);}  // Names forgotten early, for room.

    // A pass. The order of its networks does not matter: the open ones are taken first.
    Heard pass(const Net* nets,std::size_t count,const int8_t* signals,const uint8_t* channels,uint32_t ms,LocationSource location,Found& out) {
        Heard heard;Room* const r=room_.load(std::memory_order_acquire);
        if(!r)return heard;
        letGo(*r,ms);
        for(const bool open:{true,false})for(std::size_t i=0;i<count;++i) {
            if(nets[i].open!=open || !nets[i].name || !nets[i].name[0])continue;
            char name[nameMost]={};for(std::size_t k=0;k<nameMost && nets[i].name[k];++k)name[k]=nets[i].name[k];
            if(open)opened(*r,name,nets[i].address,signals?signals[i]:-127,channels?channels[i]:0,ms);else locked(*r,name,nets[i].address,ms);
        }
        return settle(*r,ms,location,heard,out);
    }
private:
    static constexpr std::size_t none=places;
    static uint16_t keyOf(const char name[nameMost]) {
        uint32_t h=2166136261u;for(std::size_t i=0;i<nameMost && name[i];++i)h=(h^static_cast<uint8_t>(name[i]))*16777619u;
        const uint16_t key=static_cast<uint16_t>(h^(h>>16));return key?key:1;       // Nought is an empty place.
    }
    static std::size_t find(const Room& r,const char name[nameMost]) {
        const uint16_t key=keyOf(name);
        for(std::size_t i=0;i<places;++i)if(r.key[i]==key && !std::memcmp(r.entry[i].name,name,nameMost))return i;
        return none;
    }
    void forget(Room& r,std::size_t i) {r.key[i]=0;if(last_==i)last_=none;}
    static bool waiting(const Entry& e) {return e.state==Paired || e.state==Ripe;}
    void drop(Entry& e,State to) {if(waiting(e))dropped_.fetch_add(1,std::memory_order_relaxed);e.state=to;}
    // What time has ended, before the pass is read: so a network back after too long is not one that stayed.
    void letGo(Room& r,uint32_t ms) {
        for(std::size_t i=0;i<places;++i) {
            if(!r.key[i])continue;
            Entry& e=r.entry[i];
            if(e.state==Told) {
                if(airalert::since(ms,e.since)<quietMs)continue;
                const uint32_t other=e.lockedAt;const bool common=airalert::since(ms,other)<commonMs;
                forget(r,i);
                // Another open one was heard in the hour's last ten minutes: the next one heard makes two. Which it was is not
                // kept, and there may have been several, so the name waits as a common one, under no box's address.
                if(common){r.key[i]=keyOf(e.name);std::memset(e.address,0,6);e.openAt=e.since=other;e.marks=0;e.state=Shared;}
                continue;
            }
            if(e.state==Shared && airalert::since(ms,e.since)>=commonMs)e.state=Alone;
            if(waiting(e) && (airalert::since(ms,e.openAt)>pairMs || airalert::since(ms,e.lockedAt)>pairMs))drop(e,Alone);
            if(e.state==Alone && airalert::since(ms,e.openAt)>=commonMs)forget(r,i);
        }
    }
    void opened(Room& r,const char name[nameMost],const uint8_t address[6],int8_t signal,uint8_t channel,uint32_t ms) {
        std::size_t i=find(r,name);
        if(i==none) {
            i=place(r,ms);r.key[i]=keyOf(name);Entry& e=r.entry[i];e=Entry{};
            std::memcpy(e.name,name,nameMost);std::memcpy(e.address,address,6);
        }
        Entry& e=r.entry[i];
        if(std::memcmp(e.address,address,6)) {
            if(e.state==Told) {                                   // The one told keeps the place, for as long as the name is left alone.
                if(airalert::since(ms,e.openAt)<commonMs)e.marks|=Twice;
                e.lockedAt=ms;return;
            }
            // Within ten minutes of the last, or letGo() would have forgotten the name: two boxes. The newest is kept, so that a
            // third is held against it and not against the first.
            drop(e,Shared);e.since=ms;e.marks=0;std::memcpy(e.address,address,6);
        }
        e.openAt=ms;e.signal=signal;e.channel=channel;
        if(e.state==Told)e.since=ms;
    }
    void locked(Room& r,const char name[nameMost],const uint8_t address[6],uint32_t ms) {
        const std::size_t i=find(r,name);
        if(i==none)return;
        Entry& e=r.entry[i];
        if(e.state==Told || !std::memcmp(e.address,address,6))return;   // One network heard both ways is not two.
        e.lockedAt=ms;e.marks|=Locked;
        if(sameMaker(e.address,address)){e.marks|=SameMaker;if(waiting(e))drop(e,Alone);}
    }
    // Room for one more: an empty place, or that of the name least worth keeping. First one only ever heard open, then one
    // that is not to be told, and a pair waiting last; of those alike the longest unheard.
    std::size_t place(Room& r,uint32_t ms) {
        std::size_t pick=none;int least=0;uint32_t age=0;
        for(std::size_t i=0;i<places;++i) {
            if(!r.key[i])return i;
            const Entry& e=r.entry[i];
            const int worth=waiting(e)?2:e.state!=Alone || (e.marks&SameMaker)?1:0;const uint32_t old=airalert::since(ms,e.openAt);
            if(pick==none || worth<least || (worth==least && old>age)){pick=i;least=worth;age=old;}
        }
        pushedOut_.fetch_add(1,std::memory_order_relaxed);
        drop(r.entry[pick],Alone);forget(r,pick);
        return pick;
    }
    // With the whole pass read: what is a pair now, what has stayed its time, and which to tell.
    Heard settle(Room& r,uint32_t ms,LocationSource location,Heard heard,Found& out) {
        std::size_t first=none;
        for(std::size_t i=0;i<places;++i) {
            if(!r.key[i])continue;
            Entry& e=r.entry[i];const bool now=e.openAt==ms;
            if(e.state==Alone && (e.marks&(Locked|SameMaker))==Locked && airalert::since(ms,e.openAt)<=pairMs && airalert::since(ms,e.lockedAt)<=pairMs) {
                const Location at=location?location():Location{};
                e.state=Paired;e.since=ms;e.latitudeE6=at.latitudeE6;e.longitudeE6=at.longitudeE6;
                e.marks=static_cast<uint8_t>(at.fixed?e.marks|Fixed:e.marks&~Fixed);
                held_.fetch_add(1,std::memory_order_relaxed);
            } else if(e.state==Paired && now && airalert::since(ms,e.since)>=holdMs)e.state=Ripe;
            if(e.state==Ripe && (first==none || airalert::since(ms,e.since)>airalert::since(ms,r.entry[first].since)))first=i;
            if(i==last_ && now && !(e.marks&Twice)){heard.again=true;heard.signal=e.signal;heard.channel=e.channel;}
        }
        if(first==none || (any_ && airalert::since(ms,lastAt_)<gapMs))return heard;
        Entry& e=r.entry[first];
        std::memcpy(out.name,e.name,nameMost);out.name[nameMost]=0;std::memcpy(out.address,e.address,6);
        out.signal=e.signal;out.channel=e.channel;out.foundAt=e.since;out.where=Location{e.latitudeE6,e.longitudeE6,(e.marks&Fixed)!=0};
        e.state=Told;e.since=ms;last_=first;lastAt_=ms;any_=true;
        heard.told=true;
        return heard;
    }
    std::atomic<Room*> room_{nullptr};
    std::atomic<uint32_t> held_{0},dropped_{0},pushedOut_{0};
    std::size_t last_=none;uint32_t lastAt_=0;bool any_=false;     // The last one told: the one the page has.
};
}
