#pragma once
// Core: what a radio node says to the handheld it works for, and back. A node is a second
// board with a radio of its own: it listens where the handheld is not listening and reports
// what it hears, so that one board's radio need not do everything.
//
// Pure: the frames only, to and from bytes. No radio, no clock, no allocation. A platform's
// link carries them (platform/esp32-c5/node_radio.h); a frame is at most 250 bytes, which is
// what that link carries in one piece.
//
// Every frame starts the same: 'S','N', the version, the kind, the network (0 is open: any
// node and any handheld), and the last three bytes of the sender's address. Then:
//
//   Hello   node to handheld, with every report: how it is doing.
//   Report  node to handheld: up to as many networks as fit, each with its name whole.
//   Assign  handheld to node: which channels to cover, how long on each, and how.
//   Detail  node to handheld, after a Hello: the plan it is working to, how full its queue is
//           and what it has dropped, and how its deliveries have gone. A handheld or node from
//           before this kind refuses or never sends it, and the rest goes on as before.
//   Activity  node to handheld: for each channel it listened on since its last visit, the
//           frames heard, the strongest, and how long it listened. Refused or never sent by
//           one from before this kind, likewise.
//   Devices  node to handheld: Wi-Fi devices it heard since its last visit, each either on a
//           network (a client) or asking for one (a probe). Likewise.
//
//   ScanTotals  node to handheld: cumulative scan outcomes by requested channel since boot.
//
//   Bluetooth  node to handheld: Bluetooth devices it heard since its last visit, each as a
//           pass of its own scan had it (core/ble_heard.h). Sent by a node its handheld has
//           told to listen for Bluetooth and not Wi-Fi: an Assign that says so and names no
//           channel. A node from before this refuses that Assign and carries on as it was; a
//           handheld from before it refuses these frames.
//
//   Update  handheld to node: a new image of the node's own firmware is on offer. What it is
//           (the board it is for, its build number, its size and its SHA-256), a signature
//           over those, and where to fetch it: a network's name and passphrase, and the port
//           on that network's gateway. The frame carries no part of the image. A node from
//           before this kind refuses it and carries on.
//   Updated  node to handheld: what came of an Update, step by step. A handheld from before
//           this kind refuses it.
//
// A frame of another version, another network or another shape is refused whole. Numbers of
// more than a byte go low byte first.
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/channel_activity.h"
#include "skateboard/core/heard_devices.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core::nodelink {

constexpr uint8_t version = 2;            // 2: a Hello also says why and how often the node has started.
constexpr std::size_t maxFrame = 250, headerSize = 8;
constexpr uint8_t reportChannel = 1;       // Where a node and its handheld meet. The handheld stays here.
enum Kind : uint8_t { Hello = 1, Report = 2, Assign = 3, Detail = 4, Activity = 5, Devices = 6, ScanTotals = 7, Bluetooth = 8, Update = 9, Updated = 10 };

struct Header {
    uint8_t kind = 0, network = 0;
    uint8_t node[3]{};                     // The last three bytes of the sender's address.
};
struct Status {                            // A Hello's body.
    uint16_t build = 0;                    // The node firmware's own number.
    uint8_t channels = 0;                  // How many channels it is covering.
    uint32_t sweeps = 0, sent = 0, refused = 0;   // Whole sweeps done; networks reported; sends the link refused.
    uint8_t reset = 0;                     // Why it last started: the platform's own number for the cause.
    uint16_t starts = 0;                   // How many times it has started since power came on.
    uint32_t upSeconds = 0;                // How long since it last started.
};
struct Diagnostics {                       // A Detail's body. Counts since the node last started.
    uint16_t dwellMs = 0;                  // The plan it is working to: how long on each channel,
    bool active = false;                   // whether it asks or only listens,
    uint16_t planSum = 0;                  // and planSum() of its channels (how many is in the Hello).
    uint16_t held = 0, heldMost = 0;       // Networks waiting to be handed over, and how many it can hold.
    uint32_t dropped = 0;                  // Networks let go because the queue was full.
    uint32_t delivered = 0, retries = 0;   // Frames the handheld acknowledged; sends asked again.
    bool scanCounted = false;              // The next one is real: older node firmware does not send it.
    uint32_t scanOver = 0;                 // Networks a channel visit found and had no room to return.
};
struct Network {
    uint8_t bssid[6]{};
    uint8_t channel = 0, security = 0, cipher = 0, modes = 0, flags = 0, widthMhz = 20;
    int8_t signal = 0;
    char country[2]{};
    char name[33]{};                       // Empty: it hides its name.
};
struct Plan {                              // An Assign's body.
    static constexpr std::size_t most = 64;
    uint8_t channels[most]{};
    uint8_t count = 0;
    uint16_t dwellMs = 110;
    bool active = true;
    bool bluetooth = false;                // Listen for Bluetooth and not Wi-Fi: no channels, and `active` is then the Bluetooth scan's.
};

namespace detail {
inline void header(uint8_t* out, Kind kind, uint8_t network, const uint8_t node[3]) {
    out[0] = 'S'; out[1] = 'N'; out[2] = version; out[3] = kind; out[4] = network; out[5] = node[0]; out[6] = node[1]; out[7] = node[2];
}
inline void put16(uint8_t* out, uint16_t v) { out[0] = static_cast<uint8_t>(v); out[1] = static_cast<uint8_t>(v >> 8); }
inline void put32(uint8_t* out, uint32_t v) { for (int i = 0; i < 4; ++i) out[i] = static_cast<uint8_t>(v >> (8 * i)); }
inline uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
inline uint32_t get32(const uint8_t* p) { return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24; }
constexpr std::size_t fixedNetwork = 15;   // The bytes of a network before its name.
}

// What kind of frame this is, and who sent it. False for anything that is not one of these
// frames, of this version, on this network.
inline bool read(const uint8_t* frame, std::size_t length, uint8_t network, Header& out) {
    if (!frame || length < headerSize || length > maxFrame || frame[0] != 'S' || frame[1] != 'N' || frame[2] != version) return false;
    if (frame[3] < Hello || frame[3] > Updated || frame[4] != network) return false;
    out.kind = frame[3]; out.network = frame[4]; out.node[0] = frame[5]; out.node[1] = frame[6]; out.node[2] = frame[7];
    return true;
}

// --- Hello
constexpr std::size_t helloSize = headerSize + 22;
inline std::size_t writeHello(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const Status& s) {
    if (room < helloSize) return 0;
    detail::header(out, Hello, network, node);
    uint8_t* p = out + headerSize;
    detail::put16(p, s.build); p[2] = s.channels; detail::put32(p + 3, s.sweeps); detail::put32(p + 7, s.sent); detail::put32(p + 11, s.refused);
    p[15] = s.reset; detail::put16(p + 16, s.starts); detail::put32(p + 18, s.upSeconds);
    return helloSize;
}
inline bool readHello(const uint8_t* frame, std::size_t length, Status& out) {
    if (length != helloSize || frame[3] != Hello) return false;
    const uint8_t* p = frame + headerSize;
    out.build = detail::get16(p); out.channels = p[2]; out.sweeps = detail::get32(p + 3); out.sent = detail::get32(p + 7); out.refused = detail::get32(p + 11);
    out.reset = p[15]; out.starts = detail::get16(p + 16); out.upSeconds = detail::get32(p + 18);
    return true;
}

// --- Report: a sequence number, a count, then the networks.
class ReportWriter {
public:
    ReportWriter(uint8_t* out, std::size_t room) : out_(out), room_(room < maxFrame ? room : maxFrame) {}
    // Start a frame. False if there is no room even for an empty one.
    bool begin(uint8_t network, const uint8_t node[3], uint16_t sequence) {
        if (room_ < headerSize + 3) return false;
        detail::header(out_, Report, network, node);
        detail::put16(out_ + headerSize, sequence);
        out_[headerSize + 2] = 0; used_ = headerSize + 3; count_ = 0;
        return true;
    }
    // Add one. False when it does not fit: send what there is and begin another.
    bool add(const Network& n) {
        const std::size_t name = strnlen(n.name, 32);
        if (!used_ || count_ == 255 || used_ + detail::fixedNetwork + name > room_) return false;
        uint8_t* p = out_ + used_;
        memcpy(p, n.bssid, 6); p[6] = n.channel; p[7] = static_cast<uint8_t>(n.signal); p[8] = n.security; p[9] = n.cipher; p[10] = n.modes;
        p[11] = n.flags; p[12] = static_cast<uint8_t>(n.widthMhz / 20); p[13] = static_cast<uint8_t>(n.country[0]); p[14] = static_cast<uint8_t>(n.country[1]);
        // The name's length shares a byte with nothing: it follows, then the name.
        if (used_ + detail::fixedNetwork + 1 + name > room_) return false;
        p[15] = static_cast<uint8_t>(name); memcpy(p + 16, n.name, name);
        used_ += detail::fixedNetwork + 1 + name; out_[headerSize + 2] = ++count_;
        return true;
    }
    uint8_t count() const { return count_; }
    std::size_t size() const { return used_; }          // The frame's length, to send.

private:
    uint8_t* out_; std::size_t room_, used_ = 0; uint8_t count_ = 0;
};
class ReportReader {
public:
    // False for a frame that is not a report or is cut short of its own header.
    bool begin(const uint8_t* frame, std::size_t length) {
        if (!frame || length < headerSize + 3 || length > maxFrame || frame[3] != Report) return false;
        frame_ = frame; length_ = length; at_ = headerSize + 3; left_ = frame[headerSize + 2]; sequence_ = detail::get16(frame + headerSize);
        return true;
    }
    uint16_t sequence() const { return sequence_; }
    uint8_t remaining() const { return left_; }
    // The next network. False at the end, and false (with bad() true) if the frame lies about itself.
    bool next(Network& out) {
        if (!left_) return false;
        if (at_ + detail::fixedNetwork + 1 > length_) { bad_ = true; left_ = 0; return false; }
        const uint8_t* p = frame_ + at_;
        const std::size_t name = p[15];
        if (name > 32 || at_ + detail::fixedNetwork + 1 + name > length_) { bad_ = true; left_ = 0; return false; }
        memcpy(out.bssid, p, 6); out.channel = p[6]; out.signal = static_cast<int8_t>(p[7]); out.security = p[8]; out.cipher = p[9]; out.modes = p[10];
        out.flags = p[11]; out.widthMhz = static_cast<uint8_t>(p[12] > 8 ? 160 : p[12] * 20); out.country[0] = static_cast<char>(p[13]); out.country[1] = static_cast<char>(p[14]);
        memcpy(out.name, p + 16, name); out.name[name] = 0;
        at_ += detail::fixedNetwork + 1 + name; --left_;
        if (!left_ && at_ != length_) bad_ = true;          // Bytes left over: not a frame this wrote.
        return true;
    }
    bool bad() const { return bad_; }

private:
    const uint8_t* frame_ = nullptr; std::size_t length_ = 0, at_ = 0; uint8_t left_ = 0; uint16_t sequence_ = 0; bool bad_ = false;
};

// --- Assign
inline std::size_t writeAssign(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const Plan& plan) {
    const std::size_t size = headerSize + 4 + plan.count;
    if (room < size || plan.count > Plan::most) return 0;
    detail::header(out, Assign, network, node);
    uint8_t* p = out + headerSize;
    // One byte says how: 0 listen, 1 ask, and for Bluetooth 2 ask, 3 listen.
    detail::put16(p, plan.dwellMs); p[2] = static_cast<uint8_t>(plan.bluetooth ? (plan.active ? 2 : 3) : (plan.active ? 1 : 0)); p[3] = plan.count; memcpy(p + 4, plan.channels, plan.count);
    return size;
}
inline bool readAssign(const uint8_t* frame, std::size_t length, Plan& out) {
    if (length < headerSize + 4 || frame[3] != Assign) return false;
    const uint8_t* p = frame + headerSize;
    if (p[3] > Plan::most || length != headerSize + 4 + p[3] || p[2] > 3) return false;
    out.dwellMs = detail::get16(p); out.bluetooth = p[2] >= 2; out.active = p[2] == 1 || p[2] == 2; out.count = p[3]; memcpy(out.channels, p + 4, p[3]);
    for (uint8_t i = 0; i < out.count; ++i) if (!out.channels[i]) return false;
    return out.dwellMs >= 20 && out.dwellMs <= 2000;
}

// --- Detail
// A plan's channels as one number, order and all, for telling whether two plans are the same.
inline uint16_t planSum(const Plan& plan) {
    uint32_t a = 1, b = 0;
    for (uint8_t i = 0; i < plan.count && i < Plan::most; ++i) { a = (a + plan.channels[i]) % 251; b = (b + a) % 251; }
    return static_cast<uint16_t>(b << 8 | a);
}
// A Detail was 21 bytes; it is 25 with the scan's count on the end. A reader takes either, so a
// handheld still reads a node on older firmware (scanCounted then stays false).
constexpr std::size_t detailSizeBefore = headerSize + 21, detailSize = headerSize + 25;
inline std::size_t writeDetail(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const Diagnostics& d) {
    if (room < detailSize) return 0;
    detail::header(out, Detail, network, node);
    uint8_t* p = out + headerSize;
    detail::put16(p, d.dwellMs); p[2] = d.active ? 1 : 0; detail::put16(p + 3, d.planSum); detail::put16(p + 5, d.held); detail::put16(p + 7, d.heldMost);
    detail::put32(p + 9, d.dropped); detail::put32(p + 13, d.delivered); detail::put32(p + 17, d.retries); detail::put32(p + 21, d.scanOver);
    return detailSize;
}
inline bool readDetail(const uint8_t* frame, std::size_t length, Diagnostics& out) {
    if (!frame || (length != detailSize && length != detailSizeBefore) || frame[3] != Detail) return false;
    const uint8_t* p = frame + headerSize;
    if (p[2] > 1) return false;
    out.dwellMs = detail::get16(p); out.active = p[2] != 0; out.planSum = detail::get16(p + 3); out.held = detail::get16(p + 5); out.heldMost = detail::get16(p + 7);
    out.dropped = detail::get32(p + 9); out.delivered = detail::get32(p + 13); out.retries = detail::get32(p + 17);
    out.scanCounted = length == detailSize; out.scanOver = out.scanCounted ? detail::get32(p + 21) : 0;
    return true;
}

// --- Activity: a count, then for each channel its number, frames, strongest and time listened.
constexpr std::size_t activityEach = 6, activityMost = (maxFrame - headerSize - 1) / activityEach;
// Writes as many of `counts` as fit and returns the frame's length, or 0 with no room for the
// header. `written` says how many went in.
inline std::size_t writeActivity(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const ChannelCount* counts, std::size_t count, std::size_t* written = nullptr) {
    if (room > maxFrame) room = maxFrame;
    if (room < headerSize + 1) return 0;
    detail::header(out, Activity, network, node);
    std::size_t n = 0; uint8_t* p = out + headerSize + 1;
    for (; n < count && n < activityMost && headerSize + 1 + (n + 1) * activityEach <= room; ++n, p += activityEach) {
        p[0] = counts[n].channel; detail::put16(p + 1, counts[n].frames); p[3] = static_cast<uint8_t>(counts[n].strongest); detail::put16(p + 4, counts[n].listenedMs);
    }
    out[headerSize] = static_cast<uint8_t>(n);
    if (written) *written = n;
    return headerSize + 1 + n * activityEach;
}
// False for a frame that is not this kind, lies about its length, names no channel, does not
// give its channels lowest first and once each, or is more than `out` has room for.
inline bool readActivity(const uint8_t* frame, std::size_t length, ChannelCount* out, std::size_t room, std::size_t& count) {
    if (!frame || length < headerSize + 1 || length > maxFrame || frame[3] != Activity) return false;
    const std::size_t n = frame[headerSize];
    if (n > activityMost || n > room || length != headerSize + 1 + n * activityEach) return false;
    const uint8_t* p = frame + headerSize + 1;
    for (std::size_t i = 0; i < n; ++i, p += activityEach) {
        if (!p[0] || p[0] > ChannelTally::highest || (i && p[0] <= out[i - 1].channel)) return false;
        out[i].channel = p[0]; out[i].frames = detail::get16(p + 1); out[i].strongest = static_cast<int8_t>(p[3]); out[i].listenedMs = detail::get16(p + 4);
    }
    count = n;
    return true;
}

// Scan counters are sampled before deduplication and network delivery. A later
// snapshot covers lost reports. Unsigned 32-bit counters wrap independently.
struct ScanCounts {
    uint32_t attempts = 0, zeroApScans = 0, apsReturned = 0;
    void record(bool success, uint16_t returned) {
        ++attempts;
        if (success) {
            if (!returned) ++zeroApScans;
            apsReturned += returned;
        }
    }
};
constexpr size_t scanRowSize = 13;
class ScanTotalsReader {
public:
    bool begin(const uint8_t* frame, size_t length) {
        next_ = end_ = nullptr;
        if (!frame || length <= headerSize || length > maxFrame || frame[3] != ScanTotals) return false;
        const auto* rows = frame + headerSize + 1;
        const size_t count = frame[headerSize];
        if (!count || length != headerSize + 1 + count * scanRowSize) return false;
        uint8_t previous = 0;
        for (size_t i = 0; i < count; ++i) {
            const uint8_t channel = rows[i * scanRowSize];
            if (channel <= previous || channel > ChannelTally::highest) return false;
            previous = channel;
        }
        next_ = rows; end_ = frame + length;
        return true;
    }
    bool next(uint8_t& channel, ScanCounts& counts) {
        if (next_ == end_) return false;
        channel = next_[0];
        counts = {detail::get32(next_+1), detail::get32(next_+5), detail::get32(next_+9)};
        next_ += scanRowSize;
        return true;
    }
private:
    const uint8_t* next_ = nullptr;
    const uint8_t* end_ = nullptr;
};

// Called by the node loop alone. Pending bits survive failed deliveries.
// Clearing one transmitted page leaves other channels ready for the next page.
class ScanTotalsLog {
public:
    void record(uint8_t channel, bool success, uint16_t returned) {
        if (!channel || channel > ChannelTally::highest) return;
        counts_[channel].record(success, returned);
        pending_[channel] = true;
    }
    void includePlan(const Plan& plan) {
        for (size_t i = 0; i < plan.count && i < Plan::most; ++i) {
            const auto c = plan.channels[i];
            if (c && c <= ChannelTally::highest) pending_[c] = true;
        }
    }
    size_t write(uint8_t* out, size_t room, uint8_t network, const uint8_t node[3]) const {
        if (room > maxFrame) room = maxFrame;
        if (room < headerSize + 1 + scanRowSize) return 0;
        detail::header(out, ScanTotals, network, node);
        uint8_t count = 0;
        size_t used = headerSize + 1;
        size_t first = nextChannel_;
        while (first <= ChannelTally::highest && !pending_[first]) ++first;
        if (first > ChannelTally::highest) first = 1;
        for (size_t c = first; c <= ChannelTally::highest && used + scanRowSize <= room; ++c) {
            if (!pending_[c]) continue;
            uint8_t* row = out + used;
            row[0] = static_cast<uint8_t>(c);
            detail::put32(row+1, counts_[c].attempts);
            detail::put32(row+5, counts_[c].zeroApScans);
            detail::put32(row+9, counts_[c].apsReturned);
            used += scanRowSize; ++count;
        }
        out[headerSize] = count;
        return count ? used : 0;
    }
    void delivered(const uint8_t* sent) {
        for (size_t i = 0; i < sent[headerSize]; ++i)
        {
            const uint8_t c = sent[headerSize + 1 + i * scanRowSize];
            pending_[c] = false;
            nextChannel_ = c + 1;
        }
    }
private:
    size_t nextChannel_ = 1;
    ScanCounts counts_[ChannelTally::highest + 1]{};
    bool pending_[ChannelTally::highest + 1]{};
};

// --- Devices: a count, then each device: a byte that is 1 for a probe and 0 for a client,
// its address, signal and channel; then a client's network, or the length of the name a probe
// asked for and the name.
class DevicesWriter {
public:
    DevicesWriter(uint8_t* out, std::size_t room) : out_(out), room_(room < maxFrame ? room : maxFrame) {}
    bool begin(uint8_t network, const uint8_t node[3]) {
        if (room_ < headerSize + 1) return false;
        detail::header(out_, Devices, network, node);
        out_[headerSize] = 0; used_ = headerSize + 1; count_ = 0;
        return true;
    }
    // False when it does not fit: send what there is and begin another.
    bool add(const HeardDevice& d) {
        const std::size_t name = d.probe ? strnlen(d.asked, 12) : 0, size = 9 + (d.probe ? 1 + name : 6);
        if (!used_ || count_ == 255 || used_ + size > room_) return false;
        uint8_t* p = out_ + used_;
        p[0] = d.probe ? 1 : 0; memcpy(p + 1, d.address, 6); p[7] = static_cast<uint8_t>(d.signal); p[8] = d.channel;
        if (d.probe) { p[9] = static_cast<uint8_t>(name); memcpy(p + 10, d.asked, name); }
        else memcpy(p + 9, d.network, 6);
        used_ += size; out_[headerSize] = ++count_;
        return true;
    }
    uint8_t count() const { return count_; }
    std::size_t size() const { return used_; }
private:
    uint8_t* out_; std::size_t room_, used_ = 0; uint8_t count_ = 0;
};
class DevicesReader {
public:
    bool begin(const uint8_t* frame, std::size_t length) {
        if (!frame || length < headerSize + 1 || length > maxFrame || frame[3] != Devices) return false;
        frame_ = frame; length_ = length; at_ = headerSize + 1; left_ = frame[headerSize]; bad_ = false;
        return true;
    }
    uint8_t remaining() const { return left_; }
    // The next device. False at the end, and false (with bad() true) if the frame lies about itself.
    bool next(HeardDevice& out) {
        if (!left_) return false;
        auto lie = [&] { bad_ = true; left_ = 0; return false; };
        if (at_ + 9 > length_) return lie();
        const uint8_t* p = frame_ + at_;
        if (p[0] > 1) return lie();
        out = HeardDevice{}; out.probe = p[0] == 1; memcpy(out.address, p + 1, 6); out.signal = static_cast<int8_t>(p[7]); out.channel = p[8];
        if (out.probe) {
            if (at_ + 10 > length_ || p[9] > 12 || at_ + 10 + p[9] > length_) return lie();
            memcpy(out.asked, p + 10, p[9]); out.asked[p[9]] = 0; at_ += 10 + p[9];
        } else {
            if (at_ + 15 > length_) return lie();
            memcpy(out.network, p + 9, 6); at_ += 15;
        }
        --left_;
        if (!left_ && at_ != length_) bad_ = true;          // Bytes left over: not a frame this wrote.
        return true;
    }
    bool bad() const { return bad_; }
private:
    const uint8_t* frame_ = nullptr; std::size_t length_ = 0, at_ = 0; uint8_t left_ = 0; bool bad_ = false;
};

// --- Bluetooth: a count, then each device: its address; a byte of marks (1 a random address,
// 2 its name is a shortened one, 4 its first service is one it advertises data for, 8 it
// advertised that it takes connections); signal;
// the maker's number and the two bytes after it; how many services and each; the length of
// its name and the name, whole (to bleNameMost; 12 before the mark for taking connections).
class BluetoothWriter {
public:
    BluetoothWriter(uint8_t* out, std::size_t room) : out_(out), room_(room < maxFrame ? room : maxFrame) {}
    bool begin(uint8_t network, const uint8_t node[3]) {
        if (room_ < headerSize + 1) return false;
        detail::header(out_, Bluetooth, network, node);
        out_[headerSize] = 0; used_ = headerSize + 1; count_ = 0;
        return true;
    }
    // False when it does not fit: send what there is and begin another.
    bool add(const BleHeard& d) {
        const std::size_t services = d.serviceCount(), name = strnlen(d.name, bleNameMost), size = 14 + 2 * services + name;
        if (!used_ || count_ == 255 || used_ + size > room_) return false;
        uint8_t* p = out_ + used_;
        memcpy(p, d.address, 6);
        p[6] = static_cast<uint8_t>((d.randomAddress ? 1 : 0) | (d.shortenedName ? 2 : 0) | (d.serviceFromData && services ? 4 : 0) | (d.connectable ? 8 : 0));
        p[7] = static_cast<uint8_t>(d.signal); detail::put16(p + 8, d.company); detail::put16(p + 10, d.makerData);
        p[12] = static_cast<uint8_t>(services);
        for (std::size_t i = 0; i < services; ++i) detail::put16(p + 13 + 2 * i, d.services[i]);
        p[13 + 2 * services] = static_cast<uint8_t>(name); memcpy(p + 14 + 2 * services, d.name, name);
        used_ += size; out_[headerSize] = ++count_;
        return true;
    }
    uint8_t count() const { return count_; }
    std::size_t size() const { return used_; }
private:
    uint8_t* out_; std::size_t room_, used_ = 0; uint8_t count_ = 0;
};
class BluetoothReader {
public:
    bool begin(const uint8_t* frame, std::size_t length) {
        if (!frame || length < headerSize + 1 || length > maxFrame || frame[3] != Bluetooth) return false;
        frame_ = frame; length_ = length; at_ = headerSize + 1; left_ = frame[headerSize]; bad_ = false;
        return true;
    }
    uint8_t remaining() const { return left_; }
    // The next device. False at the end, and false (with bad() true) if the frame lies about itself.
    bool next(BleHeard& out) {
        if (!left_) return false;
        auto lie = [&] { bad_ = true; left_ = 0; return false; };
        if (at_ + 14 > length_) return lie();
        const uint8_t* p = frame_ + at_;
        const std::size_t services = p[12];
        if (p[6] > 15 || services > BleHeard::servicesMost || at_ + 14 + 2 * services > length_) return lie();
        const std::size_t name = p[13 + 2 * services];
        if (name > bleNameMost || at_ + 14 + 2 * services + name > length_ || ((p[6] & 4) && !services)) return lie();
        if (left_ == 1 && at_ + 14 + 2 * services + name != length_) return lie();   // Bytes left over: not a frame this wrote.
        out = BleHeard{};
        memcpy(out.address, p, 6); out.randomAddress = p[6] & 1; out.shortenedName = p[6] & 2; out.serviceFromData = p[6] & 4; out.connectable = p[6] & 8;
        out.signal = static_cast<int8_t>(p[7]); out.company = detail::get16(p + 8); out.makerData = detail::get16(p + 10);
        for (std::size_t i = 0; i < services; ++i) { out.services[i] = detail::get16(p + 13 + 2 * i); if (!out.services[i]) return lie(); }
        memcpy(out.name, p + 14 + 2 * services, name); out.name[name] = 0;
        if (strnlen(out.name, bleNameMost) != name) return lie();   // A nought inside the name: not one this wrote.
        at_ += 14 + 2 * services + name; --left_;
        return true;
    }
    bool bad() const { return bad_; }
private:
    const uint8_t* frame_ = nullptr; std::size_t length_ = 0, at_ = 0; uint8_t left_ = 0; bool bad_ = false;
};

// --- Update: the board, the build, the size, the SHA-256, the signature, the port, then the
// network's name and its passphrase, each after its length.
struct Offer {
    uint8_t board = 0;                     // Which board the image is for: the product's own numbers, never 0.
    uint16_t build = 0;                    // The image's build number: a node takes only one above its own.
    uint32_t size = 0;                     // The image's length in bytes.
    uint8_t sha256[32]{};                  // Of the whole image.
    uint8_t signature[64]{};               // Over signedBytes(): r then s, 32 bytes each, high byte first.
    uint16_t port = 0;                     // On the gateway of the network below.
    char network[33]{};                    // Where the image is served: 1 to 32 letters.
    char passphrase[64]{};                 // None (an open network), or 8 to 63 letters.
};
// What the signature is over: these four letters, then the board, the build, the size and the
// SHA-256 as the frame carries them. Not the network: that changes with every run, and an
// image fetched from the wrong place fails its SHA-256.
constexpr std::size_t signedSize = 4 + 1 + 2 + 4 + 32;
inline void signedBytes(const Offer& o, uint8_t out[signedSize]) {
    out[0] = 'S'; out[1] = 'N'; out[2] = 'U'; out[3] = '1';
    out[4] = o.board; detail::put16(out + 5, o.build); detail::put32(out + 7, o.size); memcpy(out + 11, o.sha256, 32);
}
constexpr std::size_t updateFixed = 1 + 2 + 4 + 32 + 64 + 2;
inline std::size_t writeUpdate(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const Offer& o) {
    const std::size_t name = strnlen(o.network, sizeof o.network), pass = strnlen(o.passphrase, sizeof o.passphrase);
    const std::size_t size = headerSize + updateFixed + 1 + name + 1 + pass;
    if (room > maxFrame) room = maxFrame;
    if (room < size || !o.board || !o.build || !o.size || !o.port || !name || name > 32 || (pass && (pass < 8 || pass > 63))) return 0;
    detail::header(out, Update, network, node);
    uint8_t* p = out + headerSize;
    p[0] = o.board; detail::put16(p + 1, o.build); detail::put32(p + 3, o.size); memcpy(p + 7, o.sha256, 32); memcpy(p + 39, o.signature, 64);
    detail::put16(p + 103, o.port);
    p[105] = static_cast<uint8_t>(name); memcpy(p + 106, o.network, name);
    p[106 + name] = static_cast<uint8_t>(pass); memcpy(p + 107 + name, o.passphrase, pass);
    return size;
}
// False for a frame that is not this kind, lies about its length, names no board, build, size
// or port, or gives a name or passphrase no network could have (or one with a nought inside).
inline bool readUpdate(const uint8_t* frame, std::size_t length, Offer& out) {
    if (!frame || length < headerSize + updateFixed + 2 || length > maxFrame || frame[3] != Update) return false;
    const uint8_t* p = frame + headerSize;
    const std::size_t name = p[105];
    if (!name || name > 32 || length < headerSize + updateFixed + 2 + name) return false;
    const std::size_t pass = p[106 + name];
    if ((pass && (pass < 8 || pass > 63)) || length != headerSize + updateFixed + 2 + name + pass) return false;
    Offer o;
    o.board = p[0]; o.build = detail::get16(p + 1); o.size = detail::get32(p + 3); memcpy(o.sha256, p + 7, 32); memcpy(o.signature, p + 39, 64);
    o.port = detail::get16(p + 103);
    memcpy(o.network, p + 106, name); memcpy(o.passphrase, p + 107 + name, pass);
    if (!o.board || !o.build || !o.size || !o.port || strnlen(o.network, 33) != name || strnlen(o.passphrase, 64) != pass) return false;
    out = o;
    return true;
}

// --- Updated: which board the node is, the step, the build the step is about, and how much
// of the image it has.
enum UpdateStep : uint8_t {
    // On the way.
    Taken = 1,                             // The offer is good and the node is going to fetch.
    Fetched = 2,                           // Written whole, size and SHA-256 right: the node restarts into it.
    Kept = 3,                              // The new image ran, reached its handheld, and is now the one that starts.
    WentBack = 4,                          // The new image did not keep, and the one before it is running.
    // The offer was refused, and nothing was written.
    WrongBoard = 16, NotNewer = 17, BadSignature = 18, TooLarge = 19,
    // It was taken and failed. The image that was running still is, and still starts.
    NotJoined = 32,                        // The network named could not be joined.
    NotFetched = 33,                       // No connection, or it ended early.
    NotTheSame = 34,                       // Another size, or another SHA-256, than the offer's.
    NotWritten = 35,                       // The flash would not take it, or the image is not one this chip starts.
};
struct UpdateState {
    uint8_t board = 0;                     // Which board this node is.
    uint8_t step = 0;                      // An UpdateStep.
    uint16_t build = 0;                    // The build offered; for Kept and WentBack, the build now running.
    uint32_t received = 0;                 // Bytes of the image the node has.
};
constexpr std::size_t updatedSize = headerSize + 8;
inline bool updateStep(uint8_t step) { return (step >= Taken && step <= WentBack) || (step >= WrongBoard && step <= TooLarge) || (step >= NotJoined && step <= NotWritten); }
inline std::size_t writeUpdated(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const UpdateState& s) {
    if (room < updatedSize || !s.board || !updateStep(s.step)) return 0;
    detail::header(out, Updated, network, node);
    uint8_t* p = out + headerSize;
    p[0] = s.board; p[1] = s.step; detail::put16(p + 2, s.build); detail::put32(p + 4, s.received);
    return updatedSize;
}
inline bool readUpdated(const uint8_t* frame, std::size_t length, UpdateState& out) {
    if (!frame || length != updatedSize || frame[3] != Updated) return false;
    const uint8_t* p = frame + headerSize;
    if (!p[0] || !updateStep(p[1])) return false;
    out.board = p[0]; out.step = p[1]; out.build = detail::get16(p + 2); out.received = detail::get32(p + 4);
    return true;
}

} // namespace skateboard::core::nodelink
