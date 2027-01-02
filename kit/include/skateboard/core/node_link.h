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
//   Radio   node to handheld, after a Hello: which board the node is, and what its radio has
//           (Wi-Fi on 2.4, 5 and 6 GHz, Bluetooth LE and Classic, 802.15.4). Every node before
//           this kind had Wi-Fi on 2.4 and 5 GHz and Bluetooth LE, and a node that never sends
//           one is taken to have those (radioBefore). A handheld from before it refuses the
//           frame and deals as it did, so a node without 5 GHz must go on leaving the channels
//           it is given and has not got.
//
//   Chip    node to handheld, after a Hello: how the chip itself is. Its temperature, so far. A node
//           from before this kind never sends one, and its temperature is then not said; a
//           handheld from before it refuses the frame and deals as it did.
//
//   Position  handheld to whoever listens, addressed to no one: where it is, how fast and which
//           way it is going, and a few counts of what it has. For a board that shows a ride
//           as it happens and sends nothing itself. A node, or a handheld from before this
//           kind, refuses it and carries on. With no key (core/node_lock.h) it goes in the clear, as every frame then does:
//           anyone in range who knows this form reads where the sender is, so a product sends
//           it only where its owner has chosen to.
//
//   Handheld  the same, now and then beside its Position: how the handheld itself is. Its firmware's number, how
//           warm its chip is, how long it has been up, and how its sweeps and its sends go.
//
//   Alerts  a board that manages nodes to whoever listens, addressed to no one: what it has just told its
//           holder of, a few at a time, each with a number of its own so that one heard twice is told once.
//           For a handheld riding beside it whose nodes hand what they hear to that board and not to it.
//           Nobody answers, so the sender says each one several times. A node, or a handheld from before
//           this kind, refuses it and carries on. Locked or in the clear as the rest: it names what was heard.
//
//   Standing  a board that manages to one node, with the Assign that answers its Hello: how much that
//           board wants nodes. Off: it manages nothing, and a node that still says Hello to it is to look
//           for another. On: it takes a node that has no one. Take all: it takes a node from a board that
//           is only on. What a node does with it is the product's; the usual is to work for the higher
//           standing and, between equals, to stay where it is. A board from before this kind never sends
//           one and is taken to be on (standingBefore); a node from before it refuses the frame and works
//           for whoever last sent it an Assign, as it did.
//   Claim   a board that manages to one node: the number of the fleet the node is to belong to, 1 to 254,
//           or 0 to let it go. That number is the network every frame starts with, so a node that has
//           taken one speaks and listens on it alone, and is deaf to a board of another number and unseen
//           by it. A claim goes on the network the node is on now: 0 to an open node, the fleet's own to
//           let one go. It is an identifier and not a secret, and nothing here signs it. A node from
//           before this kind refuses the frame and stays open.
//   Looking  node to everyone, every so often while it works for a board: the standing of that board, so
//           that a board of a higher standing may answer with its own and have the node. A board of the
//           same standing or a lower one says nothing, and so does one from before this kind, which
//           refuses the frame: a node that looks is no more seen by them than one that does not. The
//           node's own board answers too if the node has its standing wrong. A node with no board does
//           not look: it says its Hello to everyone, as it always has.
//
//   Lend    a board that manages to one node, with the Assign that answers its Hello: leave the round and sit
//           on one channel for the board, which has no radio to spare for it or none that reaches it. What
//           for (to follow one address's signal, so far), where, how long to stay away between two visits to
//           the meeting channel, and for how many seconds this saying holds. The board says it again at every
//           visit for as long as it wants the node; a node that hears no saying for that long goes back to
//           its plan by itself. A saying that asks for nothing gives the node back at once. Each asking has a
//           number: the same number again is the same asking. A node from before this kind refuses the frame
//           and goes on with its round, and never sends a Lent: the board knows by that, and by the build in
//           the node's Hello.
//   Lent    node to the board it works for, at each visit while it is lent and once when that ends: which
//           asking, and what came of it (sitting, ended and why, or refused and why). A board from before
//           this kind refuses it.
//   Readings  node to the board, at each visit while it follows an address: the frames that address sent
//           while the node sat on its channel, each with its strength and how long before this frame it was
//           heard, oldest first. The node's clock is not the board's, so a reading's time is an age; the
//           board takes it off its own clock. A board from before this kind refuses it.
//   Classic  node to the board it works for: Bluetooth Classic devices that answered its inquiry since its last
//           visit (core/classic_heard.h). Sent only by a node told to inquire: an Assign for Bluetooth that says so
//           too, which goes only to a node whose Radio frame says Classic. An inquiry transmits, to everyone and
//           with nothing of the sender's in it; no device is asked its name. A node from before this refuses that
//           Assign and carries on as it was; a board from before it refuses these frames.
//   Drone   node to the board it works for: what a drone it heard broadcasts of itself, Remote ID, as it came: the
//           address it was sent from, then up to four of its messages (core/remote_id.h). For the board to read as
//           it reads its own hearing, since a node's other frames carry a drone's address and a mark, and nothing it
//           says. A node or board from before this kind never sends it, or refuses it and carries on.
//
// A frame of another version, another network or another shape is refused whole. Numbers of
// more than a byte go low byte first.
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/channel_activity.h"
#include "skateboard/core/classic_heard.h"
#include "skateboard/core/heard_devices.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core::nodelink {

constexpr uint8_t version = 2;            // 2: a Hello also says why and how often the node has started.
constexpr std::size_t maxFrame = 250, headerSize = 8;
constexpr uint8_t reportChannel = 1;       // Where a node and its handheld meet. The handheld stays here.
enum Kind : uint8_t { Hello = 1, Report = 2, Assign = 3, Detail = 4, Activity = 5, Devices = 6, ScanTotals = 7, Bluetooth = 8, Update = 9, Updated = 10, Radio = 11, Position = 12, Drive = 13, Chip = 14, Alerts = 15, Standing = 16, Claim = 17, Looking = 18, Lend = 19, Lent = 20, Readings = 21, Rows = 22, Classic = 23, Handheld = 24, Drone = 25 };
constexpr uint8_t lastKind = Drone;        // The last kind there is: one past it is refused, as a board from before a kind refuses that kind.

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
    bool inquire = false;                  // With `bluetooth`: inquire for Classic devices too, whether the LE scan asks or listens.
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
    if (frame[3] < Hello || frame[3] > lastKind || frame[4] != network) return false;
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
    // One byte says how: 0 listen, 1 ask, and for Bluetooth 2 ask, 3 listen, 4 ask and inquire for Classic, 5 listen and inquire.
    detail::put16(p, plan.dwellMs); p[2] = static_cast<uint8_t>(plan.bluetooth ? (plan.active ? 2 : 3) + (plan.inquire ? 2 : 0) : (plan.active ? 1 : 0)); p[3] = plan.count; memcpy(p + 4, plan.channels, plan.count);
    return size;
}
inline bool readAssign(const uint8_t* frame, std::size_t length, Plan& out) {
    if (length < headerSize + 4 || frame[3] != Assign) return false;
    const uint8_t* p = frame + headerSize;
    if (p[3] > Plan::most || length != headerSize + 4 + p[3] || p[2] > 5) return false;
    out.dwellMs = detail::get16(p); out.bluetooth = p[2] >= 2; out.active = p[2] == 1 || p[2] == 2 || p[2] == 4; out.inquire = p[2] >= 4; out.count = p[3]; memcpy(out.channels, p + 4, p[3]);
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

// --- Classic: a count, then each device: its address; a byte of marks (1 its name is a shortened one or was
// cut, 2 the answer gave its class, 4 the answer gave its level); its level; its class of device, three bytes;
// the length of its name and the name (to bleNameMost), empty when the answer carried none.
class ClassicWriter {
public:
    static constexpr std::size_t fixed = 12;
    ClassicWriter(uint8_t* out, std::size_t room) : out_(out), room_(room < maxFrame ? room : maxFrame) {}
    bool begin(uint8_t network, const uint8_t node[3]) {
        if (room_ < headerSize + 1) return false;
        detail::header(out_, Classic, network, node);
        out_[headerSize] = 0; used_ = headerSize + 1; count_ = 0;
        return true;
    }
    // False when it does not fit: send what there is and begin another.
    bool add(const ClassicHeard& d) {
        const std::size_t name = strnlen(d.name, bleNameMost), size = fixed + name;
        if (!used_ || count_ == 255 || used_ + size > room_) return false;
        uint8_t* p = out_ + used_;
        memcpy(p, d.address, 6);
        p[6] = static_cast<uint8_t>((d.shortenedName ? 1 : 0) | (d.classKnown ? 2 : 0) | (d.signalKnown ? 4 : 0));
        p[7] = static_cast<uint8_t>(d.signalKnown ? d.signal : 0);
        const uint32_t kind = d.classKnown ? d.deviceClass & 0xFFFFFFu : 0;
        p[8] = static_cast<uint8_t>(kind); p[9] = static_cast<uint8_t>(kind >> 8); p[10] = static_cast<uint8_t>(kind >> 16);
        p[11] = static_cast<uint8_t>(name); memcpy(p + fixed, d.name, name);
        used_ += size; out_[headerSize] = ++count_;
        return true;
    }
    uint8_t count() const { return count_; }
    std::size_t size() const { return used_; }
private:
    uint8_t* out_; std::size_t room_, used_ = 0; uint8_t count_ = 0;
};
class ClassicReader {
public:
    bool begin(const uint8_t* frame, std::size_t length) {
        if (!frame || length < headerSize + 1 || length > maxFrame || frame[3] != Classic) return false;
        frame_ = frame; length_ = length; at_ = headerSize + 1; left_ = frame[headerSize]; bad_ = false;
        return true;
    }
    uint8_t remaining() const { return left_; }
    // The next device. False at the end, and false (with bad() true) if the frame lies about itself.
    bool next(ClassicHeard& out) {
        if (!left_) return false;
        auto lie = [&] { bad_ = true; left_ = 0; return false; };
        if (at_ + ClassicWriter::fixed > length_) return lie();
        const uint8_t* p = frame_ + at_;
        const std::size_t name = p[11], size = ClassicWriter::fixed + name;
        if (p[6] > 7 || name > bleNameMost || at_ + size > length_) return lie();
        if (left_ == 1 && at_ + size != length_) return lie();        // Bytes left over: not a frame this wrote.
        out = ClassicHeard{};
        memcpy(out.address, p, 6); out.shortenedName = p[6] & 1; out.classKnown = p[6] & 2; out.signalKnown = p[6] & 4;
        out.signal = static_cast<int8_t>(p[7]);
        out.deviceClass = static_cast<uint32_t>(p[8]) | static_cast<uint32_t>(p[9]) << 8 | static_cast<uint32_t>(p[10]) << 16;
        memcpy(out.name, p + ClassicWriter::fixed, name); out.name[name] = 0;
        if (strnlen(out.name, bleNameMost) != name) return lie();     // A nought inside the name: not one this wrote.
        if ((!out.classKnown && out.deviceClass) || (!out.signalKnown && out.signal)) return lie();
        at_ += size; --left_;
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

// --- Radio: the board, then what its radio has. Two bytes, and no more or fewer.
enum RadioMark : uint8_t {
    Wifi24Ghz = 1, Wifi5Ghz = 2, Wifi6Ghz = 4,
    BluetoothLe = 8, BluetoothClassic = 16,
    Radio802154 = 32,
};
// What a node that has never said is taken to have: what every node had before this kind.
constexpr uint8_t radioBefore = Wifi24Ghz | Wifi5Ghz | BluetoothLe;
struct RadioHas {
    uint8_t board = 0;                     // Which board this node is, by the product's own numbers, as an Update names it. Never 0.
    uint8_t marks = radioBefore;           // RadioMark, added up. A mark with no meaning yet is kept, and neither refused nor acted on.
};
constexpr std::size_t radioSize = headerSize + 2;
inline std::size_t writeRadio(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const RadioHas& r) {
    if (room < radioSize || !r.board) return 0;
    detail::header(out, Radio, network, node);
    out[headerSize] = r.board; out[headerSize + 1] = r.marks;
    return radioSize;
}
// False for a frame that is not this kind, is not this long, or names no board. Marks this
// reader does not know come out as they went in: a handheld older than a node must not take
// the node for one from before this kind because of them.
inline bool readRadio(const uint8_t* frame, std::size_t length, RadioHas& out) {
    if (!frame || length != radioSize || frame[3] != Radio || !frame[headerSize]) return false;
    out.board = frame[headerSize]; out.marks = frame[headerSize + 1];
    return true;
}
// Whether a radio with these marks can be on this Wi-Fi channel, as a plan names channels:
// 1 to 14 are 2.4 GHz and 32 to 177 are 5 GHz. A plan has no way to name a 6 GHz channel yet.
constexpr bool radioCovers(uint8_t marks, uint8_t channel) {
    return channel >= 1 && channel <= 14 ? (marks & Wifi24Ghz) != 0 : channel >= 32 && channel <= 177 ? (marks & Wifi5Ghz) != 0 : false;
}

// --- Position: where the handheld is and what it has, in thirty-three bytes and no more or fewer.
enum PositionMark : uint8_t {
    HasFix = 1,                            // The latitude and longitude are a position, and `ageTenths` is its age.
    HasTime = 2,                           // `utc` is the receiver's own time.
    HasSpeed = 4, HasCourse = 8,           // The receiver said how fast and which way.
    Recording = 16,                        // The sender is recording.
};
struct PositionNow {
    uint8_t marks = 0;                     // PositionMark, added up. A mark with no meaning yet is kept, and neither refused nor acted on.
    int32_t latitudeE7 = 0, longitudeE7 = 0;   // Degrees times ten million, north and east positive. Zero without a fix.
    uint8_t ageTenths = 0;                 // How old the position is, in tenths of a second; 255 is that or more.
    uint16_t speedCms = 0;                 // Over the ground, in centimetres a second.
    uint16_t courseCdeg = 0;               // Over the ground, in hundredths of a degree from north, under 36000.
    uint8_t satellites = 0, hdopTenths = 0;    // Used in the solution; its spread in tenths (0: not said, 255: that or more).
    uint32_t utc = 0;                      // Seconds since 1970, UTC.
    uint16_t sequence = 0;                 // One more with each frame, so a listener can count what it missed.
    uint32_t networks = 0, bluetooth = 0;  // What the sender holds now: Wi-Fi networks and Bluetooth devices.
    uint16_t alerts = 0;                   // Alerts it has told.
    uint8_t nodes = 0;                     // Nodes working for it now.
};
constexpr std::size_t positionSize = headerSize + 33;
constexpr int32_t latitudeMostE7 = 900000000, longitudeMostE7 = 1800000000;
constexpr uint16_t courseEnd = 36000;
// Degrees to and from the frame's whole numbers, to the nearest. Outside a half turn it is held at the end.
inline int32_t degreesE7(double degrees) {
    const double scaled = degrees * 1e7;
    if (!(scaled > -1800000000.5)) return -longitudeMostE7;
    if (!(scaled < 1800000000.5)) return longitudeMostE7;
    return static_cast<int32_t>(scaled < 0 ? scaled - 0.5 : scaled + 0.5);
}
constexpr double degreesOf(int32_t e7) { return e7 / 1e7; }
// Whether what is marked as present could be so: a place on the globe, a course under a full turn.
constexpr bool positionHolds(const PositionNow& p) {
    return (!(p.marks & HasFix) || (p.latitudeE7 >= -latitudeMostE7 && p.latitudeE7 <= latitudeMostE7
                                    && p.longitudeE7 >= -longitudeMostE7 && p.longitudeE7 <= longitudeMostE7))
        && (!(p.marks & HasCourse) || p.courseCdeg < courseEnd);
}
// Zero if there is no room or what is marked could not be so. What is not marked goes as zero,
// whatever the sender left there: a place from before the fix was lost is not sent.
inline std::size_t writePosition(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const PositionNow& p) {
    if (room < positionSize || !positionHolds(p)) return 0;
    detail::header(out, Position, network, node);
    uint8_t* b = out + headerSize;
    const bool fix = p.marks & HasFix;
    b[0] = p.marks;
    detail::put32(b + 1, fix ? static_cast<uint32_t>(p.latitudeE7) : 0); detail::put32(b + 5, fix ? static_cast<uint32_t>(p.longitudeE7) : 0);
    b[9] = fix ? p.ageTenths : 0;
    detail::put16(b + 10, p.marks & HasSpeed ? p.speedCms : 0); detail::put16(b + 12, p.marks & HasCourse ? p.courseCdeg : 0);
    b[14] = p.satellites; b[15] = p.hdopTenths;
    detail::put32(b + 16, p.marks & HasTime ? p.utc : 0);
    detail::put16(b + 20, p.sequence);
    detail::put32(b + 22, p.networks); detail::put32(b + 26, p.bluetooth);
    detail::put16(b + 30, p.alerts); b[32] = p.nodes;
    return positionSize;
}
// False for a frame that is not this kind, is not this long, or says what could not be so.
// Marks this reader does not know come out as they went in.
inline bool readPosition(const uint8_t* frame, std::size_t length, PositionNow& out) {
    if (!frame || length != positionSize || frame[3] != Position) return false;
    const uint8_t* b = frame + headerSize;
    PositionNow p;
    p.marks = b[0];
    p.latitudeE7 = static_cast<int32_t>(detail::get32(b + 1)); p.longitudeE7 = static_cast<int32_t>(detail::get32(b + 5));
    p.ageTenths = b[9];
    p.speedCms = detail::get16(b + 10); p.courseCdeg = detail::get16(b + 12);
    p.satellites = b[14]; p.hdopTenths = b[15];
    p.utc = detail::get32(b + 16); p.sequence = detail::get16(b + 20);
    p.networks = detail::get32(b + 22); p.bluetooth = detail::get32(b + 26);
    p.alerts = detail::get16(b + 30); p.nodes = b[32];
    if (!positionHolds(p)) return false;
    // What is not marked is not there, whatever the bytes say.
    if (!(p.marks & HasFix)) { p.latitudeE7 = p.longitudeE7 = 0; p.ageTenths = 0; }
    if (!(p.marks & HasSpeed)) p.speedCms = 0;
    if (!(p.marks & HasCourse)) p.courseCdeg = 0;
    if (!(p.marks & HasTime)) p.utc = 0;
    out = p;
    return true;
}
// How many frames a listener missed between two it heard, by their numbers, which go round.
constexpr uint16_t positionsMissed(uint16_t before, uint16_t now) { return static_cast<uint16_t>(now - before - 1); }

// --- Drive: a manager asks one handheld to record or to stop, in three bytes. As an Assign does, the
// header names the board it is for. The asker says it again until that board's Position shows it done, so
// each asking carries a number: the same number again is the same asking, and is acted on once.
enum DriveWant : uint8_t { DriveStop = 0, DriveRecord = 1 };
struct DriveAsk {
    uint8_t want = DriveStop;              // DriveWant. One with no meaning yet is read, and not acted on.
    uint16_t asking = 0;                   // One more with each new asking, not with each saying of it.
};
constexpr std::size_t driveSize = headerSize + 3;
inline std::size_t writeDrive(uint8_t* out, std::size_t room, uint8_t network, const uint8_t to[3], const DriveAsk& a) {
    if (!out || room < driveSize) return 0;
    detail::header(out, Drive, network, to);
    out[headerSize] = a.want; detail::put16(out + headerSize + 1, a.asking);
    return driveSize;
}
// False for a frame that is not this kind or not this long.
inline bool readDrive(const uint8_t* frame, std::size_t length, DriveAsk& out) {
    if (!frame || length != driveSize || frame[3] != Drive) return false;
    out.want = frame[headerSize]; out.asking = detail::get16(frame + headerSize + 1);
    return true;
}

// --- Chip: what is said, then the temperature. Two bytes, and a reader takes more: what follows them is
// for a later reader, so that more can be said of the chip without a new kind and without a reader of
// today losing the temperature.
enum ChipMark : uint8_t {
    HasTemperature = 1,                    // `celsius` is the chip's own sensor's reading.
};
struct ChipNow {
    uint8_t marks = 0;                     // ChipMark, added up. A mark with no meaning yet is kept, and neither refused nor acted on.
    int8_t celsius = 0;                    // Whole degrees Celsius, by the chip's own sensor: the silicon, not the air round it.
};
constexpr std::size_t chipSize = headerSize + 2;
// A reading in degrees to the frame's whole number, to the nearest, held at what a byte holds.
constexpr int8_t wholeCelsius(double degrees) {
    return !(degrees > -127.5) ? int8_t(-128) : !(degrees < 126.5) ? int8_t(127) : static_cast<int8_t>(degrees < 0 ? degrees - 0.5 : degrees + 0.5);
}
// Zero if there is no room. What is not marked goes as zero, whatever the sender left there.
inline std::size_t writeChip(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const ChipNow& c) {
    if (!out || room < chipSize) return 0;
    detail::header(out, Chip, network, node);
    out[headerSize] = c.marks; out[headerSize + 1] = c.marks & HasTemperature ? static_cast<uint8_t>(c.celsius) : 0;
    return chipSize;
}
// False for a frame that is not this kind or is shorter than this. A longer one is read as far as this
// goes. Marks this reader does not know come out as they went in, and what is not marked is not there.
inline bool readChip(const uint8_t* frame, std::size_t length, ChipNow& out) {
    if (!frame || length < chipSize || length > maxFrame || frame[3] != Chip) return false;
    out.marks = frame[headerSize];
    out.celsius = out.marks & HasTemperature ? static_cast<int8_t>(frame[headerSize + 1]) : int8_t(0);
    return true;
}

// --- Handheld: how the handheld itself is, beside its Position: its firmware, how warm its chip is and how its
// work goes, in seventeen bytes. A longer one is read as far as this, so more can be said later. To whoever
// listens, as Position; a board from before this kind refuses it and carries on.
struct HandheldNow {
    uint8_t version[3]{};                  // Its firmware's number, as 0.5.1.
    ChipNow chip{};
    uint32_t upSeconds = 0, sweeps = 0;    // Since it started: seconds, and Wi-Fi sweeps finished.
    uint32_t retries = 0;                  // Frames it had to send again to hand over what it heard.
};
constexpr std::size_t handheldSize = headerSize + 17;
inline std::size_t writeHandheld(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const HandheldNow& h) {
    if (!out || room < handheldSize) return 0;
    detail::header(out, Handheld, network, node);
    uint8_t* b = out + headerSize;
    std::memcpy(b, h.version, 3); b[3] = h.chip.marks; b[4] = h.chip.marks & HasTemperature ? static_cast<uint8_t>(h.chip.celsius) : 0;
    detail::put32(b + 5, h.upSeconds); detail::put32(b + 9, h.sweeps); detail::put32(b + 13, h.retries);
    return handheldSize;
}
inline bool readHandheld(const uint8_t* frame, std::size_t length, HandheldNow& out) {
    if (!frame || length < handheldSize || length > maxFrame || frame[3] != Handheld) return false;
    const uint8_t* b = frame + headerSize;
    std::memcpy(out.version, b, 3); out.chip.marks = b[3]; out.chip.celsius = b[3] & HasTemperature ? static_cast<int8_t>(b[4]) : int8_t(0);
    out.upSeconds = detail::get32(b + 5); out.sweeps = detail::get32(b + 9); out.retries = detail::get32(b + 13);
    return true;
}

// --- Drone: the address, then Remote ID's own pack: 0xF2, the size of a message, how many, and the messages. The
// messages go as the drone sent them, so a new reading of them needs no new frame, and what follows the address can be
// handed to RemoteId::read as it is. A whole frame or none: a length that is not what the count says is refused.
constexpr std::size_t droneMessage = 25, droneMessagesMost = 4, droneFixed = headerSize + 9;
constexpr std::size_t droneSize(std::size_t count) { return droneFixed + count * droneMessage; }
// `messages`: one after another. Zero if there is no room, none of them, too many, or a pack among them.
inline std::size_t writeDrone(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const uint8_t address[6], const uint8_t* messages, std::size_t count) {
    if (!out || !messages || !count || count > droneMessagesMost || room < droneSize(count)) return 0;
    for (std::size_t i = 0; i < count; ++i) if (messages[i * droneMessage] >> 4 == 0xF) return 0;
    detail::header(out, Drone, network, node);
    uint8_t* p = out + headerSize;
    std::memcpy(p, address, 6); p[6] = 0xF2; p[7] = droneMessage; p[8] = static_cast<uint8_t>(count);
    std::memcpy(p + 9, messages, count * droneMessage);
    return droneSize(count);
}
struct DroneSaid {
    uint8_t address[6]{};
    const uint8_t* pack = nullptr;         // In the frame it was read from, and no longer than that lives.
    std::size_t size = 0;                  // The pack's, its three bytes first.
};
inline bool readDrone(const uint8_t* frame, std::size_t length, DroneSaid& out) {
    if (!frame || length < droneSize(1) || length > maxFrame || frame[3] != Drone) return false;
    const uint8_t* p = frame + headerSize;
    if (p[6] != 0xF2 || p[7] != droneMessage || !p[8] || p[8] > droneMessagesMost || length != droneSize(p[8])) return false;
    for (std::size_t i = 0; i < p[8]; ++i) if (p[9 + i * droneMessage] >> 4 == 0xF) return false;   // A pack in a pack is nobody's.
    std::memcpy(out.address, p, 6); out.pack = p + 6; out.size = length - headerSize - 6;
    return true;
}

// --- Alerts: a sum of the sender's list, a number that is one more with each frame, a count, then each alert:
// its own number, its level, which radio heard it, marks, which entry of the list it is, the address, signal
// and channel as last heard, how long ago it was told, then the length of the thing's name and the name.
enum AlertRadio : uint8_t { AlertWifi = 1, AlertBluetooth = 2, AlertWifiClient = 3 };   // A network; a Bluetooth device; a Wi-Fi device asking for a network.
enum AlertLevel : uint8_t { AlertWarn = 1, AlertHigh = 2 };
enum AlertMark : uint8_t {
    AlertRandomAddress = 1,                // The address is one the device made up, as Bluetooth devices do.
    AlertClassic = 4,                      // It was heard by Bluetooth Classic, and not on low energy. Beside AlertBluetooth.
    AlertOffList = 2,                      // `entry` is no place in the list: it is the product's own number for something told from the air itself.
};
struct Alert {
    uint16_t number = 0;                   // The telling's own: one more with each new alert, not with each saying of it.
    uint8_t level = 0;                     // An AlertLevel, never 0. One with no meaning yet is read, and the reader's to leave alone.
    uint8_t radio = 0;                     // An AlertRadio. Likewise.
    uint8_t marks = 0;                     // AlertMark, added up. A mark with no meaning yet is kept, and neither refused nor acted on.
    uint16_t entry = 0;                    // Which entry of the sender's list it matched, by the product's own numbering; 0: not said.
    uint8_t address[6]{};
    int8_t signal = 0;                     // As the sender last heard it.
    uint8_t channel = 0;                   // Likewise; 0: not known.
    uint8_t ageSeconds = 0;                // How long before this frame the sender told it; 255 is that or more.
    char name[33]{};                       // The thing's own name, as much as the sender kept; empty: none.
};
constexpr std::size_t alertsFixed = headerSize + 5, alertFixed = 17, alertNameMost = 32;
class AlertsWriter {
public:
    AlertsWriter(uint8_t* out, std::size_t room) : out_(out), room_(room < maxFrame ? room : maxFrame) {}
    // Start a frame. `list` is the sender's sum of its own list, for a listener to know whether an entry's
    // number means to it what it means to the sender; 0: not said. False if there is no room even for an empty one.
    bool begin(uint8_t network, const uint8_t node[3], uint16_t list, uint16_t sequence) {
        if (!out_ || room_ < alertsFixed) return false;
        detail::header(out_, Alerts, network, node);
        detail::put16(out_ + headerSize, list); detail::put16(out_ + headerSize + 2, sequence);
        out_[headerSize + 4] = 0; used_ = alertsFixed; count_ = 0;
        return true;
    }
    // Add one. False when it does not fit, or has no level: send what there is and begin another.
    bool add(const Alert& a) {
        const std::size_t name = strnlen(a.name, alertNameMost);
        if (!used_ || !a.level || count_ == 255 || used_ + alertFixed + name > room_) return false;
        uint8_t* p = out_ + used_;
        detail::put16(p, a.number); p[2] = a.level; p[3] = a.radio; p[4] = a.marks; detail::put16(p + 5, a.entry);
        memcpy(p + 7, a.address, 6); p[13] = static_cast<uint8_t>(a.signal); p[14] = a.channel; p[15] = a.ageSeconds;
        p[16] = static_cast<uint8_t>(name); memcpy(p + 17, a.name, name);
        used_ += alertFixed + name; out_[headerSize + 4] = ++count_;
        return true;
    }
    uint8_t count() const { return count_; }
    std::size_t size() const { return used_; }          // The frame's length, to send.
private:
    uint8_t* out_; std::size_t room_, used_ = 0; uint8_t count_ = 0;
};
class AlertsReader {
public:
    // False for a frame that is not this kind or lies about itself anywhere: every alert is looked over
    // before the first is given, so a frame is taken whole or not at all. An alert with no level, a name
    // longer than a name can be or with a nought inside it, and bytes left over are each a lie.
    bool begin(const uint8_t* frame, std::size_t length) {
        left_ = 0;
        if (!frame || length < alertsFixed || length > maxFrame || frame[3] != Alerts) return false;
        std::size_t at = alertsFixed;
        for (std::size_t i = 0; i < frame[headerSize + 4]; ++i) {
            if (at + alertFixed > length) return false;
            const uint8_t* p = frame + at;
            const std::size_t name = p[16];
            if (!p[2] || name > alertNameMost || at + alertFixed + name > length || memchr(p + 17, 0, name)) return false;
            at += alertFixed + name;
        }
        if (at != length) return false;
        frame_ = frame; at_ = alertsFixed; left_ = frame[headerSize + 4];
        list_ = detail::get16(frame + headerSize); sequence_ = detail::get16(frame + headerSize + 2);
        return true;
    }
    uint16_t list() const { return list_; }
    uint16_t sequence() const { return sequence_; }
    uint8_t remaining() const { return left_; }
    // The next alert. False at the end.
    bool next(Alert& out) {
        if (!left_) return false;
        const uint8_t* p = frame_ + at_;
        const std::size_t name = p[16];
        out = Alert{};
        out.number = detail::get16(p); out.level = p[2]; out.radio = p[3]; out.marks = p[4]; out.entry = detail::get16(p + 5);
        memcpy(out.address, p + 7, 6); out.signal = static_cast<int8_t>(p[13]); out.channel = p[14]; out.ageSeconds = p[15];
        memcpy(out.name, p + 17, name);
        at_ += alertFixed + name; --left_;
        return true;
    }
private:
    const uint8_t* frame_ = nullptr; std::size_t at_ = 0; uint8_t left_ = 0; uint16_t list_ = 0, sequence_ = 0;
};
// How many frames a listener missed between two it heard, by their numbers, which go round. The sender is
// silent when it has nothing unfinished to say, so this counts frames and not time.
constexpr uint16_t alertsMissed(uint16_t before, uint16_t now) { return static_cast<uint16_t>(now - before - 1); }

// --- Standing: one byte, and a reader takes more: what follows it is for a later reader. As an Assign does,
// the header names the node it is for, and the node knows the sender by the address the frame came from.
enum StandingIs : uint8_t {
    StandingOff = 0,                       // It manages nothing. A node that hears this from the board it works for lets go.
    StandingOn = 1,                        // It takes a node that has no one, and keeps what it has.
    StandingTakeAll = 2,                   // It takes a node from a board that is only on.
};
constexpr uint8_t standingBefore = StandingOn;   // A board that never says its standing: one from before this kind.
struct StandingNow {
    uint8_t standing = StandingOn;         // StandingIs. A number with no meaning yet is read as it came: weighing it is the reader's.
};
constexpr std::size_t standingSize = headerSize + 1;
// Which of two standings a node goes by: the higher. One with no meaning yet weighs as on, so that a board
// of a later day is neither obeyed above take all nor dropped below a board that says nothing.
constexpr uint8_t standingWeight(uint8_t standing) { return standing <= StandingTakeAll ? standing : uint8_t(StandingOn); }
// Zero if there is no room.
inline std::size_t writeStanding(uint8_t* out, std::size_t room, uint8_t network, const uint8_t to[3], const StandingNow& s) {
    if (!out || room < standingSize) return 0;
    detail::header(out, Standing, network, to);
    out[headerSize] = s.standing;
    return standingSize;
}
// False for a frame that is not this kind or is shorter than this. A longer one is read as far as this goes.
inline bool readStanding(const uint8_t* frame, std::size_t length, StandingNow& out) {
    if (!frame || length < standingSize || length > maxFrame || frame[3] != Standing) return false;
    out.standing = frame[headerSize];
    return true;
}

// --- Claim: one byte, the fleet's number, and a reader takes more: a later day may sign it. The header
// names the node it is for and carries the network that node is on now.
constexpr uint8_t openNetwork = 0;         // No fleet: any node and any board that manages.
constexpr bool fleetNumber(uint8_t network) { return network >= 1 && network <= 254; }   // 255 is no fleet's, and not open.
struct ClaimNow {
    uint8_t fleet = openNetwork;           // The fleet the node is to belong to, or openNetwork to let it go.
};
constexpr std::size_t claimSize = headerSize + 1;
// Zero if there is no room, or for a number that is neither a fleet's nor open.
inline std::size_t writeClaim(uint8_t* out, std::size_t room, uint8_t network, const uint8_t to[3], const ClaimNow& c) {
    if (!out || room < claimSize || (c.fleet != openNetwork && !fleetNumber(c.fleet))) return 0;
    detail::header(out, Claim, network, to);
    out[headerSize] = c.fleet;
    return claimSize;
}
// False for a frame that is not this kind, is shorter than this, or names what is neither a fleet nor open.
// A longer one is read as far as this goes.
inline bool readClaim(const uint8_t* frame, std::size_t length, ClaimNow& out) {
    if (!frame || length < claimSize || length > maxFrame || frame[3] != Claim) return false;
    if (frame[headerSize] != openNetwork && !fleetNumber(frame[headerSize])) return false;
    out.fleet = frame[headerSize];
    return true;
}

// --- Looking: one byte, the standing of the board the node works for, and a reader takes more. The header
// names the node, as every frame a node sends does.
struct LookingNow {
    uint8_t standing = StandingOn;         // StandingIs, of the board it works for. Read as it came; weighed with standingWeight().
};
constexpr std::size_t lookingSize = headerSize + 1;
// Whether a board of standing `mine` answers a node that works for one of standing `theirs`: only if it
// manages at all and stands higher. The node's own board answers whenever the node has its standing wrong.
constexpr bool answersLooking(uint8_t mine, uint8_t theirs, bool ownNode) {
    return standingWeight(mine) != StandingOff && (ownNode ? standingWeight(mine) != standingWeight(theirs) : standingWeight(mine) > standingWeight(theirs));
}
// Zero if there is no room.
inline std::size_t writeLooking(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const LookingNow& l) {
    if (!out || room < lookingSize) return 0;
    detail::header(out, Looking, network, node);
    out[headerSize] = l.standing;
    return lookingSize;
}
// False for a frame that is not this kind or is shorter than this. A longer one is read as far as this goes.
inline bool readLooking(const uint8_t* frame, std::size_t length, LookingNow& out) {
    if (!frame || length < lookingSize || length > maxFrame || frame[3] != Looking) return false;
    out.standing = frame[headerSize];
    return true;
}

// --- Lend: the asking's number, what for, the channel, how long away between two visits, for how many
// seconds this saying holds, and whose frames are wanted. Thirteen bytes, and a reader takes more: what
// follows is for a purpose of a later day. As an Assign does, the header names the node it is for.
enum LendPurpose : uint8_t {
    LendStop = 0,                          // Nothing more is wanted: back to the plan at once.
    LendFind = 1,                          // Follow one address on one channel: every frame it sends is a reading.
    LendSpectrum = 2,                      // Sweep the band `channel` lies in and hand each sweep over as a row (Rows). Nowhere to sit: the node tunes as it sweeps.
    LendCapture = 3,                       // Kept for frames handed over. No node takes it yet.
    LendClassic = 4,                       // Inquire again and again for Bluetooth Classic, and end each inquiry once `target` has answered. No channel; what answers comes as Classic frames, as ever.
};
constexpr uint16_t lendSitLeastMs = 100, lendSitMostMs = 5000;   // Away from the meeting channel between two visits.
constexpr uint8_t lendLeaseMost = 120;     // Seconds a saying may hold. With the board silent, the longest a node stays lent.
struct LendAsk {
    uint16_t asking = 0;                   // One more with each new asking, not with each saying of it.
    uint8_t purpose = LendStop;            // LendPurpose. One with no meaning yet is read as it came: the node says it does not know it.
    uint8_t channel = 0;                   // Where to sit, as a plan names channels. 0: the purpose names none.
    uint16_t sitMs = 500;                  // How long there before each visit to the meeting channel.
    uint8_t leaseSeconds = 10;             // How long this saying holds, from when the node hears it.
    uint8_t target[6]{};                   // LendFind: the address whose frames are readings. LendClassic: the one waited for.
};
constexpr std::size_t lendSize = headerSize + 13;
// Whether an asking could be acted on as it stands. A stop needs nothing. Anything else needs a stay and a
// lease within their ends; following an address needs a channel a plan can name and an address that is one.
constexpr bool lendHolds(const LendAsk& a) {
    if (a.purpose == LendStop) return true;
    if (a.sitMs < lendSitLeastMs || a.sitMs > lendSitMostMs || !a.leaseSeconds || a.leaseSeconds > lendLeaseMost) return false;
    const bool named = (a.target[0] | a.target[1] | a.target[2] | a.target[3] | a.target[4] | a.target[5]) != 0;
    if (a.purpose == LendClassic) return named;
    if (a.purpose != LendFind) return true;
    const bool channel = (a.channel >= 1 && a.channel <= 14) || (a.channel >= 32 && a.channel <= 177);
    return channel && named;
}
// Zero if there is no room or the asking could not be acted on.
inline std::size_t writeLend(uint8_t* out, std::size_t room, uint8_t network, const uint8_t to[3], const LendAsk& a) {
    if (!out || room < lendSize || !lendHolds(a)) return 0;
    detail::header(out, Lend, network, to);
    uint8_t* p = out + headerSize;
    detail::put16(p, a.asking); p[2] = a.purpose; p[3] = a.channel; detail::put16(p + 4, a.sitMs); p[6] = a.leaseSeconds; memcpy(p + 7, a.target, 6);
    return lendSize;
}
// False for a frame that is not this kind, is shorter than this, or asks what could not be acted on. A longer
// one is read as far as this goes.
inline bool readLend(const uint8_t* frame, std::size_t length, LendAsk& out) {
    if (!frame || length < lendSize || length > maxFrame || frame[3] != Lend) return false;
    const uint8_t* p = frame + headerSize;
    LendAsk a;
    a.asking = detail::get16(p); a.purpose = p[2]; a.channel = p[3]; a.sitMs = detail::get16(p + 4); a.leaseSeconds = p[6]; memcpy(a.target, p + 7, 6);
    if (!lendHolds(a)) return false;
    out = a;
    return true;
}

// --- Lent: the asking's number, what came of it, and the purpose and channel the node has it as. Five bytes,
// and a reader takes more.
enum LentState : uint8_t {
    LentSitting = 1,                       // Taken: the node is off its round and sitting where it was asked.
    // Over. The node is back at its plan.
    LentStopped = 8,                       // By the board's word.
    LentExpired = 9,                       // By the node's own clock: no saying heard for as long as the last one held.
    // Refused. Nothing changed, and the node is at its plan.
    LentNotKnown = 16,                     // A purpose this node's firmware has not got.
    LentNoChannel = 17,                    // A channel this node's radio has not got.
    LentBusy = 18,                         // Not now: it is taking an image, or one it took is on trial.
};
constexpr bool lentState(uint8_t state) { return state == LentSitting || state == LentStopped || state == LentExpired || (state >= LentNotKnown && state <= LentBusy); }
constexpr bool lentOver(uint8_t state) { return state != LentSitting; }
struct LentNow {
    uint16_t asking = 0;                   // The asking it answers.
    uint8_t state = 0;                     // A LentState, never 0. One with no meaning yet is read as it came, and counts as over.
    uint8_t purpose = 0, channel = 0;      // As the node has them.
};
constexpr std::size_t lentSize = headerSize + 5;
// Zero if there is no room or no state.
inline std::size_t writeLent(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const LentNow& l) {
    if (!out || room < lentSize || !l.state) return 0;
    detail::header(out, Lent, network, node);
    uint8_t* p = out + headerSize;
    detail::put16(p, l.asking); p[2] = l.state; p[3] = l.purpose; p[4] = l.channel;
    return lentSize;
}
// False for a frame that is not this kind, is shorter than this, or says no state. A longer one is read as
// far as this goes.
inline bool readLent(const uint8_t* frame, std::size_t length, LentNow& out) {
    if (!frame || length < lentSize || length > maxFrame || frame[3] != Lent || !frame[headerSize + 2]) return false;
    const uint8_t* p = frame + headerSize;
    out.asking = detail::get16(p); out.state = p[2]; out.purpose = p[3]; out.channel = p[4];
    return true;
}

// --- Readings: the asking's number, a number that is one more with each frame, the channel, how long the
// node listened there and how many of the address's frames it heard since the frame before this one (heard,
// whether or not each is carried here), a count, then each reading in three bytes: its age in milliseconds
// with the top bit set for a beacon or an answer to a probe (sent at one strength), and its strength.
struct Reading {
    uint16_t ageMs = 0;                    // How long before this frame was written it was heard; readingAgeMost is that or more.
    int8_t dbm = 0;                        // Below zero, always: nought and above is not a reading.
    bool steady = false;                   // A beacon or an answer to a probe.
};
constexpr uint16_t readingAgeMost = 0x7FFF;
constexpr std::size_t readingsFixed = headerSize + 10, readingEach = 3, readingsMost = (maxFrame - readingsFixed) / readingEach;
struct ReadingsHead {
    uint16_t asking = 0, sequence = 0;
    uint8_t channel = 0;
    uint16_t listenedMs = 0;               // 65535 is that or more.
    uint16_t heard = 0;                    // Likewise.
};
class ReadingsWriter {
public:
    ReadingsWriter(uint8_t* out, std::size_t room) : out_(out), room_(room < maxFrame ? room : maxFrame) {}
    // Start a frame. False if there is no room even for an empty one. An empty one is worth sending: it says
    // the node listened and the address sent nothing.
    bool begin(uint8_t network, const uint8_t node[3], const ReadingsHead& h) {
        if (!out_ || room_ < readingsFixed) return false;
        detail::header(out_, Readings, network, node);
        uint8_t* p = out_ + headerSize;
        detail::put16(p, h.asking); detail::put16(p + 2, h.sequence); p[4] = h.channel; detail::put16(p + 5, h.listenedMs); detail::put16(p + 7, h.heard);
        p[9] = 0; used_ = readingsFixed; count_ = 0; last_ = readingAgeMost;
        return true;
    }
    // Add one, oldest first. False when it does not fit, is not a reading, or is older than the one before it.
    bool add(const Reading& r) {
        const uint16_t age = r.ageMs < readingAgeMost ? r.ageMs : readingAgeMost;
        if (!used_ || r.dbm >= 0 || age > last_ || used_ + readingEach > room_) return false;
        uint8_t* p = out_ + used_;
        detail::put16(p, static_cast<uint16_t>(age | (r.steady ? 0x8000u : 0u))); p[2] = static_cast<uint8_t>(r.dbm);
        used_ += readingEach; last_ = age; out_[headerSize + 9] = ++count_;
        return true;
    }
    uint8_t count() const { return count_; }
    std::size_t size() const { return used_; }          // The frame's length, to send.
private:
    uint8_t* out_; std::size_t room_, used_ = 0; uint8_t count_ = 0; uint16_t last_ = readingAgeMost;
};
class ReadingsReader {
public:
    // False for a frame that is not this kind or lies about itself anywhere: every reading is looked over
    // before the first is given, so a frame is taken whole or not at all. A strength of nought or more, an
    // age above the one before it, and bytes left over or missing are each a lie.
    bool begin(const uint8_t* frame, std::size_t length) {
        left_ = 0;
        if (!frame || length < readingsFixed || length > maxFrame || frame[3] != Readings) return false;
        const std::size_t count = frame[headerSize + 9];
        if (count > readingsMost || length != readingsFixed + count * readingEach) return false;
        uint16_t last = readingAgeMost;
        for (std::size_t i = 0; i < count; ++i) {
            const uint8_t* p = frame + readingsFixed + i * readingEach;
            const uint16_t age = detail::get16(p) & readingAgeMost;
            if (static_cast<int8_t>(p[2]) >= 0 || age > last) return false;
            last = age;
        }
        const uint8_t* p = frame + headerSize;
        head_.asking = detail::get16(p); head_.sequence = detail::get16(p + 2); head_.channel = p[4]; head_.listenedMs = detail::get16(p + 5); head_.heard = detail::get16(p + 7);
        frame_ = frame; at_ = readingsFixed; left_ = static_cast<uint8_t>(count);
        return true;
    }
    const ReadingsHead& head() const { return head_; }
    uint8_t remaining() const { return left_; }
    // The next reading, oldest first. False at the end.
    bool next(Reading& out) {
        if (!left_) return false;
        const uint8_t* p = frame_ + at_;
        const uint16_t word = detail::get16(p);
        out.ageMs = word & readingAgeMost; out.steady = (word & 0x8000u) != 0; out.dbm = static_cast<int8_t>(p[2]);
        at_ += readingEach; --left_;
        return true;
    }
private:
    const uint8_t* frame_ = nullptr; std::size_t at_ = 0; uint8_t left_ = 0; ReadingsHead head_{};
};
// How many frames the board missed between two it heard, by their numbers, which go round.
constexpr uint16_t readingsMissed(uint16_t before, uint16_t now) { return static_cast<uint16_t>(now - before - 1); }

// --- Rows: one sweep of a band as a lent node worked it out (LendSpectrum), a frame a sweep. The asking's
// number, a number that is one more with each frame (readingsMissed counts those between two), which band,
// the first place across it that is carried and how many, the sweep's own quiet in tenths of a decibel, the
// gain it was taken at, how many bursts it was made of and how many of those hit the converter's end stop
// (each 255 for that or more), then a byte a place: decibels over that quiet, 0 to 99, or 255 for a place
// nothing was heard at. What a place across a band is, is the product's to say; this carries the bytes.
constexpr uint8_t rowUnheard = 255, rowLevelMost = 99;
constexpr std::size_t rowsFixed = headerSize + 12, rowPlacesMost = maxFrame - rowsFixed;
struct RowHead {
    uint16_t asking = 0, sequence = 0;
    uint8_t band = 0;                      // The product's number for the band.
    uint8_t first = 0, count = 0;          // The places carried: `count` of them from `first`.
    int16_t quietTenths = 0;
    uint8_t gain = 0, bursts = 0, clipped = 0;
};
// Zero if there is no room, more places than a frame holds, or a level that is none.
inline std::size_t writeRows(uint8_t* out, std::size_t room, uint8_t network, const uint8_t node[3], const RowHead& h, const uint8_t* levels) {
    if (!out || h.count > rowPlacesMost || room < rowsFixed + h.count || (h.count && !levels)) return 0;
    for (std::size_t i = 0; i < h.count; ++i) if (levels[i] > rowLevelMost && levels[i] != rowUnheard) return 0;
    detail::header(out, Rows, network, node);
    uint8_t* p = out + headerSize;
    detail::put16(p, h.asking); detail::put16(p + 2, h.sequence); p[4] = h.band; p[5] = h.first; p[6] = h.count;
    detail::put16(p + 7, static_cast<uint16_t>(h.quietTenths)); p[9] = h.gain; p[10] = h.bursts; p[11] = h.clipped;
    if (h.count) memcpy(out + rowsFixed, levels, h.count);
    return rowsFixed + h.count;
}
// False for a frame that is not this kind or lies about itself: bytes left over or missing, or a level that
// is none. `levels` is left pointing into the frame, `out.count` of them.
inline bool readRows(const uint8_t* frame, std::size_t length, RowHead& out, const uint8_t*& levels) {
    if (!frame || length < rowsFixed || length > maxFrame || frame[3] != Rows) return false;
    const uint8_t* p = frame + headerSize;
    const std::size_t count = p[6];
    if (count > rowPlacesMost || length != rowsFixed + count) return false;
    for (std::size_t i = 0; i < count; ++i) if (frame[rowsFixed + i] > rowLevelMost && frame[rowsFixed + i] != rowUnheard) return false;
    out.asking = detail::get16(p); out.sequence = detail::get16(p + 2); out.band = p[4]; out.first = p[5]; out.count = static_cast<uint8_t>(count);
    out.quietTenths = static_cast<int16_t>(detail::get16(p + 7)); out.gain = p[9]; out.bursts = p[10]; out.clipped = p[11];
    levels = frame + rowsFixed;
    return true;
}

} // namespace skateboard::core::nodelink
