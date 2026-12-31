#pragma once
// What has been told lately, thing by thing, so that the holder's own list (MY LIST, skateboard/core/own_watch.h) changes nothing
// in how Lookout's own alerts are told, and no thing sounds twice. The rule is at LookoutApp::noticeWatched(); this is what it
// has to remember for it. A table's row has one mark, and his list's goes before Lookout's there, so that a row of his no
// longer says what Lookout's list made of it, nor when.
//
// Of each thing, by its radio and its address:
//   Lookout's   the entry its own list would have marked the row by, kept with the row as the table keeps its mark (marked()),
//               and since when, for one that is told only once it has stayed. And the level it has been told at in this row: it is
//               told again when that rises, when the table has it in a new row, and when it comes back after two minutes: when the
//               table would have raised it with no list of his.
//   his         whether it was told as one of his, by which key and number ALERTS has it, and which table heard it last.
//   sounded     the level it last sounded at. One that sounded as his has Lookout's place later without another sound, the first
//               time. From then on it sounds each time Lookout's own list tells it, as with no list.
//
// A device joined to a network (CLIENTS) and one that asks for networks (PROBES) are one thing here. The clients' table is
// tried against no list as it is made, and only his address= lines are held against it, by the pages, once for each new table
// (LookoutApp::noticeClients). Whichever table has a device first tells it, and ALERTS has one line for it, from the later hearing.
//
// Pure: addresses and times in, answers out. One caller, no clock, no allocation; eleven kilobytes, with the pages.
#include "skateboard/core/sightings.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout {
class ToldThings {
public:
    enum Radio : uint8_t {Network,Bluetooth,Client};
    // The longest unheard makes room, of what is his alone before anything of Lookout's own: a camera forgotten while it is heard
    // would be told at every table. One of his that a table has marked loses little by it, since the table says when it is new.
    // CLIENTS says nothing of the kind, so one of those makes room last, and for another of his only when it has been
    // unheard for `quietMs`: with more of them about than there are places, the ones over are not told, and none is told without end.
    static constexpr std::size_t most=skateboard::core::deviceCapacity;
    static constexpr uint32_t quietMs=20000;
    // Two minutes, as the tables' (LOOKOUT_ALERT_AGAIN_MINUTES), less what times read off a table can be out by: at the full
    // two, one that a table has just raised again could be taken here for one that never went.
    static constexpr uint32_t awayMs=2*60000-10000;
    // Twelve days unheard, it is forgotten: kept for longer, its times would be read as those of tomorrow, and it never told again.
    static constexpr uint32_t forgetMs=1u<<30;
    // An ALERTS row's key for one of his first heard as a client: this, and its row's number. No other table's row, no
    // telling of a manager's (told_alerts.h) and nothing from the air has it.
    static constexpr uint32_t keySpace=0xC0000000u;
    static constexpr bool keyed(uint32_t key) {return (key&keySpace)==keySpace;}
    static constexpr Radio radio(uint32_t space) {return space==0x80000000u?Bluetooth:space?Client:Network;}

    struct One {
        uint8_t address[6]{};uint16_t raised=0;            // `raised`: the number of his telling, 0 until there is one.
        uint32_t key=0,row=0,heardAtMs=0,listedAtMs=0;     // `row`, `listedAtMs`: in a table Lookout's own list is tried on. CLIENTS is not one.
        uint32_t sinceMs=0;uint16_t mark=0;                // The entry of Lookout's own list this row is known by, and since when.
        uint8_t radio=0,place=0,sounded=0,channel=0;       // Levels: 1 a MED, 2 a HIGH. The channel it was last heard joined on.
        bool his=false,was=false,joined=false;             // On his list now; ever, while it has been known; heard last as a client.
        bool away=false,later=false,made=false;            // Of the last heard(): it was unheard for two minutes before it; no hearing was later; it was not known.
        bool stayed=false,told=false,lookouts=false;       // Its mark has stayed its time; Lookout's list has told it since it was last away; it is not his alone.
    };

    // Every turn. The sum of his list: with another one, or none, nothing has been told as his. What Lookout told stays told.
    void tick(uint32_t sum,uint32_t nowMs) {
        if(sum!=sum_){sum_=sum;for(std::size_t i=0;i<count_;++i)if(auto& one=known_[i];one.his){one.his=false;one.raised=0;one.sounded=0;}}
        for(std::size_t i=0;i<count_;)if(static_cast<int32_t>(nowMs-known_[i].heardAtMs)>=static_cast<int32_t>(forgetMs))known_[i]=known_[--count_];else ++i;
    }
    const One* find(Radio radio,const uint8_t address[6]) const {
        for(std::size_t i=0;i<count_;++i)if(known_[i].radio==radio && !std::memcmp(known_[i].address,address,6))return &known_[i];
        return nullptr;
    }
    // Any device of his that CLIENTS or PROBES has; and whether a key is one of those.
    bool anyClient() const {for(std::size_t i=0;i<count_;++i)if(known_[i].his && known_[i].radio==Client)return true;return false;}
    bool client(uint32_t key) const {for(std::size_t i=0;i<count_;++i)if(known_[i].his && known_[i].radio==Client && known_[i].key==key)return true;return false;}
    // Heard at `atMs`. Null for one not known, unless it is to be from now on (`make`); and then too when it is his alone and there is
    // no place for it. `lookouts`: Lookout's own list tells it, or may yet.
    One* heard(Radio radio,const uint8_t address[6],uint32_t atMs,bool make,bool lookouts=false) {
        One* one=const_cast<One*>(find(radio,address));
        if(!one) {
            if(!make || !(one=count_<most?&known_[count_++]:room(lookouts,atMs)))return nullptr;
            *one=One{};std::memcpy(one->address,address,6);one->radio=radio;one->heardAtMs=one->listedAtMs=atMs;one->later=one->made=true;one->lookouts=lookouts;
            return one;
        }
        one->away=unheard(one->heardAtMs,atMs);one->later=static_cast<int32_t>(atMs-one->heardAtMs)>0;one->made=false;one->lookouts|=lookouts;
        if(one->away){one->sounded=0;one->told=false;}
        if(one->later)one->heardAtMs=atMs;
        return one;
    }
    // The entry of Lookout's own list (`plain`: with no other in it) that the table would have this row marked by, by the table's own
    // rule (table_tracker.h): the strongest it has shown, for as long as the row lives; one told at once as a HIGH, or one that
    // has stayed, stands. `tried`: what the row is by that list now. `raised`: the table itself has raised it by that list. `clocked`: its
    // stay is timed here, since the row is his in the table; `along()` is asked first, as the table asks onStaying(). It must
    // show the sign again to have stayed; what the row keeps of an older broadcast counts here, which the table can tell apart.
    template<class Along> static void marked(One& one,const skateboard::core::Watchlist& plain,uint32_t row,uint32_t atMs,uint16_t tried,bool raised,bool clocked,Along along) {
        using namespace skateboard::core;
        if(one.row!=row){one.row=row;one.mark=0;one.stayed=false;one.place=0;}
        const uint8_t tier=plain.tier(one.mark);
        if((!one.mark || (tier==watchCorroborate && !one.stayed) || tier==watchWarn) && plain.stronger(tried,one.mark)){one.mark=tried;one.sinceMs=atMs;}
        const uint8_t after=plain.alertAfterMinutes(one.mark);
        // A second less, by what times read off a table can be out by: at the full time it waited for the pass after.
        if(after && !one.stayed)one.stayed=raised || (clocked && plain.alertAfterMinutes(tried) && (along() || static_cast<int32_t>(atMs-one.sinceMs)>=int32_t(after)*60000-1000));
    }
    // What that makes of it: 2 a HIGH, 1 a MED, 0 nothing that is told.
    static uint8_t level(const One& one,const skateboard::core::Watchlist& plain) {
        const uint8_t tier=plain.tier(one.mark);
        return !one.mark?0:tier==skateboard::core::watchWarn?1:tier==skateboard::core::watchAlert || one.stayed?2:0;
    }
    // Whether Lookout's own list, were there no other, would raise its row now. `fresh`: the table has just raised it, by
    // whichever list. `level`: what Lookout's makes of it, 0 for nothing. `stays`: an entry that tells once it has stayed, which
    // the table raises once for each row, however long it is away. One forgotten here while it was heard has been told.
    static bool raised(One& one,uint32_t atMs,bool fresh,uint8_t level,bool stays) {
        if(one.made && !fresh){one.place=level;one.told=level;}
        if(fresh && !stays && unheard(one.listedAtMs,atMs))one.place=0;
        if(static_cast<int32_t>(atMs-one.listedAtMs)>0)one.listedAtMs=atMs;
        if(level<=one.place)return false;
        one.place=level;return true;
    }
    // Whether it sounds as Lookout's own list tells it: not where it has just sounded as his. And that it has been told, at that level.
    static bool sounds(One& one,uint8_t level) {
        const bool loud=one.sounded<2 || one.told;
        one.told=true;if(level>one.sounded)one.sounded=level;
        return loud;
    }
    // A number for a telling of a client, away from those of the other tables.
    uint16_t number() {return raised_=raised_<numbers || raised_==0xFFFF?numbers:static_cast<uint16_t>(raised_+1);}
private:
    static constexpr uint16_t numbers=0x8000;
    // Whose place is given to another, or null. One of Lookout's own holds its place against his for as long as it would be the
    // same telling: two minutes unheard, it is told as new in any case. Held for longer, the tags met on a day out took every
    // place, and nothing joined to a network was told of his list again.
    One* room(bool lookouts,uint32_t atMs) {
        One* his=nullptr;One* any=&known_[0];
        const auto longer=[](const One& a,const One& b){return static_cast<int32_t>(a.heardAtMs-b.heardAtMs)<0;};
        for(auto& o:known_) {
            if(longer(o,*any))any=&o;
            if(o.lookouts && (lookouts || !unheard(o.heardAtMs,atMs)))continue;
            const bool client=o.radio==Client;
            if(!his || (client!=(his->radio==Client)?!client:longer(o,*his)))his=&o;
        }
        if(lookouts)return his?his:any;
        return his && (his->radio!=Client || static_cast<int32_t>(atMs-his->heardAtMs)>=static_cast<int32_t>(quietMs))?his:nullptr;
    }
    static bool unheard(uint32_t since,uint32_t atMs) {return static_cast<int32_t>(atMs-since)>=static_cast<int32_t>(awayMs);}
    std::array<One,most> known_{};std::size_t count_=0;uint32_t sum_=0;uint16_t raised_=0;
};
}
