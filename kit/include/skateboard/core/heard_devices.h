#pragma once
#include "skateboard/core/client_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
// Wi-Fi devices a listening radio heard between two hand-overs: those exchanging data with a
// network (clients) and those asking for one (probes). A radio node fills one of these from
// its driver's callback and hands it to its handheld; nothing here knows a radio.
//
// A probing device with a made-up address that asks for any network says nothing about
// itself and is let go, as the handheld's own listener lets it go.
namespace skateboard::core {
struct HeardDevice {
    bool probe = false;
    uint8_t address[6]{};
    int8_t signal = -127;
    uint8_t channel = 0;
    uint8_t network[6]{};        // A client's access point.
    char asked[13]{};            // What a probe asked for; empty for any network.
};
// The network a probe request asks for, from its tagged fields (which start at byte 24):
// up to twelve characters, anything unprintable as '_'. Empty for any network or none given.
inline void probeAsked(const uint8_t* frame, std::size_t end, char name[13]) {
    name[0] = 0;
    for (std::size_t i = 24; i + 2 <= end;) {
        const uint8_t tag = frame[i], size = frame[i + 1];
        if (i + 2 + size > end) break;
        if (tag == 0) {
            std::size_t n = 0;
            for (; n < size && n < 12; ++n) { const char c = static_cast<char>(frame[i + 2 + n]); name[n] = c < 32 || c > 126 ? '_' : c; }
            name[n] = 0;
            break;
        }
        i += 2 + size;
    }
}
// A product may know a kind of device by how it asks for any network: by its address and by which fields its
// request has, in which order. Given the whole request without its check bytes, it returns a word of up to
// twelve characters, kept as if it had been asked for, so it reaches the lists, the nodes and the card like
// any name; or null. Called on the radio driver's task: no waiting, no allocation, no printing.
using ProbeKnown = const char* (*)(const uint8_t* frame, std::size_t length);
// Set once, before the radio starts.
inline ProbeKnown& probeKnown() { static ProbeKnown known = nullptr; return known; }
inline void nameProbe(const uint8_t* frame, std::size_t length, char name[13]) {
    if (name[0] || !probeKnown()) return;
    if (const char* word = probeKnown()(frame, length)) {
        std::size_t n = 0;
        for (; n < 12 && word[n]; ++n) name[n] = word[n];
        name[n] = 0;
    }
}
template <std::size_t N = 32> class HeardDevices {
public:
    // One frame as the driver hands it over: `length` without the four check bytes. True when
    // it was a client's data frame or a probe request worth keeping (kept or not: see over).
    bool frame(bool data, const uint8_t* f, std::size_t length, int8_t signal, uint8_t channel) {
        if (data) {
            ClientLink link;
            if (!clientLink(f, length, link)) return false;
            HeardDevice* d = slot(false, link.station);
            if (!d) return true;
            std::memcpy(d->network, link.network, 6); d->channel = channel;
            if (link.fromStation || d->signal == -127) d->signal = signal;   // The device's own signal once it has been heard sending.
            return true;
        }
        if (length < 28 || (f[0] & 0xFC) != 0x40) return false;
        char name[13]; probeAsked(f, length, name); nameProbe(f, length, name);
        const uint8_t* sender = f + 10;
        if ((sender[0] & 0x02) && !name[0]) { ++saidNothing; return false; }
        HeardDevice* d = slot(true, sender);
        if (!d) return true;
        d->signal = signal; d->channel = channel;
        if (name[0]) std::memcpy(d->asked, name, sizeof name);
        return true;
    }
    std::size_t count = 0;
    uint32_t over = 0, saidNothing = 0;
    HeardDevice rows[N]{};
    void clear() { count = 0; over = 0; saidNothing = 0; }
private:
    HeardDevice* slot(bool probe, const uint8_t* address) {
        for (std::size_t i = 0; i < count; ++i) if (rows[i].probe == probe && !std::memcmp(rows[i].address, address, 6)) return &rows[i];
        if (count == N) { ++over; return nullptr; }
        HeardDevice& d = rows[count++];
        d = HeardDevice{}; d.probe = probe; std::memcpy(d.address, address, 6);
        return &d;
    }
};
}
