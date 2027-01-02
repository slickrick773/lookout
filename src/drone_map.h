#pragma once
// The drones near by, for DRIVE's map (manager_map.h): where each says it is, and where its pilot stands or it took off.
// From what they said of themselves (drone_facts.h), kept in memory alone and written nowhere.
//
// A place is drawn as now for `freshMs`, then hollow, as the last one heard, and is gone after `keptMs`. One drone heard by Wi-Fi
// and by Bluetooth has two addresses and one serial number: it is drawn once, where it was heard last.
#include "drone_facts.h"
#include "manager_map.h"
namespace lookout {
class DroneMap {
public:
    static constexpr uint32_t freshMs=15000,keptMs=60000,everyMs=1000;
    using Flyer=manager::MapTrail::Flyer;
    static constexpr std::size_t most=manager::MapTrail::mostFlyers;
    // True when what is to be drawn is another than before. Null: no drones are wanted.
    bool step(const DroneFacts* facts,uint32_t now) {
        if(!facts){const bool had=count_;count_=0;asked_=false;return had;}
        if(asked_ && now-askedAt_<everyMs)return false;
        std::array<Flyer,most> next{};std::array<char[21],most> ids{};std::array<uint32_t,most> places{},pilots{};std::size_t n=0;
        if(!facts->each(now,[&](const skateboard::core::RemoteId& d,uint32_t placeAge,uint32_t pilotAge) {
            if(!d.placed())placeAge=UINT32_MAX;
            if(!d.pilotPlaced())pilotAge=UINT32_MAX;
            if(std::min(placeAge,pilotAge)>=keptMs)return;
            std::size_t i=0;
            while(i<n && !(d.id[0] && !std::strcmp(ids[i],d.id)))++i;
            if(i==n){if(n==most)return;places[i]=pilots[i]=UINT32_MAX;std::memcpy(ids[i],d.id,sizeof d.id);++n;}
            Flyer& f=next[i];
            if(placeAge<keptMs && placeAge<places[i]){places[i]=placeAge;f.placed=true;f.at=share(d.latitude,d.longitude);}
            if(pilotAge<pilots[i]){pilots[i]=pilotAge;f.piloted=true;f.pilot=share(d.pilotLatitude,d.pilotLongitude);f.stands=d.pilotPlace==1?Flyer::Pilot:d.pilotPlace==2?Flyer::Fixed:Flyer::TookOff;}
            f.quiet=(f.placed?places[i]:pilots[i])>=freshMs;
        }))return false;                                       // A radio is writing: asked again at the next turn.
        asked_=true;askedAt_=now;
        bool same=n==count_;
        for(std::size_t i=0;same && i<n;++i)same=next[i]==flyers_[i];
        if(same)return false;
        flyers_=next;count_=n;
        return true;
    }
    const Flyer* flyers() const {return flyers_.data();}
    std::size_t count() const {return count_;}
private:
    static manager::squares::Share share(int32_t north,int32_t east) {return manager::squares::share(north*1e-7,east*1e-7);}
    std::array<Flyer,most> flyers_{};std::size_t count_=0;uint32_t askedAt_=0;bool asked_=false;
};
}
