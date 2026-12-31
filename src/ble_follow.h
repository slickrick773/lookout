#pragma once
// FIND on a Bluetooth device, for a board whose one listener hands every advertisement to its loop (the 4.3" board:
// Skateboard's ble_listen.h). The handheld's scan follows the device itself (Skateboard's ble_scan.h, follow()); here
// the loop looks through what it takes from the listener for the one address, and smooths it in the same way, so
// that the meter and the beep are the handheld's.
//
// The page calls a device lost after three seconds without a reading (alerts_app.h). A board that listens a quarter
// of the time misses three advertisements of four, and calls one lost that is on the table and speaks once a second
// or two. The rule is right and the ear is short: so while a device is followed the board listens all the time, as
// the handheld always does, and goes back to its own share when the page is left.
// Pure: no radio, no clock, no lock. One caller.
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/ble_signal.h"
#include <cstdint>
#include <cstring>
namespace lookout {
class BleFollow {
public:
    // Every turn of the loop: the address the page is finding, or null. Another one, or the page opened again, begins anew.
    void target(const uint8_t* address) {
        if(!address){following_=false;return;}
        if(following_ && !std::memcmp(address_,address,6))return;
        std::memcpy(address_,address,6);following_=true;eighths_=0;readings_=0;
    }
    bool following() const {return following_;}
    // One advertisement or scan response heard. True if it is the device's and says how strong it came.
    bool heard(const uint8_t address[6],int8_t signal) {
        if(!following_ || std::memcmp(address_,address,6) || !skateboard::core::bleSignalAvailable(signal))return false;
        const int now=signal*8;
        eighths_=readings_?(eighths_*3+now)/4:now;++readings_;   // A quarter of each new one, as the handheld's.
        return true;
    }
    int8_t dbm() const {return static_cast<int8_t>(eighths_/8);}
    uint32_t readings() const {return readings_;}               // Since it was followed.
    // How long of each interval to listen now.
    uint16_t window(uint16_t usual,uint16_t all) const {return following_?all:usual;}
private:
    uint8_t address_[6]{};bool following_=false;int eighths_=0;uint32_t readings_=0;
};
// The loop's whole use of it, with no radio in it: the board's firmware makes these calls in this order and adds nothing
// of its own (main/manager_blefind_run.h), so that what the desk tests is what the board does. `App` is the pages.
class BleFind {
public:
    static constexpr uint16_t interval=0x0100;                   // Of what the board listens for a part, in units of 0.625 ms: what it asks the listener for, and all of it while a device is followed.
    // Every turn, before the reports waiting are taken. True while the page has a device.
    template<class App> bool step(uint32_t now,App& app) {
        uint8_t target[6];
        const bool wanted=app.huntTarget(target);
        follow_.target(wanted?target:nullptr);
        if(wanted)app.huntClock(now);                            // The page's clock is the readings' own: one ahead of it would read as lost.
        return wanted;
    }
    // Every report taken, whosever it is.
    template<class App> void heard(const skateboard::core::BleHeard& one,uint32_t now,App& app) {
        if(follow_.heard(one.address,one.signal))app.huntSignal(follow_.dbm(),now,true,one.signal);   // The meter gets the smoothed figure, the direction the reading itself.
    }
    uint16_t window(uint16_t usual) const {return follow_.window(usual,interval);}
    uint32_t readings() const {return follow_.readings();}
private:
    BleFollow follow_;
};
}
