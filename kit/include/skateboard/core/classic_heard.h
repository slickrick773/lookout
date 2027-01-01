#pragma once
// Core: a Bluetooth Classic device as it answered an inquiry, in a form that can be carried to another board
// (core/node_link.h). An answer gives other things than an LE advertisement: an address that is the device's own,
// the class of device it says it is, a level, and its name only when the answer carried one.
//
// Pure: no radio, no clock, no allocation.
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/ble_signal.h"
#include "skateboard/core/device_kinds.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core {
struct ClassicHeard {
    uint8_t address[6]{};
    bool shortenedName = false;              // Its name is a shortened one, or was cut to fit.
    bool classKnown = false, signalKnown = false;
    int8_t signal = 0;                       // In dBm, when known.
    uint32_t deviceClass = 0;                // Twenty-four bits, when known.
    char name[bleNameMost + 1]{};

    // The major device class: 1 a computer, 2 a phone, 4 sound and picture, 31 uncategorized: "the device says no kind".
    uint8_t major() const { return static_cast<uint8_t>(deviceClass >> 8 & 0x1F); }
    static constexpr uint8_t majorUncategorized = 31;
    bool uncategorized() const { return classKnown && major() == majorUncategorized; }
    void named(const char* from, std::size_t length, bool shortened) {
        const std::size_t most = length < bleNameMost ? length : bleNameMost;
        std::size_t n = 0; while (n < most && from[n]) { name[n] = from[n]; ++n; }
        name[n] = 0; shortenedName = n && (shortened || (n < length && from[n]));
    }
};

// Put a Classic device into the same pass as the low energy ones (mergeBle): one row for one address, marked with
// each Bluetooth it was heard by. The stronger reading stands, and a name where there was none or only a shortened one.
inline BleMerge mergeClassic(DeviceKind::Sighting* heard, char (*names)[bleNameMost + 1], bool* fromData, std::size_t& kept, std::size_t most, const ClassicHeard& d) {
    std::size_t at = 0;
    while (at < kept && std::memcmp(heard[at].address, d.address, 6)) ++at;
    const bool fresh = at == kept;
    if (fresh) {
        if (kept >= most) return BleMerge::NoRoom;
        DeviceKind::Sighting& h = heard[at];
        h = DeviceKind::Sighting{};
        std::memcpy(h.address, d.address, 6); names[at][0] = 0; h.name = names[at]; fromData[at] = false;
        h.company = noCompany; h.signal = unavailableBleSignal; h.lowEnergy = false;
        ++kept;
    }
    DeviceKind::Sighting& h = heard[at];
    h.classic = true;
    if (d.classKnown) h.deviceClass = d.deviceClass & 0xFFFFFF;
    if (d.signalKnown && bleSignalAvailable(d.signal) && (!bleSignalAvailable(h.signal) || d.signal > h.signal)) h.signal = d.signal;
    if (d.name[0] && (!names[at][0] || (h.shortenedName && !d.shortenedName))) { std::memcpy(names[at], d.name, sizeof d.name); h.shortenedName = d.shortenedName; }
    return fresh ? BleMerge::Added : BleMerge::Joined;
}
}
