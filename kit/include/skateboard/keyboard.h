#pragma once
#include "skateboard/core.h"
#include <array>
#include <cstdio>
#include <cstring>

namespace skateboard {

// An on-screen keyboard: a value box and a grid of keys. Text mode is a row of
// digits over a QWERTY layout with a shift key; numeric mode is a keypad. The screen is a view over
// a KeyboardModel; the application owns the text buffer and the shift state and
// applies each key with keyboardEdit(). Like the other pages it leaves the
// header band of its size free, so it sits inside a frame.
//
// Keys report actions in a range the model chooses: model.base is the first
// key, and the rest follow in reading order. keyboardEdit() turns one of those
// actions into an edit of the buffer, or a shift, or an accept.
//
// A page that takes passwords or keys sets `symbolKey`: the function row gains
// a key that swaps the letters for the printable symbols and back. Without it
// the layout is as it always was.
enum class KeyFunc : uint8_t { Char, Space, Back, Shift, Accept, Symbols };

struct KeyboardModel {
    const char* value = "";    // The text so far. The application owns the storage.
    const char* hint = "";     // Shown greyed in the value box while `value` is empty.
    bool shift = false;        // Text mode: upper case while true.
    bool numeric = false;      // A number pad instead of letters.
    bool symbolKey = false;    // Text mode: offer the key that shows the symbols.
    bool symbols = false;      // Text mode with symbolKey: the symbols are showing.
    Action base = 1;           // The action of the first key; the rest follow it.
};

struct KeyboardKey {
    char label[6];
    char ch;                   // The character a Char key inserts; 0 for the rest.
    KeyFunc func;
    uint8_t row;
    uint16_t x0, x1;           // Horizontal span within the key area, in permille.
};

namespace keyboard_detail {
// The rows of characters for each mode. Function keys are added after them.
inline constexpr const char* textRows[4] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
inline constexpr const char* numberRows[4] = {"123", "456", "789", "-0."};
// Every printable ASCII symbol, once: 32 of them.
inline constexpr const char* symbolRows[4] = {"!@#$%^&*()", "-_=+[]{}\\|", ";:'\",.<>/", "?`~"};

inline std::size_t build(const KeyboardModel& m, KeyboardKey* out) {
    std::size_t n = 0;
    auto put = [&](const char* label, char ch, KeyFunc func, uint8_t row, int x0, int x1) {
        KeyboardKey k{};
        std::snprintf(k.label, sizeof k.label, "%s", label);
        k.ch = ch; k.func = func; k.row = row;
        k.x0 = static_cast<uint16_t>(x0); k.x1 = static_cast<uint16_t>(x1);
        out[n++] = k;
    };
    if (!m.numeric) {
        const int cols = 10; const int cell = 1000 / cols;
        const bool showSymbols = m.symbolKey && m.symbols;
        const char* const* rowsOf = showSymbols ? symbolRows : textRows;
        for (uint8_t r = 0; r < 4; ++r) {
            const int len = static_cast<int>(std::strlen(rowsOf[r]));
            const int start = (1000 - len * cell) / 2;
            for (int c = 0; c < len; ++c) {
                const char lower = rowsOf[r][c];
                const bool letter = lower >= 'a' && lower <= 'z';
                const char ch = m.shift && letter ? static_cast<char>(lower - 'a' + 'A') : lower;
                char label[2] = {ch, 0};
                put(label, ch, KeyFunc::Char, r, start + c * cell, start + (c + 1) * cell);
            }
        }
        // Function row: shift (2), space (4), back (2), accept (2) across ten units.
        // With the symbols key, shift and it share the first three units.
        if (m.symbolKey) {
            put("SH", 0, KeyFunc::Shift, 4, 0, 150);
            put(showSymbols ? "ABC" : "#+", 0, KeyFunc::Symbols, 4, 150, 300);
            put("SPACE", ' ', KeyFunc::Space, 4, 300, 600);
        } else {
            put("SH", 0, KeyFunc::Shift, 4, 0, 200);
            put("SPACE", ' ', KeyFunc::Space, 4, 200, 600);
        }
        put("DEL", 0, KeyFunc::Back, 4, 600, 800);
        put("OK", 0, KeyFunc::Accept, 4, 800, 1000);
    } else {
        const int cols = 3; const int cell = 1000 / cols;
        for (uint8_t r = 0; r < 4; ++r)
            for (int c = 0; c < 3; ++c) {
                const char ch = numberRows[r][c];
                char label[2] = {ch, 0};
                put(label, ch, KeyFunc::Char, r, c * cell, (c + 1) * cell);
            }
        put("DEL", 0, KeyFunc::Back, 4, 0, 500);
        put("OK", 0, KeyFunc::Accept, 4, 500, 1000);
    }
    return n;
}
inline uint8_t rows(const KeyboardModel&) { return 5; }
}

inline std::size_t keyboardKeyCount(const KeyboardModel& m) {
    KeyboardKey keys[48];   // Text mode has 36 letters and digits plus four function keys.
    return keyboard_detail::build(m, keys);
}

// The outcome of applying one key action to the buffer.
enum class KeyEdit : uint8_t { None, Changed, Shift, Accept, Layer };

// Apply the key named by `action` to `buf` (capacity `cap`, including the null).
// `shift` is toggled by the shift key. Char and space keys append until full.
inline KeyEdit keyboardEdit(KeyboardModel& model, bool& shift, char* buf, std::size_t cap, Action action) {
    KeyboardKey keys[48];
    const std::size_t count = keyboard_detail::build(model, keys);
    if (action < model.base || action >= model.base + count) return KeyEdit::None;
    const KeyboardKey& key = keys[action - model.base];
    std::size_t len = std::strlen(buf);
    switch (key.func) {
    case KeyFunc::Char:
    case KeyFunc::Space:
        if (len + 1 < cap) { buf[len] = key.ch; buf[len + 1] = 0; return KeyEdit::Changed; }
        return KeyEdit::None;
    case KeyFunc::Back:
        if (len) { buf[len - 1] = 0; return KeyEdit::Changed; }
        return KeyEdit::None;
    case KeyFunc::Shift:
        shift = !shift; model.shift = shift; return KeyEdit::Shift;
    case KeyFunc::Accept:
        return KeyEdit::Accept;
    case KeyFunc::Symbols:
        model.symbols = !model.symbols; return KeyEdit::Layer;
    }
    return KeyEdit::None;
}

struct KeyboardLayout {
    Rect value{};
    Rect keys{};
    std::array<KeyboardKey, 48> key{};
    std::size_t count = 0;
    Rect boundsOf(std::size_t i) const {
        if (i >= count) return {};
        const KeyboardKey& k = key[i];
        const int rowH = keys.h / (totalRows ? totalRows : 1);
        const int x0 = keys.x + k.x0 * keys.w / 1000, x1 = keys.x + k.x1 * keys.w / 1000;
        return {x0 + 1, keys.y + k.row * rowH + 1, x1 - x0 - 2, rowH - 2};
    }
    int totalRows = 4;
};

class KeyboardScreen final : public Screen {
public:
    explicit KeyboardScreen(const KeyboardModel& model) : model_(model) {}

    KeyboardLayout layout(Size size) const {
        KeyboardLayout l;
        if (!supported(size)) return l;
        // Like every page, leave the header band free: a frame draws over it.
        const int top = chrome(size).header.h;
        const int valueH = std::max(24, std::min(40, (size.height - top) / 6));
        l.value = {4, top + 4, size.width - 8, valueH};
        l.keys = {4, top + valueH + 8, size.width - 8, size.height - top - valueH - 12};
        l.totalRows = keyboard_detail::rows(model_);
        // A key is never taller than it need be: on a tall page they sit at the bottom, by the thumbs.
        const int most = l.totalRows * 56;
        if (l.keys.h > most) { l.keys.y += l.keys.h - most; l.keys.h = most; }
        l.count = keyboard_detail::build(model_, l.key.data());
        return l;
    }
    Control keyControl(Size size, std::size_t i) const {
        const KeyboardLayout l = layout(size);
        if (i >= l.count) return {{}, nullptr, 0, Availability::Hidden};
        const KeyboardKey& key = l.key[i];
        static constexpr auto characters = [] {
            std::array<std::array<char, 2>, 128> labels{};
            for (int c = 0; c < 128; ++c) labels[c][0] = static_cast<char>(c);
            return labels;
        }();
        const char* label = nullptr;
        switch (key.func) {
        case KeyFunc::Char: label = characters[static_cast<unsigned char>(key.ch)].data(); break;
        case KeyFunc::Space: label = "SPACE"; break;
        case KeyFunc::Back: label = "DEL"; break;
        case KeyFunc::Shift: label = "SH"; break;
        case KeyFunc::Accept: label = "OK"; break;
        case KeyFunc::Symbols: label = model_.symbols ? "ABC" : "#+"; break;
        }
        return {l.boundsOf(i), label, static_cast<Action>(model_.base + i)};
    }
    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        const KeyboardLayout l = layout(size);
        p.fill({0, 0, size.width, size.height}, t.background);
        // The value box, with the text or the greyed hint, and a caret block.
        p.panel(l.value, t);
        const bool empty = !model_.value || !model_.value[0];
        const char* shown = empty ? model_.hint : model_.value;
        const int pad = 6;
        // Text longer than the box shows its end, where the typing is, with the caret after it.
        const int fits = std::max(1, (l.value.w - 2 * pad - 2 * t.textScale) / (6 * t.textScale));
        if (!empty && static_cast<int>(std::strlen(shown)) > fits) shown += std::strlen(shown) - fits;
        p.label({l.value.x + pad, l.value.y, l.value.w - 2 * pad, l.value.h}, shown,
                empty ? t.muted : t.bright, Align::Left, t.textScale);
        if (!empty) {
            const int caretX = l.value.x + pad + static_cast<int>(std::strlen(shown)) * 6 * t.textScale;
            if (caretX < l.value.x + l.value.w - 2)
                p.fill({caretX, l.value.y + 4, 2 * t.textScale, l.value.h - 8}, t.accentHigh);
        }
        // The keys. Shift is highlighted while it is on; accept wears the accent.
        for (std::size_t i = 0; i < l.count; ++i) {
            const KeyboardKey& k = l.key[i];
            const Rect r = l.boundsOf(i);
            const bool selected = (k.func == KeyFunc::Shift && model_.shift) || (k.func == KeyFunc::Symbols && model_.symbols) ||
                                  k.func == KeyFunc::Accept;
            p.button(r, k.label, t, selected);
        }
    }
    HitList hits(Size size) const override {
        HitList hits;
        const KeyboardLayout l = layout(size);
        for (std::size_t i = 0; i < l.count; ++i)
            hits.add(l.boundsOf(i), static_cast<Action>(model_.base + i), true);
        return hits;
    }
private:
    const KeyboardModel& model_;
};

} // namespace skateboard
