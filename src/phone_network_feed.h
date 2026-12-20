#pragma once
#include "skateboard/core/ghostlink.h"
#include <algorithm>
#include <cstring>
#include <cstddef>
#include <iterator>
#include <utility>

namespace lookout {
// Owned by Lookout. The caller serializes scan and bridge access. Each phone
// round reads an immutable batch while later scan passes fill the next one.
//
// The phone takes one network at a time, and on a drive far fewer than the scans hear. So a
// network the phone has not had yet goes first: the round's own new ones lead it, and while
// the round is on repeats, a new one waiting in the next batch is handed over before them.
// What the phone has had is remembered (by a fingerprint of its address, `Remembered` of them)
// until forgetSent(), at a new connection; when that memory fills it starts again.
template<size_t Capacity,size_t Remembered=32768>
class PhoneNetworkFeed {
public:
    using Ap = skateboard::core::ghostlink::Ap;

    void beginPass(uint32_t now) {
        auto* rows = batches_[pending_];
        auto end = std::remove_if(rows, rows + pendingCount_, [now](const Ap& ap) {
            return expired(ap, now);
        });
        const size_t left = static_cast<size_t>(end - rows);
        stale_ += static_cast<uint32_t>(pendingCount_ - left);
        if (left != pendingCount_) { pendingScan_ = 0; nothingToGiveUp_ = false; }
        pendingCount_ = left;
    }

    void observe(const Ap& ap) {
        auto* rows = batches_[pending_];
        for (size_t i = 0; i < pendingCount_; ++i) {
            if (std::memcmp(rows[i].mac, ap.mac, sizeof ap.mac) == 0) {
                rows[i] = ap;
                return;
            }
        }
        if (pendingCount_ < Capacity) { rows[pendingCount_++] = ap; return; }
        // Full. A network the phone has not had takes the place of one it has: the repeat is
        // the lesser loss. Only when every waiting network is new to the phone is a new one
        // turned away.
        ++overflow_;
        if (sent(ap.mac)) return;
        if (!nothingToGiveUp_) {
            for (size_t n = 0; n < Capacity; ++n) {
                const size_t i = giveUp_;
                giveUp_ = (giveUp_ + 1) % Capacity;
                if (!sent(rows[i].mac)) continue;
                rows[i] = ap;
                // Before the place the round's search for waiting new ones has reached, it
                // would wait for the next round: it changes places with the last one searched.
                if (i < pendingScan_) std::swap(rows[i], rows[--pendingScan_]);
                ++replaced_;
                return;
            }
            nothingToGiveUp_ = true;                 // Until the phone is given one, or the batch changes.
        }
        ++overflowNew_;
    }

    int next(uint32_t& cursor, Ap& ap, uint32_t now) {
        if (cursor == 0 && activeCount_ == 0) {
            activeCount_ = pendingCount_;
            pendingCount_ = 0;pendingScan_ = 0;nothingToGiveUp_ = false;
            pending_ ^= 1;
            auto* rows = batches_[pending_ ^ 1];
            std::stable_partition(rows, rows + activeCount_, [this](const Ap& a) { return !sent(a.mac); });
        }
        while (cursor < activeCount_) {
            const auto& row = batches_[pending_ ^ 1][cursor];
            if (expired(row, now)) { ++cursor; ++stale_; continue; }
            if (sent(row.mac)) {
                if (const Ap* fresh = waitingNew(now)) { give(*fresh, ap); return 1; }
            }
            ++cursor;
            give(row, ap);
            return 1;
        }
        activeCount_ = 0;
        return -1;
    }

    // A new phone, or the same one again: everything is new to it.
    void forgetSent() { std::fill(std::begin(seen_), std::end(seen_), 0u); seenCount_ = 0; pendingScan_ = 0; }

    size_t pending() const { return pendingCount_; }
    // Sightings that found the waiting batch full: every one, whatever became of it.
    uint32_t overflow() const { return overflow_; }
    // Of those, the ones new to the phone that were turned away, every waiting network being
    // new to it too; and the ones that took the place of a network the phone had had. The
    // rest were repeats, turned away.
    uint32_t overflowNew() const { return overflowNew_; }
    uint32_t replaced() const { return replaced_; }
    // Networks that waited a minute without the phone taking them, and were dropped.
    uint32_t stale() const { return stale_; }
    // Networks handed to the phone, and of those, the first time for that phone.
    uint32_t given() const { return given_; }
    uint32_t givenNew() const { return givenNew_; }

private:
    static bool expired(const Ap& ap, uint32_t now) {
        return now - ap.at >= skateboard::core::ghostlink::AP_FRESH_MS;
    }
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
    // The next network in the waiting batch that the phone has not had, if any.
    const Ap* waitingNew(uint32_t now) {
        const auto* rows = batches_[pending_];
        while (pendingScan_ < pendingCount_) {
            const Ap& row = rows[pendingScan_++];
            if (!expired(row, now) && !sent(row.mac)) return &row;
        }
        return nullptr;
    }
    void give(const Ap& row, Ap& out) {
        out = row;++given_;
        if (!sent(row.mac)) { ++givenNew_; remember(row.mac); nothingToGiveUp_ = false; }
    }
    Ap batches_[2][Capacity]{};
    unsigned pending_ = 0;
    size_t pendingCount_ = 0, activeCount_ = 0, pendingScan_ = 0;
    size_t giveUp_ = 0;
    bool nothingToGiveUp_ = false;
    uint32_t overflow_ = 0, overflowNew_ = 0, replaced_ = 0, stale_ = 0, given_ = 0, givenNew_ = 0;
    uint32_t seen_[Remembered]{};
    size_t seenCount_ = 0;
};
}
