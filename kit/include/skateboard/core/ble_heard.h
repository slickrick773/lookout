#pragma once
// Core: a Bluetooth device as one radio heard it in a pass, in a form that can be carried to
// another board (core/node_link.h) and put into that board's own pass. A second radio that
// does nothing but listen for Bluetooth hears far more than one that shares its time with
// Wi-Fi; this is how what it hears reaches the table, the watchlist and the card.
//
// Pure: no radio, no clock, no allocation.
#include "skateboard/core/ble_signal.h"
#include "skateboard/core/device_kinds.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core {
// Another service the device advertised, kept beside the entry's own while there is room.
inline void bleAlso(DeviceKind::Sighting& h, uint16_t service) {
    if (!service || service == h.service) return;
    for (uint16_t& other : h.moreServices) {
        if (other == service) return;
        if (!other) { other = service; return; }
    }
}
// A service the device advertised. One it advertises data for takes the entry's own place,
// once; the one it displaces is kept beside it. `fromData`: the entry's own is already such a one.
inline void bleService(DeviceKind::Sighting& h, bool& fromData, uint16_t uuid, bool data) {
    if (!uuid) return;
    if (data && !fromData) {
        const uint16_t listed = h.service; h.service = uuid; fromData = true;
        // Promotion must not consume two slots for the same UUID.
        for (std::size_t i = 0; i < DeviceKind::Sighting::moreServicesMost; ++i) if (h.moreServices[i] == uuid) {
            for (std::size_t j = i + 1; j < DeviceKind::Sighting::moreServicesMost; ++j) h.moreServices[j - 1] = h.moreServices[j];
            h.moreServices[DeviceKind::Sighting::moreServicesMost - 1] = 0; break;
        }
        bleAlso(h, listed);
    } else if (!h.service) h.service = uuid;
    else bleAlso(h, uuid);
}
// What the data a device advertises for a service begins with. Kept where the maker's two bytes
// go, for a device that has sent no maker number, and only for the entry's own service: so two
// things sent under one service number can be told apart (sightings.h, bleDataBegins). A maker
// number heard later in the pass takes the place back.
inline void bleServiceData(DeviceKind::Sighting& h, uint16_t uuid, uint8_t first) {
    if (uuid && h.service == uuid && h.company == noCompany) h.makerData = bleDataBegins(first);
}

struct BleHeard {
    static constexpr std::size_t servicesMost = 1 + DeviceKind::Sighting::moreServicesMost;
    uint8_t address[6]{};
    bool randomAddress = false, shortenedName = false;
    bool serviceFromData = false;            // The first service is one it advertises data for.
    bool connectable = false;                // It advertised that it takes connections.
    int8_t signal = unavailableBleSignal;
    uint16_t company = noCompany, makerData = 0xFFFF;
    uint16_t services[servicesMost]{};       // The entry's own first; zero ends them.
    char name[bleNameMost + 1]{};

    std::size_t serviceCount() const { std::size_t n = 0; while (n < servicesMost && services[n]) ++n; return n; }
    // A pass's entry, as it stands when the pass ends.
    static BleHeard from(const DeviceKind::Sighting& h, bool fromData) {
        BleHeard d;
        std::memcpy(d.address, h.address, 6);
        d.randomAddress = h.randomAddress; d.shortenedName = h.shortenedName; d.serviceFromData = fromData && h.service;
        d.connectable = h.connectable;
        d.signal = h.signal; d.company = h.company; d.makerData = h.makerData;
        std::size_t n = 0;
        if (h.service) d.services[n++] = h.service;
        for (const uint16_t other : h.moreServices) if (other && n < servicesMost) d.services[n++] = other;
        if (h.name) { std::size_t i = 0; for (; i < sizeof d.name - 1 && h.name[i]; ++i) d.name[i] = h.name[i]; d.name[i] = 0; }
        return d;
    }
};

enum class BleMerge : uint8_t { Added, Joined, NoRoom };
// Put what another radio heard into a pass of `most` entries, `kept` of them used. `names` and
// `fromData` run beside `heard`, an entry's name and whether its own service came from data.
// A device this pass already has keeps what it has and gains what it lacked: the stronger
// reading, a name where it had none or only a shortened one, the maker's number, more services,
// and that it takes connections if either radio heard it say so.
inline BleMerge mergeBle(DeviceKind::Sighting* heard, char (*names)[bleNameMost + 1], bool* fromData, std::size_t& kept, std::size_t most, const BleHeard& d) {
    std::size_t at = 0;
    while (at < kept && std::memcmp(heard[at].address, d.address, 6)) ++at;
    const bool fresh = at == kept;
    if (fresh) {
        if (kept >= most) return BleMerge::NoRoom;
        DeviceKind::Sighting& h = heard[at];
        std::memcpy(h.address, d.address, 6); names[at][0] = 0; h.name = names[at];
        h.shortenedName = false; h.randomAddress = d.randomAddress; h.connectable = false; h.classic = false;
        h.company = noCompany; h.makerData = 0xFFFF; h.service = 0; fromData[at] = false;
        for (uint16_t& other : h.moreServices) other = 0;
        h.signal = d.signal;
        ++kept;
    }
    DeviceKind::Sighting& h = heard[at];
    h.lowEnergy = true;
    if (bleSignalAvailable(d.signal) && (!bleSignalAvailable(h.signal) || d.signal > h.signal)) h.signal = d.signal;
    if (d.name[0] && (!names[at][0] || (h.shortenedName && !d.shortenedName))) {
        std::size_t i = 0;
        for (; i < bleNameMost && d.name[i]; ++i) names[at][i] = d.name[i];
        names[at][i] = 0; h.shortenedName = d.shortenedName;
    }
    if (h.company == noCompany && d.company != noCompany) { h.company = d.company; h.makerData = d.makerData; }
    if (d.connectable) h.connectable = true;
    for (std::size_t i = 0; i < BleHeard::servicesMost && d.services[i]; ++i) bleService(h, fromData[at], d.services[i], i == 0 && d.serviceFromData);
    // What the other radio's data began with, when neither has a maker number and the data is for this entry's own service.
    if (h.company == noCompany && d.company == noCompany && d.makerData != 0xFFFF && d.serviceFromData && h.service == d.services[0]) h.makerData = d.makerData;
    return fresh ? BleMerge::Added : BleMerge::Joined;
}
// One device heard twice before it was handed on: what waits is one row that knows all of it. The newer
// hearing is kept as it is, its maker's data above all, since a device may send one thing and then another;
// from the older comes only what the newer lacks, by mergeBle's rules, and the stronger reading.
inline BleHeard bleJoined(const BleHeard& newer, const BleHeard& older) {
    if (std::memcmp(newer.address, older.address, 6)) return newer;
    DeviceKind::Sighting one{};
    char name[1][bleNameMost + 1]; bool fromData[1]; std::size_t kept = 0;
    mergeBle(&one, name, fromData, kept, 1, newer);
    mergeBle(&one, name, fromData, kept, 1, older);
    // mergeBle takes the data that comes second, for a service that is this entry's own: here that is the older.
    if (one.company == noCompany && newer.makerData != 0xFFFF && newer.serviceFromData && one.service == newer.services[0]) one.makerData = newer.makerData;
    return BleHeard::from(one, fromData[0]);
}
} // namespace skateboard::core
