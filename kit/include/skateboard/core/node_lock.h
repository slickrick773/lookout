#pragma once
// Core: the node link, locked. A person's set of boards holds one secret key; a frame of the link
// (core/node_link.h) goes whole inside a locked one, and a board that holds the key takes nothing else.
//
// Pure: no radio, no clock, no allocation, no storage. The platform's link seals what it sends and opens what it
// hears (platform/<chip>/node_radio.h); the product makes the key, keeps it, and gives this the room to work in.
//
//   'S' 'N' 3    a version every board from before this refuses whole, and carries on
//   mark         a byte that tells one key from another, and nothing of either
//   start        four bytes: which start of the sender this is. It only ever goes up (nextStart).
//   count        four bytes: which frame of that start
//   for          four bytes: the call of the board it is for, or nought. A call is worked out from the key, that board's
//                address and its present start, so two boards on the same start number have not the same call.
//   ...          the frame, locked
//   check        sixteen bytes over all of it and the address it was sent to
//
// What is refused, beside what does not open: a frame heard before; one of an older start; and anything but a
// question (Hello, Looking) from a board that has not yet said this board's own present call. That last is
// what keeps a frame recorded yesterday from working on a board just switched on, which remembers nothing: only a
// board that has heard this one since it started can say it. A board that wants to hear another says Hello.
//
// What it does not do: hide that the boards are there, stop a radio from being drowned out, or help once a board
// is in somebody's hands. A frame kept from arriving and let through later, before the sender's next, is taken.
#include "skateboard/core/chachapoly.h"
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace skateboard::core::nodelink {
constexpr uint8_t lockedVersion = 3;
constexpr std::size_t lockHead = 16, lockTag = chachapoly::tagSize, lockMore = lockHead + lockTag, lockedMost = maxFrame + lockMore;

// A frame by which a node or a handheld asks who is there: always taken, as it is how two boards begin. It may be an old one,
// said again by somebody else: answer it, and hold nothing to be there on its word alone while heldUnproven() says so.
constexpr bool asksOnly(uint8_t kind) { return kind == Hello || kind == Looking; }
// A frame to a node or a handheld by name: the header's three bytes are then whom it is for, not who sent it.
constexpr bool namesReceiver(uint8_t kind) { return kind == Assign || kind == Update || kind == Standing || kind == Claim || kind == Lend || kind == Drive; }
// What a board with the key says in the clear to one that has none, while its owner lets it: what deals a node and no more.
constexpr bool openTo(uint8_t kind) { return kind == Assign || kind == Update || kind == Standing || kind == Lend; }
// What it takes in the clear from one: what a node hands over. Never a place, an alert or a word to record. What a drone
// says of itself (Drone) is among what a node hands over: the drone itself says it to everyone in the clear, and it raises no alert.
constexpr bool openFrom(uint8_t kind) { return kind >= Hello && kind <= lastKind && !namesReceiver(kind) && kind != Position && kind != Alerts && kind != Handheld; }

// The start number for a board switched on now, from the one it kept: written down before a frame goes out. Nought
// when there are none left, and the board then says nothing locked.
constexpr uint32_t nextStart(uint32_t kept) { return kept == 0xFFFFFFFFu ? 0 : kept + 1; }
// And at pairing: from the clock (seconds since 1970) of whatever pairs it, so that a board wiped and given the same key again
// does not count from the bottom, where its old frames are. Never less than what it kept.
constexpr uint32_t pairedStart(uint32_t kept, uint32_t clock) { const uint32_t next = nextStart(kept); return !next ? 0 : next > clock ? next : clock; }

enum class Heard : uint8_t {
    Taken,        // Opened, fresh, and from a board that is here now.
    Plain,        // In the clear, from a board with no key, and let through.
    NotOurs,      // Not a frame of this link.
    InTheClear,   // One in the clear that a board with the key does not take.
    OtherKey,     // Locked with another set's key.
    Bad,          // Changed on the way, cut, or sent to another board.
    Again,        // Heard before, or older than what has been.
    Unproven,     // From a board that has not said this one's call.
    Full,         // More boards than there is room to remember.
    last = Full
};
enum class Say : uint8_t { Locked, Plain, No };

struct LockPeer {                              // A board of the set that has been heard since this one started.
    uint8_t address[6];
    bool proven;                               // It has said this board's call.
    bool used;
    uint32_t start, count, seen;               // Its start, its highest count, and which of the 32 up to that have come.
    uint32_t call;                             // What to say so that it knows it is spoken to now.
};
struct LockTicket { uint32_t start = 0, count = 0, call = 0; };

class NodeLock {
public:
    // The key, this board's own address, its start number, and room for the boards it will hear. The room is the
    // caller's and stays; what is in it is forgotten here. False, and no lock, for a start of nought.
    bool begin(const uint8_t key[chachapoly::keySize], const uint8_t own[6], uint32_t start, LockPeer* peers, std::size_t room) {
        end();
        if (!start || !peers || !room) return false;
        std::memcpy(key_, key, sizeof key_); std::memcpy(own_, own, 6);
        peers_ = peers; room_ = room; start_ = start; count_ = 0; hasBoard_ = false;
        std::memset(static_cast<void*>(peers_), 0, room_ * sizeof *peers_);
        uint8_t block[64];
        label("mark", nullptr, block);
        mark_ = block[0]; digits_ = chachapoly::detail::get(block + 4) % 1000000u;
        senderKey(own_, ownKey_);
        call_ = callOf(own_, start_);
        chachapoly::detail::wipe(block, sizeof block);
        keyed_ = true;
        return true;
    }
    void end() {
        keyed_ = false;
        chachapoly::detail::wipe(key_, sizeof key_); chachapoly::detail::wipe(ownKey_, sizeof ownKey_);
        peers_ = nullptr; room_ = 0; start_ = count_ = digits_ = call_ = 0; mark_ = 0; hasBoard_ = open_ = false;
    }
    bool keyed() const { return keyed_; }
    uint32_t digits() const { return digits_; }                 // Six figures that are the same on every board with the key, and give nothing of it.
    uint32_t start() const { return start_; }
    // Whether boards with no key are still dealt with. Only a board that manages: a node with the key never is.
    void takeOpen(bool yes) { open_ = yes; }
    bool takesOpen() const { return open_; }
    // The board this one works for: what it says to everyone then has that board's call, so that the board knows it is said now.
    void worksFor(const uint8_t* board) { hasBoard_ = board != nullptr; if (board) std::memcpy(board_, board, 6); }

    // ---- To send: ticket(), alone at a time; then seal(), which only reads.
    // How this frame is to go to `to`. Locked: seal it with the ticket. Plain: send it as it is. No: it is not to be sent.
    Say ticket(const uint8_t to[6], const uint8_t* frame, std::size_t length, LockTicket& out) {
        if (!keyed_) return Say::Plain;
        if (!frame || length < headerSize || length > maxFrame) return Say::No;
        const LockPeer* whom = everyone(to) ? named(frame) : find(to);
        // To a node by name, and it has not been heard locked: it has no key, or has not spoken yet. In the clear while that is let.
        if (!whom && open_ && openTo(frame[3]) && !allNodes(frame)) return Say::Plain;
        if (count_ == 0xFFFFFFFFu) return Say::No;
        out.start = start_; out.count = ++count_; out.call = whom ? whom->call : 0;
        return Say::Locked;
    }
    // The locked frame, into `out` (not over `frame`). Its length, or nought for too little room.
    std::size_t seal(const LockTicket& t, const uint8_t to[6], const uint8_t* frame, std::size_t length, uint8_t* out, std::size_t room) const {
        if (!keyed_ || !frame || !out || length < headerSize || length > maxFrame || room < length + lockMore) return 0;
        out[0] = 'S'; out[1] = 'N'; out[2] = lockedVersion; out[3] = mark_;
        chachapoly::detail::put(out + 4, t.start); chachapoly::detail::put(out + 8, t.count); chachapoly::detail::put(out + 12, t.call);
        uint8_t beside[lockHead + 6], nonce[chachapoly::nonceSize];
        around(out, to, beside, nonce);
        chachapoly::seal(ownKey_, nonce, beside, sizeof beside, frame, length, out + lockHead, out + lockHead + length);
        return length + lockMore;
    }

    // ---- To hear: open(), which only reads; then judge(), alone at a time.
    // The frame inside, into `out` (maxFrame of room), for judge() to say whether it may be used. Taken here means only that it opened.
    Heard open(const uint8_t* frame, std::size_t length, const uint8_t from[6], const uint8_t to[6], uint8_t* out, std::size_t& size, LockTicket& t) const {
        size = 0;
        if (!frame || length < headerSize || frame[0] != 'S' || frame[1] != 'N') return Heard::NotOurs;
        if (frame[2] == version) {
            if (length > maxFrame) return Heard::NotOurs;
            if (keyed_ && (!open_ || !openFrom(frame[3]) || everyoneIs(from))) return Heard::InTheClear;
            std::memcpy(out, frame, length); size = length;
            return Heard::Plain;
        }
        if (frame[2] != lockedVersion || length < lockMore + headerSize || length > lockedMost) return Heard::NotOurs;
        if (!keyed_ || frame[3] != mark_) return Heard::OtherKey;
        if (!std::memcmp(from, own_, 6)) return Heard::Bad;       // Its own, said back to it.
        uint8_t beside[lockHead + 6], nonce[chachapoly::nonceSize], key[chachapoly::keySize];
        around(frame, to, beside, nonce);
        senderKey(from, key);
        const std::size_t inside = length - lockMore;
        const bool good = chachapoly::open(key, nonce, beside, sizeof beside, frame + lockHead, inside, frame + lockHead + inside, out);
        chachapoly::detail::wipe(key, sizeof key);
        if (!good) return Heard::Bad;
        t.start = chachapoly::detail::get(frame + 4); t.count = chachapoly::detail::get(frame + 8); t.call = chachapoly::detail::get(frame + 12);
        if (out[0] != 'S' || out[1] != 'N' || out[2] != version || !t.start || !t.count) return Heard::Bad;
        size = inside;
        return Heard::Taken;
    }
    // Whether what open() gave may be used: `kind` is that frame's. Only Taken and Plain may.
    // `node` is the three bytes the frame's header names, or null. A frame in the clear is refused by those as well as by
    // the address it came from: whoever reads it goes by the header, and an address can be made up.
    Heard judge(Heard opened, const uint8_t from[6], const LockTicket& t, uint8_t kind, const uint8_t* node = nullptr) {
        if (opened == Heard::Plain) return keyed_ && (find(from) || (node && knowsNode(node))) ? Heard::InTheClear : opened;    // It has the key and has used it: this is another's, in its name.
        if (opened != Heard::Taken) return opened;
        LockPeer* p = find(from);
        if (!p) {
            for (std::size_t i = 0; i < room_ && !p; ++i) if (!peers_[i].used) p = &peers_[i];
            if (!p) return Heard::Full;                          // None is forgotten to make room: its old frames would then pass for new.
            std::memcpy(p->address, from, 6); p->used = true; began(*p, t.start);
        }
        if (t.start < p->start) return Heard::Again;
        if (t.start > p->start) began(*p, t.start);
        if (t.count > p->count) {
            const uint32_t on = t.count - p->count;
            p->seen = on >= 32 ? 1u : p->seen << on | 1u;
            p->count = t.count;
        } else {                                                 // Two of the sender's tasks can pass one another by a little.
            const uint32_t back = p->count - t.count;
            if (back >= 32 || p->seen >> back & 1u) return Heard::Again;
            p->seen |= 1u << back;
        }
        // It is here now. What it said before this frame may be from before this board was switched on: none of that is taken any more.
        if (t.call == call_ && !p->proven) { p->proven = true; p->count = t.count > p->count ? t.count : p->count; p->seen = 0xFFFFFFFFu; }
        return p->proven || asksOnly(kind) ? Heard::Taken : Heard::Unproven;
    }
    // How many boards of the set have been heard since the start, and whether one has.
    std::size_t boards() const { std::size_t n = 0; for (std::size_t i = 0; i < room_; ++i) n += peers_[i].used; return n; }
    bool knows(const uint8_t address[6]) const { return find(address) != nullptr; }
    // The same by the three bytes a frame's header has: whether that node has spoken with the key.
    bool knowsNode(const uint8_t node[3]) const { for (std::size_t i = 0; i < room_; ++i) if (peers_[i].used && !std::memcmp(peers_[i].address + 3, node, 3)) return true; return false; }
    // Whether the board a frame's header names has used the key and has yet to say this one's call: what it has said since may be a recording.
    bool heldUnproven(const uint8_t node[3]) const {
        bool some = false;
        for (std::size_t i = 0; i < room_; ++i) if (peers_[i].used && !std::memcmp(peers_[i].address + 3, node, 3)) { if (peers_[i].proven) return false; some = true; }
        return some;
    }

private:
    static bool everyoneIs(const uint8_t a[6]) { for (int i = 0; i < 6; ++i) if (a[i] != 0xFF) return false; return true; }
    static bool everyone(const uint8_t to[6]) { return everyoneIs(to); }
    static bool allNodes(const uint8_t* frame) { return frame[5] == 0xFF && frame[6] == 0xFF && frame[7] == 0xFF; }
    const LockPeer* find(const uint8_t a[6]) const { for (std::size_t i = 0; i < room_; ++i) if (peers_[i].used && !std::memcmp(peers_[i].address, a, 6)) return &peers_[i]; return nullptr; }
    LockPeer* find(const uint8_t a[6]) { return const_cast<LockPeer*>(static_cast<const NodeLock*>(this)->find(a)); }
    void began(LockPeer& p, uint32_t start) const { p.start = start; p.count = p.seen = 0; p.proven = false; p.call = callOf(p.address, start); }
    // Whom a frame sent to everyone is for: the node its header names, or the board this one works for.
    const LockPeer* named(const uint8_t* frame) const {
        if (!namesReceiver(frame[3])) return hasBoard_ ? find(board_) : nullptr;
        const LockPeer* one = nullptr;
        for (std::size_t i = 0; i < room_; ++i) if (peers_[i].used && !std::memcmp(peers_[i].address + 3, frame + 5, 3)) { if (one) return nullptr; one = &peers_[i]; }
        return one;
    }
    // A key of its own for each use, worked out from the set's: one for each sender, so that no two ever lock with the same.
    void label(const char* what, const uint8_t* address, uint8_t out[64]) const {
        uint8_t nonce[chachapoly::nonceSize]{};
        std::memcpy(nonce, what, 4);
        if (address) std::memcpy(nonce + 4, address, 6);
        chachapoly::block(key_, nonce, 0, out);
    }
    void senderKey(const uint8_t address[6], uint8_t out[chachapoly::keySize]) const {
        uint8_t block[64];
        label("from", address, block);
        std::memcpy(out, block, chachapoly::keySize);
        chachapoly::detail::wipe(block, sizeof block);
    }
    uint32_t callOf(const uint8_t address[6], uint32_t start) const {
        uint8_t block[64], nonce[chachapoly::nonceSize]{};
        std::memcpy(nonce, "call", 4); std::memcpy(nonce + 4, address, 6);
        chachapoly::block(key_, nonce, start, block);
        const uint32_t call = chachapoly::detail::get(block);
        chachapoly::detail::wipe(block, sizeof block);
        return call ? call : 1;
    }
    static void around(const uint8_t* head, const uint8_t to[6], uint8_t* beside, uint8_t* nonce) {
        std::memcpy(beside, head, lockHead); std::memcpy(beside + lockHead, to, 6);
        std::memset(nonce, 0, chachapoly::nonceSize); std::memcpy(nonce, head + 4, 8);
    }
    uint8_t key_[chachapoly::keySize]{}, ownKey_[chachapoly::keySize]{}, own_[6]{}, board_[6]{};
    uint8_t mark_ = 0;
    bool keyed_ = false, open_ = false, hasBoard_ = false;
    LockPeer* peers_ = nullptr;
    std::size_t room_ = 0;
    uint32_t start_ = 0, count_ = 0, digits_ = 0, call_ = 0;
};
}   // namespace skateboard::core::nodelink
