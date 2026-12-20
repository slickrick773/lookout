#pragma once
#include <cinttypes>
#include <cstdint>
#include <cstdio>

namespace lookout {
// One line for each live radio node, every ten seconds, in a file of its own on the card
// (lookout_nodes_NNN.csv): what the node says of itself and what the handheld saw of it, so
// that a drive shows what each node did and what a different number of nodes, or a different
// plan for them, is worth. Totals count from the node's start (what it reports) or from when
// this handheld first heard it (what the handheld counts); a line-to-line difference is the
// work of ten seconds. Numbers and the node's own address tail only: nothing of what it heard.
struct NodeRecord {
    uint32_t atMs=0,pass=0;                 // The handheld's clock and Wi-Fi pass when written.
    uint8_t id[3]{};                        // The last three bytes of the node's address.
    unsigned liveNodes=0;                   // How many nodes were live with it.
    uint32_t ageMs=0;int signal=0;          // Its last Hello: how old, how strong.
    unsigned build=0;
    unsigned askedChannels=0,appliedChannels=0,dwellMs=0;bool active=false,asAsked=false;
    uint32_t upSeconds=0,sweeps=0;          // From its Hello: time up, whole sweeps of its plan.
    uint32_t sent=0,gaveUp=0;               // From its Hello: networks handed over, deliveries given up.
    bool detailed=false;                    // It sends details: the next five are real.
    unsigned queue=0,queueMost=0;uint32_t dropped=0,delivered=0,retries=0;
    // Counted by the handheld. A network is "new" when nothing was waiting for the next pass
    // under its address, and "repeat" when one was (from this node or another): repeats are
    // the overlap between nodes and between visits. "No room" found the waiting list full.
    uint32_t frames=0,rows=0,rowsNew=0,rowsRepeat=0,rowsNoRoom=0;
    unsigned restartsSeen=0;
    // From its Hello: why it last started (the platform's number: 1 power on, 3 software,
    // 4 panic, 5 to 7 watchdogs, 9 brownout, 11 the USB side, 14 a power glitch) and how many times since power
    // came on. A node back after a silence with starts 1 lost its power; with more, it reset.
    unsigned reset=0,starts=0;
    // From its details, node build 8 on: networks its channel visits found and had no room to
    // return (32 a visit). Empty in the file for a node that does not say.
    bool scanCounted=false;uint32_t scanOver=0;
    static constexpr char header[] =
        "uptime_ms,pass,node,live_nodes,age_ms,signal_dbm,build,asked_channels,applied_channels,dwell_ms,active,as_asked,"
        "up_s,sweeps_total,sent_total,gave_up_total,detailed,queue,queue_most,dropped_total,delivered_total,retries_total,"
        "frames_total,rows_total,rows_new_total,rows_repeat_total,rows_no_room_total,restarts_seen,reset,starts,scan_over_total\n";
    std::size_t format(char* out,std::size_t room) const {
        char over[12]="";
        if(scanCounted)std::snprintf(over,sizeof over,"%" PRIu32,scanOver);
        const int n=std::snprintf(out,room,"%" PRIu32 ",%" PRIu32 ",%02X%02X%02X,%u,%" PRIu32 ",%d,%u,%u,%u,%u,%u,%u,"
            "%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%u,%u,%u,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ","
            "%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%u,%u,%u,%s\n",
            atMs,pass,id[0],id[1],id[2],liveNodes,ageMs,signal,build,askedChannels,appliedChannels,dwellMs,unsigned(active),unsigned(asAsked),
            upSeconds,sweeps,sent,gaveUp,unsigned(detailed),queue,queueMost,dropped,delivered,retries,
            frames,rows,rowsNew,rowsRepeat,rowsNoRoom,restartsSeen,reset,starts,over);
        return n>0 && std::size_t(n)<room?std::size_t(n):0;
    }
};
}
