#pragma once
#include "skateboard/presentation.h"
#include "skateboard/heat.h"
#include <cmath>

// Pages for a field instrument: a menu of tiles that doubles as a status page,
// a signal meter, a radar plot, and a banner that can appear over any page.
// All of them only draw what the application supplies.
namespace skateboard {

// --- Menu ------------------------------------------------------------------
// A grid of tiles. Each names a section and can show one live figure with a
// coloured bar, so the menu is also an at-a-glance status page.
struct MenuTile {
    ItemId id;
    const char* label;
    Action action;
    const char* figure = "";       // For example "142", "LIVE", "9/10". Empty for a plain tile.
    Role role = Role::Count;       // Colour of the figure and the bar. Role::Count: no bar, plain figure.
    Availability state = Availability::Available;
    const char* note = "";         // A few small words under the label of a plain tile: what to know before tapping it.
};
struct MenuModel {
    const char* title = "";
    const MenuTile* tiles = nullptr;
    std::size_t count = 0;         // Up to twelve are shown.
};
inline bool validateMenu(const MenuModel& m) {
    if (!m.title || m.count > 12 || (m.count && !m.tiles)) return false;
    for (std::size_t i = 0; i < m.count; ++i) {
        if (!m.tiles[i].id || !m.tiles[i].label || !m.tiles[i].figure || !m.tiles[i].action) return false;
        for (std::size_t j = 0; j < i; ++j) if (m.tiles[j].id == m.tiles[i].id) return false;
    }
    return true;
}
class MenuScreen final : public Screen {
public:
    explicit MenuScreen(const MenuModel& model) : model_(model) {}
    // Four across on a wide screen and two on a tall one; rows as needed.
    Rect tileBounds(Size size, std::size_t slot) const {
        const std::size_t count = model_.count < 12 ? model_.count : 12;
        if (!model_.tiles || slot >= count || !supported(size)) return {};
        const Chrome c = chrome(size);
        const int columns = size.width > size.height ? 4 : 2;
        const int rows = static_cast<int>((count + columns - 1) / columns);
        // No footer of its own: the tiles use the page down to the bottom.
        const Rect area{c.body.x, c.body.y, c.body.w, size.height - c.body.y - c.gap};
        Rect r = cell(area, static_cast<int>(slot), columns, rows, c.gap);
        if (slot + 1 == count && count % static_cast<std::size_t>(columns)) r.w = area.x + area.w - r.x;   // The last takes what is left of its row.
        return r;
    }
    Control tileControl(Size size, std::size_t slot) const {
        const Rect r = tileBounds(size, slot);
        if (!r.w) return {{}, nullptr, 0, Availability::Hidden};
        const MenuTile& tile = model_.tiles[slot];
        return {r, tile.label, tile.action, tile.state, false, tile.id};
    }
    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        p.fill({0, 0, size.width, size.height}, t.background);
        const Chrome c = chrome(size);
        p.fill(c.header, t.panel);
        p.text(c.header, model_.title, t.bright, t.textScale);
        for (std::size_t i = 0; i < model_.count && i < 12; ++i) {
            const MenuTile& tile = model_.tiles[i];
            if (tile.state == Availability::Hidden) continue;
            const Rect r = tileBounds(size, i);
            const bool live = tile.state == Availability::Available;
            const uint16_t ink = live ? t.bright : tile.state == Availability::Disabled ? t.disabled : t.unavailable;
            p.panel(r, t);
            const bool figure = tile.figure[0] != 0;
            if (live && tile.role != Role::Count) p.fill({r.x + 1, r.y + 1, 2 * t.textScale, r.h - 2}, color(t, tile.role));
            if (figure) {
                p.text({r.x + 1, r.y + r.h / 8, r.w - 2, r.h * 3 / 8}, tile.label, ink, t.textScale); // Nearly the full width: nine letters fit four across.
                p.text({r.x + 6, r.y + r.h / 2, r.w - 12, r.h * 3 / 8}, tile.figure,
                       !live ? ink : tile.role == Role::Count ? t.text : color(t, tile.role), t.textScale + 1);
            } else {
                const int noted = tile.note && tile.note[0] ? 12 : 0;
                p.text({r.x + 1, r.y, r.w - 2, r.h - noted}, tile.label, ink, t.textScale);
                if (noted) p.text({r.x + 1, r.y + r.h / 2 + 4 * t.textScale - noted / 2 + 2, r.w - 2, 9}, tile.note, t.muted, 1);
            }
        }
    }
    HitList hits(Size size) const override {
        HitList hits;
        for (std::size_t i = 0; i < model_.count && i < 12; ++i) tileControl(size, i).addHit(hits);
        return hits;
    }
private:
    const MenuModel& model_;
};

// --- Meter -----------------------------------------------------------------
// One big reading for homing in on something: a segmented bar, the figure
// with its unit, and what is being measured.
struct MeterModel {
    const char* title = "";
    const char* subject = "";      // What is being measured, for example a device name.
    int level = 0;                 // 0 to 100: how much of the bar is lit.
    const char* reading = "";      // The figure with its unit, for example "-52 dBm".
    const char* note = "";         // A short line under it, for example "GETTING CLOSER".
    Role role = Role::Accent;      // Colour of the lit bar and the figure.
    std::array<ControlModel, 2> footer{};
};
struct MeterLayout { Rect subject{}, reading{}, bar{}, note{}; int segments = 0; };
inline MeterLayout meterLayout(Size size) {
    MeterLayout l;
    if (!supported(size)) return l;
    const Rect b = chrome(size).body;
    const int row = b.h / 5;
    l.subject = {b.x, b.y, b.w, row};
    l.reading = {b.x, b.y + row, b.w, row * 2};
    l.bar = {b.x + 4, b.y + row * 3 + row / 6, b.w - 8, row * 2 / 3};
    l.note = {b.x, b.y + row * 4, b.w, row};
    l.segments = size.width >= 400 ? 24 : 16;
    return l;
}
inline bool validateMeter(const MeterModel& m) { return m.title && m.subject && m.reading && m.note; }
class MeterScreen final : public Screen {
public:
    explicit MeterScreen(const MeterModel& model) : model_(model) {}
    Control footerControl(Size size, std::size_t slot) const {
        if (slot >= 2) return {{}, nullptr, 0, Availability::Hidden};
        const Chrome c = chrome(size);
        const ControlModel& f = model_.footer[slot];
        if (!f.label) return {{}, nullptr, 0, Availability::Hidden};
        return {buttonBounds(c.footer, model_.footer.data(), 2, slot, c.gap), f.label, f.action, f.state};
    }
    // How many of the bar's segments are lit for the model's level.
    int litSegments(Size size) const {
        const int level = model_.level < 0 ? 0 : model_.level > 100 ? 100 : model_.level;
        return (meterLayout(size).segments * level + 50) / 100;
    }
    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        const MeterLayout l = meterLayout(size);
        const Chrome c = chrome(size);
        p.fill({0, 0, size.width, size.height}, t.background);
        p.fill(c.header, t.panel);
        p.text(c.header, model_.title, t.bright, t.textScale);
        const uint16_t ink = color(t, model_.role);
        p.text(l.subject, model_.subject, t.text, t.textScale);
        p.text(l.reading, model_.reading, ink, t.textScale + 2);
        const int lit = litSegments(size);
        for (int i = 0; i < l.segments; ++i) {
            const Rect segment = cell(l.bar, i, l.segments, 1, 2);
            p.fill(segment, i < lit ? ink : t.panel);
            if (i >= lit) p.outline(segment, t.border);
        }
        p.text(l.note, model_.note, t.muted, t.textScale);
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).paint(p, t);
    }
    HitList hits(Size size) const override {
        HitList hits;
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).addHit(hits);
        return hits;
    }
private:
    const MeterModel& model_;
};

// --- Finder ----------------------------------------------------------------
// One device's signal while walking toward it: the reading, whether it is getting stronger,
// the last thirty seconds as columns, and the best so far. The application works out the
// figures; this only draws them.
struct FinderModel {
    const char* title = "";
    const char* subject = "";      // What is being found.
    const char* reading = "";      // "-52 dBm", or a word when there is no reading.
    const char* trend = "";        // "WARMER", "COLDER", "STEADY" or a word for no signal.
    Role trendRole = Role::Muted;
    int level = 0;                 // 0 to 100: the bar.
    const int8_t* trace = nullptr; // dBm, oldest first; 0 where nothing was heard.
    std::size_t traceCount = 0;
    const char* best = "";         // "BEST -48 dBm 12 S AGO".
    Role role = Role::Accent;      // The reading and the bar.
    std::array<ControlModel, 2> footer{};
    // With dial.around set the page is a dial round the holder, the reading in its middle.
    DialModel dial{};
};
struct FinderLayout { Rect subject{}, reading{}, trend{}, bar{}, trace{}, best{}; int segments = 0; };
// Nine equal bands: name, reading (two), trend, bar, trace (three), best.
// `footer`: whether the page has buttons. Without any, a page too low for its words to clear each other has that room too.
inline FinderLayout finderLayout(Size size, bool footer = true) {
    FinderLayout l;
    if (!supported(size)) return l;
    const Chrome c = chrome(size);
    Rect b = c.body;
    if (!footer && b.h / 9 < 18) b.h = c.footer.y + c.footer.h - b.y;
    const int u = b.h / 9;
    l.subject = {b.x, b.y, b.w, u};
    l.reading = {b.x, b.y + u, b.w, u * 2};
    l.trend = {b.x, b.y + u * 3, b.w, u};
    l.bar = {b.x + 4, b.y + u * 4 + u / 5, b.w - 8, u * 3 / 5};
    l.trace = {b.x + 4, b.y + u * 5, b.w - 8, u * 3 - 2};
    l.best = {b.x, b.y + u * 8, b.w, u};
    l.segments = size.width >= 400 ? 24 : 16;
    return l;
}
// The same page with a dial: across the page upright, at the left of it on its side.
struct FinderDialLayout { Rect subject{}, dial{}, reading{}, unit{}, trend{}, trace{}, best{}; };
inline FinderDialLayout finderDialLayout(Size size) {
    FinderDialLayout l;
    if (!supported(size)) return l;
    const Rect b = chrome(size).body;
    if (b.h > b.w) {
        const int words = 24 + 34 + 24, side = std::min(b.w, b.h - words - 44);
        l.subject = {b.x, b.y, b.w, 24};
        l.dial = {b.x + (b.w - side) / 2, b.y + 26, side, side};
        l.trend = {b.x, l.dial.y + side + 2, b.w, 32};
        l.best = {b.x, b.y + b.h - 20, b.w, 20};
        l.trace = {b.x, l.trend.y + 34, b.w, l.best.y - 2 - l.trend.y - 34};
    } else {
        const int side = std::min(b.h, b.w / 2), x = b.x + side + 12, w = b.w - side - 12;
        l.dial = {b.x, b.y + (b.h - side) / 2, side, side};
        l.subject = {x, b.y, w, 24};
        l.trend = {x, b.y + 28, w, 36};
        l.best = {x, b.y + b.h - 20, w, 20};
        l.trace = {x, b.y + 70, w, b.h - 70 - 24};
    }
    const int hub = l.dial.w * 34 / 100, cx = l.dial.x + l.dial.w / 2, cy = l.dial.y + l.dial.h / 2;
    l.reading = {cx - hub / 2, cy - hub / 2 + 4, hub, hub * 50 / 100};
    l.unit = {cx - hub / 2, l.reading.y + l.reading.h, hub, hub * 22 / 100};
    return l;
}
inline bool validateFinder(const FinderModel& m) {
    return m.title && m.subject && m.reading && m.trend && m.best && (m.traceCount == 0 || m.trace) &&
           (!m.dial.around || (m.dial.count >= 8 && m.dial.count <= 72 && m.dial.you >= 0 && m.dial.you < 360 && m.dial.mark >= -1 && m.dial.mark < 360));
}
// The height of one trace column for a reading: -100 dBm or nothing is none, -30 dBm is full.
inline int finderColumn(int8_t dbm, int height) {
    if (dbm >= 0 || dbm <= -100) return 0;
    const int v = dbm < -30 ? dbm : -30;
    return (v + 100) * height / 70;
}
class FinderScreen final : public Screen {
public:
    explicit FinderScreen(const FinderModel& model) : model_(model) {}
    bool hasFooter() const { return model_.footer[0].label || model_.footer[1].label; }
    Control footerControl(Size size, std::size_t slot) const {
        if (slot >= 2) return {{}, nullptr, 0, Availability::Hidden};
        const Chrome c = chrome(size);
        const ControlModel& f = model_.footer[slot];
        if (!f.label) return {{}, nullptr, 0, Availability::Hidden};
        return {buttonBounds(c.footer, model_.footer.data(), 2, slot, c.gap), f.label, f.action, f.state};
    }
    int litSegments(Size size) const {
        const int level = model_.level < 0 ? 0 : model_.level > 100 ? 100 : model_.level;
        return (finderLayout(size, hasFooter()).segments * level + 50) / 100;
    }
    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        if (model_.dial.around) { paintRound(p, size, t); return; }
        const FinderLayout l = finderLayout(size, hasFooter());
        const Chrome c = chrome(size);
        p.fill({0, 0, size.width, size.height}, t.background);
        p.fill(c.header, t.panel);
        p.text(c.header, model_.title, t.bright, t.textScale);
        const uint16_t ink = color(t, model_.role);
        p.text(l.subject, model_.subject, t.text, t.textScale);
        p.text(l.reading, model_.reading, ink, t.textScale + 2);
        p.text(l.trend, model_.trend, color(t, model_.trendRole), t.textScale + 1);
        const int lit = litSegments(size);
        for (int i = 0; i < l.segments; ++i) {
            const Rect segment = cell(l.bar, i, l.segments, 1, 2);
            p.fill(segment, i < lit ? ink : t.panel);
            if (i >= lit) p.outline(segment, t.border);
        }
        p.fill(l.trace, t.panel);
        if (model_.traceCount && l.trace.w > 0) {
            const int n = static_cast<int>(model_.traceCount);
            for (int i = 0; i < n; ++i) {
                const int x0 = l.trace.x + l.trace.w * i / n, x1 = l.trace.x + l.trace.w * (i + 1) / n;
                const int h = finderColumn(model_.trace[i], l.trace.h - 2);
                if (h > 0 && x1 - x0 > 0)
                    p.fill({x0, l.trace.y + l.trace.h - 1 - h, x1 - x0 > 2 ? x1 - x0 - 1 : x1 - x0, h}, i == n - 1 ? ink : t.accent);
            }
        }
        p.outline(l.trace, t.border);
        p.text(l.best, model_.best, t.muted, t.textScale);
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).paint(p, t);
    }
    HitList hits(Size size) const override {
        HitList hits;
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).addHit(hits);
        return hits;
    }
private:
    void paintRound(Painter& p, Size size, const Theme& t) const {
        const FinderDialLayout l = finderDialLayout(size);
        const Chrome c = chrome(size);
        p.fill({0, 0, size.width, size.height}, t.background);
        p.fill(c.header, t.panel);
        p.text(c.header, model_.title, t.bright, t.textScale);
        p.text(l.subject, model_.subject, t.text, t.textScale);
        paintDial(p, l.dial, model_.dial, t);
        // "-52 dBm" in two lines: the figure as large as the middle takes, its unit under it.
        char figure[12]{};
        std::size_t n = 0;
        while (model_.reading[n] && model_.reading[n] != ' ' && n + 1 < sizeof figure) { figure[n] = model_.reading[n]; ++n; }
        const bool unit = model_.reading[n] == ' ';
        p.text(l.reading, figure, t.bright, t.textScale + 2);
        if (unit) p.text(l.unit, model_.reading + n + 1, t.muted, t.textScale);
        p.text(l.trend, model_.trend, color(t, model_.trendRole), t.textScale + 1);
        if (model_.traceCount) {
            const int8_t* trace = model_.trace;
            paintArea(p, l.trace, static_cast<int>(model_.traceCount), [trace](int i) { return trace[i] ? std::clamp((trace[i] + 100) * 100 / 70, 1, 100) : 0; }, t);
        }
        p.text(l.best, model_.best, t.muted, t.textScale);
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).paint(p, t);
    }
    const FinderModel& model_;
};

// --- Radar -----------------------------------------------------------------
// Contacts around the handheld. A contact is nearer the centre the stronger it
// is. If it has a bearing it is drawn at that bearing, with a line from the
// centre; if not, its angle only spreads the contacts apart and means nothing,
// and the page says so.
struct RadarContact {
    ItemId id;
    const char* label;
    int strength = 0;              // 0 to 100. Stronger is drawn nearer the centre.
    int bearing = -1;              // Degrees clockwise from the top, 0 to 359, or -1 for unknown.
    int confidence = 0;            // 0 to 100, for a bearing.
    Role role = Role::Text;
    Action action = 0;
};
struct RadarModel {
    const char* title = "";
    const RadarContact* contacts = nullptr;
    std::size_t count = 0;         // Up to sixteen are drawn.
    ItemId selected = 0;
    const char* detail = "";       // A line about the selected contact, supplied by the application.
    std::array<ControlModel, 2> footer{};
    bool framed = false;         // The outer frame draws the header.
};
struct RadarLayout { Rect plot{}, info{}; Point centre{}; int radius = 0; };
inline RadarLayout radarLayout(Size size) {
    RadarLayout l;
    if (!supported(size)) return l;
    const Rect b = chrome(size).body;
    const bool wide = b.w > b.h;
    const int side = wide ? b.h : (b.w < b.h * 2 / 3 ? b.w : b.h * 2 / 3);
    l.plot = {b.x, b.y, side, side};
    l.info = wide ? Rect{b.x + side + 6, b.y, b.w - side - 6, b.h} : Rect{b.x, b.y + side + 6, b.w, b.h - side - 6};
    l.centre = {l.plot.x + side / 2, l.plot.y + side / 2};
    l.radius = side / 2 - 6;
    return l;
}
inline bool validateRadar(const RadarModel& m) {
    if (!m.title || !m.detail || m.count > 16 || (m.count && !m.contacts)) return false;
    for (std::size_t i = 0; i < m.count; ++i) {
        const RadarContact& c = m.contacts[i];
        if (!c.id || !c.label || c.bearing < -1 || c.bearing > 359) return false;
        for (std::size_t j = 0; j < i; ++j) if (m.contacts[j].id == c.id) return false;
    }
    return true;
}
class RadarScreen final : public Screen {
public:
    explicit RadarScreen(const RadarModel& model) : model_(model) {}
    bool directional() const {
        for (std::size_t i = 0; i < model_.count && i < 16; ++i) if (model_.contacts[i].bearing >= 0) return true;
        return false;
    }
    RadarLayout layout(Size size) const {
        if(!model_.framed || !supported(size))return radarLayout(size);
        const int bottom=(model_.footer[0].label || model_.footer[1].label)?chrome(size).footer.y:size.height;
        RadarLayout l;
        if(size.width>size.height) {
            const int readout=std::max(136,size.width/3);
            l.plot={0,0,size.width-readout-2,bottom};
            l.info={size.width-readout,0,readout,bottom};
        } else {
            const int readout=std::min(84,bottom/4);
            l.plot={0,0,size.width,bottom-readout-2};
            l.info={0,bottom-readout,size.width,readout};
        }
        const int top=chrome(size).header.h;
        l.plot.y+=top;l.plot.h-=top;
        if(size.width>size.height){l.info.y+=top;l.info.h-=top;}
        l.centre={l.plot.w/2,l.plot.y+l.plot.h/2};
        l.radius=std::min(l.plot.w,l.plot.h)/2-10;
        return l;
    }
    // Where a contact is drawn. Without a bearing the angle comes from its id.
    Point position(Size size, std::size_t slot) const {
        const RadarLayout l = layout(size);
        if (!model_.contacts || slot >= model_.count) return l.centre;
        const RadarContact& c = model_.contacts[slot];
        // 137 degrees apart keeps successive ids well spread around the plot.
        const int degrees = c.bearing >= 0 ? c.bearing : static_cast<int>((c.id * 137u) % 360);
        const int strength = c.strength < 0 ? 0 : c.strength > 100 ? 100 : c.strength;
        const double distance = l.radius * (0.12 + 0.88 * (100 - strength) / 100.0);
        const double radians = degrees * 3.14159265358979 / 180.0;
        return {l.centre.x + static_cast<int>(std::lround(std::sin(radians) * distance)),
                l.centre.y - static_cast<int>(std::lround(std::cos(radians) * distance))};
    }
    Control contactControl(Size size, std::size_t slot) const {
        if (!model_.contacts || slot >= model_.count || slot >= 16) return {{}, nullptr, 0, Availability::Hidden};
        const RadarContact& c = model_.contacts[slot];
        const Point at = position(size, slot);
        const int reach = model_.framed ? 22 : (size.width >= 400 || size.height >= 400 ? 18 : 10); // A finger-sized target.
        const Rect plot = layout(size).plot;
        return {intersect({at.x - reach, at.y - reach, 2 * reach, 2 * reach}, plot), c.label, c.action,
                c.action ? Availability::Available : Availability::Disabled, c.id == model_.selected, c.id};
    }
    Control footerControl(Size size, std::size_t slot) const {
        if (slot >= 2 || !model_.footer[slot].label) return {{}, nullptr, 0, Availability::Hidden};
        const Chrome c = chrome(size);
        const ControlModel& f = model_.footer[slot];
        return {buttonBounds(c.footer, model_.footer.data(), 2, slot, c.gap), f.label, f.action, f.state};
    }
    void paint(Painter& p, Size size, const Theme& t) const override {
        if (!supported(size)) return;
        const RadarLayout l = layout(size);
        const Chrome c = chrome(size);
        p.fill({0, 0, size.width, size.height}, t.background);
        p.fill(c.header, t.panel);
        p.text(c.header, model_.title, t.bright, t.textScale);
        p.panel(l.plot, t);
        // Draw the signal rings with integer symmetry so strip rendering
        // does not evaluate trigonometry for every background pixel.
        for(int ring=1;ring<=3;++ring) {
            const auto ink=ring==3?t.accentHigh:t.border;
            int x=l.radius*ring/3,y=0,error=1-x;
            while(x>=y) {
                for(int sx:{-1,1})for(int sy:{-1,1}) {
                    p.fill({l.centre.x+sx*x,l.centre.y+sy*y,1,1},ink);
                    p.fill({l.centre.x+sx*y,l.centre.y+sy*x,1,1},ink);
                }
                ++y;
                if(error<0)error+=2*y+1;
                else {--x;error+=2*(y-x)+1;}
            }
        }
        for(int d=8;d<l.radius;d+=8)for(int sign:{-1,1}) {
            p.fill({l.centre.x+sign*d,l.centre.y,2,1},t.border);
            p.fill({l.centre.x,l.centre.y+sign*d,1,2},t.border);
        }
        const int mark = 2 * t.textScale;
        p.fill({l.centre.x - mark, l.centre.y - mark, 2 * mark, 2 * mark}, t.bright);
        for (std::size_t i = 0; i < model_.count && i < 16; ++i) {
            const RadarContact& contact = model_.contacts[i];
            const Point at = position(size, i);
            const uint16_t ink = color(t, contact.role);
            const int half = 3 * t.textScale;
            if (contact.bearing >= 0) {
                // A known bearing: a dotted line from the centre, and a solid mark.
                for (int step = 1; step < 12; ++step)
                    p.fill({l.centre.x + (at.x - l.centre.x) * step / 12, l.centre.y + (at.y - l.centre.y) * step / 12, 2, 2}, ink);
                p.fill({at.x - half, at.y - half, 2 * half, 2 * half}, ink);
            } else {
                // No bearing: a hollow mark. Its angle carries no meaning.
                p.outline({at.x - half, at.y - half, 2 * half, 2 * half}, ink);
                if(contact.id==model_.selected)p.fill({at.x-2,at.y-2,4,4},t.accentHigh);
            }
            if (contact.id == model_.selected) p.outline({at.x - half - 3, at.y - half - 3, 2 * half + 6, 2 * half + 6}, t.accentHigh);
        }
        // Beside the plot: what is selected, and whether the picture is directional.
        const int row = l.info.h / 4;
        const RadarContact* selected = nullptr;
        for (std::size_t i = 0; i < model_.count && i < 16; ++i) if (model_.contacts[i].id == model_.selected) selected = &model_.contacts[i];
        p.text({l.info.x, l.info.y, l.info.w, row}, selected ? selected->label : "NO CONTACT", selected ? t.bright : t.muted, t.textScale);
        p.text({l.info.x, l.info.y + row, l.info.w, row}, model_.detail, t.text, t.textScale);
        p.text({l.info.x, l.info.y + 2 * row, l.info.w, row},
               !selected ? "" : selected->bearing >= 0 ? "BEARING KNOWN" : "NO BEARING", selected && selected->bearing >= 0 ? t.success : t.muted, t.textScale);
        p.text({l.info.x, l.info.y + 3 * row, l.info.w, row}, directional() ? "SOLID = BEARING" : "NOT DIRECTIONAL", t.warning, t.textScale);
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).paint(p, t);
    }
    HitList hits(Size size) const override {
        HitList hits;
        for (std::size_t i = 0; i < model_.count && i < 16; ++i) contactControl(size, i).addHit(hits);
        for (std::size_t i = 0; i < 2; ++i) footerControl(size, i).addHit(hits);
        return hits;
    }
private:
    const RadarModel& model_;
};

// --- Banner ----------------------------------------------------------------
// A notice across the top of any page, for something that cannot wait. While
// it shows, a tap on it sends its action and nothing under it can be tapped.
struct BannerModel {
    bool visible = false;
    const char* title = "";
    const char* message = "";
    Role role = Role::Danger;
    Action action = 0;
};
// One line directly under the header, so the header, its back arrow and its
// status symbols stay visible and usable while an alert is showing.
inline Rect bannerBounds(Size size) {
    if (!supported(size)) return {};
    const int band = chrome(size).header.h;
    return {0, band, size.width, band * 2 / 3};
}
class BannerScreen final : public Screen {
public:
    BannerScreen(const BannerModel& model, const Screen& base) : model_(model), base_(base) {}
    void paint(Painter& p, Size size, const Theme& t) const override {
        base_.paint(p, size, t);
        if (!model_.visible) return;
        const Rect r = bannerBounds(size);
        // Role colour as the ground, with the darkest tone for the words:
        // what it is on the left, what a tap does on the right.
        p.fill(r, color(t, model_.role));
        const int half = (r.w - 16) / 2;
        p.label({r.x + 6, r.y, half, r.h}, model_.title, t.background, Align::Left, t.textScale);
        p.label({r.x + r.w - 6 - half, r.y, half, r.h}, model_.message, t.background, Align::Right, t.textScale);
    }
    HitList hits(Size size) const override {
        HitList hits = base_.hits(size);
        if (!model_.visible) return hits;
        const Rect r = bannerBounds(size);
        if (model_.action) hits.add(r, model_.action, true);
        else hits.add(r, 0xFFFFFFFEu, false); // Blocks what is under it even with nothing to do.
        return hits;
    }
private:
    const BannerModel& model_;
    const Screen& base_;
};

} // namespace skateboard
