#pragma once
#include "skateboard/core.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace skateboard {

// A display in front of the real one that leaves out a strip the panel already shows. A page that is drawn
// again because one figure changed is mostly the same pixels, and sending them is most of the time a frame
// takes (and holds the bus, where a card shares it).
//
// It knows a strip by a 32-bit sum of its pixels, so one in some four thousand million changes could be
// missed; and something else might write to the panel, or a write go wrong. So what is remembered is let go
// every `keepMs`, and the next frame is sent whole. Call forget() when the panel is turned, cleared, or
// written to by anything else. One task only.
class UnchangedStrips final : public Display {
public:
    explicit UnchangedStrips(Display& to, uint32_t keepMs = 15000) : to_(to), keepMs_(keepMs) {}
    void forget() { for (auto& e : held_) e.where = {}; }
    // Once a pass, with the time.
    void now(uint32_t ms) { if (ms - since_ >= keepMs_) { since_ = ms; forget(); } }
    bool write(Rect where, const uint16_t* pixels) override {
        const uint32_t sum = sumOf(pixels, static_cast<std::size_t>(where.w) * where.h);
        Entry* same = nullptr;
        for (auto& e : held_) {
            if (e.where.x == where.x && e.where.y == where.y && e.where.w == where.w && e.where.h == where.h) same = &e;
            else if (overlap(e.where, where)) e.where = {};      // About to be drawn over, in part or whole.
        }
        if (same && same->sum == sum) { ++skipped_; return true; }
        if (same) same->where = {};
        ++sent_;
        if (!to_.write(where, pixels)) return false;
        for (auto& e : held_) if (!e.where.w) { e = {where, sum}; break; }       // No room: that one is sent each time.
        return true;
    }
    uint32_t sent() const { return sent_; }
    uint32_t skipped() const { return skipped_; }

private:
    struct Entry { Rect where{}; uint32_t sum = 0; };
    static bool overlap(Rect a, Rect b) { return a.w && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }
    static uint32_t sumOf(const uint16_t* pixels, std::size_t count) {
        uint32_t sum = 2166136261u; std::size_t i = 0;
        for (; i + 1 < count; i += 2) {
            uint32_t two; std::memcpy(&two, pixels + i, 4);
            sum = (sum ^ two) * 16777619u; sum ^= sum >> 15;
        }
        if (i < count) { sum = (sum ^ pixels[i]) * 16777619u; sum ^= sum >> 15; }
        return sum;
    }
    Display& to_; uint32_t keepMs_, since_ = 0, sent_ = 0, skipped_ = 0;
    std::array<Entry, 40> held_{};
};

}
