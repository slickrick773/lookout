#pragma once
// What each drone near by has said of itself, for its alert's page: from the broadcasts as this board's own
// radios heard them (the kit's core/remote_id.h reads them), or as one of its nodes did and handed them on (takeDrone,
// below; the node's side is src/drone_relay.h, from node build 31 on, 3112 on a Zero). The 4.3" board and a handheld that is
// its node hand each other theirs (src/drone_sayer.h). Whichever came last is what is
// shown, and the page says nothing of how old it is. But a place from another board was heard some seconds before it
// came, so it does not take the place of what may be newer, by the rule in src/drone_age.h: the drone would jump back to
// where it had been. So with each place goes whose word it is, and of two nodes which.
//
// Where its pilot stands is in here. It is shown as a distance and a direction, kept in memory until other
// drones take its place, and written nowhere.
//
// The radios' tasks add and the screen's task reads. Neither waits for the other: a broadcast that comes
// while a read is under way is dropped, and the drone says it again within seconds.
#include "drone_age.h"
#include "gpx_track.h"
#include "skateboard/core/node_link.h"
#include "skateboard/core/remote_id.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout {
class DroneFacts {
public:
    static constexpr std::size_t most=8;
    // When it came, and from whom: this board's own radios, unless another board handed it over. (Without a time: tests alone.)
    void heard(const uint8_t address[6],const uint8_t* messages,std::size_t size,uint32_t now=0,const DroneWho& who=DroneWho()) {
        if(busy_.test_and_set(std::memory_order_acquire)){missed_.fetch_add(1,std::memory_order_relaxed);return;}
        Drone* d=nullptr;
        for(auto& one:drones_)if(one.turn && !std::memcmp(one.address,address,6))d=&one;
        Drone fresh=d?*d:Drone{};bool any=false;
        DroneRelay::each(messages,size,[&](const uint8_t* m) {
            const std::size_t kind=DroneRelay::kindOf(m);
            if(kind==kinds)return;
            Last& last=fresh.last[kind];
            if(DroneRelay::moves(kind) && last.any && !DroneAge::takes(who,last.who,now-last.at))return;
            if(!fresh.said.read(m,DroneRelay::messageSize))return;
            any=true;last=Last{true,who,now};
        });
        if(any) {
            if(!d){d=&drones_[0];for(auto& one:drones_)if(one.turn<d->turn)d=&one;std::memcpy(fresh.address,address,6);}   // The longest unheard gives way.
            fresh.turn=++turn_;*d=fresh;
        }
        busy_.clear(std::memory_order_release);
    }
    bool of(const uint8_t address[6],skateboard::core::RemoteId& out) const {
        if(busy_.test_and_set(std::memory_order_acquire))return false;
        bool found=false;
        for(const auto& one:drones_)if(one.turn && !std::memcmp(one.address,address,6)){out=one.said;found=true;}
        busy_.clear(std::memory_order_release);
        return found;
    }
    // Each drone there is, for a map: `to(said,placeAge,pilotAge)`, how many milliseconds ago its place and its pilot's were heard, as
    // near as is known, or UINT32_MAX for one that never came. False, and nothing given, while a radio's task is writing.
    template<class To> bool each(uint32_t now,To to) const {
        if(busy_.test_and_set(std::memory_order_acquire))return false;
        const auto age=[now](const Last& l) {if(!l.any)return UINT32_MAX;const uint32_t since=now-l.at;return (since+1000<1000?0:since)+DroneAge::of(l.who.from);};
        for(const auto& one:drones_)if(one.turn)to(one.said,age(one.last[1]),age(one.last[2]));
        busy_.clear(std::memory_order_release);
        return true;
    }
    uint32_t count() const {return turn_;}                              // Broadcasts read since the start.
    uint32_t missed() const {return missed_.load(std::memory_order_relaxed);}
private:
    static constexpr std::size_t kinds=DroneRelay::kinds;
    struct Last {bool any=false;DroneWho who;uint32_t at=0;};                      // Whose word is kept, and when it came.
    struct Drone {uint8_t address[6]{};uint32_t turn=0;skateboard::core::RemoteId said;std::array<Last,kinds> last{};};
    std::array<Drone,most> drones_{};std::atomic<uint32_t> turn_{0},missed_{0};
    mutable std::atomic_flag busy_=ATOMIC_FLAG_INIT;
};
// What a drone said, in a frame from a board that heard it. It is for the drone's page and no more: it raises no alert.
// False for a frame that is not one, or not whole. Whose frames are taken is the caller's to say; which board it was is in the frame.
inline bool takeDrone(DroneFacts& facts,const uint8_t* frame,std::size_t length,uint32_t now,DroneFrom from) {
    skateboard::core::nodelink::DroneSaid said;
    if(!skateboard::core::nodelink::readDrone(frame,length,said))return false;
    facts.heard(said.address,said.pack,said.size,now,DroneWho(from,frame+5));
    return true;
}
// "0.4 MI NE" from here to there, or "250 FT NE" when nearer than a tenth of a mile. Along the globe, so that it is
// right across an ocean too: the distance over the surface and the way to set out.
inline const char* awayWords(char* out,std::size_t room,double latitude,double longitude,int32_t north,int32_t east) {
    static constexpr const char* ways[]={"N","NE","E","SE","S","SW","W","NW"};
    constexpr double rad=3.14159265358979/180;
    const double from=latitude*rad,to=north*1e-7*rad,across=(east*1e-7-longitude)*rad;
    const double half=std::sin((to-from)/2)*std::sin((to-from)/2)+std::cos(from)*std::cos(to)*std::sin(across/2)*std::sin(across/2);
    const double metres=2*6371008.8*std::asin(std::min(1.0,std::sqrt(half)));
    const double turn=std::atan2(std::sin(across)*std::cos(to),std::cos(from)*std::sin(to)-std::sin(from)*std::cos(to)*std::cos(across))/rad;
    const char* way=ways[static_cast<int>(std::floor((turn+360+22.5)/45))%8];
    if(metres<160)std::snprintf(out,room,"%d FT %s",static_cast<int>(std::lround(metres*3.28084/10)*10),way);
    else std::snprintf(out,room,"%.1f MI %s",metres/1609.344,way);
    return out;
}
inline const char* droneState(uint8_t status) {return status==1?"ON THE GROUND":status==2?"IN THE AIR":status==3?"EMERGENCY":status==4?"ID FAULT":"NOT SAID";}
}
