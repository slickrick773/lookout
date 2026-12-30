#pragma once
// Four things told from the air itself, not from a maker's list: a Pwnagotchi, a run of frames that throw
// clients off one network, an open network wearing the name of a locked one, and a Bluetooth Classic device that
// looks like a card skimmer's radio (skimmer.h; only where a node that has Bluetooth Classic listens). Plain C++, so the desk can
// run it. The handheld feeds it the listener's frames and each pass's networks; it hands its own alerts to
// the detector's live list directly (src/lookout_app.h), each with its own level and word. It does NOT go
// through the Wi-Fi name list: a real network merely named "PWNAGOTCHI" is not one of these events.
//
// None of the four is proof of an attack on its own. A Pwnagotchi's sender is a fixed value anyone can copy
// (this firmware's own test pad copies it); an open-and-locked pair of one name is also what a guest network
// makes; a run of disconnect frames is disruptive but names no victim beyond the one it is aimed at. So the
// words below say what was seen, not what it proves, and only the deauth run is a high.
//
// Pwnagotchi: its program (pwngrid) sends beacons whose sender is always DE:AD:BE:EF:DE:AD, with no network
// name in them. Written from pwngrid's published source; not heard from a real one.
//
// Flood: deauthentication and disassociation frames are ordinary one or two at a time. A tool attacking one
// network sends many at that one network in a short span. We count each network's own frames over a short
// sliding window, so a burst at one network stands out while ordinary frames spread across many networks, or
// a slow trickle at one, do not. Networks are counted apart, so two attacked at once are each told.
//
// A radio node goes from channel to channel and hears a tenth of a second of each at a time. It judges a run by the
// time it listened there (Passing, below) and tells its board, which lists it as its own (Findings::handed): by the
// network's address, so that one flood is one alert however many nodes and boards heard it. A Pwnagotchi's beacon it
// hears is told the same way (Beacons, below; Findings::handedBeacon).
#include "serial_module.h"
#include "skimmer.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::airalert {
inline constexpr const char *pwnagotchiWord="PWNAGOTCHI",*floodWord="DEAUTH FLOOD",*twinWord="EVIL TWIN";
inline constexpr uint8_t pwnagotchiSender[6]={0xDE,0xAD,0xBE,0xEF,0xDE,0xAD};
// Levels: a deauth run is a high (2); a Pwnagotchi and an open twin are mediums (1).
inline constexpr uint8_t floodLevel=2,pwnagotchiLevel=1,twinLevel=1;
// A frame as the radio hands it over, without its four check bytes.
inline bool pwnagotchi(const uint8_t* frame,std::size_t length) {
    return length>=24 && (frame[0]&0xFC)==0x80 && !std::memcmp(frame+10,pwnagotchiSender,6);
}
// A frame that throws a client off: deauthentication or disassociation.
inline bool throwsOff(const uint8_t* frame,std::size_t length) {
    if(length<24)return false;
    const uint8_t kind=frame[0]&0xFC;
    return kind==0xC0 || kind==0xA0;
}
// The sender's own retry of a frame nobody acknowledged. A router telling one device that is gone, or that it never
// let on, sends each such frame up to seven times over: a run told as a flood on 2026-12-27 was seven frames to
// one device in ten seconds and fifty retries of them.
inline bool again(const uint8_t* frame) {return frame[1]&0x08;}
// An air event's key on the pages: the Pwnagotchi's, the twin's, then one for each flood slot. Under them, the
// keys the pages give an event that is over when another of the same key begins (src/lookout_app.h).
inline constexpr uint32_t keySpace=0xA1000000u,pastKeys=0xA1800000u;
inline constexpr bool keyed(uint32_t key) {return (key&0xFF000000u)==keySpace;}
// The skimmers' keys, a place each: apart from the others', so a key says which radio its event came by.
inline constexpr uint32_t skimmerKeys=0xA1000100u;
// And those of a serial module known by its factory name (serial_module.h).
inline constexpr uint32_t moduleKeys=0xA1000200u;
inline constexpr bool byClassic(uint32_t key) {return (key&0xFFFFFF00u)==skimmerKeys || (key&0xFFFFFF00u)==moduleKeys;}
// One network of a pass, as much as the twin rule needs.
struct Net {const char* name;const uint8_t* address;bool open;};
// A fix copied when an air episode begins. Keeping six decimal places as integers avoids formatting a
// location in the radio callback; the card writer can run much later, after the handheld has moved.
struct Location {int32_t latitudeE6=0,longitudeE6=0;bool fixed=false;};
// What an open network's name says of it in one pass. A copy: a locked network at another address has the name
// and no other open one does. Shared: a locked one has it and so does another open one, which is a provider's
// hotspots or a chain's guest network and not a copy. A hidden name is never either.
enum class Wears : uint8_t {Nothing,Copy,Shared};
inline Wears wears(const Net* nets,std::size_t count,std::size_t i) {
    if(!nets[i].open || !nets[i].name || !nets[i].name[0])return Wears::Nothing;
    bool locked=false,another=false;
    for(std::size_t j=0;j<count;++j) {
        if(j==i || !nets[j].name || std::strcmp(nets[i].name,nets[j].name) || !std::memcmp(nets[i].address,nets[j].address,6))continue;
        if(nets[j].open)another=true;else locked=true;
    }
    return !locked?Wears::Nothing:another?Wears::Shared:Wears::Copy;
}
// The first open network, from `from` on, whose name a locked network in the same pass also has and no other
// open network has: an open copy of a locked network. `count` if there is none. Two open networks of one name,
// or two locked ones, are an ordinary set of access points. A copy is one address; the locked network it
// copies may be many, and is still found. Two open copies at once are not.
inline std::size_t openTwin(const Net* nets,std::size_t count,std::size_t from=0) {
    for(std::size_t i=from;i<count;++i)if(wears(nets,count,i)==Wears::Copy)return i;
    return count;
}
// Whether an open network at another address than `address` has this name in the pass.
inline bool openElsewhere(const Net* nets,std::size_t count,const char* name,uint64_t address);
// How long ago a stamp was, by a clock read on another task. A frame is stamped on the radio's task with the
// time of that moment; the pages ask with a clock they read at the start of their tick, which can be the older
// of the two. Taken away unsigned, a stamp a few milliseconds ahead read as forty-nine days old, and a flood
// still running left the list for a tick. A stamp ahead of the clock is no age at all. Only by up to a minute,
// though: further than that it is a stamp from more than forty-eight days back, and stays old.
inline constexpr uint32_t aheadMs=60000;
inline constexpr uint32_t since(uint32_t now,uint32_t stamp) {return stamp-now<=aheadMs?0:now-stamp;}
inline uint64_t packed(const uint8_t a[6]) {uint64_t v=0;for(int i=0;i<6;++i)v=v<<8|a[i];return v;}
inline void unpack(uint64_t v,uint8_t a[6]) {for(int i=0;i<6;++i)a[i]=static_cast<uint8_t>(v>>(8*(5-i)));}
inline bool openElsewhere(const Net* nets,std::size_t count,const char* name,uint64_t address) {
    for(std::size_t j=0;j<count;++j)
        if(nets[j].open && nets[j].name && !std::strcmp(nets[j].name,name) && packed(nets[j].address)!=address)return true;
    return false;
}
// A run of frames that throw clients off, as a node on its round can tell it. The rule is the board's own, thirty of one
// network's in five seconds, with the seconds counted only while the radio was on that channel; and the thirty
// within half a minute by the clock, so that a few now and a few much later are no run. How much of a real flood that
// catches is not measured: a tool that sends hundreds in a burst fills it in a stay or two, and one that sends
// twenty-five a second will often be missed. What one node heard is never added to what another did: twelve that heard
// the same three frames heard three.
//
// frame() is the radio's task's, stay(), left() and the rest the loop's; the caller guards them all together. No clock of its own.
class Passing {
public:
    static constexpr unsigned least=30;
    static constexpr uint32_t listenedMs=5000,withinMs=30000;
    static constexpr uint32_t goneMs=60000;                  // No run this long, and it is over. The odd frame after one is not it going on.
    static constexpr std::size_t slots=6;                    // Networks counted at once, each on each channel it is heard on.
    struct Run {uint8_t address[6];int8_t signal;uint8_t channel;uint16_t number;uint32_t heardAtMs;};
    // The number the first run gets. Any: a node switched on again must not seem to repeat itself.
    void first(uint16_t number) {number_=number;}
    // The radio is on a channel from now; and has left it.
    void stay(uint8_t channel,uint32_t ms) {stay_=placed(channel)<channels?channel:0;from_=ms;}
    void left(uint32_t ms) {if(stay_)listened_[placed(stay_)]+=since(ms,from_);stay_=0;}
    // A frame heard, of any kind. Between stays nothing is counted.
    void frame(const uint8_t* f,std::size_t length,int8_t signal,uint32_t ms) {
        if(!stay_ || !throwsOff(f,length))return;
        ++frames_;
        if(again(f))return;
        uint64_t net=0;for(int i=0;i<6;++i)net=net<<8|f[16+i];
        const uint32_t clock=listened_[placed(stay_)]+since(ms,from_);
        Slot& s=slotFor(net,stay_,ms);
        const std::size_t at=s.count%least;s.wall[at]=ms;s.clock[at]=clock;++s.count;
        if(!s.fresh || signal>s.signal)s.signal=signal;
        s.last=ms;
        const std::size_t oldest=s.count%least;
        if(s.count<least || clock-s.clock[oldest]>listenedMs || ms-s.wall[oldest]>withinMs)return;
        if(!running(s,ms)) {
            s.number=0;
            for(const Slot& o:slot_)if(&o!=&s && running(o,ms) && o.net==net)s.number=o.number;   // Heard beside its own channel as well: one run.
            if(!s.number){if(!++number_)++number_;s.number=number_;++runs_;}
        }
        s.ran=ms;s.fresh=true;
    }
    // The runs heard since they were last given here, one for each network: where it is loudest. notSaid(): the frame that
    // carried them did not arrive, and they are given again.
    std::size_t take(Run* out,std::size_t room,uint32_t ms) {
        std::size_t n=0;
        for(Slot& s:slot_) {
            s.given=false;
            if(s.count && ms-s.last>=goneMs)s=Slot{};
            if(!running(s,ms))s.fresh=false;                 // One never told, with no board there, is not told when it is long over.
            if(!s.fresh)continue;
            std::size_t at=0;uint8_t address[6];for(int i=0;i<6;++i)address[i]=static_cast<uint8_t>(s.net>>(8*(5-i)));
            while(at<n && std::memcmp(out[at].address,address,6))++at;
            if(at==room)continue;
            s.given=true;s.fresh=false;
            if(at==n)++n;else if(out[at].signal>=s.signal)continue;
            std::memcpy(out[at].address,address,6);out[at].signal=s.signal;out[at].channel=s.channel;out[at].number=s.number;out[at].heardAtMs=s.ran;
        }
        return n;
    }
    void notSaid() {for(Slot& s:slot_)if(s.given)s.fresh=true;}
    uint32_t frames() const {return frames_;}                // Frames that throw off, retries among them.
    uint32_t runs() const {return runs_;}
private:
    struct Slot {uint64_t net=0;uint32_t count=0,last=0,ran=0;uint32_t wall[least]={},clock[least]={};uint16_t number=0;uint8_t channel=0;int8_t signal=-127;bool fresh=false,given=false;};
    static bool running(const Slot& s,uint32_t ms) {return s.number && ms-s.ran<goneMs;}
    // A channel's place: 1 to 14, then 32 to 177 by fours.
    static constexpr std::size_t channels=14+37;
    static constexpr std::size_t placed(uint8_t channel) {return channel>=1 && channel<=14?channel-1u:channel>=32 && channel<=177?14u+(channel-32u)/4u:channels;}
    // Its own; else one empty or long quiet; else, of those that are no run, the one with the fewest frames: the odd
    // frame of many a network goes by without holding a place against a flood.
    Slot& slotFor(uint64_t net,uint8_t channel,uint32_t ms) {
        Slot* pick=nullptr;
        for(Slot& s:slot_)if(s.count && s.net==net && s.channel==channel){pick=&s;break;}
        if(pick && ms-pick->last<goneMs)return *pick;
        if(!pick)for(Slot& s:slot_)if(!s.count || ms-s.last>=goneMs){pick=&s;break;}
        if(!pick)for(Slot& s:slot_)if(!running(s,ms) && (!pick || s.count<pick->count || (s.count==pick->count && ms-s.last>ms-pick->last)))pick=&s;
        if(!pick)for(Slot& s:slot_)if(!pick || ms-s.last>ms-pick->last)pick=&s;
        *pick=Slot{};pick->net=net;pick->channel=channel;
        return *pick;
    }
    Slot slot_[slots];uint32_t listened_[channels]={};uint32_t from_=0,frames_=0,runs_=0;uint16_t number_=0;uint8_t stay_=0;
};
// A Pwnagotchi's beacons as a node on its round hears them: one is enough, as for the board itself. Given at each visit
// that follows one, loudest first heard since; not once a minute has gone by with nobody to tell. Guarded as Passing is.
class Beacons {
public:
    static constexpr uint32_t goneMs=60000;
    void first(uint16_t number) {number_=number;}
    void frame(int8_t signal,uint8_t channel,uint32_t ms) {
        if(!heard_ || ms-last_>=goneMs){if(!++number_)++number_;}         // After that long quiet, another time.
        ++heard_;last_=ms;
        if(!fresh_ || signal>signal_){signal_=signal;channel_=channel;}
        fresh_=true;
    }
    bool take(Passing::Run& out,uint32_t ms) {
        given_=false;
        if(fresh_ && ms-last_>=goneMs)fresh_=false;
        if(!fresh_)return false;
        std::memcpy(out.address,pwnagotchiSender,6);out.signal=signal_;out.channel=channel_;out.number=number_;out.heardAtMs=last_;
        fresh_=false;given_=true;return true;
    }
    void notSaid() {if(given_)fresh_=true;}
    uint32_t heard() const {return heard_;}
private:
    uint32_t heard_=0,last_=0;uint16_t number_=0;int8_t signal_=-127;uint8_t channel_=0;bool fresh_=false,given_=false;
};
// What the three rules found. frame() is called for every management frame on the driver's task; it reads the
// frame and keeps a little per-network state, all without a lock. networks() is called on the scan's task at
// the end of a pass. events() is called on the handheld's task while it builds its alert list; it reads what
// the other two stored and says which events are live now. Every field a reader touches is atomic; frame() and
// handed(), called on that same task, are the writers of the flood slots, so their window rings need no lock. A reader may see one field a step
// ahead of another, which only changes a signal or address shown, never whether an alert stands.
class Findings {
public:
    using LocationSource=Location(*)();
    explicit Findings(LocationSource location=nullptr):location_(location){}
    // A flood is `least` of one network's disconnect frames inside a `windowMs` span; it stays live while its
    // frames keep coming within `quietMs`, and is a fresh event once that much quiet has passed.
    static constexpr unsigned least=30;
    // Room for a network's name, whole: 32 bytes and the end.
    static constexpr std::size_t nameCap=33;
    static constexpr std::size_t logCapacity=16;             // Episodes that can wait for the card at once.
    static constexpr uint32_t windowMs=5000,quietMs=10000;
    // One a node handed over stays live this long after the node last heard it running: a node is back on a channel every few
    // seconds at best, and with one node on every channel a good deal less often. This board's own frames do not lengthen
    // that: one odd frame a minute would keep it up for good, and the next flood of that network would go untold.
    static constexpr uint32_t handedQuietMs=60000;
    // How long a Pwnagotchi or twin stays listed after it was last seen, with nothing new.
    static constexpr uint32_t listMs=60000;
    // A twin is held this long before it is told, and dropped untold if another open network turns up with its
    // name in that time. On its first ride (2026-12-22) the rule told a provider's hotspot once: one open and
    // one locked in the pass that found it, a second open one five seconds on. Thirty seconds, by the owner's
    // ruling, is one round of every channel at BALANCE (wifi_dwell.h), whose least visited channels come round
    // every 26 s; it was twenty for a day, a round at the DRIVING pace of then.
    static constexpr uint32_t holdMs=30000;
    // A name found open from two or more addresses is left alone this long, and at most this many are kept.
    static constexpr uint32_t commonMs=600000;
    static constexpr std::size_t commonSlots=8;
    // At most this many networks are watched for a flood at once; a Pwnagotchi and a twin are two more events.
    static constexpr std::size_t floodSlots=4,skimmerSlots=4,moduleSlots=4,maxEvents=floodSlots+2+skimmerSlots+moduleSlots;

    void frame(const uint8_t* f,std::size_t length,int8_t signal,uint8_t channel,uint32_t ms) {
        if(pwnagotchi(f,length)) {
            pwn_.fetch_add(1,std::memory_order_relaxed);
            beaconAt(signal,channel,ms,ms);
        } else if(throwsOff(f,length)) {
            kicks_.fetch_add(1,std::memory_order_relaxed);
            if(again(f))return;                         // The same frame sent once more is not one more: counted above, and in no run.
            Slot* s=slotFor(packed(f+16),ms);
            if(!s)return;                               // Every slot is busy with another network: this one is counted, not separately told.
            // The slot's own network, back after the quiet: a fresh window and a fresh episode, not the old one.
            if(s->count && !s->live(ms))end(*s);
            s->times[s->count%least]=ms;++s->count;
            // The oldest of the last `least` frames, once there are that many, is the one about to be overwritten.
            const bool full=s->count>=least && since(ms,s->times[s->count%least])<=windowMs;
            const bool live=s->episode.load(std::memory_order_acquire)!=0;
            s->signal.store(signal,std::memory_order_relaxed);s->channel.store(channel,std::memory_order_relaxed);
            s->lastKick.store(ms,std::memory_order_relaxed);   // Every frame keeps the slot this network's and extends a running flood.
            // episode is the gate events() reads first; writing it last (release), after the address and time,
            // means a reader that sees a flood sees this network's address, never a slot's former one.
            if(!live && full) {
                const uint32_t ep=floodSeq_.fetch_add(1,std::memory_order_relaxed)+1;
                s->episode.store(ep,std::memory_order_release);
                // Keep this episode in the pending RAM queue at the instant it begins, with its own address: the card
                // writer records it later even if the flood has expired or the slot has moved on by then.
                logEpisode(0xA1000003u+static_cast<uint32_t>(s-slots_),ep,f+16,signal,channel,floodLevel,floodWord,ms);
            }
        }
    }
    // A Pwnagotchi's beacon a node on its round heard (Beacons), `heardAt` by this board's clock: on frame()'s task, and the one event with
    // what this board and other nodes hear of it.
    void handedBeacon(int8_t signal,uint8_t channel,uint32_t heardAt,uint32_t ms) {
        pwnHanded_.fetch_add(1,std::memory_order_relaxed);
        beaconAt(signal,channel,heardAt,ms);
    }
    // A run a node on its round told of (Passing), heard `heardAt` by this board's clock: on the task frame() is called on.
    // It is the same event this board's own radio, or another node, may have found: one for a network.
    void handed(const uint8_t address[6],int8_t signal,uint8_t channel,uint32_t heardAt,uint32_t ms) {
        handed_.fetch_add(1,std::memory_order_relaxed);
        Slot* s=slotFor(packed(address),ms,true);
        if(!s)return;
        // By when the node heard it, not when it could say so: what it heard while this board did is the same flood,
        // though this board's own ten seconds are over.
        if(s->count && !s->live(ms) && since(heardAt,s->newest())>=handedQuietMs)end(*s);
        if(!s->count){s->times[0]=heardAt;s->count=1;s->lastKick.store(heardAt,std::memory_order_relaxed);}   // Its place is taken, as by a frame.
        if(!s->byNode.load(std::memory_order_relaxed) || int32_t(heardAt-s->handedAt.load(std::memory_order_relaxed))>0)s->handedAt.store(heardAt,std::memory_order_relaxed);
        s->byNode.store(true,std::memory_order_relaxed);
        s->signal.store(signal,std::memory_order_relaxed);s->channel.store(channel,std::memory_order_relaxed);
        if(s->episode.load(std::memory_order_acquire))return;
        // Or its place was cleared since, by an odd frame or by another network: told already, and going on.
        for(const Past& p:past_)if(p.episode && p.net==packed(address) && since(heardAt,p.at)<handedQuietMs){s->episode.store(p.episode,std::memory_order_release);return;}
        const uint32_t ep=floodSeq_.fetch_add(1,std::memory_order_relaxed)+1;
        s->episode.store(ep,std::memory_order_release);
        logEpisode(0xA1000003u+static_cast<uint32_t>(s-slots_),ep,address,signal,channel,floodLevel,floodWord,ms);
    }
    // A Bluetooth Classic device that answered a node's inquiry: one that looks like a skimmer's radio (skimmer.h),
    // or else one that wears a serial module's factory name (serial_module.h), is an event for as long as it is heard
    // and listMs after, and a fresh one after that long unheard. From one task at a time. With every place holding another heard within that time it is counted and not told.
    void classic(const skateboard::core::ClassicHeard& d,uint32_t ms) {
        const uint64_t address=packed(d.address);
        if(skimmer::suspect(d)) {
            // The higher alone: what was told by its name before its class was known gives way.
            for(auto& one:modules_)if(one.address.load(std::memory_order_relaxed)==address)one.raised.store(0,std::memory_order_release);
            classicEvent(skimmers_,skimmerSlots,skimmersSeen_,skimmersTold_,skimmersNoRoom_,skimmerKeys,skimmer::level,skimmer::word,d,address,ms);
        } else if(serialmodule::named(d)) {
            for(const auto& one:skimmers_)if(one.raised.load(std::memory_order_relaxed) && one.address.load(std::memory_order_relaxed)==address && since(ms,one.atMs.load(std::memory_order_relaxed))<listMs)return;
            classicEvent(modules_,moduleSlots,modulesSeen_,modulesTold_,modulesNoRoom_,moduleKeys,serialmodule::level,serialmodule::word,d,address,ms);
        }
    }
private:
    void beaconAt(int8_t signal,uint8_t channel,uint32_t heardAt,uint32_t ms) {
        const uint32_t last=pwnAtMs_.load(std::memory_order_relaxed),raised=pwnRaised_.load(std::memory_order_relaxed);
        if(raised && heardAt!=last && last-heardAt<=300000)return;                   // Older than what is known of it already.
        const bool fresh=!raised || since(heardAt,last)>=listMs;                     // A beacon after a long quiet is a fresh sighting.
        pwnSignal_.store(signal,std::memory_order_relaxed);pwnChannel_.store(channel,std::memory_order_relaxed);
        pwnAtMs_.store(heardAt,std::memory_order_relaxed);
        if(!fresh)return;
        pwnRaised_.store(raised+1,std::memory_order_release);
        logEpisode(0xA1000001u,raised+1,pwnagotchiSender,signal,channel,pwnagotchiLevel,pwnagotchiWord,ms);
    }
    struct Module {std::atomic<uint64_t> address{0};std::atomic<uint32_t> raised{0},atMs{0};std::atomic<int8_t> signal{-127};};   // raised: 0 for a place never used.
    void classicEvent(Module* places,std::size_t most,std::atomic<uint32_t>& seen,std::atomic<uint32_t>& told,std::atomic<uint32_t>& noRoom,
                      uint32_t keys,uint8_t level,const char* word,const skateboard::core::ClassicHeard& d,uint64_t address,uint32_t ms) {
        seen.fetch_add(1,std::memory_order_relaxed);
        Module* s=nullptr;
        for(std::size_t i=0;i<most;++i)if(auto& one=places[i];one.raised.load(std::memory_order_relaxed) && one.address.load(std::memory_order_relaxed)==address)s=&one;
        const bool known=s!=nullptr;
        if(!s)for(std::size_t i=0;i<most;++i)if(auto& one=places[i];!one.raised.load(std::memory_order_relaxed) || since(ms,one.atMs.load(std::memory_order_relaxed))>=listMs){s=&one;break;}
        if(!s){noRoom.fetch_add(1,std::memory_order_relaxed);return;}
        const int8_t signal=d.signalKnown?d.signal:-127;
        const bool fresh=!known || since(ms,s->atMs.load(std::memory_order_relaxed))>=listMs;
        if(fresh)s->raised.store(0,std::memory_order_release);    // The gate, as a flood's episode is: shut while the place changes hands.
        s->address.store(address,std::memory_order_release);
        s->signal.store(signal,std::memory_order_relaxed);s->atMs.store(ms,std::memory_order_relaxed);
        if(fresh) {
            const uint32_t r=told.fetch_add(1,std::memory_order_relaxed)+1;
            s->raised.store(r,std::memory_order_release);
            logEpisode(keys+static_cast<uint32_t>(s-places),r,d.address,signal,0,level,word,ms,d.name);
        }
    }
public:
    uint32_t skimmersSeen() const {return skimmersSeen_.load(std::memory_order_relaxed);}
    uint32_t skimmersTold() const {return skimmersTold_.load(std::memory_order_relaxed);}
    uint32_t skimmersNoRoom() const {return skimmersNoRoom_.load(std::memory_order_relaxed);}
    uint32_t modulesTold() const {return modulesTold_.load(std::memory_order_relaxed);}
    uint32_t modulesNoRoom() const {return modulesNoRoom_.load(std::memory_order_relaxed);}
    // A pass's networks. An open copy among them is held, not told: holdMs later it becomes the live twin event,
    // unless a pass in between showed its name open from another address, which makes the name a common one.
    // Called on the scan's task alone, which is the one reader and writer of what is held and of the common
    // names; what events() reads is atomic, as before.
    void networks(const Net* nets,std::size_t count,const int8_t* signals,const uint8_t* channels,uint32_t ms) {
        const bool live=twinSeen_.load(std::memory_order_relaxed)!=0 && since(ms,twinAtMs_.load(std::memory_order_relaxed))<listMs;
        const uint64_t liveAddr=twinAddr_.load(std::memory_order_relaxed);
        if(held_ && openElsewhere(nets,count,heldName_,heldAddr_)) {
            common(heldName_,ms);held_=false;twinDropped_.fetch_add(1,std::memory_order_relaxed);
        }
        // The twin already told, likewise: it is not told again while its name is a common one.
        if(live && openElsewhere(nets,count,liveName_,liveAddr))common(liveName_,ms);
        std::size_t fresh=count;
        for(std::size_t i=0;i<count;++i) {
            const Wears w=wears(nets,count,i);
            if(w==Wears::Shared){common(nets[i].name,ms);continue;}
            if(w!=Wears::Copy || isCommon(nets[i].name,ms))continue;
            const uint64_t addr=packed(nets[i].address);
            const int8_t sig=signals?signals[i]:-127;const uint8_t ch=channels?channels[i]:0;
            if(live && addr==liveAddr) {                       // The twin told, seen again: the same episode.
                twinSignal_.store(sig,std::memory_order_relaxed);twinChannel_.store(ch,std::memory_order_relaxed);
                twinAtMs_.store(ms,std::memory_order_relaxed);twinSeen_.fetch_add(1,std::memory_order_relaxed);
            } else if(held_ && addr==heldAddr_) {heldSignal_=sig;heldChannel_=ch;}
            else if(fresh==count)fresh=i;
        }
        // A new one, or the told one after a long quiet, or a copy of a DIFFERENT network than the one told:
        // held from here. One is held at a time; another waits for a pass after this one is told or dropped.
        if(!held_ && fresh<count) {
            held_=true;heldAddr_=packed(nets[fresh].address);heldSinceMs_=ms;
            heldSignal_=signals?signals[fresh]:-127;heldChannel_=channels?channels[fresh]:0;
            std::memset(heldName_,0,sizeof heldName_);std::strncpy(heldName_,nets[fresh].name,nameCap-1);
            heldWhere_=location_?location_():Location{};
            twinHeld_.fetch_add(1,std::memory_order_relaxed);
        }
        if(!held_ || since(ms,heldSinceMs_)<holdMs)return;
        // Held its time and nothing spoke against it: told now, whether or not it is still heard, as where and
        // when it was first found.
        held_=false;
        const uint32_t r=twinRaised_.fetch_add(1,std::memory_order_relaxed)+1;
        uint8_t address[6];unpack(heldAddr_,address);
        keepTwinName(heldName_);std::memcpy(liveName_,heldName_,sizeof liveName_);
        logEpisode(0xA1000002u,r,address,heldSignal_,heldChannel_,twinLevel,twinWord,heldSinceMs_,heldName_,&heldWhere_);
        twinAddr_.store(heldAddr_,std::memory_order_relaxed);
        twinSignal_.store(heldSignal_,std::memory_order_relaxed);
        twinChannel_.store(heldChannel_,std::memory_order_relaxed);
        twinAtMs_.store(ms,std::memory_order_relaxed);twinSeen_.fetch_add(1,std::memory_order_relaxed);
    }
    // One live air event, ready to become a detector alert in src/lookout_app.h.
    struct Event {
        const char* label;const char* why;uint8_t evidence;
        uint8_t address[6];int8_t signal;uint8_t channel;
        uint32_t key,raised,heardAtMs;
        Location location{};              // Only queued card records have a fix from the episode's moment.
        char name[nameCap]={};            // A twin: the network's name it wears. Empty for the others.
    };
    // The air events live now, at most maxEvents: every network in a flood, then the Pwnagotchi and the twin
    // while each was seen within listMs. `key` is the event's own and never zero; `raised` stays the same
    // while one event goes on and changes when a fresh one begins, so an acknowledged event is new again only
    // when it truly happens afresh, not on every repeat.
    std::size_t events(Event* out,std::size_t cap,uint32_t ms) const {
        std::size_t n=0;
        for(std::size_t i=0;i<floodSlots && n<cap;++i) {
            const Slot& s=slots_[i];
            const uint32_t ep=s.episode.load(std::memory_order_acquire);   // The gate: a non-zero value means the address below is this flood's.
            const uint32_t last=s.newest();
            if(!ep || !s.live(ms))continue;
            const uint64_t net=s.net.load(std::memory_order_acquire);
            const int8_t sig=s.signal.load(std::memory_order_relaxed);const uint8_t ch=s.channel.load(std::memory_order_relaxed);
            // If the slot was made over to another network between reading the episode and its fields, episode
            // has changed: skip it this pass rather than pair the old episode with the new address. The list is
            // rebuilt on the next frame, which catches the new network.
            if(s.episode.load(std::memory_order_acquire)!=ep)continue;
            uint8_t addr[6];unpack(net,addr);
            out[n++]={floodWord,"DEAUTH RUN",floodLevel,{addr[0],addr[1],addr[2],addr[3],addr[4],addr[5]},
                      sig,ch,0xA1000003u+static_cast<uint32_t>(i),ep,last};
        }
        const uint32_t pwnRaised=pwnRaised_.load(std::memory_order_acquire),pwnAt=pwnAtMs_.load(std::memory_order_relaxed);
        if(pwnRaised && since(ms,pwnAt)<listMs && n<cap)
            out[n++]={pwnagotchiWord,"ITS BEACON",pwnagotchiLevel,
                      {pwnagotchiSender[0],pwnagotchiSender[1],pwnagotchiSender[2],pwnagotchiSender[3],pwnagotchiSender[4],pwnagotchiSender[5]},
                      pwnSignal_.load(std::memory_order_relaxed),pwnChannel_.load(std::memory_order_relaxed),
                      0xA1000001u,pwnRaised,pwnAt};
        const uint32_t twinAt=twinAtMs_.load(std::memory_order_relaxed);
        if(twinSeen_.load(std::memory_order_relaxed) && since(ms,twinAt)<listMs && n<cap) {
            uint8_t addr[6];unpack(twinAddr_.load(std::memory_order_relaxed),addr);
            out[n]={twinWord,"OPEN COPY",twinLevel,{addr[0],addr[1],addr[2],addr[3],addr[4],addr[5]},
                    twinSignal_.load(std::memory_order_relaxed),twinChannel_.load(std::memory_order_relaxed),
                    0xA1000002u,twinRaised_.load(std::memory_order_relaxed),twinAt};
            twinName(out[n++].name);
        }
        const auto modules=[&](const Module* places,std::size_t most,uint32_t keys,uint8_t level,const char* word,const char* what) {
            for(std::size_t i=0;i<most && n<cap;++i) {
                const Module& s=places[i];
                const uint32_t raised=s.raised.load(std::memory_order_acquire),last=s.atMs.load(std::memory_order_relaxed);
                if(!raised || since(ms,last)>=listMs)continue;
                uint8_t addr[6];unpack(s.address.load(std::memory_order_acquire),addr);const int8_t signal=s.signal.load(std::memory_order_relaxed);
                if(s.raised.load(std::memory_order_acquire)!=raised)continue;   // Its place was given to another meanwhile: at the next list.
                out[n++]={word,what,level,{addr[0],addr[1],addr[2],addr[3],addr[4],addr[5]},signal,0,keys+static_cast<uint32_t>(i),raised,last};
            }
        };
        modules(skimmers_,skimmerSlots,skimmerKeys,skimmer::level,skimmer::word,"MODULE");
        modules(modules_,moduleSlots,moduleKeys,serialmodule::level,serialmodule::word,"ITS NAME");
        return n;
    }
    // Bumps whenever anything new is seen, so the list is rebuilt when an air event arrives between passes.
    uint32_t generation() const {
        return pwn_.load(std::memory_order_relaxed)+kicks_.load(std::memory_order_relaxed)+handed_.load(std::memory_order_relaxed)+pwnHanded_.load(std::memory_order_relaxed)
              +twinSeen_.load(std::memory_order_relaxed)+skimmersSeen_.load(std::memory_order_relaxed)+modulesSeen_.load(std::memory_order_relaxed);
    }
    uint32_t thrownOff() const {return kicks_.load(std::memory_order_relaxed);}
    // For the serial line only: beacons seen, flood runs begun, twin sightings.
    uint32_t pwnHanded() const {return pwnHanded_.load(std::memory_order_relaxed);}   // Tellings of nodes.
    uint32_t pwnBeacons() const {return pwn_.load(std::memory_order_relaxed);}
    uint32_t floodsHanded() const {return handed_.load(std::memory_order_relaxed);}   // Tellings of nodes, every one counted.
    uint32_t floods() const {return floodSeq_.load(std::memory_order_relaxed);}
    uint32_t twinsSeen() const {return twinSeen_.load(std::memory_order_relaxed);}
    // Twins held, and those of them dropped untold because their name turned out a common one.
    uint32_t twinsHeld() const {return twinHeld_.load(std::memory_order_relaxed);}
    uint32_t twinsDropped() const {return twinDropped_.load(std::memory_order_relaxed);}

    // The pending RAM queue for the card writer. Each episode is kept here from the instant it begins until
    // it is recorded, so one that began and ended between two passes — even across a pass longer than the quiet
    // — is still written while power stays on, and each entry carries its own address so a reused slot never crosses an old episode
    // with a new network. The log has a single reader (the task that writes the card); frame() and networks()
    // are its writers. nextToLog peeks the oldest unrecorded entry without removing it; loggedOne removes it,
    // and is called only after the write has succeeded, so a failed write is retried next time, not lost.
    bool nextToLog(Event& out) const {
        const uint32_t c=consumed_.load(std::memory_order_relaxed);
        if(seq_[c%logCap].load(std::memory_order_acquire)!=c+1)return false;   // Nothing ready at the cursor.
        const Logged& e=ring_[c%logCap];
        out={e.label,"",e.evidence,{e.address[0],e.address[1],e.address[2],e.address[3],e.address[4],e.address[5]},
             e.signal,e.channel,e.key,e.raised,e.heardAtMs,e.location};
        if(const char* names=logNames_.load(std::memory_order_acquire))std::memcpy(out.name,names+(c%logCap)*nameCap,nameCap);
        out.name[nameCap-1]=0;
        return true;
    }
    // Where the names of queued episodes are kept until the card has them: logCap rows of nameCap bytes, the
    // caller's and zeroed (on a board, its large memory: the small one has none to spare). Give it once, before
    // the first pass. Without it a queued line carries no name.
    void logNames(char* room) {logNames_.store(room,std::memory_order_release);}
    void loggedOne(){consumed_.fetch_add(1,std::memory_order_release);}
    // Write every unrecorded episode through `append` (Event -> bool, true when written); stop at the first
    // that is not written and keep it, and everything after it, for next time.
    template<class Append> void drainLog(Append append) {
        Event e;
        while(nextToLog(e)){if(!append(e))return;loggedOne();}
    }
    uint32_t logDropped() const {return logDropped_.load(std::memory_order_relaxed);}
private:
    // One episode as logged: a self-contained snapshot, so the reader never reads a slot field that has since
    // changed. `label` points at a string literal (floodWord and the rest), which outlives the log.
    struct Logged {
        uint32_t key=0,raised=0,heardAtMs=0;
        uint8_t address[6]={};int8_t signal=-127;uint8_t channel=0;uint8_t evidence=0;const char* label="";
        Location location{};
    };
    static constexpr std::size_t logCap=logCapacity;
    // A bounded many-writer, one-reader ring. A writer claims an index, fills its entry, then publishes it by
    // writing the index+1 into seq_; the reader consumes in order while seq_ says the entry at its cursor is
    // ready. When the log is full (the reader has fallen a whole lap behind), the episode is dropped and counted
    // rather than clobbering an unread entry.
    void logEpisode(uint32_t key,uint32_t raised,const uint8_t addr[6],int8_t signal,uint8_t channel,uint8_t evidence,const char* label,uint32_t ms,const char* name=nullptr,const Location* where=nullptr) {
        uint32_t i=claimed_.load(std::memory_order_relaxed);
        for(;;) {
            if(i-consumed_.load(std::memory_order_acquire)>=logCap){logDropped_.fetch_add(1,std::memory_order_relaxed);return;}
            if(claimed_.compare_exchange_weak(i,i+1,std::memory_order_acq_rel,std::memory_order_relaxed))break;
        }
        Logged& e=ring_[i%logCap];
        e.key=key;e.raised=raised;for(int k=0;k<6;++k)e.address[k]=addr[k];
        e.signal=signal;e.channel=channel;e.evidence=evidence;e.label=label;e.heardAtMs=ms;
        if(where)e.location=*where;else if(location_)e.location=location_();else e.location={};
        if(char* names=logNames_.load(std::memory_order_acquire)) {
            char* row=names+(i%logCap)*nameCap;std::memset(row,0,nameCap);
            if(name)std::strncpy(row,name,nameCap-1);
        }
        seq_[i%logCap].store(i+1,std::memory_order_release);
    }
    // The live twin's name, for events() on another task: eight bytes to a word, and a count that is odd while
    // networks(), its one writer, is changing them. A reader that meets a change tries again, and after three
    // tries says no name rather than half of one.
    void keepTwinName(const char* name) {
        uint8_t bytes[nameCap-1]={};
        if(name)for(std::size_t i=0;i<sizeof bytes && name[i];++i)bytes[i]=static_cast<uint8_t>(name[i]);
        twinNameTurn_.fetch_add(1,std::memory_order_acq_rel);
        for(std::size_t w=0;w<4;++w){uint64_t v=0;for(std::size_t b=0;b<8;++b)v|=static_cast<uint64_t>(bytes[w*8+b])<<(8*b);twinName_[w].store(v,std::memory_order_release);}
        twinNameTurn_.fetch_add(1,std::memory_order_acq_rel);
    }
    void twinName(char out[nameCap]) const {
        out[0]=0;
        for(int tries=0;tries<3;++tries) {
            const uint32_t before=twinNameTurn_.load(std::memory_order_acquire);
            if(before&1)continue;
            uint64_t words[4];for(std::size_t w=0;w<4;++w)words[w]=twinName_[w].load(std::memory_order_acquire);
            if(twinNameTurn_.load(std::memory_order_acquire)!=before)continue;
            for(std::size_t w=0;w<4;++w)for(std::size_t b=0;b<8;++b)out[w*8+b]=static_cast<char>(words[w]>>(8*b));
            out[nameCap-1]=0;return;
        }
    }
    // One network watched for a flood. frame() is the only writer, so the window ring is plain; the handful of
    // fields events() reads from another task are atomic.
    struct Slot {
        std::atomic<uint64_t> net{0};
        std::atomic<uint32_t> lastKick{0},episode{0};       // episode 0 means this slot holds no flood.
        std::atomic<uint32_t> handedAt{0};std::atomic<bool> byNode{false};   // When a node last heard it running, if one did.
        std::atomic<int8_t> signal{-127};
        std::atomic<uint8_t> channel{0};
        uint32_t times[least]={};std::uint32_t count=0;     // The slot's own recent frame times, frame()-only.
        // Going on still: by this board's own frames, or by a node's word.
        bool live(uint32_t ms) const {
            return since(ms,lastKick.load(std::memory_order_relaxed))<quietMs ||
                   (byNode.load(std::memory_order_relaxed) && since(ms,handedAt.load(std::memory_order_relaxed))<handedQuietMs);
        }
        uint32_t newest() const {
            const uint32_t own=lastKick.load(std::memory_order_relaxed),node=handedAt.load(std::memory_order_relaxed);
            return byNode.load(std::memory_order_relaxed) && int32_t(node-own)>0?node:own;
        }
        void over() {episode.store(0,std::memory_order_release);count=0;byNode.store(false,std::memory_order_relaxed);}
    };
    // The floods last ended, on the task of frame() and handed() alone: a node's word of one can come after.
    struct Past {uint64_t net=0;uint32_t at=0,episode=0;};
    Past past_[floodSlots];std::size_t pastTurn_=0;
    void end(Slot& s) {
        if(const uint32_t ep=s.episode.load(std::memory_order_relaxed)) {
            const uint64_t net=s.net.load(std::memory_order_relaxed);
            Past* p=nullptr;for(Past& one:past_)if(one.episode && one.net==net)p=&one;
            if(!p){p=&past_[pastTurn_];pastTurn_=(pastTurn_+1)%floodSlots;}
            *p={net,s.newest(),ep};
        }
        s.over();
    }
    // The slot already holding this network, or a free or quiet one made over to it (its window cleared). A
    // slot stays a network's own while that network keeps sending frames (its last within quietMs); when all
    // slots are busy with other networks, nothing is returned, so at most floodSlots networks are watched at
    // once and none in a run is dropped to make room for another. For a `run` a node has judged already, a network with
    // only the odd frame gives up its place.
    Slot* slotFor(uint64_t net,uint32_t ms,bool run=false) {
        for(auto& s:slots_)if(s.count && s.net.load(std::memory_order_relaxed)==net)return &s;
        Slot* pick=nullptr;
        for(auto& s:slots_) {
            const bool busy=s.count && s.live(ms) && !(run && !s.episode.load(std::memory_order_relaxed));
            if(busy)continue;                                // Leave a network that is still sending its frames.
            if(!s.count){pick=&s;break;}                     // A slot never used wins outright.
            if(!pick || int32_t(s.newest()-pick->newest())<0)pick=&s;
        }
        if(!pick)return nullptr;
        // Clear the gate (episode) before the address changes, so a reader never pairs a stale episode with the
        // new network; set the address with release so the next activation's episode publishes it.
        end(*pick);
        pick->net.store(net,std::memory_order_release);
        pick->lastKick.store(0,std::memory_order_relaxed);pick->handedAt.store(0,std::memory_order_relaxed);
        return pick;
    }
    Slot slots_[floodSlots];
    Module skimmers_[skimmerSlots],modules_[moduleSlots];
    std::atomic<uint32_t> skimmersSeen_{0},skimmersTold_{0},skimmersNoRoom_{0},modulesSeen_{0},modulesTold_{0},modulesNoRoom_{0};
    std::atomic<uint32_t> pwn_{0},pwnRaised_{0},kicks_{0},handed_{0},pwnHanded_{0},floodSeq_{0},twinSeen_{0},twinRaised_{0};
    std::atomic<uint64_t> twinAddr_{0};
    std::atomic<uint64_t> twinName_[4]{};std::atomic<uint32_t> twinNameTurn_{0};
    std::atomic<int8_t> pwnSignal_{-127},twinSignal_{-127};
    std::atomic<uint8_t> pwnChannel_{0},twinChannel_{0};
    std::atomic<uint32_t> pwnAtMs_{0},twinAtMs_{0};
    // The twin held and the common names: the scan's task only.
    bool held_=false;uint64_t heldAddr_=0;uint32_t heldSinceMs_=0;int8_t heldSignal_=-127;uint8_t heldChannel_=0;
    char heldName_[nameCap]={},liveName_[nameCap]={};Location heldWhere_{};
    struct Common{uint32_t name=0,atMs=0;bool used=false;};
    Common common_[commonSlots];
    std::atomic<uint32_t> twinHeld_{0},twinDropped_{0};
    static uint32_t nameKey(const char* name) {uint32_t h=2166136261u;for(;*name;++name)h=(h^static_cast<uint8_t>(*name))*16777619u;return h;}
    bool isCommon(const char* name,uint32_t ms) const {
        const uint32_t key=nameKey(name);
        for(const Common& c:common_)if(c.used && c.name==key && since(ms,c.atMs)<commonMs)return true;
        return false;
    }
    // Kept in the place it has, or an empty one, or the one longest unseen.
    void common(const char* name,uint32_t ms) {
        const uint32_t key=nameKey(name);Common* pick=nullptr;
        for(Common& c:common_)if(c.used && c.name==key){c.atMs=ms;return;}
        for(Common& c:common_)if(!c.used || since(ms,c.atMs)>=commonMs){pick=&c;break;}
        if(!pick){pick=&common_[0];for(Common& c:common_)if(since(ms,c.atMs)>since(ms,pick->atMs))pick=&c;}
        *pick={key,ms,true};
    }
    Logged ring_[logCap];
    std::atomic<uint32_t> seq_[logCap]{};
    std::atomic<uint32_t> claimed_{0},consumed_{0},logDropped_{0};
    std::atomic<char*> logNames_{nullptr};
    LocationSource location_=nullptr;
};
// The word the match-log CSV uses for an air event's level: ALERT for a high (the deauth flood), WARN for a
// medium (Pwnagotchi, twin) — the same words a table match uses, so the record reads the same without a
// watch-list index.
inline const char* tierWord(uint8_t evidence){return evidence>=2?"ALERT":"WARN";}
// A queued event may be logged just after STOP. Use when it was heard, not the recorder's current switch,
// to decide whether it belongs in the drive's distinct alert count. Drives are far shorter than half a tick wrap.
inline bool duringDrive(uint32_t heardAt,uint32_t began,uint32_t ended,bool active) {
    return int32_t(heardAt-began)>=0 && (active || int32_t(ended-heardAt)>=0);
}
// One air event as a line of the card's match-log CSV (skateboard_matches), in the file's own column order:
// ms,radio,list,tier,address,name,channel,dbm,where. The list column is the air word itself; air carries no
// network name. Its position is the fix saved with the event, never the board's position at drain time.
// Without a fix the position columns are empty. Returns the line's length, or 0 if it would not fit.
inline std::size_t matchRow(char* out,std::size_t cap,const Findings::Event& e) {
    const bool classic=byClassic(e.key);char detail[8]="";       // Bluetooth Classic has no one channel to say.
    if(!classic)std::snprintf(detail,sizeof detail,"%u",static_cast<unsigned>(e.channel));
    // A twin's network name, or the name a skimmer's radio gave, in its column. In quotes, a quote doubled, when it holds a comma or a quote; what
    // would break the line (a line end, any control byte) becomes a space.
    char name[2*Findings::nameCap+3];std::size_t at=0;
    const bool quote=std::strpbrk(e.name,",\"")!=nullptr;
    if(quote)name[at++]='"';
    for(const char* c=e.name;*c;++c) {
        const unsigned char u=static_cast<unsigned char>(*c);
        if(*c=='"')name[at++]='"';
        name[at++]=(u<0x20 || u==0x7F)?' ':*c;
    }
    if(quote)name[at++]='"';
    name[at]=0;
    char where[28]=",";
    if(e.location.fixed)std::snprintf(where,sizeof where,"%.6f,%.6f",e.location.latitudeE6/1000000.0,e.location.longitudeE6/1000000.0);
    const int len=std::snprintf(out,cap,"%lu,%s,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,%s,%s,%d,%s\n",
        static_cast<unsigned long>(e.heardAtMs),classic?"BT CLASSIC":"WIFI",e.label,tierWord(e.evidence),
        e.address[0],e.address[1],e.address[2],e.address[3],e.address[4],e.address[5],name,detail,static_cast<int>(e.signal),where);
    return (len>0 && len<static_cast<int>(cap))?static_cast<std::size_t>(len):0;
}
// Tells air episodes apart so a record or a notice is made once per occurrence: fresh(key,raised) is true the
// first time it meets that episode of that key, false while the same one goes on, and true again for a new one.
class AirEpisodes {
public:
    bool fresh(uint32_t key,uint32_t raised) {
        // The floods' places share one count, and a flood that a node goes on telling of can come back in another place.
        const auto flood=[](uint32_t k){return k-0xA1000003u<Findings::floodSlots;};
        if(flood(key))for(std::size_t i=0;i<count_;++i)if(flood(seen_[i].key) && seen_[i].raised==raised)return false;
        for(std::size_t i=0;i<count_;++i)if(seen_[i].key==key){if(seen_[i].raised==raised)return false;seen_[i].raised=raised;return true;}
        if(count_<Findings::maxEvents){seen_[count_++]={key,raised};return true;}
        return true;                                        // No room to remember: tell rather than swallow.
    }
private:
    struct Seen{uint32_t key=0,raised=0;};
    Seen seen_[Findings::maxEvents]{};std::size_t count_=0;
};
}
