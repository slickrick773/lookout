#pragma once
// Drawing in shades: a ramp of a theme's own colours from its paper to its brightest, and a round
// dial painted pixel by pixel with it. Whole numbers only; nothing is allocated. Both ask the
// painter for the part it keeps, so a strip costs its own pixels and no more.
#include "skateboard/core.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace skateboard {
// `of` parts in 256 of `ink` over `paper`.
inline uint16_t blend(uint16_t paper, uint16_t ink, int of) {
    const auto mix = [of](int a, int b) { return a + (((b - a) * of) >> 8); };
    return static_cast<uint16_t>(mix(paper >> 11, ink >> 11) << 11 | mix((paper >> 5) & 63, (ink >> 5) & 63) << 5 | mix(paper & 31, ink & 31));
}
// 65 steps: paper, the accent in the dark, the accent, its high shade, the brightest.
class Ramp {
public:
    Ramp() = default;
    explicit Ramp(const Theme& t) {
        const uint16_t stops[] = {t.background, blend(t.background, t.accent, 96), t.accent, t.accentHigh, t.bright};
        constexpr int at[] = {0, 16, 38, 52, 64};
        for (int s = 0; s < 4; ++s)
            for (int i = at[s]; i <= at[s + 1]; ++i) steps_[static_cast<std::size_t>(i)] = blend(stops[s], stops[s + 1], (i - at[s]) * 256 / (at[s + 1] - at[s]));
    }
    // The same 65 steps through colours of the application's own: paper, then six, evenly apart.
    Ramp(uint16_t paper, const std::array<uint16_t, 6>& through) {
        for (int i = 0; i <= 64; ++i) {
            const int at = i * 6 * 4, s = std::min(5, at / 256);          // 0 to 1536, 256 to a stop.
            steps_[static_cast<std::size_t>(i)] = blend(s ? through[static_cast<std::size_t>(s - 1)] : paper, through[static_cast<std::size_t>(s)], at - s * 256);
        }
    }
    uint16_t operator[](int i) const { return steps_[static_cast<std::size_t>(i < 0 ? 0 : i > 64 ? 64 : i)]; }
private:
    std::array<uint16_t, 65> steps_{};
};
// Runs of one colour along a row, put down as single fills.
class Run {
public:
    Run(Painter& p, int x, int y) : p_(p), from_(x), y_(y) {}
    void to(int x, uint16_t color) {        // The pixel at x has this colour. Call for each x in turn.
        if (x != from_ && color != ink_) { p_.fill({from_, y_, x - from_, 1}, ink_); from_ = x; }
        ink_ = color;
    }
    void end(int x) { if (x > from_) p_.fill({from_, y_, x - from_, 1}, ink_); }
private:
    Painter& p_; int from_, y_; uint16_t ink_ = 0;
};

// Round the holder: how strong the thing is each way, as a shape that bulges where it is strongest
// and a lit rim over the ways looked at. The circle stands still and a needle is the holder: it
// goes right as they turn right. Once the way is known a mark on the rim is the thing; they turn
// until the needle meets it. (A circle that turned under a fixed needle was read as backwards.)
struct DialModel {
    const uint8_t* around = nullptr;       // Strength 0 to 100 by sector, clockwise; 255: not looked at.
    std::size_t count = 0;                 // Sectors in the circle, 8 to 72.
    int top = 0;                           // 0 to 359: where in the sectors' own count the top of the screen is.
    int you = 0;                           // 0 to 359 clockwise from the top: the way the holder faces.
    int mark = -1;                         // The same for the thing, or -1: not known.
};
namespace dial_detail {
constexpr int circle = 1024;               // Angles here: 1024 to the turn.
// The angle of (x right, y up), clockwise from the top.
inline int angleOf(int x, int y) {
    static const std::array<uint8_t, 65> steep = [] {
        std::array<uint8_t, 65> a{};
        for (int i = 0; i <= 64; ++i) a[static_cast<std::size_t>(i)] = static_cast<uint8_t>(std::lround(std::atan(i / 64.0) * circle / 6.283185307179586));
        return a;
    }();
    const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (!ax && !ay) return 0;
    const int a = ax <= ay ? steep[static_cast<std::size_t>((ax * 64 + ay / 2) / ay)] : circle / 4 - steep[static_cast<std::size_t>((ay * 64 + ax / 2) / ax)];
    const int half = y >= 0 ? a : circle / 2 - a;
    return (x >= 0 ? half : circle - half) & (circle - 1);
}
}
inline void paintDial(Painter& p, Rect box, const DialModel& m, const Theme& t) {
    using namespace dial_detail;
    const Rect show = p.kept(box);
    if (show.w <= 0 || show.h <= 0 || m.count < 8 || m.count > 72 || !m.around) return;
    const Ramp ramp(t);
    const int size = box.w < box.h ? box.w : box.h, cx = box.x + box.w / 2, cy = box.y + box.h / 2;
    const int R = size / 2 - 1, rim = R - 5, hub = R * 38 / 100, reach = R - 13;
    // How far the shape reaches for each of 256 ways, in eighths of a pixel; 0 where nothing was looked at.
    std::array<uint16_t, 256> edge{};std::array<uint8_t, 256> heat{}, seen{};
    const int n = static_cast<int>(m.count), from = ((m.top % 360 + 360) % 360) * 256 / 360;
    for (int w = 0; w < 256; ++w) {
        const int at = ((w + from) & 255) * n * 16 / 256 - 8, i = (at < 0 ? at + n * 16 : at) / 16, part = (at + 16) & 15;
        const uint8_t a = m.around[i % n], b = m.around[(i + 1) % n];
        seen[static_cast<std::size_t>(w)] = m.around[((w + from) & 255) * n / 256] <= 100;
        if (!seen[static_cast<std::size_t>(w)]) continue;
        const int va = a <= 100 ? a : b, vb = b <= 100 ? b : a, v = (va * (16 - part) + vb * part) / 16;
        heat[static_cast<std::size_t>(w)] = static_cast<uint8_t>(v);
        edge[static_cast<std::size_t>(w)] = static_cast<uint16_t>((hub + 6 + (reach - hub - 6) * v / 100) * 8);
    }
    const int way = m.you * circle / 360, mark = m.mark < 0 ? -1 : m.mark * circle / 360;
    const int meet = R * 80 / 100;         // Where the needle ends and the mark begins.
    const uint16_t grid = blend(t.background, t.border, 110), far = blend(t.background, t.accent, 18);
    for (int y = show.y; y < show.y + show.h; ++y) {
        const int dy = cy - y, inside = R * R - dy * dy;
        if (inside < 0) continue;
        int half = 0;while ((half + 1) * (half + 1) <= inside) ++half;
        const int x0 = std::max(show.x, cx - half), x1 = std::min(show.x + show.w, cx + half + 1);
        if (x0 >= x1) continue;
        Run run(p, x0, y);
        int r8 = 0;                         // The distance from the middle, in eighths, followed along the row.
        for (int x = x0; x < x1; ++x) {
            const int dx = x - cx, d2 = (dx * dx + dy * dy) * 64;
            if (x == x0) { int step = 1 << 11; while (step) { if ((r8 + step) * (r8 + step) <= d2) r8 += step; step >>= 1; } }
            else { while ((r8 + 1) * (r8 + 1) <= d2) ++r8; while (r8 * r8 > d2) --r8; }
            const int r = r8 / 8;
            uint16_t ink = t.background;
            if (r < hub - 3) ink = t.background;
            else {
                const int a = angleOf(dx, dy);
                const std::size_t w = static_cast<std::size_t>(a / 4);
                const bool sawn = seen[w];
                if (r >= rim) ink = sawn ? ramp[30 + heat[w] * 30 / 100] : (a * 72 / circle) % 2 ? grid : t.background;
                else if (r < hub) ink = blend(t.background, t.accent, 150);
                else if (r < reach + 2) {
                    ink = sawn ? far : t.background;
                    if ((r == (hub + reach) / 2 || r == reach) && (a / 6) % 2) ink = grid;       // Two dotted circles.
                    if (sawn) {
                        const int out = static_cast<int>(edge[w]) - r8;
                        if (out >= 16) {
                            const int depth = (r - hub) * 100 / (reach - hub);                     // Dark at the middle, lit toward its edge.
                            ink = ramp[8 + depth * (12 + heat[w] * 24 / 100) / 100 + heat[w] * 8 / 100];
                        } else if (out > 0) ink = ramp[26 + heat[w] * 38 / 100];                   // Its edge shines.
                        else if (out > -8) ink = blend(ink, ramp[26 + heat[w] * 38 / 100], (out + 8) * 32);
                    }
                }
                if (mark >= 0 && r >= meet) {
                    // The mark: a wedge on the rim that comes to a point inward, outlined in the paper's colour.
                    int off = ((a - mark) & (circle - 1));if (off > circle / 2) off = circle - off;
                    if (off < circle / 8) {
                        const int wide = off * r8 * 201 / 32768, blade = (r - meet) * 8 * 62 / 100;
                        if (wide <= blade) ink = t.success;
                        else if (wide <= blade + 20) ink = t.background;
                    }
                }
                if (r >= hub + 4) {
                    // The needle: a pointed blade from the middle, outlined too.
                    int off = ((a - way) & (circle - 1));if (off > circle / 2) off = circle - off;
                    if (off < circle / 8) {
                        const int wide = off * r8 * 201 / 32768;                 // Sideways from its line, eighths of a pixel.
                        const int tip = meet, neck = tip - R * 26 / 100;
                        const int blade = r > tip ? -1 : r >= neck ? (tip - r) * 8 * 62 / 100 : R * 8 * 4 / 100;
                        if (blade >= 0 && wide <= blade) ink = t.bright;
                        else if (blade >= 0 && wide <= blade + 20) ink = t.background;
                    }
                }
            }
            run.to(x, ink);
        }
        run.end(x1);
    }
}
// Readings over time as a lit shape: `heat` gives each column 0 to 100, 0 for nothing heard.
template <class Heat> void paintArea(Painter& p, Rect r, int columns, Heat heat, const Theme& t) {
    const Rect show = p.kept(r);
    if (show.w <= 0 || show.h <= 0 || columns < 2) return;
    const Ramp ramp(t);
    std::array<int16_t, 480> top{};const int w = std::min(r.w, 480);
    for (int x = 0; x < w; ++x) {
        const int at = x * (columns - 1) * 16 / (w - 1), i = at / 16, part = at & 15;
        const int a = heat(i), b = heat(i + 1 < columns ? i + 1 : i), v = !a ? (part > 7 ? b : 0) : !b ? (part > 7 ? 0 : a) : (a * (16 - part) + b * part) / 16;
        top[static_cast<std::size_t>(x)] = static_cast<int16_t>(v <= 0 ? 0 : 2 + v * (r.h - 2) / 100);
    }
    for (int y = show.y; y < show.y + show.h; ++y) {
        const int up = r.y + r.h - y;
        Run run(p, r.x, y);
        for (int x = 0; x < w; ++x) {
            const int h = top[static_cast<std::size_t>(x)];
            uint16_t ink = t.background;
            if (up <= h) ink = up > h - 2 ? ramp[34 + h * 30 / r.h] : ramp[6 + up * 34 / r.h];
            else if (up == 1) ink = blend(t.background, t.border, 128);
            run.to(r.x + x, ink);
        }
        run.end(r.x + w);
    }
}
}
