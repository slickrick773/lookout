#pragma once
// One part of a book as one long page, dragged up and down: each entry's name, its mark, its drawing
// and its words, one after the other. A tap in a list can start it at any entry.
#include "badge.h"
#include <cstring>

namespace skateboard {
struct ReaderEntry {
    const char* name;                       // Short enough for its row upright at full size, beside its mark.
    const char* mark;                       // A few characters in the accent colour, such as a year, or "".
    uint8_t emblem;                         // Its drawing, or emblem::count for none.
    const char* says;                       // Paragraphs, with a line break between them.
};
struct ReaderPart { const char* name; const ReaderEntry* entries; std::size_t count; };

class ReaderScreen final : public Screen {
public:
    static constexpr std::size_t most = 96;
    void show(const ReaderPart& part, int offset) { part_ = &part; offset_ = offset; }
    static Rect viewport(Size size) {
        const auto c = chrome(size);
        const int top = c.body.y - c.gap;
        return {c.body.x, top, c.body.w, size.height - top};
    }
    // How far down the page entry `i` starts, and how far the page goes: the last entry can be brought to the top too.
    int start(const ReaderPart& part, std::size_t i, Size size, int scale) const {
        measure(part, size, scale);
        return tops_[std::min(i, part.count - 1)];
    }
    int limit(const ReaderPart& part, Size size, int scale) const {
        measure(part, size, scale);
        return std::max(tops_[part.count - 1], tops_[part.count] - viewport(size).h);
    }
    HitList hits(Size) const override { return {}; }
    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size) || !part_) return;
        p.fill({0, 0, size.width, size.height}, t.background);
        const Rect view = viewport(size), show = p.kept(view);
        const int room = limit(*part_, size, t.textScale), offset = std::clamp(offset_, 0, room);
        ClippedPainter clip(p, view);
        for (std::size_t i = 0; i < part_->count; ++i) {                     // Only the entries that are in sight.
            const int y = view.y - offset + tops_[i], end = view.y - offset + tops_[i + 1];
            if (end > show.y && y < show.y + show.h) draw(&clip, part_->entries[i], view, y, size, t.textScale, &t);
        }
        if (room) {
            const int thumb = std::max(16, view.h * view.h / (room + view.h));
            p.fill({size.width - 6, view.y, 5, view.h}, t.panel);       // As wide as a list's, to be seen for what it is.
            p.fill({size.width - 6, view.y + int(int64_t(offset) * (view.h - thumb) / room), 5, thumb}, t.accentHigh);
        }
    }

private:
    void measure(const ReaderPart& part, Size size, int scale) const {
        if (measured_ == &part && size_.width == size.width && size_.height == size.height && scale_ == scale) return;
        const auto view = viewport(size);
        int y = 0;
        for (std::size_t i = 0; i < part.count && i < most; ++i) {
            tops_[i] = y;
            y += draw(nullptr, part.entries[i], view, 0, size, scale, nullptr);
        }
        tops_[part.count] = y;
        measured_ = &part; size_ = size; scale_ = scale;
    }
    // Draws one entry from `top` down when there is a painter; its height either way.
    static int draw(Painter* p, const ReaderEntry& e, Rect v, int top, Size size, int s, const Theme* t) {
        const int line = 10 * s, x = v.x;
        int y = top + 8, w = v.w - 6;
        const bool drawn = e.emblem < emblem::count, wide = size.width > size.height;
        const int big = int(std::strlen(e.name)) * 6 * (s + 1) <= w - (drawn && wide ? badgeSide + 14 : 0) ? s + 1 : s;
        if (drawn) {
            const int bx = wide ? v.x + v.w - 6 - badgeSide : v.x + (v.w - badgeSide) / 2;
            if (p) paintBadge(*p, e.emblem, bx + badgeSide / 2, y + badgeSide / 2, -1, t->accentHigh, *t);
            if (wide) w -= badgeSide + 14; else y += badgeSide + 12;
        }
        if (p) p->label({x, y, w, 9 * big}, e.name, t->bright, Align::Left, big);
        y += 9 * big + 4;
        if (*e.mark) {
            if (p) p->label({x, y, w, line}, e.mark, t->accentHigh, Align::Left, s);
            y += line + 2;
        }
        if (p) p->fill({x, y, w, 1}, t->border);
        y += 8;
        char part[64];
        const int room = std::min(63, w / (6 * s));
        for (const char* at = e.says; *at;) {
            if (*at == '\n') { y += line / 2 + 2; ++at; continue; }
            int n = 0, cut = 0;
            while (at[n] && at[n] != '\n' && n < room) { if (at[n] == ' ') cut = n; ++n; }
            if (at[n] && at[n] != '\n' && at[n] != ' ' && cut) n = cut;
            if (p) {
                std::memcpy(part, at, std::size_t(n));
                part[n] = 0;
                p->label({x, y, w, 8 * s}, part, t->text, Align::Left, s);
            }
            y += line;
            at += n;
            while (*at == ' ') ++at;
        }
        if (drawn && wide) y = std::max(y, top + badgeSide + 12);
        return y - top + 18;
    }
    const ReaderPart* part_ = nullptr;
    int offset_ = 0;
    mutable const ReaderPart* measured_ = nullptr;
    mutable Size size_{};
    mutable int scale_ = 0;
    mutable std::array<int, most + 1> tops_{};
};
}
