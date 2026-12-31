#pragma once
// Core: one Bluetooth advertising report, as a radio's host hands it over, read into the form a pass takes
// (ble_heard.h). A board that listens all the time and keeps no pass of its own reads each report by itself
// and lets the pass join an advertisement to its scan response (mergeBle).
//
// What a drone says of itself in such a report goes to whoever set remoteIdHeard(), from the task that reads it.
//
// Pure: no radio, no clock, no allocation.
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/remote_id.h"
#include "skateboard/core/sightings.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core {
// The 16-bit service a 128-bit one stands for, last byte first as it is on the air; zero if it is not one.
inline uint16_t bleBaseService(const uint8_t* uuid) {
    static constexpr uint8_t base[12] = {0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00};
    if (std::memcmp(uuid, base, sizeof base) || uuid[14] || uuid[15]) return 0;
    return static_cast<uint16_t>(uuid[12] | uuid[13] << 8);
}
// `address` first byte first, as a maker's prefix reads. `data` is the report's run of fields: a length, a
// type, then the field. A field that runs past the end ends the reading; what came before it is kept.
inline BleHeard bleFromReport(const uint8_t address[6], bool randomAddress, int8_t signal, bool connectable, const uint8_t* data, std::size_t length) {
    DeviceKind::Sighting h{};
    char name[bleNameMost + 1]{};
    bool fromData = false;
    std::memcpy(h.address, address, 6);
    h.name = name; h.randomAddress = randomAddress; h.company = noCompany; h.makerData = 0xFFFF; h.signal = signal; h.connectable = connectable;
    for (std::size_t i = 0; data && i + 1 < length;) {
        const uint8_t size1 = data[i];
        if (!size1 || i + 1 + size1 > length) break;
        const uint8_t type = data[i + 1]; const uint8_t* field = data + i + 2; const std::size_t size = size1 - 1u;
        if ((type == 0x09 || (type == 0x08 && !name[0])) && size) {                        // The name, whole or cut short.
            std::size_t n = 0; for (; n < size && n < sizeof name - 1; ++n) name[n] = static_cast<char>(field[n]);
            name[n] = 0; h.shortenedName = type == 0x08;
        } else if (type == 0xFF && size >= 2) {                                             // The maker's number, then its own data.
            h.company = static_cast<uint16_t>(field[0] | field[1] << 8);
            h.makerData = bleMakerData(h.company, field + 2, size - 2);
        } else if (type == 0x16 && size >= 2) {                                             // Data for a 16-bit service.
            const uint16_t uuid = static_cast<uint16_t>(field[0] | field[1] << 8);
            bleService(h, fromData, uuid, true);
            if (size >= 3) bleServiceData(h, uuid, field[2]);
            if (uuid == 0xFFFA) remoteIdFromService(address, field + 2, size - 2);
        } else if ((type == 0x02 || type == 0x03) && size >= 2 && size % 2 == 0) {          // A list of 16-bit services.
            for (std::size_t n = 0; n < size; n += 2) bleService(h, fromData, static_cast<uint16_t>(field[n] | field[n + 1] << 8), false);
        } else if ((type == 0x06 || type == 0x07) && size >= 16 && size % 16 == 0) {        // A list of 128-bit services.
            for (std::size_t n = 0; n < size; n += 16) bleService(h, fromData, bleBaseService(field + n), false);
        } else if (type == 0x21 && size >= 16) {                                            // Data for a 128-bit service.
            bleService(h, fromData, bleBaseService(field), true);
        }
        i += 1u + size1;
    }
    return BleHeard::from(h, fromData);
}
} // namespace skateboard::core
