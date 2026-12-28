#pragma once
#include "skateboard/presentation.h"
#include <array>

namespace skateboard {

// Small built-in marks on a 7x7 grid, drawn the same way as text.
enum class Glyph : uint8_t { None, Menu, Back, Ring, Dot, Fix, Nodes, Card, Battery, Rotate, Home, Bell, Scan, Flag, Warn, Check };

// Draw `glyph` centred in `box`, at `scale` or the largest smaller scale that fits.
inline void drawGlyph(Painter& painter, Rect box, Glyph glyph, uint16_t color, int scale = 1) {
    static constexpr uint8_t shapes[][7] = {
        {0, 0, 0, 0, 0, 0, 0},
        {0b0000000, 0b1111111, 0b0000000, 0b1111111, 0b0000000, 0b1111111, 0b0000000}, // Menu
        {0b0001000, 0b0011000, 0b0111000, 0b1111111, 0b0111000, 0b0011000, 0b0001000}, // Back
        {0b0011100, 0b0100010, 0b1000001, 0b1000001, 0b1000001, 0b0100010, 0b0011100}, // Ring
        {0b0011100, 0b0111110, 0b1111111, 0b1111111, 0b1111111, 0b0111110, 0b0011100}, // Dot
        {0b0001000, 0b0001000, 0b0011100, 0b1110111, 0b0011100, 0b0001000, 0b0001000}, // Fix
        {0b0001000, 0b0010100, 0b0010100, 0b0100010, 0b0100010, 0b1000001, 0b1111111}, // Nodes
        {0b0011111, 0b0110101, 0b1010101, 0b1000001, 0b1000001, 0b1000001, 0b1111111}, // Card
        {0b0000000, 0b1111110, 0b1000011, 0b1011011, 0b1000011, 0b1111110, 0b0000000}, // Battery
        {0b0011110, 0b0100001, 0b1000001, 0b1000111, 0b1000010, 0b0100000, 0b0011110}, // Rotate
        {0b0001000, 0b0011100, 0b0111110, 0b1111111, 0b0110110, 0b0110110, 0b0110110}, // Home
        {0b0001000, 0b0011100, 0b0111110, 0b0111110, 0b0111110, 0b1111111, 0b0001000}, // Bell
        {0b0011100, 0b0100010, 0b1001001, 0b1011101, 0b1001001, 0b0100010, 0b0011100}, // Scan
        {0b0111111, 0b0111110, 0b0111111, 0b0100000, 0b0100000, 0b0100000, 0b0100000}, // Flag
        {0b0001000, 0b0011100, 0b0010100, 0b0110110, 0b0111110, 0b1110111, 0b1111111}, // Warn
        {0b0000000, 0b0000001, 0b0000011, 0b1000110, 0b1101100, 0b0111000, 0b0010000}, // Check
    };
    const auto index = static_cast<std::size_t>(glyph);
    if (glyph == Glyph::None || index >= sizeof(shapes) / sizeof(shapes[0]) || scale < 1) return;
    while (scale > 1 && (7 * scale > box.w || 7 * scale > box.h)) --scale;
    if (7 * scale > box.w || 7 * scale > box.h) return;
    const int x = box.x + (box.w - 7 * scale) / 2, y = box.y + (box.h - 7 * scale) / 2;
    for (int row = 0; row < 7; ++row)
        for (int col = 0; col < 7; ++col)
            if (shapes[index][row] & (1 << (6 - col)))
                painter.fill({x + col * scale, y + row * scale, scale, scale}, color);
}

// A drawn mark: a 16-level mask, two pixels to a byte, the left one in the high half.
// 0 leaves the paper alone and 15 is full ink, so one drawing takes any colour.
struct Mark { int w = 0, h = 0; const uint8_t* pixels = nullptr; };
// How a mark is sized in its box: at its own size (smaller where the box is), or as large as fits.
enum class MarkFit : uint8_t { Own, Fill };

namespace mark_detail {
inline int level(const Mark& mark, int x, int y) {
    x = x < 0 ? 0 : x >= mark.w ? mark.w - 1 : x;
    y = y < 0 ? 0 : y >= mark.h ? mark.h - 1 : y;
    const int pixel = y * mark.w + x;
    return (mark.pixels[pixel / 2] >> (pixel % 2 ? 0 : 4)) & 15;
}
// Paper to ink in 256 steps.
inline uint16_t shade(uint16_t paper, uint16_t ink, int value) {
    auto mix = [value](int from, int to) { return from + (to - from) * value / 255; };
    return static_cast<uint16_t>(mix(paper >> 11, ink >> 11) << 11 | mix((paper >> 5) & 63, (ink >> 5) & 63) << 5 |
                                 mix(paper & 31, ink & 31));
}
}

// Draw `mark` in `box` with its shape kept, in `ink` on `paper`. Between the mask's own
// pixels the level is interpolated, so a mark drawn larger than it was made stays smooth.
inline void drawMark(Painter& painter, Rect box, const Mark& mark, uint16_t paper, uint16_t ink,
                     MarkFit fit = MarkFit::Fill, Align align = Align::Center) {
    if (!mark.pixels || mark.w <= 0 || mark.h <= 0 || box.w <= 0 || box.h <= 0) return;
    int width = mark.w, height = mark.h;
    if (fit == MarkFit::Fill || width > box.w || height > box.h) {
        height = box.h; width = mark.w * height / mark.h;
        if (width > box.w) { width = box.w; height = mark.h * width / mark.w; }
        if (fit == MarkFit::Own && (width > mark.w || height > mark.h)) { width = mark.w; height = mark.h; }
    }
    if (width <= 0 || height <= 0) return;
    const int left = align == Align::Left ? box.x : align == Align::Right ? box.x + box.w - width : box.x + (box.w - width) / 2;
    const int top = box.y + (box.h - height) / 2;
    // Only the pixels the painter can show are worked out: a page painted in strips asks
    // for the whole mark once per strip, and most of it is outside each one.
    const Rect seen = painter.kept({left, top, width, height});
    if (seen.w <= 0 || seen.h <= 0) return;
    for (int y = seen.y - top; y < seen.y - top + seen.h; ++y) {
        int sy = (2 * y + 1) * mark.h * 128 / height - 128; if (sy < 0) sy = 0;
        const int y0 = sy >> 8, fy = sy & 255;
        for (int x = seen.x - left; x < seen.x - left + seen.w; ++x) {
            int sx = (2 * x + 1) * mark.w * 128 / width - 128; if (sx < 0) sx = 0;
            const int x0 = sx >> 8, fx = sx & 255;
            const int upper = mark_detail::level(mark, x0, y0) * (256 - fx) + mark_detail::level(mark, x0 + 1, y0) * fx;
            const int lower = mark_detail::level(mark, x0, y0 + 1) * (256 - fx) + mark_detail::level(mark, x0 + 1, y0 + 1) * fx;
            const int value = (upper * (256 - fy) + lower * fy) * 17 >> 16;   // 0..255
            if (value) painter.fill({left + x, top + y, 1, 1}, mark_detail::shade(paper, ink, value));
        }
    }
}

// Status symbols for the header, drawn on a 24x24 grid: 24 pixels tall at body
// text size 2 (the 3.5-inch display) and 12 at size 1. Colour carries the state.
// BatteryCharging is the battery with a lightning bolt through its fill.
enum class Symbol : uint8_t { None, Pin, Card, Battery, Nodes, Phone, Position, BatteryCharging };

namespace frame_detail {
// A length given in 24ths of the symbol height, in pixels at `scale`.
inline int units(int value, int scale) { return (value * scale + 1) / 2; }
inline int symbolWidth(Symbol symbol, int scale) {
    return symbol == Symbol::None ? 0 : units(symbol == Symbol::Battery || symbol == Symbol::BatteryCharging ? 30 : 24, scale);
}
}

// Draw `symbol` centred vertically at the left of `box`. `level` is the
// battery's charge, 0 to 100, shown as its fill. `behind` is the colour under
// the symbol: the charging bolt is drawn in it where it crosses the fill, and
// in `color` where it crosses the empty part, so it shows at any charge.
inline void drawSymbol(Painter& painter, Rect box, Symbol symbol, uint16_t color, int scale = 2, int level = 100, uint16_t behind = 0) {
    using frame_detail::units;
    if (symbol == Symbol::None || scale < 1) return;
    const int height = units(24, scale), top = box.y + (box.h - height) / 2;
    if (symbol == Symbol::Battery || symbol == Symbol::BatteryCharging) {
        // A wide body with a terminal on the right; the fill shows the charge.
        const int w = units(27, scale), h = units(14, scale), line = units(2, scale);
        const int x = box.x, y = box.y + (box.h - h) / 2;
        painter.fill({x, y, w, line}, color);
        painter.fill({x, y + h - line, w, line}, color);
        painter.fill({x, y, line, h}, color);
        painter.fill({x + w - line, y, line, h}, color);
        painter.fill({x + w, y + (h - units(6, scale)) / 2, units(3, scale), units(6, scale)}, color);
        const int clamped = level < 0 ? 0 : level > 100 ? 100 : level;
        const int inner = w - 2 * line - 2 * units(1, scale);
        const int innerX = x + line + units(1, scale), innerY = y + line + units(1, scale), innerH = h - 2 * line - 2 * units(1, scale);
        const int filled = inner * clamped / 100;
        painter.fill({innerX, innerY, filled, innerH}, color);
        if (symbol == Symbol::BatteryCharging && innerH > 0) {
            // A bolt 8 wide by 10 tall, as tall as the inside of the outline and centred in it.
            static constexpr uint8_t bolt[10] = {0x07, 0x0E, 0x1C, 0x38, 0x7F, 0xFE, 0x1C, 0x38, 0x70, 0xE0};
            const int boltH = h - 2 * line, boltY = y + line, boltW = (boltH * 8 + 9) / 10, boltX = innerX + (inner - boltW) / 2;
            for (int row = 0; row < boltH; ++row) {
                const uint8_t bits = bolt[row * 10 / boltH];
                const bool inFill = row + boltY >= innerY && row + boltY < innerY + innerH;
                for (int col = 0; col < boltW; ++col)
                    if ((bits >> (7 - col * 8 / boltW)) & 1u)
                        painter.fill({boltX + col, boltY + row, 1, 1}, inFill && boltX + col < innerX + filled ? behind : color);
            }
        }
        return;
    }
    static constexpr uint32_t art[][24] = {
        // Pin: a map pin, for position fix.
        {0x000000,0x007E00,0x01FF80,0x03FFC0,0x07FFE0,0x07C3E0,0x0781E0,0x0781E0,0x0781E0,0x0781E0,0x07C3E0,0x07FFE0,
         0x03FFC0,0x03FFC0,0x01FF80,0x01FF80,0x00FF00,0x00FF00,0x007E00,0x007E00,0x003C00,0x001800,0x000000,0x000000},
        // Card: a storage card outline with its contacts.
        {0x000000,0x003FF0,0x007FF0,0x00E030,0x01C030,0x03EDB0,0x076DB0,0x0E6DB0,0x0C6DB0,0x0C6DB0,0x0C0030,0x0C0030,
         0x0C0030,0x0C0030,0x0C0030,0x0C0030,0x0C0030,0x0C0030,0x0C0030,0x0C0030,0x0C0030,0x0FFFF0,0x0FFFF0,0x000000},
        // Nodes: three radios joined, for radio nodes working with this board.
        {0x000000,0x000000,0x001C00,0x003E00,0x007F00,0x007F00,0x007F00,0x003E00,0x007F00,0x007700,0x00E380,0x01C380,0x01C1C0,0x0381C0,0x0380E0,0x1F00F8,0x3E007C,0x7F00FE,0x7FFFFE,0x7FFFFE,0x3E007C,0x1C0038,0x000000,0x000000},
        // Phone: a handset, for a link to a phone.
        {0x000000,0x01FF80,0x03FFC0,0x0300C0,0x037EC0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x0300C0,0x033CC0,0x033CC0,0x0300C0,0x03FFC0,0x01FF80,0x000000},
        // Position: a satellite with its panels spread and two waves below, for position fix.
        {0x020000,0x070000,0x0F0000,0x1EC000,0x0DE000,0x03E000,0x03EC00,0x01FE00,0x003F00,0x007F80,0x007F80,0x003F00,0x007FE0,0x306DF0,0x3601F0,0x3301EC,0x1980DE,0x08803C,0x0E0038,0x03C010,0x01C000,0x000000,0x000000,0x000000},
    };
    const uint32_t* rows = art[symbol == Symbol::Pin ? 0 : symbol == Symbol::Card ? 1 : symbol == Symbol::Nodes ? 2 : symbol == Symbol::Phone ? 3 : 4];
    auto on = [&](int col, int row) { return (rows[row] >> (23 - col)) & 1u; };
    if (scale >= 3 && scale % 2) {
        // Half as large again, and so on: each pixel takes the art's nearest, a row's lit runs filled whole.
        for (int row = 0; row < height; ++row)
            for (int col = 0, from = -1; col <= height; ++col) {
                const bool lit = col < height && on(col * 24 / height, row * 24 / height);
                if (lit && from < 0) from = col;
                if (!lit && from >= 0) { painter.fill({box.x + from, top + row, col - from, 1}, color); from = -1; }
            }
    } else if (scale >= 2) {
        const int block = scale / 2;
        for (int row = 0; row < 24; ++row)
            for (int col = 0; col < 24; ++col)
                if (on(col, row)) painter.fill({box.x + col * block, top + row * block, block, block}, color);
    } else {
        // Half size: a pixel is lit if any of the four it stands for is.
        for (int row = 0; row < 12; ++row)
            for (int col = 0; col < 12; ++col)
                if (on(2*col, 2*row) || on(2*col+1, 2*row) || on(2*col, 2*row+1) || on(2*col+1, 2*row+1))
                    painter.fill({box.x + col, top + row, 1, 1}, color);
    }
}

// One status reading: an optional mark or symbol, an optional short text, and a
// semantic colour. With none of them the slot is empty. A symbol takes the
// place of the small mark; `level` is the battery symbol's charge, 0 to 100.
struct StatusItem {
    Glyph glyph = Glyph::None;
    const char* text = nullptr;
    Role role = Role::Muted;
    Symbol symbol = Symbol::None;
    uint8_t level = 100;
    const char* under = nullptr;   // A few characters in the smallest text beneath a symbol, for example "64%".
    Action action = 0;           // Optional individual header shortcut.
    bool present() const { return glyph != Glyph::None || symbol != Symbol::None || (text && text[0]); }
};

// A header, and optionally a footer, that stay on screen around every page.
//
// Header: a navigation chip (menu on the home page, back elsewhere), the page
// title, and up to three status symbols on the right whose colour carries the
// state, such as position fix, storage card and battery charge.
//
// Footer: optional. It appears only when the model gives it something to
// show: up to three readings on the left and one framed primary control on the
// right, such as START / STOP. A page that needs neither gets the full height.
//
// Tabs: optional. Up to four, in a band under the header, the selected one
// underlined. They switch between pages that belong together, such as a
// device's SCANNING and CONNECTION views.
//
// The application supplies every word, colour and action.
// How the tab band is drawn. Tabs are pages of one thing: plain labels, the
// selected one underlined. Buttons are things to do to the page below (sort
// it, search it): outlined, and one can be highlighted to show it is in force.
enum class TabStyle : uint8_t { Tabs, Buttons };

struct FrameModel {
    const char* title = "";
    bool back = false;       // Chip shows the back arrow instead of the menu mark.
    Action navigate = 0;     // Chip action; 0 draws the chip but ignores taps.
    std::array<StatusItem, 6> indicators{};
    Action indicatorsAction = 0;        // Sent by a tap on the header symbols; 0 for none.
    std::array<ControlModel, 4> tabs{}; // Label and action for each tab.
    std::size_t tabCount = 0;           // 0 draws no tab band.
    std::size_t tab = 0;                // The selected tab, or the highlighted button; tabCount for none.
    TabStyle tabStyle = TabStyle::Tabs;
    std::array<StatusItem, 3> status{};
    ControlModel primary{nullptr, 0};  // A null label hides the control.
    Glyph primaryGlyph = Glyph::None;  // For example Ring when ready, Dot when recording.
    Role primaryRole = Role::Bright;   // Colour of the control's mark, label and frame.
    const Mark* titleMark = nullptr;   // A drawn name shown in place of the title text, at its own size, close to the chip.
    uint8_t chipScale = 0;             // Size of the chip's mark in 7-row glyph sizes; 0 is the body text size.

    bool hasFooter() const {
        if (primary.label) return true;
        for (const StatusItem& item : status) if (item.present()) return true;
        return false;
    }
};

struct FrameLayout {
    Rect header{}, chip{}, title{}, indicators{}, content{};
    Rect tabs{};                 // The tab band; empty when the model has no tabs.
    std::array<Rect, 4> tab{};
    Rect footer{}, status{}, primary{}; // All empty when the model has no footer.
    Size contentSize{};
};

namespace frame_detail {
inline int markWidth(const StatusItem& item, int scale) {
    return item.symbol != Symbol::None ? symbolWidth(item.symbol, scale) : item.glyph == Glyph::None ? 0 : 7 * scale;
}
// Width of one reading at `scale`: its mark, a small space, and its text.
inline int itemWidth(const StatusItem& item, int scale) {
    if (!item.present()) return 0;
    int length = 0;
    while (item.text && item.text[length] && length < 64) ++length;
    const int mark = markWidth(item, scale);
    return mark + (mark && length ? 2 * scale : 0) + length * 6 * scale;
}
inline int spacing(int scale) { return 5 * scale; }
// Draw readings left to right inside `room`. One that no longer fits is
// squeezed by the usual text rule rather than dropped.
template <std::size_t N>
void paintItems(Painter& p, Rect room, const std::array<StatusItem, N>& items, const Theme& t) {
    const int scale = t.textScale;
    int x = room.x;
    // Beside large text every symbol leaves the line a word takes under any one of them, so they stand level.
    bool anyWord = false;
    for (const StatusItem& item : items) anyWord = anyWord || (item.symbol != Symbol::None && item.under && item.under[0]);
    for (const StatusItem& item : items) {
        const int left = room.x + room.w - x;
        if (!item.present() || left <= 0) continue;
        const int wanted = itemWidth(item, scale), width = wanted < left ? wanted : left;
        const uint16_t ink = color(t, item.role);
        const int mark = markWidth(item, scale);
        if (item.symbol != Symbol::None) {
            // With a word beneath it the symbol moves up to leave a line for the word.
            const int small = captionScale(scale), line = 7 * small + 2;
            const bool word = item.under && item.under[0] && room.h >= frame_detail::units(24, scale) / 2 + 11 + line;
            const bool raised = word || (small > 1 && anyWord && room.h >= frame_detail::units(24, scale) / 2 + 11 + line);
            drawSymbol(p, {x, room.y, mark, raised ? room.h - line : room.h}, item.symbol, ink, scale, item.level, t.panel);
            if (word) p.text({x - 4, room.y + room.h - line - 2, mark + 8, line}, item.under, ink, small);
        }
        else if (mark) drawGlyph(p, {x, room.y, mark < width ? mark : width, room.h}, item.glyph, ink, scale);
        const int textX = x + (mark ? mark + 2 * scale : 0);
        if (item.text && item.text[0] && x + width > textX)
            p.label({textX, room.y, x + width - textX, room.h}, item.text, ink, Align::Left, scale);
        x += width + spacing(scale);
    }
}
template <std::size_t N>
int itemsWidth(const std::array<StatusItem, N>& items, int scale) {
    int total = 0;
    for (const StatusItem& item : items)
        if (item.present()) total += itemWidth(item, scale) + (total ? spacing(scale) : 0);
    return total;
}
} // namespace frame_detail

// Put a host's symbol in front of a frame's own header symbols, and make the
// block send `action` when tapped. Call after setting the frame's own symbols.
inline void withShellStatus(FrameModel& model, const StatusItem& shell, Action action) {
    for (std::size_t i = model.indicators.size() - 1; i > 0; --i) model.indicators[i] = model.indicators[i - 1];
    model.indicators[0] = shell;
    model.indicatorsAction = action;
}

// The page is laid out for the screen minus the footer band and the tab band,
// where present. Its own header band is covered by the frame header, or by the
// tab band when there is one; `content` says where the page is drawn.
inline FrameLayout frameLayout(Size size, const FrameModel& model, int textScale = 1) {
    FrameLayout l{};
    if (!supported(size)) return l;
    const Chrome outer = chrome(size);
    const int band = outer.header.h, gap = outer.gap;
    const bool footer = model.hasFooter();
    const std::size_t tabCount = model.tabCount < model.tabs.size() ? model.tabCount : model.tabs.size();
    // The tab band is as tall as the page's own header, which it then covers.
    const int below = size.height - (footer ? band : 0);
    const int tabBand = tabCount ? chrome({size.width, below - band}).header.h : 0;
    l.contentSize = {size.width, below - tabBand};
    if (!supported(l.contentSize)) return FrameLayout{};
    l.content = {0, tabBand, l.contentSize.width, l.contentSize.height};
    l.header = {0, 0, size.width, chrome(l.contentSize).header.h};
    if (tabCount) {
        // From under the frame header down to the bottom of the page's own header.
        l.tabs = {0, l.header.h, size.width, l.content.y + chrome(l.contentSize).header.h - l.header.h};
        for (std::size_t i = 0; i < tabCount; ++i)
            l.tab[i] = cell(l.tabs, static_cast<int>(i), static_cast<int>(tabCount), 1, 0);
    }
    l.chip = {0, 0, l.header.h + gap, l.header.h};
    // The symbols take the width they need, up to half the header; the title has the rest.
    const int titleX = l.chip.w + gap;
    int symbols = frame_detail::itemsWidth(model.indicators, textScale);
    if (symbols > size.width / 2) symbols = size.width / 2;
    l.indicators = {size.width - gap - symbols, 0, symbols, l.header.h - 1};
    l.title = {titleX, 0, l.indicators.x - gap - titleX, l.header.h};
    if (footer) {
        l.footer = {0, size.height - band, size.width, band};
        const bool standard = model.primary.label && size.width >= 300 && band >= buttonHeight;      // The same button as on any page.
        const bool large = standard && largePage(size) && band >= 56;                                // Half as large again, as the page's text is.
        const int high = large ? buttonHeight * 4 / 3 : buttonHeight;
        const int primaryWidth = !model.primary.label ? 0 : standard ? buttonWidth(model.primary.label) * (large ? 3 : 2) / 2
                               : size.width > size.height ? size.width * 2 / 5 : size.width / 3;
        if (primaryWidth) l.primary = {size.width - primaryWidth - gap, l.footer.y + (standard ? (band - high) / 2 : 3), primaryWidth, standard ? high : band - 6};
        l.status = {gap, l.footer.y, (primaryWidth ? l.primary.x : size.width) - 2 * gap, band};
    }
    return l;
}

class FrameScreen final : public Screen {
public:
    // Both are borrowed and must stay stable while a frame is being painted.
    FrameScreen(const FrameModel& model, const Screen& content) : model_(model), content_(content) {}

    FrameLayout layout(Size size, int textScale = 1) const { return frameLayout(size, model_, textScale); }
    // What the page inside the frame is laid out for. Changes when the footer comes or goes.
    Size contentSize(Size size) const { return frameLayout(size, model_).contentSize; }
    Control chipControl(Size size) const {
        return {frameLayout(size, model_).chip, "", model_.navigate,
                model_.navigate ? Availability::Available : Availability::Disabled};
    }
    Control tabControl(Size size, std::size_t slot) const {
        if (slot >= model_.tabCount || slot >= model_.tabs.size()) return {{}, nullptr, 0, Availability::Hidden};
        const ControlModel& tab = model_.tabs[slot];
        return {frameLayout(size, model_).tab[slot], tab.label, tab.action, tab.state, slot == model_.tab};
    }
    Control primaryControl(Size size) const {
        if (!model_.primary.label) return {{}, nullptr, 0, Availability::Hidden};
        return {frameLayout(size, model_).primary, model_.primary.label, model_.primary.action, model_.primary.state};
    }

    void paint(Painter& p, Size size, const Theme& t) const override {
        paintedScale_=t.textScale;
        const FrameLayout l = frameLayout(size, model_, t.textScale);
        if (l.contentSize.width == 0) return;
        ClippedPainter clip(p, l.content);
        OffsetPainter body(clip, l.content.x, l.content.y);
        content_.paint(body, l.contentSize, t);

        // Header: chip, title, status symbols.
        p.fill(l.header, t.panel);
        p.fill({0, l.header.h - 1, size.width, 1}, t.border);
        // Menu is an unboxed glyph; keep the complete navigation hit rectangle.
        if(model_.back) {p.fill(l.chip, t.background);p.outline(l.chip, t.accentHigh);}
        drawGlyph(p, l.chip, model_.back ? Glyph::Back : Glyph::Menu,
                  model_.navigate ? t.bright : t.disabled, model_.chipScale ? model_.chipScale : t.textScale);
        if (model_.titleMark && model_.titleMark->pixels) {
            const Rect box{l.chip.x + l.chip.w - 2, l.title.y + 2, l.title.x + l.title.w - (l.chip.x + l.chip.w - 2), l.title.h - 5};
            if (captionScale(t.textScale) > 1) {              // Beside large text the name is half as large again, where it fits.
                const int most = model_.titleMark->h * 3 / 2, high = most < box.h ? most : box.h, wide = model_.titleMark->w * 3 / 2;
                drawMark(p, {box.x, box.y + (box.h - high) / 2, wide < box.w ? wide : box.w, high}, *model_.titleMark, t.panel, t.accentHigh, MarkFit::Fill, Align::Left);
            } else drawMark(p, box, *model_.titleMark, t.panel, t.accentHigh, MarkFit::Own, Align::Left);
        }
        else p.label(l.title, model_.title, t.accentHigh, Align::Left, t.textScale);
        frame_detail::paintItems(p, l.indicators, model_.indicators, t);

        // Tabs: the selected one is bright and underlined.
        if (l.tabs.h > 0) {
            p.fill(l.tabs, t.panel);
            p.fill({0, l.tabs.y + l.tabs.h - 1, size.width, 1}, t.border);
            // One size for the whole row: the largest at which every label fits.
            const bool buttons = model_.tabStyle == TabStyle::Buttons;
            const auto face = [&](std::size_t i) {
                const Rect r = l.tab[i];
                return buttons ? Rect{r.x + 7, r.y + 3, r.w - 14, r.h - 8} : r;   // Inside the button's outline.
            };
            int scale = t.textScale;
            for (std::size_t i = 0; i < model_.tabCount && i < model_.tabs.size(); ++i)
                scale = std::min(scale, fitScale(face(i), model_.tabs[i].label, t.textScale));
            for (std::size_t i = 0; i < model_.tabCount && i < model_.tabs.size(); ++i) {
                const bool selected = i == model_.tab;
                const bool live = model_.tabs[i].state == Availability::Available;
                if (buttons) {
                    const Rect r = l.tab[i];
                    const Rect box{r.x + 3, r.y + 3, r.w - 6, r.h - 8};
                    p.fill(box, t.background);
                    p.outline(box, selected && live ? t.accentHigh : t.border);
                    p.label(face(i), model_.tabs[i].label, !live ? t.disabled : selected ? t.accentHigh : t.bright, Align::Left, scale);
                    continue;
                }
                p.text(l.tab[i], model_.tabs[i].label, !live ? t.disabled : selected ? t.bright : t.muted, scale);
                if (selected)
                    p.fill({l.tab[i].x + 6, l.tabs.y + l.tabs.h - 1 - 2 * t.textScale, l.tab[i].w - 12, 2 * t.textScale}, t.accentHigh);
            }
        }

        if (l.footer.h == 0) return;
        p.fill(l.footer, t.background);     // Dark behind its outlined button, and no line over it.
        frame_detail::paintItems(p, l.status, model_.status, t);
        paintPrimary(p, l.primary, t);
    }

    HitList hits(Size size) const override {
        const FrameLayout l = frameLayout(size, model_);
        HitList hits = content_.hits(l.contentSize);
        hits.shift(l.content.x, l.content.y);
        // The frame's bands sit above the page: nothing under them can be hit.
        hits.add(l.header, blocked, false);
        if (model_.indicatorsAction && l.indicators.w > 0)
            hits.add({l.indicators.x - l.indicators.w, 0, 2 * l.indicators.w + 8, l.header.h}, model_.indicatorsAction, true);   // Drawn larger than laid out here.
        const auto drawn=frameLayout(size,model_,paintedScale_);
        // A symbol is narrower than a fingertip, so its touch area is wider than its drawing: half the
        // space to each neighbour, the free header left of the first, and the last to the screen's edge.
        const int space=frame_detail::spacing(paintedScale_),end=drawn.indicators.x+drawn.indicators.w;
        int x=drawn.indicators.x;
        bool first=true;
        for(const auto& item:model_.indicators) {
            if(!item.present() || end-x<=0)continue;
            const int width=std::min(end-x,frame_detail::itemWidth(item,paintedScale_));
            const int from=std::max(0,x-(first?2*space:space/2)),to=x+width>=end?size.width:x+width+(space+1)/2;
            if(item.action)hits.add({from,0,to-from,drawn.header.h},item.action,true);
            x+=width+space;first=false;
        }
        hits.add(l.tabs, blocked, false);
        hits.add(l.footer, blocked, false);
        chipControl(size).addHit(hits);
        for (std::size_t i = 0; i < model_.tabCount && i < model_.tabs.size(); ++i) tabControl(size, i).addHit(hits);
        primaryControl(size).addHit(hits);
        return hits;
    }

private:
    static constexpr Action blocked = 0xFFFFFFFFu; // Never reported: the hit is disabled.

    void paintPrimary(Painter& p, Rect r, const Theme& t) const {
        if (!model_.primary.label || r.w <= 0) return;
        const bool live = model_.primary.state == Availability::Available;
        const uint16_t ink = live ? color(t, model_.primaryRole)
                           : model_.primary.state == Availability::Disabled ? t.disabled : t.unavailable;
        p.fill(r, t.background);
        p.outline(r, live ? ink : t.border);
        const int mark = model_.primaryGlyph == Glyph::None ? 0 : 7 * t.textScale + 8;
        if (mark) drawGlyph(p, {r.x + 4, r.y, mark, r.h}, model_.primaryGlyph, ink, t.textScale);
        p.text({r.x + mark, r.y, r.w - mark - 4, r.h}, model_.primary.label, ink, t.textScale);
    }

    mutable int paintedScale_=1;
    const FrameModel& model_;
    const Screen& content_;
};

} // namespace skateboard
