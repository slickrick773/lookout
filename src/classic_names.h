#pragma once
// Which Bluetooth Classic devices a node asks for their name, and the names it has been given. Plain C++, so the desk
// can run it; the radio's part is firmware/s31_zero_node.
//
// By the owner's ruling (2026-12-28) every device that answers an inquiry without its whole name is asked, whatever it
// says it is: a module of Bluetooth 2.0 cannot put its name in its answer. Asking is a short contact with that one
// device. Each is asked until it has said its name, three times at the most, and left alone after that until it has
// gone unheard for ten minutes. A name given is put on that device's later answers.
#include "skateboard/core/classic_heard.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout {
class ClassicNames {
public:
    using Heard=skateboard::core::ClassicHeard;
    static constexpr std::size_t room=128;
    static constexpr uint8_t triesMost=3;
    static constexpr uint32_t forgetMs=600000;
    struct Entry {uint8_t address[6]{};uint32_t heardAt=0;char name[skateboard::core::bleNameMost+1]{};uint8_t tries=0;bool used=false,cut=false,here=false;};
    // `entries` holds `room` of them, and is this object's from here on.
    void begin(Entry* entries) {entries_=entries;for(std::size_t i=0;i<room;++i)entries_[i]=Entry{};}
    // A device answered. If its answer lacks its whole name and that is known from an asking, it is put in.
    void answered(Heard& d,uint32_t nowMs) {
        Entry* e=find(d.address);
        if(e && uint32_t(nowMs-e->heardAt)>=forgetMs){*e=Entry{};e=nullptr;}
        if(!e){e=place(nowMs);*e=Entry{};e->used=true;std::memcpy(e->address,d.address,6);}
        e->heardAt=nowMs;e->here=!whole(d);
        if(e->here && e->name[0]){std::memcpy(d.name,e->name,sizeof d.name);d.shortenedName=e->cut;e->here=false;}
    }
    // The next to ask of those that answered since the last clear(): the fewest askings first. False: none.
    bool next(uint8_t out[6]) {
        Entry* best=nullptr;
        for(std::size_t i=0;i<room;++i){Entry& e=entries_[i];if(e.used && e.here && e.tries<triesMost && (!best || e.tries<best->tries))best=&e;}
        if(!best)return false;
        ++best->tries;best->here=false;std::memcpy(out,best->address,6);return true;
    }
    // It said its name.
    void said(const uint8_t address[6],const char* name,std::size_t length) {
        Entry* e=find(address);if(!e)return;
        Heard d;d.named(name,length,false);
        if(d.name[0]){std::memcpy(e->name,d.name,sizeof e->name);e->cut=d.shortenedName;}
    }
    // The name a device gave when asked, or null.
    const Entry* known(const uint8_t address[6]) {const Entry* e=find(address);return e && e->name[0]?e:nullptr;}
    // Before an inquiry: who is there is found out afresh.
    void clear() {for(std::size_t i=0;i<room;++i)entries_[i].here=false;}
private:
    static bool whole(const Heard& d) {return d.name[0] && !d.shortenedName;}
    Entry* find(const uint8_t address[6]) {for(std::size_t i=0;i<room;++i)if(entries_[i].used && !std::memcmp(entries_[i].address,address,6))return &entries_[i];return nullptr;}
    Entry* place(uint32_t nowMs) {
        Entry* oldest=&entries_[0];
        for(std::size_t i=0;i<room;++i){Entry& e=entries_[i];if(!e.used)return &e;if(uint32_t(nowMs-e.heardAt)>uint32_t(nowMs-oldest->heardAt))oldest=&e;}
        return oldest;
    }
    Entry* entries_=nullptr;
};
}
