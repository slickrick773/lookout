#pragma once
// RADAR: everything in earshot, at once. Each device heard is kept with its level, smoothed, and its
// name if it gives one; the page (radar_screen.h) puts the loud near the middle. That needs no turning.
//
// Which way a thing is cannot be told standing still with one antenna. So each also gets what FIND gives
// one device (direction.h): its level in each of 24 sectors of the way faced. If the holder does turn
// with a directional antenna on (a panel antenna gave 10 dB front over back, 2026-12-18), a fit
// says which way is loudest and the page moves the mark there. Nothing asks for the turn, and until
// half the circle has been faced no fit is even tried.
//
// Kept for the devices heard of late, the loudest first when room runs out; an address the product
// has pinned (an alert) is not put out for a louder stranger. Nothing is written anywhere.
// Pure: no clock, no radio, no gyro. One task calls it.
#include "direction.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout {
class Radar {
public:
    static constexpr std::size_t most=512;
    static constexpr uint32_t goneMs=120000;              // Unheard this long, a place is free.
    struct Contact {
        uint8_t address[6]{};bool ble=false,used=false,pinned=false;
        bool byMaker=false,makerTried=false;             // Its name is only its maker's; its maker has been asked for.
        int8_t last=0;uint8_t channel=0;                 // Wi-Fi: the channel it was last heard on.
        uint32_t firstMs=0,lastMs=0,readings=0;
        int16_t level16=0;                               // Its level, smoothed: dBm times 16.
        char name[21]{};                                 // As it names itself; empty if it does not.
        Direction way;
        int level() const {return (level16-8)/16;}
        // A place round the dial that is its own and stays its own: 0 to 359, from its address. It says nothing
        // of where the thing is; it keeps the marks apart and still.
        int spot() const {uint32_t h=2166136261u;for(uint8_t b:address)h=(h^b)*16777619u;return static_cast<int>((h^h>>13)%360u);}
    };
    struct Seen {
        const Contact* contact=nullptr;
        bool known=false;int ahead=-1;                   // Degrees clockwise from straight ahead, or -1.
        int within=180,swingDb=0,covered=0;bool round=false;
    };
    void clear() {for(auto& c:contacts_)c=Contact{};turned_.fill(false);began_=false;}
    // The way faced now; call often. It keeps count of how much of the circle has been faced, and
    // lets each contact's mark stay while the holder stands still (see Direction::silence).
    void turned(float degrees,uint32_t ms) {
        turned_[Direction::sectorAt(degrees)]=true;began_=true;facing_=degrees;
        for(auto& c:contacts_)if(c.used)c.way.silence(degrees,ms,false);
    }
    // How much of the circle has been faced since clear(): 0 to 100.
    int circle() const {
        int n=0;for(bool t:turned_)n+=t;
        return n*100/static_cast<int>(Direction::sectors);
    }
    // The parts of the circle faced since clear(), as seen from the way faced now: bit k is the 15 degrees that
    // start k*15 clockwise from straight ahead.
    uint32_t faced() const {
        uint32_t bits=0;const std::size_t now=Direction::sectorAt(facing_);
        for(std::size_t i=0;i<Direction::sectors;++i)if(turned_[i])bits|=1u<<((i+Direction::sectors-now)%Direction::sectors);
        return bits;
    }
    // One reading of one device, and the way the handheld faced when it was heard.
    void heard(const uint8_t address[6],bool ble,int8_t dbm,uint32_t ms,float faced,const char* name=nullptr,uint8_t channel=0) {
        if(dbm>=0 || dbm<-120)return;
        Contact* c=find(address);
        if(!c) {
            c=place(dbm,ms);
            if(!c)return;
            *c=Contact{};std::memcpy(c->address,address,6);c->ble=ble;c->used=true;c->firstMs=ms;c->way.lasting(true);
        }
        c->level16=static_cast<int16_t>(c->readings?c->level16+(dbm*16-c->level16)/4:dbm*16);
        if(name && *name && (!c->name[0] || c->byMaker)){std::snprintf(c->name,sizeof c->name,"%s",name);c->byMaker=false;}
        if(channel)c->channel=channel;
        c->last=dbm;c->lastMs=ms;++c->readings;
        c->way.add(faced,dbm,ms);
    }
    // An alert's address: kept though louder strangers come. Unpinned when no longer asked for.
    void unpinAll() {for(auto& c:contacts_)c.pinned=false;}
    void pin(const uint8_t address[6]) {if(Contact* c=find(address))c->pinned=true;}
    // Every contact heard of late, the pinned first, then the loudest. Returns how many.
    std::size_t solve(uint32_t ms,Seen* out,std::size_t room) {
        std::size_t n=0;
        for(auto& c:contacts_) {
            if(!c.used)continue;
            if(ms-c.lastMs>=goneMs){c=Contact{};continue;}
            if(n==room)continue;
            if(circle()<50){out[n++]={&c};continue;}       // No turn made: nothing to fit, and no time spent trying.
            const auto& r=c.way.solve(ms);
            out[n++]={&c,r.known,r.known?Direction::from(facing_,r.toward):-1,r.within,r.swingDb,r.covered,r.round};
        }
        std::sort(out,out+n,[](const Seen& a,const Seen& b){
            if(a.contact->pinned!=b.contact->pinned)return a.contact->pinned;
            return a.contact->level16>b.contact->level16;});
        return n;
    }
    const Contact* contact(const uint8_t address[6]) const {
        for(const auto& c:contacts_)if(c.used && !std::memcmp(c.address,address,6))return &c;
        return nullptr;
    }
    // Every contact in use, to be read or marked: f(Contact&) returns false to stop.
    template<class F> void each(F f) {for(auto& c:contacts_)if(c.used && !f(c))return;}
    Seen* scratch() {return scratch_.data();}            // Room for solve(), here and not on a task's stack.
    std::size_t index(const Contact* c) const {return static_cast<std::size_t>(c-contacts_.data());}
    std::size_t count() const {std::size_t n=0;for(const auto& c:contacts_)n+=c.used;return n;}
    bool began() const {return began_;}
private:
    Contact* find(const uint8_t address[6]) {
        for(auto& c:contacts_)if(c.used && !std::memcmp(c.address,address,6))return &c;
        return nullptr;
    }
    // A place for a new device: a free one, else one gone quiet, else the weakest that is not pinned
    // and is weaker than the newcomer by 6 dB (so two of a strength do not keep putting each other out).
    Contact* place(int8_t dbm,uint32_t ms) {
        Contact* weakest=nullptr;
        for(auto& c:contacts_) {
            if(!c.used || ms-c.lastMs>=goneMs)return &c;
            if(!c.pinned && (!weakest || c.last<weakest->last))weakest=&c;
        }
        return weakest && weakest->last+6<=dbm?weakest:nullptr;
    }
    std::array<Contact,most> contacts_{};std::array<Seen,most> scratch_{};
    std::array<bool,Direction::sectors> turned_{};
    float facing_=0;bool began_=false;
};
}
