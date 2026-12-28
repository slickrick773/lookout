#pragma once
#include "skateboard/frame.h"
#include <array>

namespace skateboard {

// A bar along the bottom of every page: up to five places, one tap to any of
// them from anywhere. It wraps whatever screen is showing, gives that screen
// the room above the bar, and draws the bar under it.
//
// The application owns the labels, the actions and which place is selected. A
// place may carry a mark, or a short figure (a count), drawn above its label, and
// a colour of its own (a record button that is recording, for example).
struct NavBarItem {
    const char* label = "";
    Action action = 0;
    const char* figure = "";       // For example a count. May be empty.
    Role figureRole = Role::Count; // Role::Count is the default colour.
    Glyph glyph = Glyph::None;     // A mark above the label; it takes the figure's place.
    Role role = Role::Count;       // Colour of the mark and label; Role::Count is the default.
    const Mark* mark = nullptr;    // A drawn mark above the label, as tall as the bar allows; it takes the glyph's place.
};
struct NavBarModel {
    static constexpr std::size_t most = 5;
    std::array<NavBarItem, most> items{};
    std::size_t count = 0;
    std::size_t selected = most;   // The place that is showing; `most` or more for none.
    bool underline = true;         // False: no underline; the place that is showing takes the accent colour instead.
};
inline bool validateNavBar(const NavBarModel& m) {
    if (m.count < 2 || m.count > NavBarModel::most) return false;
    for (std::size_t i = 0; i < m.count; ++i) {
        if (!m.items[i].label || !m.items[i].label[0] || !m.items[i].figure || !m.items[i].action) return false;
        for (std::size_t j = 0; j < i; ++j) if (m.items[j].action == m.items[i].action) return false;
    }
    return true;
}

// Tall enough for a thumb, and for a figure above a label.
inline int navBarHeight(Size size) { return !supported(size) ? 0 : size.height < 240 ? 30 : largePage(size) && size.height >= 400 ? 62 : 46; }
inline Rect navBarBounds(Size size) {
    const int h = navBarHeight(size);
    return {0, size.height - h, size.width, h};
}
// The room left for the page above the bar.
inline Size navBarContent(Size size) { return {size.width, size.height - navBarHeight(size)}; }
inline Rect navBarItemBounds(Size size, std::size_t count, std::size_t index) {
    const Rect bar = navBarBounds(size);
    if (!count || index >= count) return {};
    const int left = bar.x + static_cast<int>(bar.w * index / count), right = bar.x + static_cast<int>(bar.w * (index + 1) / count);
    return {left, bar.y, right - left, bar.h};
}

class NavBarScreen final : public Screen {
public:
    NavBarScreen(const NavBarModel& model, const Screen& base) : model_(model), base_(base) {}

    void paint(Painter& p, Size size, const Theme& t) const override {
        base_.paint(p, navBarContent(size), t);
        const Rect bar = navBarBounds(size);
        if (!bar.h) return;
        p.fill(bar, t.panel);
        p.fill({bar.x, bar.y, bar.w, 1}, t.border);
        // One text size for every label: the largest at which the longest still fits, up to
        // one size above the page's own text, since these are read at a glance.
        // Under drawn marks the labels keep to the smallest text, so the marks get the rows.
        int scale = marked(size) ? labelScale(size) : t.textScale + 1;
        for (std::size_t i = 0; i < model_.count; ++i) {
            const int fits = fitScale(labelBounds(size, i), model_.items[i].label, scale);
            if (fits < scale) scale = fits;
        }
        for (std::size_t i = 0; i < model_.count; ++i) {
            const NavBarItem& item = model_.items[i];
            const Rect r = navBarItemBounds(size, model_.count, i);
            const bool here = i == model_.selected;
            if (here) {
                p.fill({r.x, r.y + 1, r.w, r.h - 1}, t.background);
                if (model_.underline) p.fill({r.x + 4, r.y + r.h - 3, r.w - 8, 2}, t.accentHigh);   // An underline marks where you are.
            }
            if (i) p.fill({r.x, r.y + 6, 1, r.h - 12}, t.border);
            // The label, with the figure above it in the smallest text where there is room for both.
            const uint16_t ink = item.role != Role::Count ? color(t, item.role) : !here ? t.text : model_.underline ? t.bright : t.accent;
            p.label(labelBounds(size, i), item.label, ink, Align::Center, scale);
            if (marked(size)) {
                const Rect art{r.x + 2, r.y + 3, r.w - 4, r.h - 5 - labelRows(size)};
                if (item.mark) drawMark(p, art, *item.mark, here ? t.background : t.panel, ink);
                else if (item.glyph != Glyph::None) drawGlyph(p, art, item.glyph, ink, 2);
                else if (item.figure[0])
                    p.label(art, item.figure, item.figureRole == Role::Count ? t.muted : color(t, item.figureRole), Align::Center, 1);
            } else if (item.glyph != Glyph::None && figured(size))
                drawGlyph(p, {r.x + 2, r.y + 3, r.w - 4, r.h / 2 - 5}, item.glyph, ink, 2);
            else if (item.figure[0] && figured(size))
                p.label({r.x + 2, r.y + 2, r.w - 4, r.h / 2 - 9}, item.figure,
                        item.figureRole == Role::Count ? t.muted : color(t, item.figureRole), Align::Center, 1);
        }
    }
    HitList hits(Size size) const override {
        HitList hits = base_.hits(navBarContent(size));
        for (std::size_t i = 0; i < model_.count; ++i)
            hits.add(navBarItemBounds(size, model_.count, i), model_.items[i].action, true);
        return hits;
    }

    // Whether figures are drawn at all: when any place has one and the bar is tall enough. Every
    // label then sits on the lower line, so the words stay level with one another.
    bool figured(Size size) const {
        if (navBarHeight(size) < 36) return false;
        for (std::size_t i = 0; i < model_.count; ++i) if (model_.items[i].figure[0] || model_.items[i].glyph != Glyph::None) return true;
        return false;
    }
    // Whether drawn marks are shown: when any place has one and the bar is tall enough.
    bool marked(Size size) const {
        if (navBarHeight(size) < 36) return false;
        for (std::size_t i = 0; i < model_.count; ++i) if (model_.items[i].mark) return true;
        return false;
    }
    Rect labelBounds(Size size, std::size_t i) const {
        const Rect r = navBarItemBounds(size, model_.count, i);
        if (marked(size)) return {r.x + 1, r.y + r.h - labelRows(size) - 1, r.w - 2, labelRows(size) - 1};
        return figured(size) ? Rect{r.x + 2, r.y + r.h / 2 - 3, r.w - 4, r.h / 2 - 1} : Rect{r.x + 2, r.y + 2, r.w - 4, r.h - 6};
    }

private:
    // Under a drawn mark: one line of the smallest text and its margin, of the next size on a large page.
    static int labelScale(Size size) { return navBarHeight(size) >= 60 ? 2 : 1; }
    static int labelRows(Size size) { return 7 * labelScale(size) + 4; }
    const NavBarModel& model_;
    const Screen& base_;
};

} // namespace skateboard
