#pragma once
// An emblem on a round face, with a thin ring in four quarters round it.
#include "emblems.h"
#include "heat.h"
#include <algorithm>
#include <array>
#include <cstdlib>

namespace skateboard {
// `bars` quarters of the ring are lit; below zero the ring is whole and quiet. Edges are smoothed
// against the page's own colour, so it stands on that.
inline constexpr int badgeSide = 138;
inline void paintBadge(Painter& p, uint8_t which, int cx, int cy, int bars, uint16_t ink, const Theme& t) {
    constexpr int half = badgeSide / 2, disc = 60, ringIn = 65, ringOut = 68, in = emblem::side / 2;
    const Rect show = p.kept({cx - half, cy - half, badgeSide, badgeSide});
    if (show.w <= 0 || show.h <= 0 || which >= emblem::count) return;
    const uint16_t face = blend(t.background, ink, 26), body = blend(t.background, ink, 74), dim = blend(t.background, t.border, 150);
    // A sixteenth of a pixel is enough for a smooth edge.
    const auto far16 = [](int d2) {
        uint32_t v = uint32_t(d2) << 8, r = 0, bit = 1u << 22;
        while (bit > v) bit >>= 2;
        while (bit) { if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; } else r >>= 1; bit >>= 2; }
        return int(r);
    };
    const auto cover = [](int sixteenths) { return std::clamp(sixteenths + 8, 0, 16) * 16; };
    std::array<uint16_t, badgeSide> row;
    std::array<uint16_t, 16> look;
    for (int y = show.y; y < show.y + show.h; ++y) {
        const int dy = y - cy;
        // The line is a little brighter at the top than at the foot.
        const uint16_t line = blend(ink, t.bright, std::clamp(70 - (dy + in) * 70 / (2 * in), 0, 70));
        look[0] = face;
        for (int i = 1; i < 6; ++i) look[std::size_t(i)] = blend(face, line, i * 256 / 6);
        for (int i = 0; i < 6; ++i) look[std::size_t(6 + i)] = blend(body, line, i * 256 / 5);
        for (int i = 1; i < 5; ++i) look[std::size_t(11 + i)] = blend(body, t.bright, i * 64);
        for (int i = 0; i < badgeSide; ++i) {
            const int dx = i - half, d2 = dx * dx + dy * dy;
            uint16_t k = t.background;
            if (d2 < (disc - 1) * (disc - 1)) k = look[std::size_t(emblem::cell(which, dx + in, dy + in))];
            else if (d2 <= (disc + 1) * (disc + 1)) k = blend(t.background, face, cover(disc * 16 - far16(d2)));
            else if (d2 >= (ringIn - 1) * (ringIn - 1) && d2 <= (ringOut + 1) * (ringOut + 1)) {
                const bool gap = bars >= 0 && (std::abs(dx) < 4 || std::abs(dy) < 4);
                const int quarter = dx > 0 ? (dy < 0 ? 0 : 1) : (dy > 0 ? 2 : 3), far = far16(d2);
                if (!gap) k = blend(t.background, bars >= 0 && quarter < bars ? ink : dim,
                                  std::min(cover(ringOut * 16 - far), cover(far - ringIn * 16)));
            }
            row[std::size_t(i)] = k;
        }
        p.pixels(cx - half, y, row.data(), badgeSide);
    }
}
}
