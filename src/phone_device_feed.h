#pragma once
#include "skateboard/core/ghostlink.h"
#include <algorithm>
#include <cstring>
#include <cstddef>
#include <iterator>

namespace lookout {
// Owned by Lookout. The Bluetooth devices waiting to go to the phone; the caller serializes
// scan and bridge access.
//
// The link has little room and the networks have most of it, so a device goes to the phone
// once for each connection: what the phone has had is remembered (by a fingerprint of its
// address, `Remembered` of them) until forgetSent(); when that memory fills it starts again.
// A device waits in the order it was first heard, is refreshed while it is still heard, and
// is dropped after a minute unheard, since the phone gives a device the place where the
// phone is when the line arrives.
//
// When the phone asks for Bluetooth only, the link is all Bluetooth's and the phone expects
// what a WardriveESP board gives it then: each device heard, about once a window of ten
// seconds. So in that mode what was sent is forgotten at the switch and at each window.
template<size_t Capacity,size_t Remembered=16384>
class PhoneDeviceFeed {
public:
    using Bt = skateboard::core::ghostlink::Bt;

    void observe(const Bt& bt) {
        if (sent(bt.mac)) return;
        for (size_t i = 0; i < count_; ++i) {
            Bt& row = rows_[(head_ + i) % Capacity];
            if (std::memcmp(row.mac, bt.mac, sizeof bt.mac) == 0) { refresh(row, bt); return; }
        }
        if (count_ == Capacity) {
            // Room only by letting go of the one that has waited longest, if its minute is up.
            if (!expired(rows_[head_], bt.at)) { ++overflow_; return; }
            pop(); ++stale_;
        }
        rows_[(head_ + count_++) % Capacity] = bt;
    }

    // The next device for the phone: 1 and `out` filled, 0 when none waits.
    int next(Bt& out, uint32_t now) {
        while (count_) {
            const Bt& row = rows_[head_];
            if (expired(row, now)) { pop(); ++stale_; continue; }
            out = row; pop();
            remember(out.mac); ++given_; if (out.connectable) ++givenConnectable_;
            if (std::strlen(out.name) > 12) ++givenLongName_;
            return 1;
        }
        return 0;
    }

    // The phone's mode, told at each pass heard. In Bluetooth only a window begins at the
    // switch and every BT_WINDOW_MS after; each begins with nothing sent.
    void mode(bool bluetoothOnly, uint32_t now) {
        if (bluetoothOnly && (!only_ || now - windowAt_ >= skateboard::core::ghostlink::BT_WINDOW_MS)) {
            forgetSent(); windowAt_ = now; ++windows_;
        }
        only_ = bluetoothOnly;
    }
    // Windows begun in Bluetooth only.
    uint32_t windows() const { return windows_; }

    // A new phone, or the same one again: everything is new to it.
    void forgetSent() { std::fill(std::begin(seen_), std::end(seen_), 0u); seenCount_ = 0; }

    size_t pending() const { return count_; }
    // Devices turned away because the waiting ones filled the room.
    uint32_t overflow() const { return overflow_; }
    // Devices that waited a minute unheard without the phone taking them, and were dropped.
    uint32_t stale() const { return stale_; }
    // Devices handed to the phone, each once for a connection.
    uint32_t given() const { return given_; }
    // Of those, the ones heard to say they take connections.
    uint32_t givenConnectable() const { return givenConnectable_; }
    // And the ones whose name is longer than the 12 characters the table's row keeps.
    uint32_t givenLongName() const { return givenLongName_; }

private:
    static bool expired(const Bt& bt, uint32_t now) {
        return now - bt.at >= skateboard::core::ghostlink::AP_FRESH_MS;
    }
    // Heard again while waiting: the newest reading, and a name or a maker once heard stays.
    static void refresh(Bt& row, const Bt& bt) {
        row.rssi = bt.rssi; row.at = bt.at; row.random = bt.random;
        if (bt.name[0]) std::memcpy(row.name, bt.name, sizeof row.name);
        if (bt.hasCompany) { row.hasCompany = true; row.company = bt.company; }
        row.connectable = row.connectable || bt.connectable;
        // On low energy once, it goes as that; a class once given stays.
        row.classic = row.classic && bt.classic;
        if (bt.classic && bt.deviceClass != Bt{}.deviceClass) row.deviceClass = bt.deviceClass;
    }
    void pop() { head_ = (head_ + 1) % Capacity; --count_; }
    static uint32_t fingerprint(const uint8_t mac[6]) {
        uint32_t h = 2166136261u;
        for (int i = 0; i < 6; ++i) h = (h ^ mac[i]) * 16777619u;
        return h ? h : 1;
    }
    bool sent(const uint8_t mac[6]) const {
        const uint32_t f = fingerprint(mac);
        for (size_t i = f % Remembered, n = 0; n < Remembered; i = (i + 1) % Remembered, ++n) {
            if (seen_[i] == f) return true;
            if (!seen_[i]) return false;
        }
        return false;
    }
    void remember(const uint8_t mac[6]) {
        if (seenCount_ >= Remembered * 3 / 4) forgetSent();
        const uint32_t f = fingerprint(mac);
        size_t i = f % Remembered;
        while (seen_[i] && seen_[i] != f) i = (i + 1) % Remembered;
        if (!seen_[i]) { seen_[i] = f; ++seenCount_; }
    }
    Bt rows_[Capacity]{};
    size_t head_ = 0, count_ = 0;
    uint32_t overflow_ = 0, stale_ = 0, given_ = 0, givenConnectable_ = 0, givenLongName_ = 0;
    uint32_t seen_[Remembered]{};
    size_t seenCount_ = 0;
    bool only_ = false;
    uint32_t windowAt_ = 0, windows_ = 0;
};
}
