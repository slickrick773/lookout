#pragma once
#include "skateboard/core/sightings.h"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <utility>
// A live table kept from what a radio really heard. A scanner hands it one
// pass at a time: everything heard in that pass. The tracker gives each new
// entry an id that is never used again, keeps count of how often and how
// recently each was heard, makes room when the table is full (rowToDrop)
// and publishes the whole table once per pass. It listens to nothing itself and
// knows no radio: the board's scan task calls pass(), and so does a desk test.
// One caller at a time; the pages read through store() from any task.
//
// `Kind` says what is tracked: the row, the table's size, what one sighting
// carries, where the six-byte address is in each, how a sighting is written
// into a row, what a new row starts with, and how a row is tried against the watchlist. NetworkTracker (Wi-Fi
// networks) is below; DeviceTracker and ProbeTracker are in device_kinds.h.
namespace skateboard::core {
// What became of everything one source heard in one pass. `heard` is counted where a thing
// first asks for a place in the pass's buffer; `kept` and `over` where it gets one or does
// not; the tracker counts the rest as it goes through what was kept. Two sums must hold:
//     heard = kept + over            and            kept = updated + added + refused
// What the radio or its driver let fall before anything here saw it is not in these counts
// and cannot be: it is unknown, never zero.
struct PassCounts {
    uint32_t heard=0,kept=0,over=0;          // From the source: asked for a place, got one, did not.
    uint32_t updated=0,added=0,refused=0;    // From the tracker: a row already listed, a new row, no row to be had.
    uint32_t replaced=0;                     // Of `added`, how many took a listed row's place. Not part of the sums.
    bool balanced() const {return heard==kept+over && kept==updated+added+refused;}
    uint32_t saved() const {return updated+added;}
    uint32_t dropped() const {return over+refused;}
};
// A kind may also offer match(list,row,sighting), for what a sighting carries that the row
// has no room to keep. It can supply stronger evidence than the retained row.
namespace detail {
template <typename Kind,typename=void> struct MatchesSighting : std::false_type {};
template <typename Kind> struct MatchesSighting<Kind,std::void_t<decltype(Kind::match(std::declval<const Watchlist&>(),
    std::declval<typename Kind::Row&>(),std::declval<const typename Kind::Sighting&>()))>> : std::true_type {};
template <typename Kind> uint16_t matchRow(const Watchlist& list,typename Kind::Row& r,const typename Kind::Sighting& h) {
    if constexpr(MatchesSighting<Kind>::value)return Kind::match(list,r,h);
    else {(void)h;return Kind::match(list,static_cast<const typename Kind::Row&>(r));}
}
}
template <typename Kind> class TableTracker {
public:
    using Row=typename Kind::Row;
    using Sighting=typename Kind::Sighting;
    using Table=skateboard::SnapshotTable<Row,Kind::capacity>;
    using Store=skateboard::SnapshotStore<Table>;
    TableTracker()=default;
    TableTracker(const TableTracker&)=delete;
    TableTracker& operator=(const TableTracker&)=delete;

    const Store& store() const {return store_;}
    NetworkPins& pins() {return pins_;}
    // The product's watchlist, or null. Set it before the first pass. A listed entry whose
    // address comes to match is marked on its row and numbered in the order matches were made.
    void watch(const Watchlist* list) {watch_=list;}
    // Called once for each row as it is marked, and once more if it later becomes an alert by
    // staying (its `hit` is then not zero), from inside pass(), with the row as it will be
    // published. For a log: keep it short, and do not call back into the tracker.
    using Marked=void(*)(void* context,const Row& row,uint16_t which);
    void onMarked(Marked call,void* context) {marked_=call;markedContext_=context;}
    // A row an alert entry raised at once raises again, with a new number, when it is heard
    // after going unheard for this many minutes. 0, the default: once only. Set it before the
    // first pass. An entry that alerts by staying is left out: it would have to stay again.
    void alertAgainAfter(uint16_t minutes) {againMinutes_=minutes;}
    // For an entry that alerts by staying: asked on every pass that hears such a row, before its minutes are
    // up. True: it has stayed enough already, by whatever else the product knows (that it has been heard in
    // places far apart, say), and it is an alert now. On the scan's task, while the table is being made.
    using Stayed=bool(*)(void*,const Row&);
    void onStaying(Stayed call,void* context) {stayed_=call;stayedContext_=context;}
    uint32_t matched() const {return matched_.load(std::memory_order_relaxed);}     // Rows marked, either tier.
    uint32_t alerted() const {return alerted_.load(std::memory_order_relaxed);}     // Of those, by an alert entry.
    uint32_t warned() const {return warned_.load(std::memory_order_relaxed);}       // And by a warn entry.
    // One scan pass. False: no bank was free, nothing was published and nothing counted;
    // hand the same pass in again or let the next one stand in for it.
    // `source` is the source's own count of the pass, if it keeps one: `heard`, `kept` and `over`
    // are taken from it as they stand, so a source that miscounts shows as unbalanced. Without
    // one, everything handed in is taken as kept and nothing as over.
    bool pass(const Sighting* heard,std::size_t count,uint32_t nowMs,const PassCounts* source=nullptr) {
        return apply(heard,count,nowMs,source,nullptr,nullptr);
    }

    struct EarlyResult {
        uint32_t id=0;
        uint8_t address[6]{};
        bool added=false,replaced=false;
    };
    // The scan task owns these receipts until it closes the sweep. A busy snapshot
    // bank leaves the receipt empty so the completed pass can deliver normally.
    EarlyResult publishDirectHigh(const Sighting& sighting,uint32_t nowMs) {
        EarlyResult result{};
        if(!watch_)return result;
        Row candidate{};
        Kind::write(candidate,sighting);
        std::memcpy(Kind::address(candidate),Kind::address(sighting),6);
        const auto which=detail::matchRow<Kind>(*watch_,candidate,sighting);
        if(!which || watch_->tier(which)!=watchAlert || watch_->alertAfterMinutes(which))return result;
        {
            const auto table=store_.acquire();
            if(table)for(size_t i=0;i<table->count;++i) {
                const auto& row=table->rows[i];
                if(std::memcmp(Kind::address(row),Kind::address(sighting),6))continue;
                if(row.hit && watch_->tier(row.watch)==watchAlert && !watch_->stronger(which,row.watch) &&
                   (!againMinutes_ || watch_->alertAfterMinutes(row.watch) || (nowMs-lastMs_[i])/60000<againMinutes_))return result;
                break;
            }
        }
        apply(&sighting,1,nowMs,nullptr,nullptr,&result);
        return result;
    }
    bool finishPass(const Sighting* heard,size_t count,uint32_t nowMs,const PassCounts& source,const EarlyResult* early) {
        return apply(heard,count,nowMs,&source,early,nullptr);
    }
private:
    bool apply(const Sighting* heard,size_t count,uint32_t nowMs,const PassCounts* source,
               const EarlyResult* receipts,EarlyResult* publishingEarly) {
        std::size_t added=0,swapped=0,refused=0,updated=0;
        // The change runs only when a bank was free, so what it alters here is never half done.
        auto& first=firstMs_;auto& last=lastMs_;auto& since=sinceMs_;uint32_t& next=nextId_;
        const bool done=store_.update([&](Table& t) {
            ++t.revision;
            // Another list of the holder's own than the one these rows were tried against: what it marked is as if never
            // tried, and is tried afresh when next heard. The same list read again has the same sum, and changes nothing.
            if(watch_ && watch_->own)if(const uint32_t sum=watch_->own->sum();sum!=ownSum_) {
                ownSum_=sum;
                for(std::size_t i=0;i<t.count;++i)if(watch_->isOwn(t.rows[i].watch))t.rows[i].watch=t.rows[i].hit=0;
            }
            for(std::size_t s=0;s<count;++s) {
                const Sighting& h=heard[s];
                std::size_t at=0,fresh=t.capacity;              // `fresh`: the row, if this sighting began it.
                while(at<t.count && std::memcmp(Kind::address(t.rows[at]),Kind::address(h),6))++at;
                if(receipts && receipts[s].id && !std::memcmp(receipts[s].address,Kind::address(h),6)) {
                    const auto& receipt=receipts[s];
                    // Late node/listener metadata can enrich this same observation.
                    if(at<t.count && t.rows[at].id==receipt.id)Kind::write(t.rows[at],h);
                    if(receipt.added)++added;else ++updated;
                    if(receipt.replaced)++swapped;
                    continue;
                }
                if(at==t.count) {
                    if(t.count<t.capacity)++t.count;
                    else {
                        age(t,last,nowMs);                      // The drop rule reads how long each has gone unheard.
                        at=rowToDrop(t,pins_);
                        if(at>=t.count){++refused;continue;}    // Every row is pinned.
                        ++swapped;
                    }
                    t.rows[at]=Row{};Kind::start(t.rows[at]);
                    t.rows[at].id=++next;std::memcpy(Kind::address(t.rows[at]),Kind::address(h),6);
                    first[at]=since[at]=nowMs;++added;fresh=at;
                }
                else ++updated;
                auto& r=t.rows[at];
                Kind::write(r,h);
                r.signal=r.base=h.signal;
                if(r.timesSeen<0xFFFF)++r.timesSeen;
                bool matchedNow=false;
                // A delayed corroborating entry with a hit has already become a high alert.
                // And one that is high already may be on the holder's own list, which goes before it.
                if(watch_ && (!r.watch || !r.hit || watch_->tier(r.watch)==watchWarn || (ownSum_ && !watch_->isOwn(r.watch))))
                    if(const uint16_t which=detail::matchRow<Kind>(*watch_,r,h);watch_->stronger(which,r.watch)) {
                    if(!r.watch)matched_.fetch_add(1,std::memory_order_relaxed);
                    r.watch=which;matchedNow=true;
                    if(watch_->alertAfterMinutes(which))since[at]=nowMs;       // The stay is timed from here, not from the address's first packet.
                    // An alert entry and a warn entry are numbered: the number is what raises a notice.
                    if(watch_->tier(which)!=watchCorroborate) {
                        if(hits_<0xFFFF)++hits_;
                        r.hit=hits_;told(which);
                    }
                    if(marked_)marked_(markedContext_,r,which);
                }
                // An entry for things that matter only if they stay: an alert once it has been known for
                // what it is long enough, on a sighting that itself shows it again. The time is counted from
                // the first sighting that matched, and what the row remembers is not evidence that it is
                // here now: an address listed ten minutes ago for something else is not a tag that stayed,
                // and a tag heard once is not raised by whatever else that address sends later.
                if(watch_ && r.watch && !r.hit)if(const uint8_t after=watch_->alertAfterMinutes(r.watch)) {
                    Row alone{};Kind::start(alone);Kind::write(alone,h);std::memcpy(Kind::address(alone),Kind::address(h),6);
                    if(watch_->alertAfterMinutes(detail::matchRow<Kind>(*watch_,alone,h))) {
                        const bool early=stayed_ && stayed_(stayedContext_,r); // Asked each time, so it can keep count.
                        if(early || (nowMs-since[at])/60000>=after) {
                            if(hits_<0xFFFF)++hits_;
                            r.hit=hits_;alerted_.fetch_add(1,std::memory_order_relaxed);
                            if(marked_)marked_(markedContext_,r,r.watch);
                        }
                    }
                }
                if(watch_ && !matchedNow && againMinutes_ && r.hit && fresh!=at && !watch_->alertAfterMinutes(r.watch)
                        && (nowMs-last[at])/60000>=againMinutes_) {
                    if(hits_<0xFFFF)++hits_;
                    r.hit=hits_;told(r.watch);
                    if(marked_)marked_(markedContext_,r,r.watch);
                }
                if(publishingEarly) {
                    publishingEarly->id=r.id;
                    std::memcpy(publishingEarly->address,Kind::address(h),6);
                    publishingEarly->added=added!=0;publishingEarly->replaced=swapped!=0;
                }
                last[at]=nowMs;
            }
            age(t,last,nowMs);
            for(std::size_t i=0;i<t.count;++i) {
                const uint32_t minutes=(nowMs-first[i])/60000;
                t.rows[i].firstMinutes=static_cast<uint16_t>(minutes>0xFFFF?0xFFFF:minutes);
                t.rows[i].check=static_cast<uint16_t>(t.revision);
            }
        });
        if(publishingEarly)return done;
        if(!done){dropped_.fetch_add(1,std::memory_order_relaxed);return false;}
        PassCounts counts{};
        if(source){counts.heard=source->heard;counts.kept=source->kept;counts.over=source->over;}
        else counts.heard=counts.kept=static_cast<uint32_t>(count);
        counts.updated=static_cast<uint32_t>(updated);counts.added=static_cast<uint32_t>(added);
        counts.refused=static_cast<uint32_t>(refused);counts.replaced=static_cast<uint32_t>(swapped);
        last_=counts;
        saved_.fetch_add(counts.saved(),std::memory_order_relaxed);
        lostToRoom_.fetch_add(counts.dropped(),std::memory_order_relaxed);
        if(!counts.balanced())unbalanced_.fetch_add(1,std::memory_order_relaxed);
        found_.fetch_add(static_cast<uint32_t>(added),std::memory_order_relaxed);
        replaced_.fetch_add(static_cast<uint32_t>(swapped),std::memory_order_relaxed);
        refused_.fetch_add(static_cast<uint32_t>(refused),std::memory_order_relaxed);
        published_.fetch_add(1,std::memory_order_relaxed);
        return true;
    }
public:
    // For whoever watches: entries ever listed, rows that made way for a newcomer, newcomers
    // turned away because every row was pinned, tables published, passes lost for want of a bank.
    uint32_t found() const {return found_.load(std::memory_order_relaxed);}
    uint32_t replaced() const {return replaced_.load(std::memory_order_relaxed);}
    uint32_t refused() const {return refused_.load(std::memory_order_relaxed);}
    uint32_t published() const {return published_.load(std::memory_order_relaxed);}
    uint32_t dropped() const {return dropped_.load(std::memory_order_relaxed);}
    // The last pass published, for the task that calls pass(); and since start, for anyone:
    // sightings that reached a row, sightings that found no room (the pass's buffer or the
    // table), and passes whose two sums did not hold.
    const PassCounts& lastPass() const {return last_;}
    uint32_t saved() const {return saved_.load(std::memory_order_relaxed);}
    uint32_t lostToRoom() const {return lostToRoom_.load(std::memory_order_relaxed);}
    uint32_t unbalanced() const {return unbalanced_.load(std::memory_order_relaxed);}

private:
    using Times=std::array<uint32_t,Kind::capacity>;
    static void age(Table& t,const Times& last,uint32_t nowMs) {
        for(std::size_t i=0;i<t.count;++i) {
            const uint32_t seconds=(nowMs-last[i])/1000;
            t.rows[i].lastSeconds=static_cast<uint16_t>(seconds>0xFFFF?0xFFFF:seconds);
        }
    }
    Store store_;NetworkPins pins_;
    Times firstMs_{},lastMs_{};                  // Beside the rows, slot for slot: when each was first and last heard.
    Times sinceMs_{};                            // When each first matched an entry that waits for a stay.
    uint32_t nextId_=0,ownSum_=0;                // The sum of the holder's own list the rows were last tried against.
    const Watchlist* watch_=nullptr;uint16_t hits_=0,againMinutes_=0;std::atomic<uint32_t> matched_{0},alerted_{0},warned_{0};
    void told(uint16_t which) {(watch_->tier(which)==watchWarn?warned_:alerted_).fetch_add(1,std::memory_order_relaxed);}
    Marked marked_=nullptr;void* markedContext_=nullptr;
    Stayed stayed_=nullptr;void* stayedContext_=nullptr;
    std::atomic<uint32_t> found_{0},replaced_{0},refused_{0},published_{0},dropped_{0};
    PassCounts last_{};std::atomic<uint32_t> saved_{0},lostToRoom_{0},unbalanced_{0};
};

struct NetworkKind {
    using Row=NetworkRow;
    static constexpr std::size_t capacity=networkCapacity;
    struct Sighting {
        uint8_t bssid[6];
        const char* name;                        // Null or empty: the network hides its name.
        uint8_t channel,widthMhz,security;       // security indexes securities.
        int8_t signal;                           // dBm.
        uint8_t flags=0;                         // As NetworkRow; a flag once heard stays.
        uint8_t cipher=0,modes=0;                // As NetworkRow; zero when the source does not say.
        char country[2]={0,0};
    };
    static uint8_t* address(Row& r) {return r.bssid;}
    static const uint8_t* address(const Row& r) {return r.bssid;}
    static const uint8_t* address(const Sighting& s) {return s.bssid;}
    // Keep address precedence at equal levels, but do not mask stronger name/flag evidence.
    static uint16_t match(const Watchlist& list,const Row& r) {
        if(list.own && (list.own->address(r.bssid) || list.own->name(OwnEntry::Wifi,r.name)))return list.ownNumber();
        const uint16_t address=list.match(r.bssid),named=list.matchName(r.name,r.flags);
        return list.stronger(named,address)?named:address;
    }
    static void start(Row&) {}
    static void write(Row& r,const Sighting& h) {
        // A network that hides its name in one frame and gives it in another keeps the name.
        if(h.name && *h.name)std::snprintf(r.name,sizeof r.name,"%s",h.name);
        r.channel=h.channel;r.widthMhz=h.widthMhz;r.security=h.security;r.vendor=vendorUnknown;
        r.flags|=h.flags;
        // What a beacon says of itself is kept once heard: a source that does not say leaves it.
        if(h.cipher)r.cipher=h.cipher;
        if(h.modes)r.modes=h.modes;
        if(h.country[0]){r.country[0]=h.country[0];r.country[1]=h.country[1];}
    }
};
using NetworkTracker=TableTracker<NetworkKind>;
}
