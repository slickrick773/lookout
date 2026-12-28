#pragma once
#include "handheld_sections.h"
#include "skateboard/catalog_views.h"
#include "skateboard/frame.h"
#include "skateboard/instruments.h"
#include "skateboard/keyboard.h"
#include "skateboard/runtime.h"
#include "skateboard/scroll.h"
#include "skateboard/settings.h"
#include "skateboard/slick.h"
#include "skateboard/views.h"
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <initializer_list>
namespace lookout {
// The plumbing every section of the handheld shares, so that a section is only
// its pages. A section says what kind of page is showing and fills that page's
// model with the helpers below; this class owns the widgets, the frame around
// them, drag scrolling, the keyboard's text buffer, and the back arrow that
// asks a host to close the section.
//
// A section implements:
//   pageId()  a small number naming the page that is showing (1 to 15)
//   first()   true on the page the section opens on
//   kind()    which widget shows the page
//   build()   fill that widget's model, the title, and any tabs or footer
//   on()      act on a tap; return true when nothing moved, so input stays live
// and may implement typed() for the keyboard's OK and ticked() for the clock.
class SectionApp : public skateboard::Application {
public:
    enum class Kind : uint8_t {List,Detail,Settings,Cards,Dialog,Keyboard,Task,Chart,Line,Meter,Facts,Custom};
    enum : skateboard::Action {Navigate=1,DragTo=2,DragEnd=3,Primary=4,Yes=5,No=6,ButtonA=7,ButtonB=8,
                               TabBase=10,SettingBase=20,RowBase=100,KeyBase=200};
    static constexpr std::size_t maxRows=16,maxFields=28,maxItems=8,maxCards=8,maxFacts=6,maxSamples=32,entryCap=20,
                                 entryRoom=96;   // The keyboard's buffer: a page may let more than entryCap be typed (keys(), limit).

    SectionApp(const SectionApp&)=delete;
    SectionApp& operator=(const SectionApp&)=delete;

    bool valid() const {return valid_;}
    // Running inside a larger application: the first page's chip becomes a back
    // arrow that asks the host to close this one.
    void hosted(bool on) {hosted_=on;rebuild();}
    skateboard::Size size() const {return size_;}
    skateboard::Size contentSize() const {return frame_.contentSize(size_);}
    // Where the page inside the frame is drawn, for turning its rectangles into screen ones.
    skateboard::Point origin() const {const auto c=frame_.layout(size_).content;return {c.x,c.y};}
    const skateboard::FrameScreen& frame() const {return frame_;}
    const skateboard::FrameModel& frameModel() const {return frameModel_;}
    const skateboard::ListScreen& list() const {return list_;}
    const skateboard::ListModel& listModel() const {return listModel_;}
    const skateboard::DetailScreen& detail() const {return detail_;}
    const skateboard::SettingsListScreen& settingsList() const {return settings_;}
    const skateboard::SettingsListModel& settingsModel() const {return settingsModel_;}
    const skateboard::DashboardScreen& cards() const {return cards_;}
    const skateboard::DashboardModel& cardsModel() const {return cardsModel_;}
    const skateboard::DetailModel& detailModel() const {return detailModel_;}
    const skateboard::DialogScreen& dialog() const {return dialog_;}
    const skateboard::TaskScreen& task() const {return task_;}
    const skateboard::KeyboardScreen& keyboard() const {return keyboard_;}
    const char* entry() const {return entry_;}
    std::size_t rowCount() const {return rowCount_;}
    int scrollOffset() const {return scrollFor_[pageId()&15];}
    skateboard::Rect scrollViewport() const {
        const Kind k=kind();
        skateboard::Rect r=k==Kind::List?list_.layout(contentSize()).viewport:k==Kind::Detail?detail_.layout(contentSize()).body:
                           k==Kind::Settings?settings_.layout(contentSize()).viewport:k==Kind::Custom?customViewport(contentSize()):skateboard::Rect{};
        if(r.w){r.x+=origin().x;r.y+=origin().y;}
        return r;
    }
    int scrollLimit() const {
        const Kind k=kind();
        return k==Kind::List?skateboard::listScrollLimit(contentSize(),listModel_.count,false,listModel_.rowLines):
               k==Kind::Detail?skateboard::detailScrollLimit(contentSize(),fieldCount_,false,detailFooter_):
               k==Kind::Settings?settings_.scrollLimit(contentSize()):k==Kind::Custom?customLimit(contentSize()):0;
    }
    // The action setting `index` sends. A Step setting sends this for minus and this plus one for plus.
    static skateboard::Action settingAction(std::size_t index) {return static_cast<skateboard::Action>(SettingBase+2*index);}
    // Every model the widgets read is well formed. Tests call this on each page.
    bool check() const {
        return skateboard::validateList(listModel_) && skateboard::validateDetail(detailModel_) &&
               skateboard::validateSettingsList(settingsModel_) && skateboard::validateDashboard(cardsModel_) &&
               skateboard::validateDialog(dialogModel_) && skateboard::validateTask(taskModel_) &&
               skateboard::validateChart(chartModel_) && skateboard::validateLineHistory(lineModel_) &&
               skateboard::validateMeter(meterModel_) && skateboard::validateDiagnostics(factsModel_);
    }

    // --- skateboard::Application
    void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {frame_.paint(p,s,t);}
    skateboard::HitList hits(skateboard::Size s) const override {return frame_.hits(s);}
    const skateboard::Theme& theme() const override {return theme_;}
    uint32_t generation() const override {return input_.generation();}
    uint32_t route() const override {return pageId();}
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(!valid_)return 0;
        const Kind k=kind();
        if(k!=Kind::List && k!=Kind::Detail && k!=Kind::Settings && !(k==Kind::Custom && scrollViewport().w))return input_.dispatch(event,hits(size_),ready);
        const auto result=scrollInput_.dispatch(event,hits(size_),scrollViewport(),scrollOffset(),scrollLimit(),ready);
        if(result.scrolling) {
            pending_=result.offset;pendingGeneration_=event.generation;
            return result.finished?DragEnd:DragTo;
        }
        return result.action;
    }
    bool liveScroll(skateboard::Action action) const override {return action==DragTo || action==DragEnd;}
    skateboard::Repaint perform(skateboard::Action action) override {
        if(liveScroll(action)) {
            if(pendingGeneration_==input_.generation() && scrollLimit()>0) {
                scrollFor_[pageId()&15]=std::max(0,std::min(pending_,scrollLimit()));
                rebuild();
                if(action==DragEnd)input_.reset();
            }
            // Repaint the page area only: below the tabs, down to the bottom.
            const auto l=frame_.layout(size_);
            const int top=l.tabs.h?l.tabs.y+l.tabs.h:l.header.h;
            return {{0,top,size_.width,l.content.y+l.content.h-top},false,false};
        }
        bool keep=false;
        if(kind()==Kind::Keyboard && action>=KeyBase && action<KeyBase+skateboard::keyboardKeyCount(keyboardModel_)) {
            if(skateboard::keyboardEdit(keyboardModel_,shift_,entry_,entryLimit_+1,action)==skateboard::KeyEdit::Accept)typed(entry_);
        } else keep=on(action);
        rebuild();
        if(keep)return {skateboard::Rect{},true,false};
        input_.reset();
        return {};
    }
    void resized(skateboard::Size size) override {
        size_=size;theme_=skateboard::sized(skateboard::slick,size_);scrollFor_={};
        rebuild();input_.reset();
    }
    void shellStatus(const skateboard::StatusItem& item,skateboard::Action action) override {shell_=item;shellAction_=action;if(valid_)rebuild();}
    // The mock clock: one beat every two seconds.
    bool tick(uint32_t nowMs) override {
        const uint32_t beat=nowMs/2000;
        if(beat==beat_)return false;
        beat_=beat;
        const bool changed=ticked(beat);
        if(changed)rebuild();
        return changed;
    }

protected:
    SectionApp(skateboard::Input& input,skateboard::Size size)
        : size_(size),input_(input),scrollInput_(input),list_(listModel_),detail_(detailModel_),settings_(settingsModel_),
          cards_(cardsModel_),dialog_(dialogModel_),task_(taskModel_),chart_(chartModel_),line_(lineModel_),meter_(meterModel_),
          facts_(factsModel_),keyboard_(keyboardModel_),page_(*this),frame_(frameModel_,page_) {
        keyboardModel_.base=KeyBase;keyboardModel_.value=entry_;
        clearModels();
    }
    // A section calls this at the end of its constructor, once its own state exists.
    void start() {rebuild();valid_=skateboard::supported(frame_.contentSize(size_)) && check();}

    virtual uint32_t pageId() const=0;
    virtual bool first() const=0;
    virtual Kind kind() const=0;
    virtual void build()=0;
    virtual bool on(skateboard::Action action)=0;
    virtual void typed(const char* /*text*/) {}
    virtual bool ticked(uint32_t /*beat*/) {return false;}
    // The page for Kind::Custom: a screen the section draws itself.
    virtual const skateboard::Screen& custom() const {return list_;}
    // Where that page can be dragged, inside the frame, and how far. None unless it says so.
    virtual skateboard::Rect customViewport(skateboard::Size) const {return {};}
    virtual int customLimit(skateboard::Size) const {return 0;}

    // --- helpers for build()
    using R=skateboard::Role;
    // A formatted string that lives until the next rebuild.
    const char* text(const char* format,...) {
        auto& out=pool_[poolUsed_<pool_.size()?poolUsed_++:pool_.size()-1];
        va_list args;va_start(args,format);std::vsnprintf(out.data(),out.size(),format,args);va_end(args);
        return out.data();
    }
    void title(const char* label) {frameModel_.title=label;}
    // Whether a title has room in the header at the theme's own size; one that has not would be drawn smaller.
    bool titleFits(const char* label) const {
        if(!label)return false;
        skateboard::FrameModel m=frameModel_;                 // As the header will be: its symbols take their room first.
        {const auto& symbols=handheld::headerSymbols();m.indicators={{symbols[0],symbols[1],symbols[2],symbols[3],symbols[4]}};}
        skateboard::withShellStatus(m,shell_,shellAction_);
        return static_cast<int>(std::strlen(label))*6*theme_.textScale<=skateboard::frameLayout(size_,m,theme_.textScale).title.w;
    }
    void tabs(std::initializer_list<const char*> labels,std::size_t selected) {band(labels,selected,skateboard::TabStyle::Tabs);}
    // Buttons act on the page below; `lit` highlights one, or none when past the end.
    void buttons(std::initializer_list<const char*> labels,std::size_t lit=4) {band(labels,std::min(lit,labels.size()),skateboard::TabStyle::Buttons);}
    void primary(const char* label,R role=R::AccentHigh,skateboard::Glyph glyph=skateboard::Glyph::Ring,bool enabled=true) {
        frameModel_.primary={label,Primary,enabled?skateboard::Availability::Available:skateboard::Availability::Disabled};
        frameModel_.primaryRole=role;frameModel_.primaryGlyph=glyph;
    }
    void status(const char* label,R role=R::Success,skateboard::Glyph glyph=skateboard::Glyph::Dot) {frameModel_.status[0]={glyph,label,role};}
    skateboard::ListRow& row(const char* label,const char* value="") {
        const std::size_t i=rowCount_<maxRows?rowCount_++:maxRows-1;
        rows_[i]={static_cast<skateboard::ItemId>(i+1),label,value,static_cast<skateboard::Action>(RowBase+i)};
        return rows_[i];
    }
    // The height of this page's list rows, when it gives them all: skateboard::denseListRows for NEARBY's.
    void rowLines(int lines) {pageLines_=lines;}
    // Supply only visible rows to the shared scrolling-list layout.
    skateboard::ListWindow windowedList(std::size_t total,int lines=2) {
        windowed_=true;listTotal_=total;listLines_=lines;
        scroll()=std::max(0,std::min(scroll(),skateboard::listScrollLimit(contentSize(),total,false,lines)));
        const auto window=skateboard::listWindow(contentSize(),total,scroll(),false,lines);
        listFirst_=window.first;return window;
    }
    void field(const char* label,const char* value,bool highlighted=false) {if(fieldCount_<maxFields)fields_[fieldCount_++]={label,value,highlighted};}
    void detailButtons(const char* a,const char* b=nullptr) {
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        detailModel_.footer={{a?skateboard::ControlModel{a,ButtonA}:hidden,b?skateboard::ControlModel{b,ButtonB}:hidden}};detailFooter_=a || b;
    }
    void setting(const char* label,skateboard::SettingKind kind,const char* value="",bool on=false,R role=R::Count,const char* hint="") {
        if(itemCount_>=maxItems)return;
        items_[itemCount_]={static_cast<skateboard::ItemId>(itemCount_+1),label,kind,value,
                            kind==skateboard::SettingKind::Info?skateboard::Action(0):settingAction(itemCount_),on,skateboard::Availability::Available,role};
        items_[itemCount_].hint=hint;
        ++itemCount_;
    }
    void card(const char* label,const char* value) {if(cardCount_<maxCards)cardList_[cardCount_++]={label,value};}
    void cardButtons(const char* a,const char* b=nullptr) {
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        cardsModel_.footer={{a?skateboard::ControlModel{a,ButtonA}:hidden,b?skateboard::ControlModel{b,ButtonB}:hidden}};
    }
    void fact(const char* label,const char* value,R role=R::Text) {if(factCount_<maxFacts)factList_[factCount_++]={label,value,role};}
    void ask(const char* question,const char* message,const char* yes,const char* no="CANCEL") {dialogModel_={question,message,{{{yes,Yes},{no,No}}}};}
    void progress(const char* phase,const char* what,uint32_t done,uint32_t total,R role,const char* a=nullptr,const char* b=nullptr) {
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        taskModel_={"",phase,what,done,total,role,{{a?skateboard::ControlModel{a,ButtonA}:hidden,b?skateboard::ControlModel{b,ButtonB}:hidden}}};
    }
    std::array<skateboard::ChartSample,maxSamples>& bars() {return bars_;}
    void chart(std::size_t count,int32_t minimum,int32_t maximum,const char* caption) {
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        chartModel_={"",bars_.data(),std::min(count,maxSamples),minimum,maximum,caption,{{hidden,hidden}}};
    }
    std::array<skateboard::LineSample,maxSamples>& points() {return points_;}
    void line(std::size_t count,int16_t minimum,int16_t maximum,int16_t threshold) {lineModel_={"",points_.data(),std::min(count,maxSamples),minimum,maximum,threshold,true,false};}
    // With up to two buttons under it, sending ButtonA and ButtonB.
    void meter(const char* subject,int level,const char* reading,const char* note,R role,const char* a=nullptr,const char* b=nullptr) {
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        meterModel_={"",subject,level,reading,note,role,{{a?skateboard::ControlModel{a,ButtonA}:hidden,b?skateboard::ControlModel{b,ButtonB}:hidden}}};
    }
    // The keyboard's hint, and what it takes: a number pad, the symbols key, and the longest text
    // (entryCap-1 unless a page asks for more, at most entryRoom-1).
    void keys(const char* hint,bool numeric=false,bool symbols=false,std::size_t longest=entryCap-1) {
        keyboardModel_.hint=hint;keyboardModel_.numeric=numeric;keyboardModel_.symbolKey=symbols;
        entryLimit_=std::min(longest,entryRoom-1);
    }
    void setEntry(const char* value) {std::snprintf(entry_,entryLimit_+1,"%s",value);shift_=false;keyboardModel_.symbols=false;}
    // Clear what was typed, so a password or key does not stay in memory.
    void wipeEntry() {volatile char* p=entry_;for(std::size_t i=0;i<entryRoom;++i)p[i]=0;}
    int& scroll() {return scrollFor_[pageId()&15];}
    uint32_t beat() const {return beat_;}
    bool isHosted() const {return hosted_;}
    void rebuild() {
        clearModels();
        build();
        listModel_.rows=rows_.data();listModel_.count=windowed_?listTotal_:rowCount_;
        if(windowed_){listModel_.windowFirst=listFirst_;listModel_.windowCount=rowCount_;listModel_.rowLines=listLines_;}
        listModel_.scrollOffset=kind()==Kind::List?scroll():0;
        for(std::size_t i=0;!windowed_ && i<rowCount_;++i)if(rows_[i].subtitle)listModel_.rowLines=2;
        if(!windowed_ && pageLines_)listModel_.rowLines=pageLines_;
        listModel_.first=static_cast<std::size_t>(listModel_.scrollOffset/skateboard::listRowPitch(contentSize(),listModel_.rowLines));
        detailModel_.fields=fields_.data();detailModel_.count=fieldCount_;detailModel_.scrollOffset=kind()==Kind::Detail?scroll():0;
        settingsModel_={"",items_.data(),itemCount_,kind()==Kind::Settings?scroll():0,theme_.textScale};
        cardsModel_.cards=cardList_.data();cardsModel_.count=cardCount_;
        factsModel_.facts=factList_.data();factsModel_.count=factCount_;
        keyboardModel_.shift=shift_;
        frameModel_.back=!first() || hosted_;
        frameModel_.navigate=!first()?skateboard::Action(Navigate):hosted_?skateboard::exitAction:skateboard::Action(0);
        {const auto& symbols=handheld::headerSymbols();frameModel_.indicators={{symbols[0],symbols[1],symbols[2],symbols[3],symbols[4]}};}
        skateboard::withShellStatus(frameModel_,shell_,shellAction_);
    }

private:
    struct PageScreen final : skateboard::Screen {
        explicit PageScreen(const SectionApp& app):app_(app){}
        void paint(skateboard::Painter& p,skateboard::Size s,const skateboard::Theme& t) const override {current().paint(p,s,t);}
        skateboard::HitList hits(skateboard::Size s) const override {return current().hits(s);}
        const skateboard::Screen& current() const {
            switch(app_.kind()) {
            case Kind::Detail: return app_.detail_;
            case Kind::Settings: return app_.settings_;
            case Kind::Cards: return app_.cards_;
            case Kind::Dialog: return app_.dialog_;
            case Kind::Keyboard: return app_.keyboard_;
            case Kind::Task: return app_.task_;
            case Kind::Chart: return app_.chart_;
            case Kind::Line: return app_.line_;
            case Kind::Meter: return app_.meter_;
            case Kind::Facts: return app_.facts_;
            case Kind::Custom: return app_.custom();
            default: return app_.list_;
            }
        }
        const SectionApp& app_;
    };
    void band(std::initializer_list<const char*> labels,std::size_t selected,skateboard::TabStyle style) {
        std::size_t i=0;
        for(const char* label:labels)if(i<frameModel_.tabs.size()){frameModel_.tabs[i]={label,static_cast<skateboard::Action>(TabBase+i)};++i;}
        frameModel_.tabCount=i;frameModel_.tab=selected;frameModel_.tabStyle=style;
    }
    // Every model back to empty and well formed, before a section fills the one it shows.
    void clearModels() {
        const skateboard::ControlModel hidden{"",0,skateboard::Availability::Hidden};
        windowed_=false;pageLines_=0;poolUsed_=0;rowCount_=fieldCount_=itemCount_=cardCount_=factCount_=0;detailFooter_=false;
        listModel_={"",rows_.data(),0,0,0,{{hidden,hidden}},0};
        detailModel_={"",fields_.data(),0,{{hidden,hidden}},0,0};
        settingsModel_={"",items_.data(),0,0};
        cardsModel_={"",cardList_.data(),0,{{hidden,hidden}}};
        dialogModel_={"","",{{{"OK",Yes},{"CANCEL",No}}}};
        taskModel_={"","","",0,1,R::Accent,{{hidden,hidden}}};
        chartModel_={"",bars_.data(),0,0,100,"",{{hidden,hidden}}};
        lineModel_={"",points_.data(),0,0,1,0,false,false};
        meterModel_={};
        factsModel_={"",factList_.data(),0,{{hidden,hidden}}};
        frameModel_.title="";frameModel_.tabCount=0;frameModel_.tab=0;frameModel_.tabStyle=skateboard::TabStyle::Tabs;
        frameModel_.status={};frameModel_.primary={nullptr,0};
    }

    skateboard::Size size_;skateboard::Input& input_;skateboard::ScrollInput scrollInput_;
    bool windowed_=false;std::size_t listTotal_=0,listFirst_=0;int listLines_=2,pageLines_=0;
    bool valid_=false,hosted_=false,shift_=false,detailFooter_=false;
    skateboard::StatusItem shell_{};skateboard::Action shellAction_=0;
    int pending_=0;uint32_t pendingGeneration_=0,beat_=0;
    std::array<int,16> scrollFor_{};
    std::size_t poolUsed_=0,rowCount_=0,fieldCount_=0,itemCount_=0,cardCount_=0,factCount_=0;
    char entry_[entryRoom]={};std::size_t entryLimit_=entryCap-1;
    std::array<std::array<char,24>,64> pool_{};
    std::array<skateboard::ListRow,maxRows> rows_{};
    std::array<skateboard::DetailField,maxFields> fields_{};
    std::array<skateboard::SettingItem,maxItems> items_{};
    std::array<skateboard::MetricCard,maxCards> cardList_{};
    std::array<skateboard::DiagnosticFact,maxFacts> factList_{};
    std::array<skateboard::ChartSample,maxSamples> bars_{};
    std::array<skateboard::LineSample,maxSamples> points_{};
    skateboard::ListModel listModel_{};skateboard::DetailModel detailModel_{};skateboard::SettingsListModel settingsModel_{};
    skateboard::DashboardModel cardsModel_{};skateboard::DialogModel dialogModel_{};skateboard::TaskModel taskModel_{};
    skateboard::ChartModel chartModel_{};skateboard::LineHistoryModel lineModel_{};skateboard::MeterModel meterModel_{};
    skateboard::DiagnosticsModel factsModel_{};skateboard::KeyboardModel keyboardModel_{};skateboard::FrameModel frameModel_{};
    skateboard::ListScreen list_;skateboard::DetailScreen detail_;skateboard::SettingsListScreen settings_;
    skateboard::DashboardScreen cards_;skateboard::DialogScreen dialog_;skateboard::TaskScreen task_;
    skateboard::BarChartScreen chart_;skateboard::LineHistoryScreen line_;skateboard::MeterScreen meter_;
    skateboard::DiagnosticsScreen facts_;skateboard::KeyboardScreen keyboard_;
    PageScreen page_;skateboard::FrameScreen frame_;
    skateboard::Theme theme_=skateboard::sized(skateboard::slick,size_);
};
}
