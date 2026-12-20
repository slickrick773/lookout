#pragma once
#include "skateboard/presentation.h"
namespace skateboard {
// Presentation-only, fixed bounds. Applications own filtering, field validation,
// sample collection and dialog policy. All referenced data are borrowed.
struct TableRow {
    ItemId id;std::array<const char*,3> cells;Action action;
    Availability state=Availability::Available;
};
struct TableModel {
    const char* title;std::array<const char*,3> columns;
    const TableRow* rows;std::size_t count,first;ItemId selected;
    ControlModel filter;std::array<ControlModel,2> footer;
};
struct TableLayout {
    Chrome frame{};Rect filter{},headings{};std::array<Rect,8> rows{};
    std::size_t visible=0;
};
TableLayout tableLayout(Size,std::size_t count,std::size_t first);
bool validateTable(const TableModel&);
class TableScreen final : public Screen {
public:
    explicit TableScreen(const TableModel& model):model_(model){}
    Control filterControl(Size) const;
    Control rowControl(Size,std::size_t slot) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const TableModel& model_;
};
struct FormField {
    ItemId id;const char* label;const char* value;const char* error;
    ControlModel decrease,increase;
};
struct FormModel {
    const char* title;const FormField* fields;std::size_t count;
    std::array<ControlModel,2> footer;
};
struct FormFieldLayout {Rect bounds,label,value,error,decrease,increase;};
FormFieldLayout formFieldLayout(Size,std::size_t count,std::size_t slot);
bool validateForm(const FormModel&);
class FormScreen final : public Screen {
public:
    explicit FormScreen(const FormModel& model):model_(model){}
    Control fieldControl(Size,std::size_t slot,bool increase) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const FormModel& model_;
};
struct ChartSample {int32_t value;bool present=true;};
// Optional channel axis for aligned instrument plots. Labels and selection
// are supplied by the host; the renderer gives each channel the same width.
struct ChannelAxis {
    const uint8_t* labels=nullptr;
    uint8_t selected=0;
    Action firstAction=0;
    Action previousPage=0,nextPage=0;
};
struct ChartModel {
    const char* title;const ChartSample* samples;std::size_t count;
    int32_t minimum,maximum;const char* caption;
    std::array<ControlModel,2> footer;
    bool showGuide=false;int32_t guide=0;Role guideRole=Role::Muted;
    ChannelAxis channels{};
};
bool validateChart(const ChartModel&);
class BarChartScreen final : public Screen {
public:
    explicit BarChartScreen(const ChartModel& model):model_(model){}
    Rect plotBounds(Size) const;
    Control footerControl(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const ChartModel& model_;
};
struct DialogModel {const char* title;const char* message;std::array<ControlModel,2> controls;};
struct DialogLayout {Rect bounds,title,message;std::array<Rect,2> controls;};
DialogLayout dialogLayout(Size);
bool validateDialog(const DialogModel&);
class DialogScreen final : public Screen {
public:
    explicit DialogScreen(const DialogModel& model):model_(model){}
    Control control(Size,std::size_t slot) const;
    void paint(Painter&,Size,const Theme&) const override;
    HitList hits(Size) const override;
private:
    const DialogModel& model_;
};
struct LineSample {int16_t value;bool present;};
// With a unit, the plot has a scale: the highest and lowest levels at its left, the threshold's
// beside its line, the unit under them, and OLDER and NOW under the plot's ends.
struct LineHistoryModel {const char* title;const LineSample* samples;std::size_t count;int16_t minimum,maximum,threshold;bool showThreshold;bool stale;const char* unit=nullptr;};
bool validateLineHistory(const LineHistoryModel&);
class LineHistoryScreen final:public Screen {
public: explicit LineHistoryScreen(const LineHistoryModel& m):model_(m){}
 Rect plotBounds(Size) const; void paint(Painter&,Size,const Theme&) const override;
 HitList hits(Size) const override {return {};}
private: const LineHistoryModel& model_;
 int gutter() const;   // The scale's width at the plot's left; none without a unit.
};
struct WaterfallModel {
    const char* title;const uint8_t* bins;std::size_t rows,columns;bool stale;
    ChannelAxis channels{};
    const uint32_t* ageSeconds=nullptr; // Newest first, elapsed since sample.
};
bool validateWaterfall(const WaterfallModel&);
class WaterfallScreen final:public Screen {
public: explicit WaterfallScreen(const WaterfallModel& m):model_(m){}
 Rect plotBounds(Size) const; void paint(Painter&,Size,const Theme&) const override;
 HitList hits(Size) const override;
private: const WaterfallModel& model_;
};
}
