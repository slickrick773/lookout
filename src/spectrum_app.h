#pragma once
// SPECTRUM as one of Lookout's pages: what is on the air at 2.4 and 5 GHz, Wi-Fi or not, drawn as
// it is swept (spectrum_page.h). Lookout goes on running under it: the sweeps are taken in short
// turns between the scans' own (firmware/ws_c5_35/src/spectrum_live.h), so alerts, the recording
// and the nodes all carry on, each a little slower while this page is open.
//
// This is the page's side, with no radio in it. The firmware hands over the room the page is
// drawn from (it is large, and lives in external memory), reads band(), onHold() and forgets() to
// know what to sweep, and gives each finished sweep to row().
#include "spectrum_page.h"
#include "skateboard/runtime.h"
#include <optional>

namespace lookout {
// What the page is drawn from: the sweeps as last handed over, and the picture of the hills.
struct SpectrumRoom {spectrum::Sweep shown;SpectrumTerrain land;};

// A page of another kind in SPECTRUM's place, for a board whose radio cannot sweep as the handheld's does
// (manager_spectrum.h). The host opens it as it opens SpectrumApp.
class SpectrumGuest : public skateboard::Application {
public:
    virtual void open(const skateboard::Theme& theme,const std::array<uint16_t,6>& heat)=0;
};

class SpectrumApp final : public skateboard::Application {
public:
    enum : skateboard::Action {PlaceBase=0x100};        // And the place across the band: a finger on the plots.
    SpectrumApp(skateboard::Input& input,skateboard::Size size):input_(input),size_(size) {}

    // With no room there is no page, and the menu does not offer it.
    void room(SpectrumRoom* room) {
        room_=room;page_.reset();if(room)page_.emplace(room->shown,state_,room->land);
        if(later_){state_.chosen=-1;fresh_=true;if(room)room->shown.start(band_);}    // Another room, or none: nothing is kept of the last.
    }
    // A board that hands the room over only while the page is open, and takes it back when the page is left
    // (the 4.3" board's bench build): the page is on the menu without one, and opened without one it is drawn
    // bare (SpectrumPage::paintBare) with whatever trouble() says, and can be left. A handheld never says this.
    void roomLater(bool yes) {later_=yes;}
    bool later() const {return later_;}
    bool there() const {return room_!=nullptr || later_;}
    // `theme` is the host's and outlives the page; `heat` is that theme's set for this page.
    void open(const skateboard::Theme& theme,const std::array<uint16_t,6>& heat) {
        theme_=&theme;state_.heat=heat;state_.chosen=-1;state_.paused=false;state_.note="ALERTS STAY ON";
        if(room_)room_->shown.start(band_);
        fresh_=false;
    }
    // What the radio is to do.
    uint8_t band() const {return band_;}
    bool onHold() const {return state_.paused;}
    // A radio with 2.4 GHz alone: 5 GHz is shown and cannot be chosen.
    void lowOnly(bool yes) {state_.lowOnly=yes;}
    uint32_t forgets() const {return forgets_;}
    // A finished sweep. Not while a frame is being drawn: the page is drawn from what is copied here.
    void row(const spectrum::Sweep& taking) {
        if(!room_ || taking.bandIndex()!=band_)return;
        room_->shown=taking;fresh_=true;
    }
    // Said over the hills: what goes on, or stops, while the page is open.
    void note(const char* words) {if(words!=state_.note){state_.note=words;fresh_=true;}}
    // Said across the plots in place of them, or nullptr.
    void trouble(const char* words) {if(words!=state_.trouble){state_.trouble=words;fresh_=true;}}
    const SpectrumPage::State& state() const {return state_;}

    void paint(skateboard::Painter& p,skateboard::Size size,const skateboard::Theme& t) const override {
        if(page_)page_->paint(p,size,t);
        else if(later_)SpectrumPage::paintBare(p,size,t,state_,band_);
    }
    skateboard::HitList hits(skateboard::Size size) const override {
        return page_?page_->hits(size):later_?SpectrumPage::bareHits(size):skateboard::HitList{};
    }
    const skateboard::Theme& theme() const override {return *theme_;}
    uint32_t generation() const override {return input_.generation();}
    uint32_t route() const override {return 1u+band_;}
    skateboard::Action dispatch(skateboard::PointerEvent event,bool ready) override {
        if(!room_) {                                    // Bare: only the way back.
            if(!later_)return 0;
            return input_.dispatch(event,SpectrumPage::bareHits(size_),ready)==SpectrumPage::Leave?skateboard::exitAction:0;
        }
        // A finger on the plots reads out the loudest place under it, as it moves.
        if(event.phase!=skateboard::PointerPhase::Cancel && !state_.trouble) {
            const int place=page_->placeAt(size_,event.point);
            if(place>=0) {
                const int chosen=static_cast<int>(room_->shown.loudestNear(static_cast<std::size_t>(place),room_->shown.bandIndex()?1:4));
                return chosen!=state_.chosen?PlaceBase+static_cast<skateboard::Action>(chosen):0;
            }
        }
        const skateboard::Action action=input_.dispatch(event,page_->hits(size_),ready);
        return action==SpectrumPage::Leave?skateboard::exitAction:action;
    }
    skateboard::Repaint perform(skateboard::Action action) override {
        if(!room_)return {};
        if(action>=PlaceBase && action<PlaceBase+spectrum::mostCells) {
            state_.chosen=static_cast<int>(action-PlaceBase);
            return {SpectrumPage::moving(size_),true,false};
        }
        switch(action) {
        case SpectrumPage::Low: case SpectrumPage::High:
            if(action==SpectrumPage::High && state_.lowOnly)return {{},true,false};
            band_=action==SpectrumPage::High;room_->shown.start(band_);state_.chosen=-1;state_.paused=false;break;
        case SpectrumPage::Hold: state_.paused=!state_.paused;break;
        case SpectrumPage::Forget: room_->shown.forgetHeld();++forgets_;state_.chosen=-1;break;
        default: return {{},true,false};
        }
        input_.reset();
        return {};
    }
    // A new sweep is drawn only where the plots are: the header and its buttons stand.
    bool tick(uint32_t) override {const bool fresh=fresh_;fresh_=false;return fresh && (room_ || later_);}
    skateboard::Repaint refreshed() override {return {SpectrumPage::moving(size_),true,false};}
    bool blocked() const {return state_.trouble!=nullptr;}
    void resized(skateboard::Size size) override {size_=size;}
    // The hills are worked out once a frame, from the sweeps as they then are.
    void beginFrame() override {
        if(page_ && theme_)page_->prepare(size_,*theme_);
    }
private:
    skateboard::Input& input_;skateboard::Size size_;
    SpectrumRoom* room_=nullptr;const skateboard::Theme* theme_=nullptr;
    SpectrumPage::State state_{};std::optional<SpectrumPage> page_;
    uint8_t band_=0;uint32_t forgets_=0;bool fresh_=false,later_=false;
};
}
