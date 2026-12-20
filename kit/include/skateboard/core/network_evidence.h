#pragma once
#include "table_tracker.h"
#include "node_link.h"

namespace skateboard::core {
struct NetworkBandCounts {
    uint16_t low=0,high=0;
};
inline NetworkBandCounts networkBandCounts(const NetworkTracker::Sighting* rows,size_t count) {
    NetworkBandCounts bands;
    for(size_t i=0;i<count;++i) {
        if(rows[i].channel>14)++bands.high;
        else if(rows[i].channel)++bands.low;
    }
    return bands;
}
// A network pass or a node's unsent table. Prefer an existing row for the
// same sender. When full, broadcast Remote ID can displace an ordinary AP.
// The caller accounts for each displaced or refused observation as overflow.
struct NetworkSlot {
    size_t index;
    bool existing;
    bool displaced;
};
template<class Row>
NetworkSlot networkSlot(const Row* rows, size_t count, size_t capacity, const uint8_t address[6], bool remoteId) {
    size_t ordinary = capacity;
    for (size_t i = 0; i < count; ++i) {
        if (!memcmp(rows[i].bssid, address, 6)) return {i, true, false};
        if (!(rows[i].flags & networkRemoteId)) ordinary = i;
    }
    if (count < capacity) return {count, false, false};
    if (remoteId && ordinary < capacity) return {ordinary, false, true};
    return {capacity, false, false};
}

inline void mergePendingNodeEvidence(nodelink::Network& newest, const nodelink::Network& prior) {
    // A NAN sender may have no AP record. Keep the AP metadata already received
    // during this pending interval, while taking the new signal and channel.
    const bool markerOnly = (newest.flags & networkRemoteId) && !(newest.flags & (networkWps | networkFtm)) &&
                            !newest.name[0] && !newest.modes && !newest.cipher && !newest.country[0];
    if (markerOnly) {
        const uint8_t channel = newest.channel;
        const int8_t signal = newest.signal;
        newest = prior;
        newest.channel = channel;
        newest.signal = signal;
        newest.flags |= networkRemoteId;
    } else newest.flags |= prior.flags & networkRemoteId;
}

// Duplicate sources describe one sighting. The local AP retains its metadata.
// Replacing an ordinary AP counts as overflow for the displaced observation.
inline bool mergeReportedNetwork(NetworkTracker::Sighting* rows, size_t& count, size_t capacity,
                                 const NetworkTracker::Sighting& incoming, PassCounts& source) {
    const auto slot = networkSlot(rows, count, capacity, incoming.bssid, incoming.flags & networkRemoteId);
    if (slot.existing) {
        rows[slot.index].flags |= incoming.flags & networkRemoteId;
        return false;
    }
    ++source.heard;
    if (slot.index == capacity) { ++source.over; return false; }
    if (slot.displaced) ++source.over;
    else { ++count; ++source.kept; }
    rows[slot.index] = incoming;
    return true;
}
}
