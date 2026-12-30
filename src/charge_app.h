#pragma once
#include "battery_size.h"
#include "lookout_themes.h"
#include "section_app.h"
#include <cstdio>
namespace lookout {
// CHARGE MODE: the one page a board shows when it has restarted to charge (held BOOT for three
// seconds; firmware/ws_c5_35/src/charge_mode.h). Nothing scans, nothing listens, no node is
// served and nothing is written: Lookout is not running, and the page says so. It shows the
// battery as the power chip reports it, whether the cable is charging it, and for how long the
// board has been here. BACK TO LOOKOUT asks the firmware to restart into Lookout.
//
// What the power chip says is what is shown. Whether the cell is full is the chip's word
// (charging stopped with the cable in and the gauge at 100), not a measurement here.
class ChargeApp final : public SectionApp {
public:
    enum class State : uint8_t {NoReading,Charging,Full,NotCharging,OnBattery};
    ChargeApp(skateboard::Input& input,skateboard::Size size):SectionApp(input,size) {start();}

    // The theme the owner chose for Lookout, so the board looks like itself while it charges.
    void palette(const skateboard::Theme& theme) {palette_=&theme;resized(size());}
    // What the power chip says now. `percent` is -1 when there is no reading.
    void status(int8_t percent,bool charging,bool external,uint32_t minutes) {
        changed_|=percent!=percent_ || charging!=charging_ || external!=external_ || minutes!=minutes_;
        percent_=percent;charging_=charging;external_=external;minutes_=minutes;rebuild();
    }
    // The rate the board set, for one that sets its own (battery_size.h). It is the most the battery is given: less near full.
    void rate(const battery::Rate& now) {if(now==rate_)return;rate_=now;changed_=true;rebuild();}
    State state() const {
        if(percent_<0)return State::NoReading;
        if(!external_)return State::OnBattery;
        if(charging_)return State::Charging;
        return percent_>=100?State::Full:State::NotCharging;
    }
    // Moves each time BACK TO LOOKOUT is tapped. The firmware restarts the board when it does.
    uint32_t wantsLookout() const {return lookoutAsked_;}

    const skateboard::Theme& theme() const override {return theme_;}
    void resized(skateboard::Size size) override {
        SectionApp::resized(size);
        theme_=skateboard::sized(palette_?*palette_:nightOwl,size);
    }

protected:
    uint32_t pageId() const override {return 1;}
    bool first() const override {return true;}
    Kind kind() const override {return Kind::Meter;}
    void build() override {
        title("CHARGE MODE");
        static constexpr const char* said[]={"NO BATTERY READING","CHARGING","FULL","NOT CHARGING","ON BATTERY: PLUG IN"};
        const State s=state();
        std::snprintf(reading_,sizeof reading_,percent_<0?"--":"%d %%",static_cast<int>(percent_));
        std::snprintf(note_,sizeof note_,"LOOKOUT OFF, %lu MIN",static_cast<unsigned long>(minutes_));
        const R role=s==State::Charging || s==State::Full?R::Success:s==State::NoReading?R::Muted:R::Warning;
        // Not set, it is said in place of the rest: the battery may be charging faster than it should.
        const bool wrong=rate_.told && !rate_.set();
        std::snprintf(chargingAt_,sizeof chargingAt_,"CHARGING, %u MA MAX",unsigned(rate_.read));
        const char* line=wrong?"CHARGE RATE NOT SET":s==State::Charging && rate_.set()?chargingAt_:said[static_cast<int>(s)];
        meter(line,percent_<0?0:percent_>100?100:percent_,reading_,note_,wrong?R::Warning:role,"BACK TO LOOKOUT");
    }
    // The page is drawn again on the next beat after what it shows has changed.
    bool ticked(uint32_t) override {const bool was=changed_;changed_=false;return was;}
    bool on(skateboard::Action action) override {
        if(action==ButtonA)++lookoutAsked_;
        return false;
    }

private:
    int8_t percent_=-1;bool charging_=false,external_=false,changed_=false;uint32_t minutes_=0,lookoutAsked_=0;
    battery::Rate rate_{};
    char reading_[8]{},note_[28]{},chargingAt_[28]{};
    const skateboard::Theme* palette_=nullptr;
    skateboard::Theme theme_=skateboard::sized(nightOwl,size());
};
}
