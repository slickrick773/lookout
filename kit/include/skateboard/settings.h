#pragma once
#include "skateboard/presentation.h"
#include <cstring>

namespace skateboard {

// A scrolling page of typed settings. The application owns every value, label
// and action, and decides what a tap does; the page draws the right control
// for each kind and reports taps.
//
//   Toggle   an on/off switch. A tap anywhere on the row sends `action`.
//   Choice   one value out of several, with a mark showing there are more. A
//            tap on the row sends `action`; the application picks the next
//            value or opens its own picker.
//   Step     a value between a minus and a plus button. Minus sends `action`,
//            plus sends `action + 1`.
//   Command  something to do, drawn as a button. A tap sends `action`.
//   Info     a value to read. Nothing to tap.
enum class SettingKind : uint8_t { Toggle, Choice, Step, Command, Info };

struct SettingItem {
    ItemId id;
    const char* label;
    SettingKind kind;
    const char* value = "";   // Shown as written: "DARK", "80 %", "220 ms". Unused by Toggle.
    Action action = 0;
    bool on = false;          // Toggle only.
    Availability state = Availability::Available;
    Role valueRole = Role::Count; // Colour for the value; Role::Count is the default.
    const char* hint = "";    // One plain line under the label saying what the setting does. May be empty.
};

struct SettingsListModel {
    const char* title = "";
    const SettingItem* items = nullptr;
    std::size_t count = 0;
    int scrollOffset = 0;     // Pixels, moved by dragging.
    int textScale = 0;        // The theme's text size the page is drawn at, for measuring rows; 0 for 2.
};

inline bool validateSettingsList(const SettingsListModel& m) {
    if (!m.title || (m.count && !m.items)) return false;
    for (std::size_t i = 0; i < m.count; ++i) {
        const SettingItem& item = m.items[i];
        if (!item.id || !item.label || !item.value || !item.hint) return false;
        if (item.kind != SettingKind::Info && !item.action) return false;
        for (std::size_t j = 0; j < i; ++j) if (m.items[j].id == item.id) return false;
    }
    return true;
}

// Where one row's parts are. Empty rectangles are parts this kind does not have.
struct SettingRowLayout {
    Rect row{}, label{}, control{}, minus{}, plus{}, value{}, hint{};
};

class SettingsListScreen final : public Screen {
public:
    explicit SettingsListScreen(const SettingsListModel& model) : model_(model) {}

    // Text is never drawn smaller than the theme's size to make it fit. A label or a value too
    // long for its place goes onto more lines, at the same size, and that row is taller;
    // the other rows keep the list's ordinary height. Past three lines the end is cut with dots.
    // Rows run to the bottom, like a list with no footer.
    ListLayout layout(Size size) const {
        const std::size_t count = model_.items ? model_.count : 0;
        ListLayout l = scrollingListLayout(size, count, 0, false);
        if (!supported(size)) return l;
        const Rect body = l.viewport;
        const int gap = listRowPitch(size) - ordinaryHeight(size), limit = scrollLimit(size);
        const int offset = std::max(0, std::min(model_.scrollOffset, limit));
        l.first = 0; l.visible = 0; l.rows = {};
        int y = body.y - offset;
        for (std::size_t i = 0; i < count; ++i) {
            const int h = rowHeight(size, i);
            if (y + h > body.y && y < body.y + body.h) {
                if (!l.visible) l.first = i;
                if (l.visible == l.rows.size()) break;
                l.rows[l.visible++] = {body.x, y, body.w - 12, h};
            } else if (l.visible) break;
            y += h + gap;
        }
        if (limit) {
            const int thumb = std::max(12, static_cast<int>(int64_t(body.h) * body.h / (int64_t(body.h) + limit)));
            l.rail = {body.x + body.w - 6, body.y, 6, body.h};
            l.thumb = {l.rail.x, body.y + static_cast<int>(int64_t(offset) * (body.h - thumb) / limit), 6, thumb};
        } else { l.rail = {}; l.thumb = {}; }
        return l;
    }
    int scrollLimit(Size size) const {
        const std::size_t count = model_.items ? model_.count : 0;
        if (!supported(size) || !count) return 0;
        const int gap = listRowPitch(size) - ordinaryHeight(size);
        int64_t total = -gap;
        for (std::size_t i = 0; i < count; ++i) total += rowHeight(size, i) + gap;
        const Rect body = scrollingListLayout(size, count, 0, false).viewport;
        return static_cast<int>(std::max<int64_t>(0, std::min<int64_t>(total - body.h, INT32_MAX)));
    }
    // How many lines item `index`'s label and value take, one to three, at the theme's text size.
    int labelLines(Size size, std::size_t index, int scale) const { return linesFor(model_.items[index].label, columns(size, index, scale).label, scale); }
    int valueLines(Size size, std::size_t index, int scale) const {
        const SettingItem& item = model_.items[index];
        return wraps(item.kind) ? linesFor(item.value, columns(size, index, scale).value, scale) : 1;
    }

    // The parts of the row in visible slot `slot`. `row` is empty past the end.
    SettingRowLayout rowLayout(Size size, std::size_t slot) const {
        const ListLayout l = layout(size);
        SettingRowLayout r;
        if (slot >= l.visible) return r;
        const std::size_t index = l.first + slot;
        const SettingItem& item = model_.items[index];
        r.row = l.rows[slot];
        const int scale = scaleOf();
        // A stepper needs room for two buttons and a value, so it takes half the row.
        const int pad = 8, split = splitFor(index, r.row.w, scale);
        const int ordinary = ordinaryHeight(size), lines = labelLines(size, index, scale);
        r.label = {r.row.x + pad, r.row.y, split - pad, r.row.h};
        // A hint goes under the label in the smallest text. Rows too short for two lines show
        // the label alone.
        if (*item.hint && ordinary >= 34) {
            const int labelH = hintedLabelHeight(ordinary, lines, scale);
            r.label.y += 2; r.label.h = labelH;
            r.hint = {r.label.x, r.label.y + labelH, r.label.w, hintHeight(ordinary)};
        } else if (lines > 1) {
            r.label.h = std::min(r.row.h, linesHeight(2, scale));
            r.label.y = r.row.y + (r.row.h - r.label.h) / 2;
        }
        // The control keeps the ordinary row's height, centred, unless its value has two lines.
        const int valueH = item.kind == SettingKind::Step || item.kind == SettingKind::Toggle ? ordinary - 8 :
                           valueHeight(ordinary, valueLines(size, index, scale), scale);
        r.control = {r.row.x + split, r.row.y + (r.row.h - valueH) / 2, r.row.w - split - pad, valueH};
        if (item.kind == SettingKind::Step) {
            const int side = r.control.h;
            r.minus = {r.control.x, r.control.y, side, side};
            r.plus = {r.control.x + r.control.w - side, r.control.y, side, side};
            r.value = {r.minus.x + side + 2, r.control.y, r.control.w - 2 * side - 4, side};
        } else if (item.kind == SettingKind::Toggle) {
            const int height = r.control.h - 4, width = height * 2;
            r.value = {r.control.x + r.control.w - width, r.control.y + 2, width, height};
        } else if (item.kind == SettingKind::Command && commandWidth(item.value, scale) <= r.control.w && r.control.h >= buttonHeight - 4) {
            const int w = commandWidth(item.value, scale), h = std::min(buttonHeight * std::max(scale, 2) / 2, r.control.h);
            r.value = {r.control.x + r.control.w - w, r.row.y + (r.row.h - h) / 2, w, h};
        } else {
            r.value = r.control;
        }
        return r;
    }
    // The item shown in visible slot `slot`, or null past the end.
    const SettingItem* item(Size size, std::size_t slot) const {
        const ListLayout l = layout(size);
        return slot < l.visible ? &model_.items[l.first + slot] : nullptr;
    }

    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        const int scale = model_.textScale ? model_.textScale : t.textScale;
        const ListLayout l = layout(size);
        p.fill({0, 0, size.width, size.height}, t.background);
        p.fill(l.frame.header, t.panel);
        p.text(l.frame.header, model_.title, t.bright, scale);
        if (!l.visible) p.text(l.viewport, "NO SETTINGS", t.muted, scale);
        ClippedPainter ink(p, l.viewport);
        for (std::size_t slot = 0; slot < l.visible; ++slot) {
            const SettingItem& item = model_.items[l.first + slot];
            if (item.state == Availability::Hidden) continue;
            const SettingRowLayout r = rowLayout(size, slot);
            const bool live = item.state == Availability::Available;
            const uint16_t text = live ? t.text : item.state == Availability::Disabled ? t.disabled : t.unavailable;
            const uint16_t valueInk = !live ? text : item.valueRole == Role::Count ? t.bright : color(t, item.valueRole);
            ink.fill(r.row, t.panel);
            ink.outline(r.row, t.border);
            whole(ink, r.label, item.label, text, Align::Left, scale);
            if (r.hint.h) ink.label(r.hint, item.hint, live ? t.muted : text, Align::Left, 1);
            switch (item.kind) {
            case SettingKind::Toggle: {
                // A switch, with the word beside it so its state is never a guess:
                // filled with a bright knob to the right when on, hollow with a
                // dim knob to the left when off. A theme whose bright is its accent
                // gets a smaller knob in the colour that is read on the accent, with the track
                // showing all round it: at full size it would look like the switch turned off.
                const Rect track = r.value;
                const int knob = track.h - 4;
                whole(ink, {r.control.x, r.control.y, track.x - r.control.x - 6, r.control.h}, item.on ? "ON" : "OFF",
                      !live ? text : item.on ? t.bright : t.muted, Align::Right, scale);
                ink.fill(track, live && item.on ? t.accent : t.background);
                ink.outline(track, live ? (item.on ? t.accentHigh : t.border) : text);
                const bool cut = live && item.on && t.bright == t.accent;
                const int in = cut ? knob / 4 : 0;
                ink.fill({(item.on ? track.x + track.w - knob - 2 : track.x + 2) + in, track.y + 2 + in, knob - 2 * in, knob - 2 * in},
                         !live ? text : !item.on ? t.border : cut ? t.onAccent : t.bright);
                break;
            }
            case SettingKind::Choice: {
                const int mark = 6 * scale + 4;
                whole(ink, {r.value.x, r.value.y, r.value.w - mark, r.value.h}, item.value, valueInk, Align::Right, scale);
                ink.text({r.value.x + r.value.w - mark, r.value.y, mark, r.value.h}, ">", live ? t.muted : text, scale);
                break;
            }
            case SettingKind::Step:
                ink.fill(r.minus, t.background); ink.outline(r.minus, live ? t.accentHigh : text);
                ink.text(r.minus, "-", live ? t.bright : text, scale);
                ink.fill(r.plus, t.background); ink.outline(r.plus, live ? t.accentHigh : text);
                ink.text(r.plus, "+", live ? t.bright : text, scale);
                whole(ink, r.value, item.value, valueInk, Align::Center, scale);
                break;
            case SettingKind::Command:
                ink.fill(r.value, t.background);
                ink.outline(r.value, live ? t.accentHigh : text);
                whole(ink, r.value, item.value, live ? t.bright : text, Align::Center, scale);
                break;
            case SettingKind::Info:
                whole(ink, r.value, item.value, live && item.valueRole == Role::Count ? t.muted : valueInk, Align::Right, scale);
                break;
            }
        }
        if (scrollLimit(size) > 0) { p.fill(l.rail, t.border); p.fill(l.thumb, t.accent); }
    }

    HitList hits(Size size) const override {
        HitList hits;
        const ListLayout l = layout(size);
        for (std::size_t slot = 0; slot < l.visible; ++slot) {
            const SettingItem& item = model_.items[l.first + slot];
            if (item.state == Availability::Hidden || item.kind == SettingKind::Info) continue;
            const SettingRowLayout r = rowLayout(size, slot);
            const bool live = item.state == Availability::Available;
            if (item.kind == SettingKind::Step) {
                // Only the two buttons act; the rest of the row is quiet.
                hits.add(intersect(r.minus, l.viewport), item.action, live, item.id);
                hits.add(intersect(r.plus, l.viewport), item.action + 1, live, item.id);
            } else {
                hits.add(intersect(r.row, l.viewport), item.action, live, item.id);
            }
        }
        return hits;
    }

private:
    // A command's button: the kit's own widths at the ordinary text size, and as much wider as the text is larger,
    // so that a word that fits at one size fits at every size.
    static int commandWidth(const char* label, int scale) {
        if (scale <= 2) return buttonWidth(label);
        const int words = label ? static_cast<int>(std::strlen(label)) * 6 * scale + 2 * scale : 0;
        for (int w : buttonWidths) if (words <= w * scale / 2) return w * scale / 2;
        return words;
    }
    static bool wraps(SettingKind kind) { return kind == SettingKind::Choice || kind == SettingKind::Info || kind == SettingKind::Command; }
    static int splitOf(SettingKind kind, int width) { return kind == SettingKind::Step ? width / 2 : width * 11 / 20; }
    // Where the label's side ends in a row `w` wide. The shares are fixed so that values line up;
    // but a value with a word too long for its share takes what the label and the hint do not use,
    // if that is enough for it on one line, sooner than break inside the word.
    int splitFor(std::size_t index, int w, int scale) const {
        const SettingItem& item = model_.items[index];
        const int split = splitOf(item.kind, w), pad = 8;
        if (!wraps(item.kind) || !item.value) return split;
        const int mark = item.kind == SettingKind::Choice ? 6 * scale + 4 : 0, room = w - split - pad - mark;
        int whole = 0, word = 0, longest = 0;
        for (const char* c = item.value; *c; ++c) { ++whole; word = *c == ' ' ? 0 : word + 1; longest = std::max(longest, word); }
        if (widthOf(item.value, longest, scale) <= room) return split;
        const int label = std::max(widthOf(item.label, static_cast<int>(std::strlen(item.label)), scale),
                                   widthOf(item.hint, static_cast<int>(std::strlen(item.hint)), 1));
        const int moved = w - pad - mark - widthOf(item.value, whole, scale);
        return moved >= label + pad + 6 && moved < split ? moved : split;
    }
    static int lineHeight(int scale) { return 7 * scale + 3; }
    static int linesHeight(int lines, int scale) { return lines * lineHeight(scale) - 3; }
    static int hintHeight(int ordinary) { return ordinary - ordinary * 3 / 5; }
    static int hintedLabelHeight(int ordinary, int lines, int scale) { return std::max(ordinary * 3 / 5 - 2, linesHeight(lines, scale)); }
    static int valueHeight(int ordinary, int lines, int scale) { return std::max(ordinary - 8, linesHeight(lines, scale) + 4); }
    int scaleOf() const { return model_.textScale ? model_.textScale : 2; }
    static int ordinaryHeight(Size size) { const ListLayout l = scrollingListLayout(size, 1, 0, false); return l.visible ? l.rows[0].h : 0; }
    static int widthOf(const char* text, int length, int scale) { (void)text; return length * 6 * scale; }
    // Widths a row's label and value have, as in rowLayout, for a row of ordinary width.
    struct Columns { int label, value; };
    Columns columns(Size size, std::size_t index, int scale) const {
        const ListLayout l = scrollingListLayout(size, 1, 0, false);
        const int w = l.visible ? l.rows[0].w : 0, pad = 8, split = splitFor(index, w, scale);
        const int control = w - split - pad, mark = 6 * scale + 4;
        return {split - pad, model_.items[index].kind == SettingKind::Choice ? control - mark : control};
    }
    // Where `text` breaks into lines no wider than `width` at `scale`, at most three; the last is
    // cut with dots if even three are not enough. A line ends at a space (dropped) or after a
    // dot, dash, slash, colon or comma (kept); with none in reach, inside the word.
    static constexpr int mostLines = 3;
    struct Lines { int count = 0; int start[mostLines]{}; int length[mostLines]{}; };
    static Lines breakText(const char* text, int width, int scale) {
        Lines out;
        int length = 0;
        while (text && text[length] && length < 4096) ++length;
        const int fit = std::max(1, width / (6 * scale));
        int from = 0;
        while (from < length && out.count < mostLines) {
            const int rest = length - from;
            if (rest <= fit || out.count == mostLines - 1) { out.start[out.count] = from; out.length[out.count++] = rest; break; }
            int end = -1, next = -1;
            for (int i = from; i < length && i - from <= fit; ++i) {
                if (text[i] == ' ' && i > from) { end = i; next = i + 1; }
                const char c = text[i];
                if ((c == '.' || c == '-' || c == '/' || c == ':' || c == ',') && i + 1 - from <= fit && i + 1 < length) { end = i + 1; next = i + 1; }
            }
            if (end <= from) { end = from + fit; next = end; }
            out.start[out.count] = from; out.length[out.count++] = end - from;
            from = next;
            while (from < length && text[from] == ' ') ++from;
        }
        if (!out.count) out.count = 1;
        return out;
    }
    static int linesFor(const char* text, int width, int scale) { return breakText(text, width, scale).count; }
    int rowHeight(Size size, std::size_t index) const {
        const int ordinary = ordinaryHeight(size), scale = scaleOf();
        const SettingItem& item = model_.items[index];
        const int labels = labelLines(size, index, scale), values = valueLines(size, index, scale);
        const bool hinted = *item.hint && ordinary >= 34;
        const int left = hinted ? 2 + hintedLabelHeight(ordinary, labels, scale) + hintHeight(ordinary) : linesHeight(labels, scale) + 8;
        const int right = wraps(item.kind) ? valueHeight(ordinary, values, scale) + 8 : 0;
        return std::max(ordinary, std::max(left, right));
    }
    // One to three lines at `scale`, never smaller: each line drawn in a box just as wide as its
    // glyphs, and a last line too long for the box cut with dots.
    static void whole(Painter& p, Rect box, const char* text, uint16_t color, Align align, int scale) {
        if (!text || !*text || box.w <= 0) return;
        const Lines lines = breakText(text, box.w, scale);
        const int fit = std::max(1, std::min(63, box.w / (6 * scale)));
        const int lh = lineHeight(scale), height = linesHeight(lines.count, scale);
        const int top = box.y + (box.h - height) / 2;
        for (int i = 0; i < lines.count; ++i) {
            char line[64]{};
            const int length = lines.length[i];
            const bool cut = length > fit;
            const int n = std::min(length, fit);
            for (int k = 0; k < n; ++k) line[k] = cut && k >= std::max(0, n - 3) ? '.' : text[lines.start[i] + k];
            const int w = n * 6 * scale;
            const int x = align == Align::Left ? box.x : align == Align::Right ? box.x + box.w - w : box.x + (box.w - w) / 2;
            p.text({x, lines.count > 1 ? top + i * lh : box.y, w, lines.count > 1 ? 7 * scale : box.h}, line, color, scale);
        }
    }
    const SettingsListModel& model_;
};

} // namespace skateboard
