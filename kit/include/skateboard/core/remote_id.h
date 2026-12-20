#pragma once
// Core: what a drone broadcasts about itself, Remote ID, read into numbers. The messages are those of ASTM
// F3411 (25 bytes each, alone or several in a pack), which Wi-Fi beacons, Wi-Fi Aware and Bluetooth carry.
// The layout is public; this reading of it is our own.
//
// All of it is the sender's word: a serial number, a position and a pilot's place can be made up.
//
// Pure: no radio, no clock, no allocation.
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core {
struct RemoteId {
    static constexpr int32_t noPlace = INT32_MIN;
    static constexpr int16_t noMetres = INT16_MIN;
    char id[21]{};               // The serial number or registration it gives; empty until one came.
    char pilotId[21]{};          // The operator's own registration, where sent.
    uint8_t idKind = 0;          // 1 serial number, 2 registration, 3 traffic-management number, 4 session number.
    uint8_t craft = 0;           // 1 aeroplane, 2 helicopter or multirotor, and so on; 0 not said.
    uint8_t status = 0;          // 1 on the ground, 2 in the air, 3 emergency, 4 its Remote ID has failed.
    bool overTakeoff = true;     // `height` is over the place of take-off, else over the ground.
    uint8_t pilotPlace = 0;      // 0 the place of take-off, 1 where the pilot is now, 2 a fixed place.
    int32_t latitude = noPlace, longitude = noPlace;             // Ten-millionths of a degree.
    int32_t pilotLatitude = noPlace, pilotLongitude = noPlace;
    int16_t altitude = noMetres, height = noMetres;              // Whole metres.
    int16_t speed = -1;          // Tenths of a metre a second over the ground; -1 unknown.
    int16_t heading = -1;        // Degrees; -1 unknown.
    uint16_t messages = 0;       // Read so far.
    bool placed() const { return latitude != noPlace; }
    bool pilotPlaced() const { return pilotLatitude != noPlace; }
    // One message, or a pack of them. True when something in it was understood.
    bool read(const uint8_t* m, std::size_t size) {
        if (!m || size < 3) return false;
        if (m[0] >> 4 != 0xF) return size >= messageSize && one(m);
        if (m[1] != messageSize || !m[2] || m[2] > packMost) return false;
        bool any = false;
        for (std::size_t i = 0; i < m[2] && 3 + (i + 1) * messageSize <= size; ++i) any |= one(m + 3 + i * messageSize);
        return any;
    }
private:
    static constexpr std::size_t messageSize = 25, packMost = 9;
    static int32_t four(const uint8_t* p) { return static_cast<int32_t>(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24); }
    static uint16_t two(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
    static void text(char out[21], const uint8_t* p) {
        std::size_t n = 0;
        for (; n < 20 && p[n]; ++n) out[n] = p[n] < 32 || p[n] > 126 ? '_' : static_cast<char>(p[n]);
        while (n && out[n - 1] == ' ') --n;
        out[n] = 0;
    }
    static void place(const uint8_t* p, int32_t& latitude, int32_t& longitude) {
        const int32_t north = four(p), east = four(p + 4);
        // Both zero says the sender has no position yet.
        if ((!north && !east) || north < -900000000 || north > 900000000 || east < -1800000000 || east > 1800000000) return;
        latitude = north; longitude = east;
    }
    static int16_t metres(const uint8_t* p) { const uint16_t v = two(p); return v ? static_cast<int16_t>(v / 2 - 1000) : noMetres; }
    bool one(const uint8_t* m) {
        switch (m[0] >> 4) {
        case 0:
            if (!(m[1] >> 4)) return false;
            // A serial number is kept once it has come: some send a session number beside it.
            if (idKind == 1 && m[1] >> 4 != 1) break;
            idKind = m[1] >> 4; craft = m[1] & 15; text(id, m + 2); break;
        case 1: {
            status = m[1] >> 4; overTakeoff = !(m[1] & 4);
            const int direction = m[2] + (m[1] & 2 ? 180 : 0);
            heading = direction < 360 ? static_cast<int16_t>(direction) : int16_t(-1);
            speed = m[3] == 255 ? int16_t(-1) : static_cast<int16_t>(m[1] & 1 ? (m[3] * 75 + 6375) / 10 : m[3] * 25 / 10);
            place(m + 5, latitude, longitude); altitude = metres(m + 15); height = metres(m + 17); break;
        }
        case 4: pilotPlace = m[1] & 3; place(m + 2, pilotLatitude, pilotLongitude); break;
        case 5: text(pilotId, m + 2); break;
        default: return false;
        }
        if (messages < UINT16_MAX) ++messages;
        return true;
    }
};
// Called with each broadcast a radio hears, on that radio's own task: no waiting, no allocation, no printing.
// `messages` is one message or a pack, for RemoteId::read. Set once, before the radios start.
using RemoteIdHeard = void (*)(const uint8_t address[6], const uint8_t* messages, std::size_t size);
inline RemoteIdHeard& remoteIdHeard() { static RemoteIdHeard heard = nullptr; return heard; }
// The messages in Bluetooth's data for the service 0xFFFA: the application code 0x0D, a counter, then one message.
inline void remoteIdFromService(const uint8_t address[6], const uint8_t* data, std::size_t size) {
    if (size >= 27 && data[0] == 0x0D && remoteIdHeard()) remoteIdHeard()(address, data + 2, size - 2);
}
}
