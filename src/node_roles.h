#pragma once
#include <cstddef>
#include <cstdint>

namespace lookout {
// Which radio nodes listen for Bluetooth and nothing else.
//
// Measured at one desk (2026-12-05, counts only): a XIAO with its radio on Bluetooth alone
// heard 62 devices a pass where a handheld beside it, its radio shared with Wi-Fi and the node
// link, heard 7. So from three nodes up one of them is asked to listen for Bluetooth and hand
// over what it hears, and the others share the Wi-Fi channels among themselves.
//
// How many is design intent, not measured: none of one or two nodes (each is needed on Wi-Fi),
// one of three to eleven, two of twelve to sixteen, three of seventeen and more.
//
// The role stays with the node that has it for as long as that node is live, so the channels
// the others cover are not dealt again at every word from a node. Only a node whose firmware
// knows the role is asked.
//
// A node whose radio has no 5 GHz is first for the role, and takes it from one that has: on
// Wi-Fi it could cover only a third of the channels (design intent, not measured).
//
// A node that has Bluetooth and no Wi-Fi to sweep with has the role always, however few nodes there are, and is
// counted among those that have it.
struct NodeRoles {
    static constexpr uint16_t firstBuild=9;                  // The first node build that takes the role.
    static constexpr uint16_t firstClassic=3108;             // The first build that inquires for Bluetooth Classic when asked. The builds from 3101 to 3107 say they have it and refuse to be asked.
    static constexpr std::size_t wanted(std::size_t live) {return live<3?0:live<12?1:live<17?2:3;}
    // For scan health (node_health.h) a Bluetooth node's sweep is one pass of its scan, three
    // seconds: charged as three channels of a second each.
    static constexpr unsigned healthChannels=3,healthDwellMs=1000;
    struct One {bool live=false,able=false,bluetooth=false,first=false,only=false;};   // first: its radio has no 5 GHz. only: it sweeps no Wi-Fi at all.
    // Deal the role among `count` places; `bluetooth` comes in as it stood and goes out as it
    // now is. Returns how many have it. In four turns, lowest place first in each: the nodes
    // that are first for it and have it, those first for it without it, then the others that
    // have it, then the others.
    static std::size_t deal(One* nodes,std::size_t count) {
        std::size_t live=0,have=0;
        for(std::size_t i=0;i<count;++i){One& n=nodes[i];live+=n.live;n.bluetooth=n.bluetooth && n.live && n.able;}
        const std::size_t want=wanted(live);
        for(std::size_t i=0;i<count;++i)if(nodes[i].live && nodes[i].able && nodes[i].only){nodes[i].bluetooth=true;++have;}
        for(unsigned turn=0;turn<4;++turn) {
            const bool first=turn<2,held=!(turn&1);
            for(std::size_t i=0;i<count;++i) {
                One& n=nodes[i];
                if(!n.live || !n.able || n.only || n.first!=first || n.bluetooth!=held)continue;
                n.bluetooth=have<want;
                have+=n.bluetooth;
            }
        }
        return have;
    }
};
}
