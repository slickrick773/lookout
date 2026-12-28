#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace lookout {
// Which channels the radio nodes are asked to cover, and how often each.
//
// Measured on two rides (2026-12-04 and 12-05, counts only). On the first the twelve channels
// from 100 to 144 were a third of a plain sweep and gave 714 of 9,845 networks, while 6, 11,
// 36 to 48 and 149 to 161 gave most of the rest. On the second a visit to one of those ten
// returned 2 to 9 networks, a visit to 2 to 5 or 7 to 10 about one, and 12 and 13 none.
//
// So a round is three sweeps, and `often` says how many visits a round each channel gets: the
// busy ten six (twice a sweep), 2 to 5 and 7 to 10 two, 12, 13 and 100 to 144 one, the rest
// three. No channel is left out. The meeting channel is not here: a node scans it at every
// visit to the handheld.
//
// The round is dealt to the live nodes one entry each in turn (see `skipped`). A node
// alone cannot be sent a whole round (an Assign holds 64 channels), so it gets the plain list.
//
// A node whose radio has no 5 GHz takes no part in that deal. Such nodes share the round's
// 2.4 GHz visits among themselves (`shareLow`), and the others share the whole round as if
// those were not there, so no visit to a 5 GHz channel rests on a radio that cannot make it.
struct NodeRotation {
    static constexpr uint8_t plain[]={2,3,4,5,6,7,8,9,10,11,12,13,36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,144,
                                      149,153,157,161,165};
    struct Often { uint8_t channel,times; };   // Visits a round: 6, 3, 2 or 1.
    static constexpr Often often[]={{2,2},{3,2},{4,2},{5,2},{6,6},{7,2},{8,2},{9,2},{10,2},{11,6},{12,1},{13,1},
                                    {36,6},{40,6},{44,6},{48,6},{52,3},{56,3},{60,3},{64,3},
                                    {100,1},{104,1},{108,1},{112,1},{116,1},{120,1},{124,1},{128,1},{132,1},{136,1},{140,1},{144,1},
                                    {149,6},{153,6},{157,6},{161,6},{165,3}};
    static constexpr uint8_t again[]={6,36,149,11,40,153,44,157,48,161};   // The busy ten, a second time each sweep.
    static constexpr std::size_t sweeps=3;
    static constexpr std::size_t counted() {
        std::size_t n=0;
        for(const Often& o:often)n+=o.times;
        return n;
    }
    static constexpr std::size_t roundLength=105,sweepLength=roundLength/sweeps;
    static_assert(roundLength%sweeps==0,"three sweeps of one length");
    // The round, written out: each sweep goes up the channels, then the busy ten again. A
    // channel with two visits misses one sweep and a channel with one is in one sweep, and
    // both kinds are spread so the three sweeps come out the same length.
    static constexpr std::array<uint8_t,roundLength> dealt() {
        std::array<uint8_t,roundLength> round{};std::size_t n=0;
        for(std::size_t sweep=0;sweep<sweeps;++sweep) {
            std::size_t twice=0,once=0;
            for(const Often& o:often) {
                bool in=true;
                if(o.times==2)in=twice++%sweeps!=sweep;
                else if(o.times==1)in=once++%sweeps==sweep;
                if(in && n<roundLength)round[n++]=o.channel;
            }
            for(const uint8_t c:again)if(n<roundLength)round[n++]=c;
        }
        return round;
    }
    // The entry at `index` of the round.
    static uint8_t at(std::size_t index) {
        static constexpr std::array<uint8_t,roundLength> round=dealt();
        return round[index%roundLength];
    }
    // How many places the deal skips at each new sweep. A sweep that is a whole number of turns
    // round the nodes (seven nodes, 35 entries) would hand a node the same channels every sweep,
    // and one node would hold all six visits to a busy channel. Skipping on keeps the three
    // sweeps' copies of a channel on three different nodes whenever there are three.
    static constexpr std::size_t skipped(std::size_t total) {
        for(std::size_t skip=0;skip<sweeps;++skip) {
            const std::size_t moved=(sweepLength+skip)%total;
            if(moved && 2*moved%total)return skip;
        }
        return 0;
    }
    // The channels for the node at `place` among `total` live ones, in the order to visit them.
    // Returns how many were written; nothing for no nodes or a place that is not one of them.
    static std::size_t share(std::size_t place,std::size_t total,uint8_t* out,std::size_t room) {
        if(!total || place>=total)return 0;
        std::size_t n=0;
        if(sweeps*((sweepLength+total-1)/total)<=room) {
            const std::size_t skip=skipped(total);
            for(std::size_t i=0;i<roundLength;++i)if((i+skip*(i/sweepLength))%total==place)out[n++]=at(i);
            return n;
        }
        for(std::size_t i=place;i<sizeof plain && n<room;i+=total)out[n++]=plain[i];
        return n;
    }
    // The round's visits to 2.4 GHz, thirty of them, in the round's order: for the node at
    // `place` among `total` live ones that have no 5 GHz. One alone gets all thirty.
    static constexpr std::size_t lowLength=30;
    static std::size_t shareLow(std::size_t place,std::size_t total,uint8_t* out,std::size_t room) {
        if(!total || place>=total)return 0;
        std::size_t n=0,seen=0;
        for(std::size_t i=0;i<roundLength;++i) {
            const uint8_t channel=at(i);
            if(channel>14)continue;
            if(seen++%total==place && n<room)out[n++]=channel;
        }
        return n;
    }
};
}
