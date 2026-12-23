#pragma once
// SCAN PLAN on the move. The plan is a setting, kept from one day to the next, and a board left on LINGER
// or EVEN (then PARKED and WALKING) has twice been driven that way: a pass of
// 11 to 13 s where BALANCE's is 6.5, so networks went by between passes. So while a drive is being recorded and
// the positions say the holder is going faster than a run, the scan is given BALANCE whatever is set; it goes
// back to the setting two minutes after the last fast stretch (a red light is not the end of a drive).
// BALANCE is that already, and CUSTOM is left as chosen: whoever made one meant it.
//
// Speed is worked out from the positions themselves (the receiver's own figure is not read): the distance
// covered in each five seconds, two such stretches running, so one jump of the position is not a drive.
#include "gpx_track.h"
#include "wifi_dwell.h"
namespace lookout::wifidwell {
class OnTheMove {
public:
    static constexpr double fastMps=6.0,absurdMps=90.0;   // 13 mph and up; over 200 mph is a jump, not a car.
    static constexpr uint32_t stretchMs=5000,holdMs=120000;
    void reset() {*this=OnTheMove{};}
    // A position, when there is one. Call about once a second.
    void at(double latitude,double longitude,uint32_t ms) {
        if(!have_ || ms-atMs_>3*stretchMs){have_=true;run_=0;latitude_=latitude;longitude_=longitude;atMs_=ms;return;}   // None for a while: begin again.
        if(ms-atMs_<stretchMs)return;
        const double mps=gpx::Gate::metresApart(latitude_,longitude_,latitude,longitude)*1000.0/static_cast<double>(ms-atMs_);
        latitude_=latitude;longitude_=longitude;atMs_=ms;
        if(mps<fastMps || mps>absurdMps){run_=0;return;}
        if(++run_>=2){fast_=true;fastMs_=ms;}
    }
    bool fast(uint32_t ms) const {return fast_ && ms-fastMs_<holdMs;}
    // The pace to give the scan.
    uint8_t pace(uint8_t chosen,bool recording,uint32_t ms) const {
        chosen%=Count;
        return recording && (chosen==Linger || chosen==Even) && fast(ms)?static_cast<uint8_t>(Balance):chosen;
    }
private:
    double latitude_=0,longitude_=0;uint32_t atMs_=0,fastMs_=0;uint8_t run_=0;bool have_=false,fast_=false;
};
}
