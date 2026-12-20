#pragma once
#include <cinttypes>
#include <cstdio>

namespace lookout {
// Each row describes one handheld Wi-Fi pass. Totals persist until reboot.
struct CoverageRecord {
    uint32_t atMs,pass;
    bool published,nodesOn;
    unsigned liveNodes;
    int localRecords;
    unsigned lowRows,highRows;
    uint32_t reportFrames,nodeRows,nodeNoRoom,fallbackRequests,feedOverflow;
    bool recording;
    uint32_t recordingErrors,recordingRestarts,recordingDropped;
    // The first failure of the recorder's latest interruption; all zero before any.
    unsigned faultStage=0,faultError=0;uint32_t faultOffset=0,faultAtMs=0;
    // The phone feed: whether a phone is connected, networks handed to it, of those the first
    // time for that phone, and networks dropped after waiting a minute untaken.
    bool phoneConnected=false;uint32_t feedGiven=0,feedGivenNew=0,feedStale=0;
    // The GPS at the end of the pass, counts only: whether the receiver is heard, has a fix and
    // the date (a sighting row needs both), satellites used and seen. No place is written here.
    bool gpsHeard=false,gpsFix=false,gpsDated=false;unsigned gpsUsed=0,gpsInView=0;
    // The phone's Bluetooth feed: devices handed to the phone, turned away for room, dropped
    // after a minute unheard, of those handed over the ones that said they take connections
    // and the ones with a name longer than 12 characters, and how many wait now.
    uint32_t btFeedGiven=0,btFeedOver=0,btFeedStale=0,btFeedConnectable=0,btFeedLongName=0;unsigned btFeedWaiting=0;
    // Of the sightings that found the phone's waiting batch full (`feedOverflow`): the ones new
    // to the phone that were turned away, and the ones that took a repeat's place.
    uint32_t feedOverNew=0,feedReplaced=0;
    // Memory: free now and the least since the start, for the chip's own and for the external.
    // The chip's own low mark adds up its regions' marks, each at its own moment, so it reads
    // lower than any one moment was; the external one is the least seen at a look a second.
    uint32_t internalFree=0,internalLow=0,psramFree=0,psramLow=0;
    // The phone's link: how loud the phone is here (nought: not known, or none connected), the
    // link's interval in units of 1.25 ms, passes left for the next for want of memory, and
    // lines the radio refused and that were sent again.
    int phoneDbm=0;unsigned phoneInterval=0;uint32_t phoneHeld=0,phoneRetries=0;
    // Whether SPECTRUM or RADAR was open at the end of the pass: each takes the radio or the readings for itself,
    // so a thin pass can be told from a page being watched.
    bool spectrumOpen=false,radarOpen=false;
    static constexpr size_t lineRoom=512;        // More than the longest row: tests/journal_test.cpp holds it to that.
    static constexpr char header[] =
        "uptime_ms,pass,published,nodes_on,live_nodes,local_records,rows_2g,rows_5g,"
        "node_frames_total,node_rows_total,node_no_room_total,fallback_requests_total,feed_over_total,recording,rec_errors_total,rec_restarts_total,rec_dropped_rows_total,"
        "rec_fault_stage,rec_fault_errno,rec_fault_offset,rec_fault_ms,phone_connected,feed_given_total,feed_new_total,feed_stale_total,"
        "gps_heard,gps_fix,gps_dated,gps_used,gps_in_view,"
        "bt_feed_given_total,bt_feed_over_total,bt_feed_stale_total,bt_feed_conn_total,bt_feed_long_total,bt_feed_waiting,"
        "feed_over_new_total,feed_replaced_total,"
        "internal_free,internal_low,psram_free,psram_low,phone_dbm,phone_interval,phone_held_total,phone_retries_total,spectrum_open,radar_open\n";
    size_t format(char* out,size_t room) const {
        int n=std::snprintf(out,room,"%" PRIu32 ",%" PRIu32 ",%u,%u,%u,%d,%u,%u,"
            "%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%u,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%u,%u,%" PRIu32 ",%" PRIu32 ",%u,%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%u,%u,%u,%u,%u,"
            "%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%u,%" PRIu32 ",%" PRIu32 ","
            "%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%d,%u,%" PRIu32 ",%" PRIu32 ",%u,%u\n",
            atMs,pass,unsigned(published),unsigned(nodesOn),liveNodes,localRecords,lowRows,highRows,
            reportFrames,nodeRows,nodeNoRoom,fallbackRequests,feedOverflow,unsigned(recording),recordingErrors,recordingRestarts,recordingDropped,
            faultStage,faultError,faultOffset,faultAtMs,unsigned(phoneConnected),feedGiven,feedGivenNew,feedStale,
            unsigned(gpsHeard),unsigned(gpsFix),unsigned(gpsDated),gpsUsed,gpsInView,
            btFeedGiven,btFeedOver,btFeedStale,btFeedConnectable,btFeedLongName,btFeedWaiting,feedOverNew,feedReplaced,
            internalFree,internalLow,psramFree,psramLow,phoneDbm,phoneInterval,phoneHeld,phoneRetries,unsigned(spectrumOpen),unsigned(radarOpen));
        return n>0 && size_t(n)<room?size_t(n):0;
    }
};
}
