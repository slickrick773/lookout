#pragma once
#include "skateboard/frame.h"
#include <array>

namespace skateboard {

// A landing page: one band that says how things stand; under it, in whatever
// combination the application fills, a row of up to four small tiles (is each
// part working?), a row of up to four counts (what has happened?), and the
// latest few things worth a line. Each row may have a caption over it. It
// answers "is anything going on?" at a glance; every part can be tapped to go
// to the page behind it.
//
// Drawn inside a FrameScreen, which covers this page's own header band.
struct OverviewCount {
    const char* label = "";
    const char* figure = "";
    Action action = 0;
    Role role = Role::Count;       // Colour of the figure; Role::Count is the default.
};
struct OverviewTile {
    const char* label = "";
    const char* value = "";        // A word or two: "OK", "FIX 12", "NONE".
    Role role = Role::Success;     // Colour of the value: how that part is doing.
    Action action = 0;
};
struct OverviewRow {
    const char* name = "";
    const char* note = "";
    Role role = Role::Muted;       // Colour of the note and the mark at the row's left edge.
    Action action = 0;
};
struct OverviewModel {
    const char* state = "";        // The band's large line: "CLEAR", "ALERT: BODY CAM".
    const char* detail = "";       // Its small line.
    Role role = Role::Success;
    bool filled = false;           // The band in the role's colour, for a state that wants attention.
    Glyph glyph = Glyph::None;
    const char* act = "";          // A word at the band's right saying what a tap does. May be empty.
    Action action = 0;
    const char* tilesCaption = ""; // A small line over the tiles. May be empty.
    std::array<OverviewTile, 4> tiles{};
    std::size_t tileCount = 0;
    const char* countsCaption = "";
    std::array<OverviewCount, 4> counts{};
    std::size_t countCount = 0;
    // A second row of counts under the first. With one, the tiles go last, and only where they fit.
    const char* moreCaption = "";
    Role moreRole = Role::Muted;   // The caption's colour: it may have to say the counts cannot be trusted.
    std::array<OverviewCount, 4> more{};
    std::size_t moreCount = 0;
    const OverviewRow* rows = nullptr;
    std::size_t rowCount = 0;
    const char* empty = "";        // Shown where the rows would be when there are none.
    OverviewRow secondary{};       // Optional persistent second status, independent of host notices.
    bool secondaryVisible = false;
    bool fullWidthDetail = false; // Keep the body line clear of the title icon and action.
    // Up to three buttons, always in one place: along the bottom upright, at the right under the band on its side.
    std::array<ControlModel, 3> buttons{{{"", 0}, {"", 0}, {"", 0}}};
    std::size_t buttonCount = 0;
    int inset = 0;                 // Pixels to leave clear under the header, for a bar a host draws there.
};
inline bool validateOverview(const OverviewModel& m) {
    if (m.buttonCount > m.buttons.size()) return false;
    for (std::size_t i = 0; i < m.buttonCount; ++i) if (!m.buttons[i].label) return false;
    if (!m.state || !m.detail || !m.act || !m.empty || !m.tilesCaption || !m.countsCaption || m.countCount > 4 || !m.moreCaption || m.moreCount > 4 || m.tileCount > 4 ||
        (m.rowCount && !m.rows) || (m.secondaryVisible && (!m.secondary.name || !m.secondary.note))) return false;
    for (std::size_t i = 0; i < m.tileCount; ++i) if (!m.tiles[i].label || !m.tiles[i].value) return false;
    for (std::size_t i = 0; i < m.countCount; ++i) if (!m.counts[i].label || !m.counts[i].figure) return false;
    for (std::size_t i = 0; i < m.moreCount; ++i) if (!m.more[i].label || !m.more[i].figure) return false;
    for (std::size_t i = 0; i < m.rowCount; ++i) if (!m.rows[i].name || !m.rows[i].note) return false;
    return true;
}

struct OverviewLayout {
    Rect band{}, glyph{}, state{}, detail{}, act{};
    Rect secondary{}, secondaryName{}, secondaryNote{};
    int gap = 0;
    Rect tilesCaption{}, countsCaption{};
    std::array<Rect, 4> tile{};
    std::array<Rect, 4> count{};
    std::array<Rect, 4> more{};
    Rect moreCaption{};
    std::array<Rect, 3> button{};
    Rect rows{};                   // The room for the rows.
    int rowHeight = 0;
    std::size_t visible = 0;       // Rows that fit whole.
};

class OverviewScreen final : public Screen {
public:
    static constexpr std::size_t mostRows = 6;
    explicit OverviewScreen(const OverviewModel& model) : model_(model) {}

    OverviewLayout layout(Size size, int textScale) const {
        OverviewLayout l{};
        if (!supported(size)) return l;
        const Chrome c = chrome(size);
        const int gap = (model_.secondaryVisible || model_.moreCount) && size.width > size.height ? 4 : c.gap;
        l.gap = gap;
        const int x = c.body.x, w = c.body.w;
        // The buttons: along the foot on an upright page and on a large one, which has the height; else beside.
        const bool under = model_.buttonCount && (size.height > size.width || (largePage(size) && size.height >= 400)), beside = model_.buttonCount && !under;
        const int bottom = under ? c.footer.y - gap / 2 : size.height - gap;
        // On a large page they share the foot's whole width, as three do on an upright handheld.
        if (under) for (std::size_t i = 0; i < model_.buttonCount; ++i)
            l.button[i] = largePage(size) ? cell(c.footer, static_cast<int>(i), static_cast<int>(model_.buttonCount), 1, c.gap)
                                          : buttonBounds(c.footer, model_.buttons.data(), model_.buttonCount, i, c.gap);
        int y = c.body.y + (model_.inset > 0 ? model_.inset : 0);
        const int line = 7 * textScale;                               // One line of body text.
        const int tiny = 7 * captionScale(textScale);                 // One line of a caption.
        const int large = 7 * (textScale + 1);                        // The state, one size up.
        const int air = gap < c.gap ? 4 : 0;                          // On the tight page the two lines sat against the band's edges.
        const int bandH = large + line + 3 * gap + air;               // A large line, a small one, room around them.
        l.band = {x, y, w, bandH};
        const int mark = model_.glyph == Glyph::None ? 0 : 7 * (textScale + 1) + 2 * gap;
        const int actW = model_.act[0] ? static_cast<int>(lengthOf(model_.act)) * 6 * textScale + 2 * gap : 0;
        l.glyph = {x + gap, y, mark, bandH};
        l.act = {x + w - actW - gap, y, actW, bandH};
        const int textX = x + gap + mark, textW = l.act.x - gap - textX;
        l.state = {textX, y + gap / 2 + air / 2, textW, large + gap};
        l.detail = {textX, l.state.y + l.state.h, textW, y + bandH - gap / 2 - air / 2 - l.state.y - l.state.h};
        if(model_.fullWidthDetail) {
            l.detail.x=x+gap;l.detail.w=w-2*gap;
            l.glyph.h=l.state.y+l.state.h-y;l.act.h=l.glyph.h;
        }
        y += bandH + gap;
        int cw = w;                                                   // The width under the band: less with buttons beside it.
        if (beside) {
            int wide = 0;
            for (std::size_t i = 0; i < model_.buttonCount; ++i) wide = std::max(wide, buttonWidth(model_.buttons[i].label));
            for (std::size_t i = 0; i < model_.buttonCount; ++i) l.button[i] = {x + w - wide, y + static_cast<int>(i) * (buttonHeight + gap), wide, buttonHeight};
            cw -= wide + gap;
        }
        if (model_.secondaryVisible) {
            const int height = std::max(44, 2 * line + 3 * gap);
            l.secondary = {x, y, cw, height};
            l.secondaryName = {x + gap, y + gap, cw - 2 * gap, line};
            l.secondaryNote = {x + gap, y + height - gap - line, cw - 2 * gap, line};
            y += height + gap;
        }
        const int caption = tiny + gap / 2;                           // A caption is one line of the smallest text.
        int tilesW = w;
        const auto tiles = [&] {
            if (model_.tilesCaption[0]) { l.tilesCaption = {x, y, tilesW, caption}; y += caption; }
            const int tileH = tiny + line + gap + gap / 2;            // A small label over a word in the page's text.
            const Rect strip{x, y, tilesW, tileH};
            for (std::size_t i = 0; i < model_.tileCount; ++i)
                l.tile[i] = cell(strip, static_cast<int>(i), static_cast<int>(model_.tileCount), 1, gap);
            y += tileH + gap;
        };
        if (model_.tileCount && !model_.moreCount) tiles();
        if (model_.countCount && model_.countsCaption[0]) { l.countsCaption = {x, y, cw, caption}; y += caption; }
        if (model_.countCount) {
            int countH = tiny + 7 * (textScale + 1) + 3 * gap;        // A small label over a large figure.
            if (model_.moreCount) {                                   // Two rows on a full, wide screen give up room around the words, not the words.
                const int over = y + 2 * countH + gap + (model_.moreCaption[0] ? caption : 0) - size.height + 1;
                if (over > 0) countH -= std::min((over + 1) / 2, 2 * gap);
            }
            const Rect strip{x, y, cw, countH};
            for (std::size_t i = 0; i < model_.countCount; ++i)
                l.count[i] = cell(strip, static_cast<int>(i), static_cast<int>(model_.countCount), 1, gap);
            y += countH + gap;
            if (model_.moreCount) {
                if (model_.moreCaption[0]) { l.moreCaption = {x, y, cw, caption}; y += caption; }
                const Rect second{x, y, cw, countH};
                for (std::size_t i = 0; i < model_.moreCount; ++i)
                    l.more[i] = cell(second, static_cast<int>(i), static_cast<int>(model_.moreCount), 1, gap);
                y += countH + gap;
                const int need = (model_.tilesCaption[0] ? caption : 0) + tiny + line + gap + gap / 2;
                const int most = under ? bottom : size.height - gap / 2;
                if (beside) {                                         // Under the buttons when there is room, else next to them.
                    const int last = static_cast<int>(model_.buttonCount) - 1, spaces = last + 1;
                    int clear = std::max(y, l.button[last].y + buttonHeight + gap);
                    const int over = clear + need - most, each = (over + spaces - 1) / spaces;
                    if (over > 0 && each < gap && l.button[last].y + buttonHeight + gap - spaces * each >= y) {   // A little short: the spaces give it.
                        for (int i = 1; i <= last; ++i) l.button[i].y -= i * each;
                        clear -= spaces * each;
                    }
                    if (clear + need <= most) y = clear;
                    else if (y < clear) tilesW = cw;
                }
                if (model_.tileCount && y + need <= most) tiles();
            }
        }
        l.rowHeight = line + 2 * gap;
        l.rows = {x, y, w, bottom > y ? bottom - y : 0};
        const std::size_t fit = l.rowHeight ? static_cast<std::size_t>(l.rows.h / l.rowHeight) : 0;
        const std::size_t most = fit < mostRows ? fit : mostRows;
        l.visible = model_.rowCount < most ? model_.rowCount : most;
        return l;
    }
    Rect rowBounds(Size size, int textScale, std::size_t slot) const {
        const OverviewLayout l = layout(size, textScale);
        if (slot >= l.visible) return {};
        return {l.rows.x, l.rows.y + static_cast<int>(slot) * l.rowHeight, l.rows.w, l.rowHeight - 1};
    }

    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        const OverviewLayout l = layout(size, t.textScale);
        p.fill({0, 0, size.width, size.height}, t.background);
        const uint16_t tone = color(t, model_.role);
        // The band: filled with the role's colour and dark words when it wants attention,
        // otherwise a quiet panel with the words in the role's colour.
        const uint16_t ground = model_.filled ? tone : t.panel, ink = model_.filled ? t.background : tone;
        p.fill(l.band, ground);
        if (!model_.filled) p.outline(l.band, t.border);
        if (l.glyph.w) drawGlyph(p, l.glyph, model_.glyph, ink, t.textScale + 1);
        p.label(l.state, model_.state, ink, Align::Left, t.textScale + 1);
        p.label(l.detail, model_.detail, model_.filled ? t.background : t.text, Align::Left, t.textScale);
        if (l.act.w) p.label(l.act, model_.act, ink, Align::Right, t.textScale);
        if (l.secondary.h) {
            p.fill(l.secondary, t.panel);
            p.outline(l.secondary, color(t, model_.secondary.role));
            p.label(l.secondaryName, model_.secondary.name, color(t, model_.secondary.role), Align::Left, t.textScale);
            p.label(l.secondaryNote, model_.secondary.note, t.text, Align::Left, t.textScale);
        }
        const int pad = l.gap, small = captionScale(t.textScale), tiny = 7 * small;
        if (l.tilesCaption.h) p.label(l.tilesCaption, model_.tilesCaption, t.muted, Align::Left, small);
        for (std::size_t i = 0; i < model_.tileCount; ++i) {
            const Rect r = l.tile[i];
            if (!r.h) continue;
            const OverviewTile& tile = model_.tiles[i];
            p.fill(r, t.panel);
            p.outline(r, t.border);
            p.label({r.x + pad / 2, r.y + pad / 4, r.w - pad, tiny + pad / 2}, tile.label, t.muted, Align::Left, small);
            p.label({r.x + pad / 2, r.y + tiny + pad / 2, r.w - pad, r.h - tiny - pad / 2 - pad / 4}, tile.value, color(t, tile.role), Align::Left, t.textScale);
        }
        if (l.countsCaption.h) p.label(l.countsCaption, model_.countsCaption, t.muted, Align::Left, small);
        if (l.moreCaption.h) p.label(l.moreCaption, model_.moreCaption, color(t, model_.moreRole), Align::Left, small);
        for (std::size_t k = 0; k < model_.countCount + model_.moreCount; ++k) {
            const bool under = k >= model_.countCount;
            const std::size_t i = under ? k - model_.countCount : k;
            const Rect r = under ? l.more[i] : l.count[i];
            const OverviewCount& count = under ? model_.more[i] : model_.counts[i];
            p.fill(r, t.panel);
            p.outline(r, t.border);
            p.label({r.x + pad, r.y + pad / 2, r.w - 2 * pad, tiny + pad}, count.label, t.muted, Align::Left, small);
            p.label({r.x + pad, r.y + tiny + pad, r.w - 2 * pad, r.h - tiny - pad - pad / 2}, count.figure,
                    count.role == Role::Count ? t.bright : color(t, count.role), Align::Left, t.textScale + 1);
        }
        for (std::size_t i = 0; i < model_.buttonCount; ++i)
            p.button(l.button[i], model_.buttons[i].label, t, false, model_.buttons[i].state);
        if (!l.visible) {
            if (model_.empty[0] && l.rows.h >= 7 * t.textScale) p.label({l.rows.x, l.rows.y, l.rows.w, l.rowHeight}, model_.empty, t.muted, Align::Left, t.textScale);
            return;
        }
        for (std::size_t slot = 0; slot < l.visible; ++slot) {
            const Rect r = rowBounds(size, t.textScale, slot);
            const OverviewRow& row = model_.rows[slot];
            p.fill({r.x, r.y, r.w, 1}, t.border);
            p.fill({r.x, r.y + 3, 2 * t.textScale, r.h - 5}, color(t, row.role));
            const int half = (r.w - 4 * t.textScale) / 2;
            p.label({r.x + 4 * t.textScale, r.y + 1, half, r.h - 1}, row.name, t.text, Align::Left, t.textScale);
            p.label({r.x + r.w - half, r.y + 1, half, r.h - 1}, row.note, color(t, row.role), Align::Right, t.textScale);
        }
    }
    HitList hits(Size size) const override { return hitsAt(size, lastScale(size)); }
    // The layout follows the text size, so hits need it too; `hits(size)` assumes the automatic one.
    HitList hitsAt(Size size, int textScale) const {
        HitList hits;
        const OverviewLayout l = layout(size, textScale);
        if (model_.action) hits.add(l.band, model_.action, true);
        for (std::size_t i = 0; i < model_.buttonCount; ++i) Control{l.button[i], model_.buttons[i].label, model_.buttons[i].action, model_.buttons[i].state}.addHit(hits);
        if (model_.secondaryVisible && model_.secondary.action) hits.add(l.secondary, model_.secondary.action, true);
        for (std::size_t i = 0; i < model_.tileCount; ++i) if (model_.tiles[i].action && l.tile[i].h) hits.add(l.tile[i], model_.tiles[i].action, true);
        for (std::size_t i = 0; i < model_.countCount; ++i) if (model_.counts[i].action) hits.add(l.count[i], model_.counts[i].action, true);
        for (std::size_t i = 0; i < model_.moreCount; ++i) if (model_.more[i].action) hits.add(l.more[i], model_.more[i].action, true);
        for (std::size_t slot = 0; slot < l.visible; ++slot) if (model_.rows[slot].action) hits.add(rowBounds(size, textScale, slot), model_.rows[slot].action, true);
        return hits;
    }
    // An application that overrides the text size says so here, so taps land where things were drawn.
    void textScale(int scale) { scale_ = scale; }

private:
    static std::size_t lengthOf(const char* s) { std::size_t n = 0; while (s[n] && n < 32) ++n; return n; }
    int lastScale(Size size) const { return scale_ ? scale_ : sized(Theme{}, size).textScale; }
    const OverviewModel& model_;
    int scale_ = 0;
};

} // namespace skateboard
