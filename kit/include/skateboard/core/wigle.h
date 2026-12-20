#pragma once
// Core: the lines of a WigleWifi-1.6 file, the layout the WiGLE service and the tools around
// it take for wardriving records. Pure formatting into a buffer the caller owns: no file, no
// clock, no allocation. A product writes header() once and then a row for each thing heard
// while it knows where and when it is.
//
// The layout, as published: a first line naming the version and the device, a line of column
// names, then one row for each sighting:
//   MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,
//   AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type
// RCOIs is left empty. MfgrId is the maker number a Bluetooth device advertises, in decimal as
// the WiGLE app writes it (76 for 0x004C), and empty for a network or a device that gave none.
// A name's commas, quotes and control characters are written as underscores, so a row is
// always fourteen fields; that loses those characters.
#include <cstddef>
#include <cstdint>
#include <cstdio>
namespace skateboard::core::wigle {

struct Stamp {
    uint16_t year = 0; uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;   // UTC.
    double latitude = 0, longitude = 0;
    float altitudeM = 0;
    float accuracyM = 0;         // A radius the position is thought good to. An estimate, never a guarantee.
};

// 2.4 GHz channels 1 to 14 and 5 GHz channels 32 and up; zero for a channel that is neither.
constexpr unsigned frequencyMhz(unsigned channel) {
    return channel >= 1 && channel <= 13 ? 2407 + 5 * channel : channel == 14 ? 2484 : channel >= 32 && channel <= 177 ? 5000 + 5 * channel : 0;
}
// From a receiver's horizontal dilution of precision: about five metres for each unit, at
// least three. A rule of thumb for a consumer receiver, not a measurement.
constexpr float accuracyFromHdop(float hdop) { return hdop <= 0 ? 0 : hdop * 5 < 3 ? 3 : hdop * 5; }

// The two lines every file starts with. Returns the length written, or zero if it did not fit;
// the buffer is then left empty, so that part of a header can never be written by mistake.
// With short names it is about 240 characters: give it headerRoom.
constexpr std::size_t headerRoom = 320;
inline int header(char* out, std::size_t room, const char* app, const char* model, const char* brand) {
    const int n = std::snprintf(out, room,
        "WigleWifi-1.6,appRelease=%s,model=%s,release=1,device=%s,display=,board=,brand=%s\n"
        "MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\n",
        app, model, model, brand);
    if (n > 0 && static_cast<std::size_t>(n) < room) return n;
    if (room) out[0] = 0;
    return 0;
}

// The AuthMode field for a network: what it says of its security and cipher, in the bracketed
// words the service uses, ending [ESS]. `security` is one of OPEN, WEP, WPA, WPA2, WPA3 (any
// other word is written as it is); `cipher` may be empty, "-" or "NONE" for none to name.
inline void authMode(char* out, std::size_t room, const char* security, const char* cipher) {
    auto same = [](const char* a, const char* b) { for (; *a && *a == *b; ++a, ++b) {} return *a == *b; };
    const bool named = cipher && cipher[0] && !same(cipher, "-") && !same(cipher, "NONE");
    if (!security || !security[0] || same(security, "OPEN")) std::snprintf(out, room, "[ESS]");
    else if (same(security, "WEP")) std::snprintf(out, room, "[WEP][ESS]");
    else std::snprintf(out, room, "[%s-%s%s%s][ESS]", security, same(security, "WPA3") ? "SAE" : "PSK", named ? "-" : "", named ? cipher : "");
}

namespace detail {
inline void clean(char* out, std::size_t room, const char* name) {
    std::size_t n = 0;
    for (; name && name[n] && n + 1 < room; ++n) { const char c = name[n]; out[n] = c < 32 || c > 126 || c == ',' || c == '"' ? '_' : c; }
    if (room) out[n] = 0;
}
inline int row(char* out, std::size_t room, const uint8_t* a, const char* name, const char* auth, unsigned channel, unsigned mhz, int rssi, const Stamp& s, const char* type, long maker = -1) {
    char shown[33]; clean(shown, sizeof shown, name);
    char made[8] = ""; if (maker >= 0) std::snprintf(made, sizeof made, "%ld", maker);
    const int n = std::snprintf(out, room, "%02x:%02x:%02x:%02x:%02x:%02x,%s,%s,%04u-%02u-%02u %02u:%02u:%02u,%u,%u,%d,%.6f,%.6f,%.1f,%.1f,,%s,%s\n",
                                a[0], a[1], a[2], a[3], a[4], a[5], shown, auth, static_cast<unsigned>(s.year), static_cast<unsigned>(s.month), static_cast<unsigned>(s.day),
                                static_cast<unsigned>(s.hour), static_cast<unsigned>(s.minute), static_cast<unsigned>(s.second), channel, mhz, rssi,
                                s.latitude, s.longitude, static_cast<double>(s.altitudeM), static_cast<double>(s.accuracyM), made, type);
    if (n > 0 && static_cast<std::size_t>(n) < room) return n;
    if (room) out[0] = 0;                // Part of a row is worse than none.
    return 0;
}
}
// One network. Returns the length written, or zero if it did not fit, leaving the buffer empty
// (give it 192 bytes).
inline int wifiRow(char* out, std::size_t room, const uint8_t bssid[6], const char* name, const char* auth, unsigned channel, int rssi, const Stamp& stamp) {
    return detail::row(out, room, bssid, name, auth, channel, frequencyMhz(channel), rssi, stamp, "WIFI");
}
// One Bluetooth LE device. `company` is the maker number in its advertisement, or noMaker
// (the same value as core::noCompany) when it gave none: the MfgrId field is then empty.
constexpr uint16_t noMaker = 0xFFFF;
inline int bleRow(char* out, std::size_t room, const uint8_t address[6], const char* name, int rssi, const Stamp& stamp, uint16_t company = noMaker) {
    return detail::row(out, room, address, name, "Misc [LE]", 0, 0, rssi, stamp, "BLE", company == noMaker ? -1 : static_cast<long>(company));
}

} // namespace skateboard::core::wigle
