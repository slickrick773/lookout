#pragma once
// SAMSARA and MOTIVE, which many trucks on any highway carry, told a pack at a time and not a truck at a time, each
// label in packs of its own: a MOTIVE is never counted on a SAMSARA line, nor kept quiet by one. The first one
// alerts as any HIGH does and begins a pack; those that come in the ten minutes after it are counted on its line,
// SAMSARA x14, and say nothing. The next one after that alerts again and begins a pack of its own, on its own line.
// A truck heard all the while is not a next one: it stays in the pack it came with. Heard again ten minutes after
// it was first heard, it has stayed, and is told by itself, once. Unheard for an hour it is forgotten, and when it
// comes again it is a new one. Its times are kept here and not taken from the board's tables, which let a row go
// on a busy road: its ten minutes began anew with it, and one that rode along was never told.
//
// The rule, for these labels and no other: police gear and every other camera are told one
// by one as before. The card's log, the counts of a drive and the marked rows are made by the detector and know
// nothing of this.
//
// Pure: addresses and times in, what to do about them out. No clock, no radio, no allocation. One caller.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#ifndef LOOKOUT_TRACKER_MINUTES
#define LOOKOUT_TRACKER_MINUTES 10                     // As in ble_watchlist.h: a truck stays when a tracker does.
#endif
namespace lookout::trucks {
inline constexpr const char* labels[]={"SAMSARA","MOTIVE"};   // The one place that says what is grouped. At most 16.
inline constexpr std::size_t makers=sizeof labels/sizeof labels[0];
inline constexpr uint32_t packMs=10*60000;             // From its first alert: who comes later begins another.
inline constexpr uint32_t quietMs=60*60000;            // One that stayed, unheard for this long: its stay is over.
inline constexpr uint32_t awayMs=2*60000;              // Unheard for so long it has been away, as the detector has it;
inline constexpr uint32_t roundMs=10000;               // less this by a table's times, which are in seconds.
inline constexpr uint8_t stayMinutes=LOOKOUT_TRACKER_MINUTES;
inline constexpr uint32_t stayMs=uint32_t(stayMinutes)*60000;
inline bool grouped(const char* label) {
    for(const char* one:labels)if(label && !std::strcmp(label,one))return true;
    return false;
}
// Which of them, for the calls below; the first for a label that is not grouped, which nobody asks about.
inline uint8_t maker(const char* label) {
    for(std::size_t i=0;i<makers;++i)if(label && !std::strcmp(label,labels[i]))return static_cast<uint8_t>(i);
    return 0;
}

class TruckGroup {
public:
    enum class News : uint8_t {None,First,Joined,Stay};
    // Packs with a line each, the latest of all makers; those before them share one for each maker, Older and up. A
    // line's number is its pack's for as long as it has one.
    static constexpr uint8_t shown=6,Older=shown+1,lines=Older+makers;       // 0: no line of these.
    // Addresses known at once. With more, the longest unheard is forgotten and would be counted again.
    static constexpr std::size_t most=256;
    // A manager's two tellings are timed here as they arrive, some seconds apart from when it heard.
    static constexpr uint32_t slackMs=30000;

    // Every turn of the board's loop, so that ten minutes are seen to pass whatever the clock reads.
    void tick(uint32_t nowMs) {for(auto& o:latest_)if(o.open && !after(o.openedMs,nowMs) && uint32_t(nowMs-o.openedMs)>=packMs)o.open=false;}

    // A row of this board's own table, at every new table, whichever radio's. `fresh`: the detector has just raised
    // it. First, until told() says a first was: the caller may have had a worse one to tell.
    News heard(const uint8_t address[6],uint32_t atMs,bool fresh,uint8_t maker=0) {
        Member* m=find(address);const Latest& o=latest_[maker];
        // Left in the table from before, and new to nobody.
        if(!m && !fresh && (!o.open || used_==most || after(o.openedMs,atMs)))return News::None;
        // Raised once more, but never away: another of the board's radios, or a manager, had it all the while.
        return came(m,address,atMs,fresh && (!m || away(*m,atMs)>=awayMs-roundMs),fresh,stayMs,maker);
    }
    // Whether that one has now stayed and it has not been said: heard again so long after it was first. It goes on
    // being so until stays() is called, so one that had to wait its turn is not lost.
    bool due(const uint8_t address[6]) const {const Member* m=find(address);return m && !m->stayed && stood(*m,m->lastMs)>=stayMs;}
    void stays(const uint8_t address[6]) {
        Member* m=find(address);
        if(!m || m->stayed)return;
        m->stayed=1;m->number=++stays_;less(*m);                            // It has a line of its own now.
    }
    // Its notice. Several may stay at once, so each waits here until the bar is free: say() asks for one, next() is
    // one still waiting, null when none is, and said() is done with it. hush(): TELL ME keeps this stay quiet, and it
    // is not said later.
    void hush(const uint8_t address[6]) {if(Member* m=find(address))m->hushed=1;}
    void say(const uint8_t address[6]) {Member* m=find(address);if(m && m->stayed && !m->hushed)m->waits=waiting_=1;}
    const uint8_t* next() {
        if(waiting_)for(std::size_t i=0;i<used_;++i)if(members_[i].waits)return members_[i].address;
        waiting_=0;return nullptr;
    }
    void said(const uint8_t address[6]) {if(Member* m=find(address))m->waits=0;}
    void hushAll() {if(waiting_){for(auto& m:members_)m.waits=0;waiting_=0;}}
    // One a manager told. It tells an address again when that one was away, and when it has stayed, and the frame does
    // not say which: that is by this board's own times.
    News relayed(const uint8_t address[6],uint32_t toldMs,uint8_t maker=0) {
        Member* m=find(address);
        const News news=came(m,address,toldMs,!m || away(*m,toldMs)>=awayMs,true,stayMs-slackMs,maker);
        m=find(address);
        if(m->stayed || stood(*m,toldMs)<stayMs-slackMs)return news;
        stays(address);return News::Stay;
    }
    // A first was said aloud, or TELL ME kept it quiet: it is not said later. Its line is new with it: one listed
    // unsaid beside something else may have been acknowledged with that, and this would be told of a line already grey.
    void told(uint8_t maker=0) {latest_[maker].told=true;see(now(maker),false);}
    // The holder's own is in no pack. With nobody else in it there is none, and the next truck is a first.
    void leave(const uint8_t address[6]) {
        Member* m=find(address);
        if(!m)return;
        if(!m->stayed)less(*m);
        const uint8_t maker=m->maker;auto& o=latest_[maker];
        *m=members_[--used_];++changes_;
        bool any=count(slot(o.pack,maker))!=0;
        for(std::size_t i=0;i<used_ && !any;++i)any=members_[i].pack==o.pack;
        if(!any)o.open=false;
    }

    bool open(uint8_t maker=0) const {return latest_[maker].open;}
    // Which line a row is on: its pack's. One not known here was listed before it was counted, or was forgotten.
    uint8_t line(const uint8_t address[6],uint32_t atMs,uint8_t maker=0) const {
        if(const Member* m=find(address);m && m->maker==maker)return slot(m->pack,maker);
        const Latest& o=latest_[maker];
        return o.open && !after(o.openedMs,atMs)?slot(o.pack,maker):older(maker);
    }
    uint8_t now(uint8_t maker=0) const {return slot(latest_[maker].pack,maker);}   // The latest pack's.
    uint8_t lineOf(const uint8_t address[6]) const {const Member* m=find(address);return m && !m->stayed?slot(m->pack,m->maker):0;}   // The line an address is counted on: 0, on none.
    // Addresses that came with a line's pack and in no later one, less those with a line of their own.
    uint32_t count(uint8_t l) const {return l && l<lines?packs_[l-1].count:0;}
    bool stayed(const uint8_t address[6]) const {const Member* m=find(address);return m && m->stayed;}
    uint8_t stayNumber(const uint8_t address[6]) const {const Member* m=find(address);return m?m->number:0;}
    // Acknowledged is the pack's, not a truck's: who joins later does not undo it. A new pack is new.
    bool seen(uint8_t l) const {return l && l<lines && packs_[l-1].seen;}
    void see(uint8_t l,bool on) {if(l && l<lines)packs_[l-1].seen=on;}
    // The pack a line is for, by its number out of all there have been; 0 for an older ones' line.
    uint32_t pack(uint8_t l) const {return l && l<Older && opens_?opens_-(opens_+shown-l+1)%shown:0;}
    uint32_t opens() const {return opens_;}            // Packs begun.
    uint32_t changes() const {return changes_;}        // Another number: a truck has come, gone, or changed its line.
private:
    // `number`: its stay's, out of all there have been, so that an acknowledgement of an earlier one never answers
    // for this. `waits`, `hushed`: say(). `firstMs`: when it was first heard, or told. `pack`: the one it came with,
    // or came back in after being away. `maker`: whose packs it goes into.
    struct Member {
        Member():address{},stayed(0),waits(0),hushed(0),maker(0),number(0),lastMs(0),firstMs(0),pack(0) {}
        uint8_t address[6],stayed:1,waits:1,hushed:1,maker:4,number;uint32_t lastMs,firstMs,pack;
    };
    static_assert(sizeof(Member)==20 && makers<=16);
    struct Pack {uint32_t count=0;bool seen=false;uint8_t maker=0;};
    struct Latest {uint32_t pack=0,openedMs=0;bool open=false,told=false;};  // A maker's own: its last pack, and whether that still takes in.
    static bool after(uint32_t a,uint32_t b) {return int32_t(a-b)>0;}
    static uint32_t away(const Member& m,uint32_t atMs) {return after(atMs,m.lastMs)?atMs-m.lastMs:0;}
    static uint32_t stood(const Member& m,uint32_t atMs) {return after(atMs,m.firstMs)?atMs-m.firstMs:0;}
    static void touch(Member& m,uint32_t atMs) {if(after(atMs,m.lastMs))m.lastMs=atMs;}
    const Member* find(const uint8_t address[6]) const {
        for(std::size_t i=0;i<used_;++i)if(!std::memcmp(members_[i].address,address,6))return &members_[i];
        return nullptr;
    }
    Member* find(const uint8_t address[6]) {return const_cast<Member*>(static_cast<const TruckGroup*>(this)->find(address));}
    static constexpr uint8_t older(uint8_t maker) {return static_cast<uint8_t>(Older+maker);}
    uint8_t slot(uint32_t pack,uint8_t maker) const {return pack && opens_-pack<shown?static_cast<uint8_t>(pack%shown+1):older(maker);}
    void less(const Member& m) {auto& c=packs_[slot(m.pack,m.maker)-1].count;if(c)--c;++changes_;}
    void more(const Member& m) {++packs_[slot(m.pack,m.maker)-1].count;++changes_;}
    // One heard, or told: into the latest pack if it `comes`, and otherwise where it was. One that has stayed goes on
    // staying, and one about to be told so (`stay`) begins no pack and joins none.
    News came(Member* m,const uint8_t address[6],uint32_t atMs,bool comes,bool fresh,uint32_t stay,uint8_t maker) {
        if(m && away(*m,atMs)>=quietMs) {              // As if never heard before.
            if(m->stayed){m->stayed=0;more(*m);}
            m->waits=m->hushed=0;m->firstMs=atMs;
        }
        if(m && (m->stayed || stood(*m,atMs)>=stay)){touch(*m,atMs);return News::None;}
        bool added=false;
        if(!m || comes)m=join(comes?begin(m,address,atMs,maker):m,address,atMs,added,maker);
        touch(*m,atMs);
        Latest& o=latest_[maker];
        if(o.open && fresh && !o.told && m->pack==o.pack){if(after(atMs,o.openedMs))o.openedMs=atMs;return News::First;}   // The ten minutes run from the first that is told.
        return added?News::Joined:News::None;
    }
    // Into the latest pack, from the one it was in before it was away. A row left from no pack joins the one there is.
    Member* join(Member* m,const uint8_t address[6],uint32_t atMs,bool& added,uint8_t maker) {
        const uint32_t pack=latest_[maker].pack;
        if(m && m->pack==pack)return m;
        if(m)less(*m);
        else {
            if(used_<most)m=&members_[used_++];
            else {
                // One that stays keeps its place, but not for good: after an hour unheard it is as the others are.
                const auto stays=[&](const Member& o){return o.stayed && away(o,atMs)<quietMs;};
                m=&members_[0];
                for(auto& o:members_)if(stays(o)!=stays(*m)?!stays(o):after(m->lastMs,o.lastMs))m=&o;
            }
            *m=Member{};std::memcpy(m->address,address,6);m->lastMs=m->firstMs=atMs;
        }
        m->maker=maker&15;m->pack=pack;more(*m);added=true;return m;
    }
    // A pack for it to come into, if there is none; and where it itself is after that, since members move.
    Member* begin(Member* m,const uint8_t address[6],uint32_t atMs,uint8_t maker) {
        Latest& o=latest_[maker];
        if(o.open)return m;
        if(m)touch(*m,atMs);
        // What was heard an hour ago and has no line is let go, and after twelve days one that stayed, whose row may
        // still be listed: kept for longer its times would be read as those of tomorrow, and it never told again.
        for(std::size_t i=0;i<used_;)if((members_[i].stayed || slot(members_[i].pack,members_[i].maker)>=Older) && away(members_[i],atMs)>=(members_[i].stayed?1u<<30:quietMs))members_[i]=members_[--used_];else ++i;
        Pack& mine=packs_[(opens_+1)%shown];Pack& before=packs_[older(mine.maker)-1];
        if(mine.count){before.seen=(!before.count || before.seen) && mine.seen;before.count+=mine.count;}
        mine=Pack{};mine.maker=maker;++opens_;++changes_;o.pack=opens_;o.openedMs=atMs;o.open=true;o.told=false;
        return m?find(address):nullptr;
    }
    std::array<Member,most> members_{};std::size_t used_=0;
    std::array<Pack,lines-1> packs_{};std::array<Latest,makers> latest_{};
    uint32_t opens_=0,changes_=0;
    uint8_t stays_=0,waiting_=0;
};
}
