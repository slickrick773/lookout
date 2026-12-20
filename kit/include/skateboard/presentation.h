#pragma once
#include "skateboard/core.h"
#include <array>
namespace skateboard {
struct ControlModel {const char* label;Action action;Availability state=Availability::Available;};
// One set of button sizes: 36 high, and 96, 148 or 200 wide, the least its words fit at the size a
// handheld's pages use. Three, two and one and a half of them fill an upright 320 page.
inline constexpr int buttonHeight=36,buttonWidths[]={96,148,200};
int buttonWidth(const char* label);
// Where button `slot` of a row goes in `band`: all as wide as the widest needs, against the right
// edge, or in the middle for a dialog; a hidden one takes no room. When they do not fit, and on a
// small screen, they share the band.
Rect buttonBounds(Rect band,const ControlModel* row,std::size_t count,std::size_t slot,int gap,bool centred=false);
// `mark` draws a coloured bar at the row's left edge, for health or severity.
// `detail` and `extra` are one or two short middle columns between the label
// and the value, right-aligned so figures line up; each can have its own
// colour. `valueRole` colours the value. Role::Count means none or the default.
struct ListRow {
    ItemId id;const char* label;const char* value;Action action;
    Availability state=Availability::Available;
    Role mark=Role::Count;const char* detail=nullptr;Role valueRole=Role::Count;
    Role detailRole=Role::Count;const char* extra=nullptr;Role extraRole=Role::Count;
    // Optional secondary lines below label and signal bars at right. With bars, a `value`
    // is the figure they stand for: the bars take the row's full height and the figure sits
    // small at their foot, to their left, in `signalRole`'s colour.
    const char* subtitle=nullptr;int signalBars=-1;
    const char* caption=nullptr;Role signalRole=Role::Muted; // Optional status below subtitle.
    bool smallerSecondary=false;
    bool elideTitle=false; // Keep the theme scale and shorten an oversized subtitle-row title.
};
// Compact rows reserve room for a title and up to two smaller secondary lines.
inline constexpr int compactListRows=3;
// Dense rows are compact rows in less height, closer together: for a product whose lists run to
// hundreds and that would rather show more of them than have the largest row to tap.
inline constexpr int denseListRows=4;
struct ListModel {
    const char* title;
    const ListRow* rows;
    std::size_t count, first;
    ItemId selected;
    std::array<ControlModel,2> footer;
    int scrollOffset=-1; // Negative: paged first; otherwise continuous pixels.
    // A long list need not supply every row. With windowCount set, `rows` holds
    // only that many, the first of them being row `windowFirst` of the `count`
    // in the list; `count` still sets the scroll range. listWindow() says which
    // rows a page will show. With windowCount zero, `rows` holds all of them.
    std::size_t windowFirst=0,windowCount=0;
    int rowLines=1; // Two-line rows reserve a full normal row height per line.
};
// The rows a list shows at this scroll position: build these and no others.
struct ListWindow {std::size_t first=0,count=0;};
struct ListLayout {
    Chrome frame{};
    std::array<Rect,12> rows{};
    std::array<Rect,2> footer{};
    std::size_t visible=0,first=0;
    Rect viewport{},rail{},thumb{};
};
ListLayout listLayout(Size size,std::size_t count,std::size_t first,int rowLines=1);
// `footer` false is a list whose two footer controls are both hidden: the
// rows then run to the bottom of the screen.
int listScrollLimit(Size size,std::size_t count,bool footer=true,int rowLines=1);
int listRowPitch(Size size,int rowLines=1);
ListLayout scrollingListLayout(Size size,std::size_t count,int offset,bool footer=true,int rowLines=1);
ListWindow listWindow(Size size,std::size_t count,int offset,bool footer=true,int rowLines=1);
bool validateList(const ListModel& model);
// Models/strings are borrowed and must be stable throughout rendering/gestures.
// A caller updates the model between frames and resets input for rebinding.
class ListScreen final : public Screen {
public:
    explicit ListScreen(const ListModel& model) : model_(model) {}
    ListLayout layout(Size size) const;
    Control rowControl(Size size,std::size_t visibleSlot) const;
    Control footerControl(Size size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const ListModel& model_;
};
struct DetailField {const char* label;const char* value;bool highlighted=false;};
// Up to four fields share the body evenly. With more, the page shows one
// screenful starting at `first`; the application moves `first` by
// detailCapacity() to page through them.
struct DetailModel {
    const char* title;
    const DetailField* fields;
    std::size_t count;
    std::array<ControlModel,2> footer;
    std::size_t first=0;
    int scrollOffset=-1; // Negative: paged by `first`; otherwise continuous pixels, dragged.
};
struct DetailLayout {
    Rect bounds,title,body;
    std::array<Rect,10> fields{};
    std::array<Rect,2> footer{};
    std::size_t visible=0;
    std::size_t first=0,capacity=0; // The page shown, and how many fields one page holds.
    Rect rail{},thumb{};            // Position marker; empty when everything fits.
    bool scrolling=false;           // Rows may be cut by the body's edge and must be clipped.
};
// Fields per page once a detail has more than four: between four and eight.
// `footer` false is a detail whose two footer controls are both hidden: the
// panel then runs to the bottom of the page.
std::size_t detailCapacity(Size size,bool inset=false);
DetailLayout detailLayout(Size size,std::size_t fieldCount,bool inset=false,std::size_t first=0,bool footer=true);
// Continuous scrolling: fixed rows moved by `offset` pixels, for dragging.
int detailRowPitch(Size size);
int detailScrollLimit(Size size,std::size_t fieldCount,bool inset=false,bool footer=true);
DetailLayout scrollingDetailLayout(Size size,std::size_t fieldCount,bool inset,int offset,bool footer=true);
bool validateDetail(const DetailModel& model);
class DetailScreen final : public Screen {
public:
    explicit DetailScreen(const DetailModel& model,bool inset=false) : model_(model),inset_(inset) {}
    DetailLayout layout(Size) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const DetailModel& model_;
    bool inset_;
};
// Bounded presentation pages: strings, values, choices and commands are borrowed.
// A dashboard holds up to eight cards: two by two up to four, then three or
// four across in landscape and two across in portrait.
struct MetricCard {const char* label;const char* value;};
struct DashboardModel {
    const char* title;const MetricCard* cards;std::size_t count;
    std::array<ControlModel,2> footer;
};
bool validateDashboard(const DashboardModel&);
class DashboardScreen final : public Screen {
public:
    explicit DashboardScreen(const DashboardModel& model):model_(model){}
    Rect cardBounds(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const DashboardModel& model_;
};
struct SettingRow {
    const char* label;const char* value;Action action;
    Availability state=Availability::Available;bool selected=false;
};
struct SettingsModel {
    const char* title;const SettingRow* rows;std::size_t count;
    std::array<ControlModel,2> footer;
};
bool validateSettings(const SettingsModel&);
class SettingsScreen final : public Screen {
public:
    explicit SettingsScreen(const SettingsModel& model):model_(model){}
    Rect rowBounds(Size,std::size_t slot) const;
    Control rowControl(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const SettingsModel& model_;
};
}
