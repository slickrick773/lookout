#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
// Core: what one IEEE 802.15.4 frame says of itself, read from its MAC header: its kind, which
// network (PAN) it belongs to, who sent it and to whom, and whether it looks like Zigbee or
// Thread. Only the header is read, and a beacon's first payload byte; nothing of what a frame
// carries otherwise. Pure: no radio, no allocation.
//
// `psdu` is the frame as it came off the air, without its length byte and without its two
// check bytes. The family is a reading, not a proof: Zigbee and Thread both run on 802.15.4,
// and a frame that says too little of itself is Unknown.
namespace skateboard::core::ieee802154 {
enum class Kind : uint8_t { Beacon = 0, Data = 1, Ack = 2, Command = 3, Other = 4 };
enum class Family : uint8_t { Unknown = 0, Zigbee = 1, Thread = 2 };
struct Address {
    uint8_t mode = 0;          // 0 none, 2 short (two bytes), 3 extended (eight bytes).
    uint8_t bytes[8]{};        // Low byte first, as on the air.
    bool known() const { return mode == 2 || mode == 3; }
};
struct Frame {
    Kind kind = Kind::Other;
    bool secured = false, panCompressed = false;
    uint8_t version = 0, sequence = 0;
    uint16_t panId = 0xFFFF;   // The destination's PAN, or the source's when there is none.
    bool hasPan = false;
    Address destination, source;
    Family family = Family::Unknown;
};
inline uint16_t get16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
// False for anything too short or with an address mode that cannot be.
inline bool read(const uint8_t* psdu, std::size_t length, Frame& out) {
    out = Frame{};
    if (!psdu || length < 3) return false;
    const uint16_t fc = get16(psdu);
    const uint8_t type = fc & 7;
    out.kind = type <= 3 ? Kind(type) : Kind::Other;
    out.secured = fc & (1u << 3);
    out.panCompressed = fc & (1u << 6);
    const uint8_t dmode = (fc >> 10) & 3, smode = (fc >> 14) & 3;
    out.version = (fc >> 12) & 3;
    out.sequence = psdu[2];
    if (dmode == 1 || smode == 1) return false;                   // Reserved.
    std::size_t at = 3;
    auto address = [&](uint8_t mode, Address& a) {
        a.mode = mode;
        const std::size_t n = mode == 2 ? 2 : mode == 3 ? 8 : 0;
        if (at + n > length) return false;
        std::memcpy(a.bytes, psdu + at, n); at += n;
        return true;
    };
    if (dmode) {
        if (at + 2 > length) return false;
        out.panId = get16(psdu + at); out.hasPan = true; at += 2;
        if (!address(dmode, out.destination)) return false;
    }
    if (smode) {
        // The source's PAN is left out when it is the destination's (2003 and 2006 frames).
        if (!(out.panCompressed && dmode) && out.version < 2) {
            if (at + 2 > length) return false;
            if (!out.hasPan) { out.panId = get16(psdu + at); out.hasPan = true; }
            at += 2;
        }
        if (!address(smode, out.source)) return false;
    }
    // What it most likely is: a beacon's payload starts with its protocol's number (0 Zigbee,
    // 3 Thread); a data frame's own header says 6LoWPAN (Thread) or Zigbee's network layer.
    if (out.kind == Kind::Beacon) {
        // Superframe (2 bytes), GTS (1 byte, here with no descriptors), pending (1 byte, none).
        const std::size_t payload = at + 4;
        if (payload < length && !out.secured) {
            if (psdu[payload] == 0x00) out.family = Family::Zigbee;
            else if (psdu[payload] == 0x03) out.family = Family::Thread;
        }
    } else if (out.kind == Kind::Data && !out.secured && at < length) {
        const uint8_t d = psdu[at];
        if ((d & 0xE0) == 0x60 || (d & 0xC0) == 0x80 || d == 0x41 || (d & 0xF8) == 0xC0 || (d & 0xF8) == 0xE0) out.family = Family::Thread;
        else if (at + 2 <= length && ((get16(psdu + at) >> 2) & 0xF) == 2 && (d & 3) <= 1) out.family = Family::Zigbee;
    } else if (out.kind == Kind::Data && out.secured && out.version == 2) {
        out.family = Family::Thread;                               // Thread secures at the MAC layer with 2015 frames; Zigbee does not.
    }
    return true;
}
}
