#pragma once
// Three things told from the air itself, not from a maker's list: a Pwnagotchi, a run of frames that throw
// clients off one network, and an open network wearing the name of a locked one. Plain C++, so the desk can
// run it. The handheld feeds it the listener's frames and each pass's networks; it hands its own alerts to
// the detector's live list directly (src/lookout_app.h), each with its own level and word. It does NOT go
// through the Wi-Fi name list: a real network merely named "PWNAGOTCHI" is not one of these events.
//
// None of the three is proof of an attack on its own. A Pwnagotchi's sender is a fixed value anyone can copy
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
// One network of a pass, as much as the twin rule needs.
struct Net {const char* name;const uint8_t* address;bool open;};
// A fix copied when an air episode begins. Keeping six decimal places as integers avoids formatting a
// location in the radio callback; the card writer can run much later, after the handheld has moved.
struct Location {int32_t latitudeE6=0,longitudeE6=0;bool fixed=false;};
// The first open network, from `from` on, whose name a locked network in the same pass also has: an open
// copy of a locked network. A hidden name is never a twin. `count` if there is none. Two open networks of
// one name, or two locked ones, are an ordinary set of access points.
inline std::size_t openTwin(const Net* nets,std::size_t count,std::size_t from=0) {
    for(std::size_t i=from;i<count;++i) {
        if(!nets[i].open || !nets[i].name || !nets[i].name[0])continue;
        for(std::size_t j=0;j<count;++j)
            if(j!=i && !nets[j].open && nets[j].name && !std::strcmp(nets[i].name,nets[j].name) && std::memcmp(nets[i].address,nets[j].address,6))return i;
    }
    return count;
}
inline uint64_t packed(const uint8_t a[6]) {uint64_t v=0;for(int i=0;i<6;++i)v=v<<8|a[i];return v;}
inline void unpack(uint64_t v,uint8_t a[6]) {for(int i=0;i<6;++i)a[i]=static_cast<uint8_t>(v>>(8*(5-i)));}
// What the three rules found. frame() is called for every management frame on the driver's task; it reads the
// frame and keeps a little per-network state, all without a lock. networks() is called on the scan's task at
// the end of a pass. events() is called on the handheld's task while it builds its alert list; it reads what
// the other two stored and says which events are live now. Every field a reader touches is atomic; frame() is
// the one writer of the flood slots, so their window rings need no lock. A reader may see one field a step
// ahead of another, which only changes a signal or address shown, never whether an alert stands.
class Findings {
public:
    using LocationSource=Location(*)();
    explicit Findings(LocationSource location=nullptr):location_(location){}
    // A flood is `least` of one network's disconnect frames inside a `windowMs` span; it stays live while its
    // frames keep coming within `quietMs`, and is a fresh event once that much quiet has passed.
    static constexpr unsigned least=30;
    static constexpr uint32_t windowMs=5000,quietMs=10000;
    // How long a Pwnagotchi or twin stays listed after it was last seen, with nothing new.
    static constexpr uint32_t listMs=60000;
    // At most this many networks are watched for a flood at once; a Pwnagotchi and a twin are two more events.
    static constexpr std::size_t floodSlots=4,maxEvents=floodSlots+2;

    void frame(const uint8_t* f,std::size_t length,int8_t signal,uint8_t channel,uint32_t ms) {
        if(pwnagotchi(f,length)) {
            const uint32_t last=pwnAtMs_.load(std::memory_order_relaxed);
            if(pwn_.load(std::memory_order_relaxed)==0 || ms-last>=listMs) { // A beacon after a long quiet is a fresh sighting.
                const uint32_t r=pwnRaised_.fetch_add(1,std::memory_order_relaxed)+1;
                logEpisode(0xA1000001u,r,pwnagotchiSender,signal,channel,pwnagotchiLevel,pwnagotchiWord,ms);
            }
            pwnSignal_.store(signal,std::memory_order_relaxed);pwnChannel_.store(channel,std::memory_order_relaxed);
            pwnAtMs_.store(ms,std::memory_order_relaxed);pwn_.fetch_add(1,std::memory_order_relaxed);
        } else if(throwsOff(f,length)) {
            kicks_.fetch_add(1,std::memory_order_relaxed);
            Slot* s=slotFor(packed(f+16),ms);
            if(!s)return;                               // Every slot is busy with another network: this one is counted, not separately told.
            // The slot's own network, back after the quiet: a fresh window and a fresh episode, not the old one.
            if(s->count && ms-s->lastKick.load(std::memory_order_relaxed)>=quietMs){s->count=0;s->episode.store(0,std::memory_order_release);}
            s->times[s->count%least]=ms;++s->count;
            // The oldest of the last `least` frames, once there are that many, is the one about to be overwritten.
            const bool full=s->count>=least && ms-s->times[s->count%least]<=windowMs;
            const bool live=s->episode.load(std::memory_order_acquire)!=0 && ms-s->lastKick.load(std::memory_order_relaxed)<quietMs;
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
    // A pass's networks: the open twin among them, if there is one, becomes the live twin event.
    void networks(const Net* nets,std::size_t count,const int8_t* signals,const uint8_t* channels,uint32_t ms) {
        const std::size_t at=openTwin(nets,count);
        if(at==count)return;
        const uint64_t addr=packed(nets[at].address);
        const uint32_t last=twinAtMs_.load(std::memory_order_relaxed);
        // A fresh sighting: the first ever, one after a long quiet, or a twin of a DIFFERENT open network than
        // the one last seen. Without the last, a new twin within a minute would inherit the old one's episode,
        // keeping its acknowledgement and raising no new notice.
        const int8_t sig=signals?signals[at]:-127;const uint8_t ch=channels?channels[at]:0;
        if(twinSeen_.load(std::memory_order_relaxed)==0 || ms-last>=listMs || twinAddr_.load(std::memory_order_relaxed)!=addr) {
            const uint32_t r=twinRaised_.fetch_add(1,std::memory_order_relaxed)+1;
            logEpisode(0xA1000002u,r,nets[at].address,sig,ch,twinLevel,twinWord,ms);
        }
        twinAddr_.store(addr,std::memory_order_relaxed);
        twinSignal_.store(sig,std::memory_order_relaxed);
        twinChannel_.store(ch,std::memory_order_relaxed);
        twinAtMs_.store(ms,std::memory_order_relaxed);twinSeen_.fetch_add(1,std::memory_order_relaxed);
    }
    // One live air event, ready to become a detector alert in src/lookout_app.h.
    struct Event {
        const char* label;const char* why;uint8_t evidence;
        uint8_t address[6];int8_t signal;uint8_t channel;
        uint32_t key,raised,heardAtMs;
        Location location{};              // Only queued card records have a fix from the episode's moment.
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
            const uint32_t last=s.lastKick.load(std::memory_order_relaxed);
            if(!ep || ms-last>=quietMs)continue;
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
        const uint32_t pwnAt=pwnAtMs_.load(std::memory_order_relaxed);
        if(pwn_.load(std::memory_order_relaxed) && ms-pwnAt<listMs && n<cap)
            out[n++]={pwnagotchiWord,"ITS BEACON",pwnagotchiLevel,
                      {pwnagotchiSender[0],pwnagotchiSender[1],pwnagotchiSender[2],pwnagotchiSender[3],pwnagotchiSender[4],pwnagotchiSender[5]},
                      pwnSignal_.load(std::memory_order_relaxed),pwnChannel_.load(std::memory_order_relaxed),
                      0xA1000001u,pwnRaised_.load(std::memory_order_relaxed),pwnAt};
        const uint32_t twinAt=twinAtMs_.load(std::memory_order_relaxed);
        if(twinSeen_.load(std::memory_order_relaxed) && ms-twinAt<listMs && n<cap) {
            uint8_t addr[6];unpack(twinAddr_.load(std::memory_order_relaxed),addr);
            out[n++]={twinWord,"OPEN COPY",twinLevel,{addr[0],addr[1],addr[2],addr[3],addr[4],addr[5]},
                      twinSignal_.load(std::memory_order_relaxed),twinChannel_.load(std::memory_order_relaxed),
                      0xA1000002u,twinRaised_.load(std::memory_order_relaxed),twinAt};
        }
        return n;
    }
    // Bumps whenever anything new is seen, so the list is rebuilt when an air event arrives between passes.
    uint32_t generation() const {
        return pwn_.load(std::memory_order_relaxed)+kicks_.load(std::memory_order_relaxed)
              +twinSeen_.load(std::memory_order_relaxed);
    }
    uint32_t thrownOff() const {return kicks_.load(std::memory_order_relaxed);}
    // For the serial line only: beacons seen, flood runs begun, twin sightings.
    uint32_t pwnBeacons() const {return pwn_.load(std::memory_order_relaxed);}
    uint32_t floods() const {return floodSeq_.load(std::memory_order_relaxed);}
    uint32_t twinsSeen() const {return twinSeen_.load(std::memory_order_relaxed);}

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
        return true;
    }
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
    static constexpr std::size_t logCap=16;
    // A bounded many-writer, one-reader ring. A writer claims an index, fills its entry, then publishes it by
    // writing the index+1 into seq_; the reader consumes in order while seq_ says the entry at its cursor is
    // ready. When the log is full (the reader has fallen a whole lap behind), the episode is dropped and counted
    // rather than clobbering an unread entry.
    void logEpisode(uint32_t key,uint32_t raised,const uint8_t addr[6],int8_t signal,uint8_t channel,uint8_t evidence,const char* label,uint32_t ms) {
        uint32_t i=claimed_.load(std::memory_order_relaxed);
        for(;;) {
            if(i-consumed_.load(std::memory_order_acquire)>=logCap){logDropped_.fetch_add(1,std::memory_order_relaxed);return;}
            if(claimed_.compare_exchange_weak(i,i+1,std::memory_order_acq_rel,std::memory_order_relaxed))break;
        }
        Logged& e=ring_[i%logCap];
        e.key=key;e.raised=raised;for(int k=0;k<6;++k)e.address[k]=addr[k];
        e.signal=signal;e.channel=channel;e.evidence=evidence;e.label=label;e.heardAtMs=ms;
        if(location_)e.location=location_();else e.location={};
        seq_[i%logCap].store(i+1,std::memory_order_release);
    }
    // One network watched for a flood. frame() is the only writer, so the window ring is plain; the handful of
    // fields events() reads from another task are atomic.
    struct Slot {
        std::atomic<uint64_t> net{0};
        std::atomic<uint32_t> lastKick{0},episode{0};       // episode 0 means this slot holds no flood.
        std::atomic<int8_t> signal{-127};
        std::atomic<uint8_t> channel{0};
        uint32_t times[least]={};std::uint32_t count=0;     // The slot's own recent frame times, frame()-only.
    };
    // The slot already holding this network, or a free or quiet one made over to it (its window cleared). A
    // slot stays a network's own while that network keeps sending frames (its last within quietMs); when all
    // slots are busy with other networks, nothing is returned, so at most floodSlots networks are watched at
    // once and none in a run is dropped to make room for another.
    Slot* slotFor(uint64_t net,uint32_t ms) {
        for(auto& s:slots_)if(s.count && s.net.load(std::memory_order_relaxed)==net)return &s;
        Slot* pick=nullptr;
        for(auto& s:slots_) {
            const bool busy=s.count && ms-s.lastKick.load(std::memory_order_relaxed)<quietMs;
            if(busy)continue;                                // Leave a network that is still sending its frames.
            if(!s.count){pick=&s;break;}                     // A slot never used wins outright.
            if(!pick || int32_t(s.lastKick.load(std::memory_order_relaxed)-pick->lastKick.load(std::memory_order_relaxed))<0)pick=&s;
        }
        if(!pick)return nullptr;
        // Clear the gate (episode) before the address changes, so a reader never pairs a stale episode with the
        // new network; set the address with release so the next activation's episode publishes it.
        pick->episode.store(0,std::memory_order_release);
        pick->net.store(net,std::memory_order_release);
        pick->lastKick.store(0,std::memory_order_relaxed);pick->count=0;
        return pick;
    }
    Slot slots_[floodSlots];
    std::atomic<uint32_t> pwn_{0},pwnRaised_{0},kicks_{0},floodSeq_{0},twinSeen_{0},twinRaised_{0};
    std::atomic<uint64_t> twinAddr_{0};
    std::atomic<int8_t> pwnSignal_{-127},twinSignal_{-127};
    std::atomic<uint8_t> pwnChannel_{0},twinChannel_{0};
    std::atomic<uint32_t> pwnAtMs_{0},twinAtMs_{0};
    Logged ring_[logCap];
    std::atomic<uint32_t> seq_[logCap]{};
    std::atomic<uint32_t> claimed_{0},consumed_{0},logDropped_{0};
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
    char detail[8];std::snprintf(detail,sizeof detail,"%u",static_cast<unsigned>(e.channel));
    char where[28]=",";
    if(e.location.fixed)std::snprintf(where,sizeof where,"%.6f,%.6f",e.location.latitudeE6/1000000.0,e.location.longitudeE6/1000000.0);
    const int len=std::snprintf(out,cap,"%lu,WIFI,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,,%s,%d,%s\n",
        static_cast<unsigned long>(e.heardAtMs),e.label,tierWord(e.evidence),
        e.address[0],e.address[1],e.address[2],e.address[3],e.address[4],e.address[5],detail,static_cast<int>(e.signal),where);
    return (len>0 && len<static_cast<int>(cap))?static_cast<std::size_t>(len):0;
}
// Tells air episodes apart so a record or a notice is made once per occurrence: fresh(key,raised) is true the
// first time it meets that episode of that key, false while the same one goes on, and true again for a new one.
class AirEpisodes {
public:
    bool fresh(uint32_t key,uint32_t raised) {
        for(std::size_t i=0;i<count_;++i)if(seen_[i].key==key){if(seen_[i].raised==raised)return false;seen_[i].raised=raised;return true;}
        if(count_<Findings::maxEvents){seen_[count_++]={key,raised};return true;}
        return true;                                        // No room to remember: tell rather than swallow.
    }
private:
    struct Seen{uint32_t key=0,raised=0;};
    Seen seen_[Findings::maxEvents]{};std::size_t count_=0;
};
}
