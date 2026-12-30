#pragma once
// The rate the handheld charges its battery at: 200 mA for everybody, 400 mA once its owner has said in SETTINGS,
// BATTERY that the battery holds 3,000 mAh or more. The rule is src/battery_size.h. Included by main.cpp.
//
// begin() runs in setup() as soon as the shared bus is up, in every kind of start, CHARGE MODE's and BOARD UPDATE's
// too: a board that comes from an older version still has 400 in its power chip. After that the bus belongs to the
// GPS task, and so does telling the chip (onBus, which may not touch the flash: that task's stack is in external
// memory). Where there is no such task, in CHARGE MODE and on a board that stays dark, loop() calls it. The screen's
// loop reads the choice, keeps it and shows what came of it (step).
//
// Serial: CHARGE_CURRENT each time the chip is told, BATTERY_SIZE each time a choice is kept, and when the kept one
// could not be read. Counts only.
#include "battery_size.h"
#include <atomic>

namespace cellcharge {
using lookout::battery::Rate;using lookout::battery::Size;
static std::atomic<uint16_t> wanted{lookout::battery::smallMa};
static std::atomic<uint32_t> last{0};                       // The last Rate, both halves at once: one task writes it, another reads.
static Size size=Size::Small;                               // This and the four under it: the screen's loop alone, after begin().
static bool unsaved=false,failed=false;                     // A choice the flash has not taken yet; and it has refused it.
static bool largeKept=false;                                // The flash holds LARGE, or may: it could not be read, or refused a write.
static uint32_t triedAt=0;
static Rate rate() {const uint32_t both=last.load();return {static_cast<uint16_t>(both>>16),static_cast<uint16_t>(both)};}
struct Chip {
    void set(uint16_t ma) {WsC5_35::Battery::setChargeCurrentMa(ma);}
    bool read(uint16_t& ma) {return WsC5_35::Battery::chargeCurrentMa(ma);}
    void rest() {delay(50);}
};
static void tell(unsigned tries) {
    const Rate now=lookout::battery::tell(Chip{},wanted.load(),tries);
    last.store(static_cast<uint32_t>(now.told)<<16|now.read);
    Serial.printf("CHARGE_CURRENT,set=%d,wanted=%u,ma=%u\n",now.set(),static_cast<unsigned>(now.told),static_cast<unsigned>(now.read));
}
// Ask for the power chip, which the package's driver must have found before it can be told anything. Its begin() opens
// the bus afresh and reads without holding it, so it is held here: the touch panel and the GPS are on it too. Let go
// again before the chip is told, as telling takes the bus itself and one task cannot take it twice.
static bool look() {
    const Esp32C5::I2cBus::Guard bus(100);
    return bus && WsC5_35::Battery::begin();
}
// False when the flash could not be read. That is not the same as nothing kept: it may hold LARGE.
static bool readKept(uint16_t& mah) {
    mah=0;nvs_handle_t store;
    auto status=nvs_open("lookout",NVS_READONLY,&store);
    if(status==ESP_OK){status=nvs_get_u16(store,lookout::battery::savedName,&mah);nvs_close(store);}
    if(status!=ESP_OK)mah=0;
    return status==ESP_OK || status==ESP_ERR_NVS_NOT_FOUND;
}
static void save() {
    Preferences store;
    const bool ok=store.begin("lookout",false) && store.putUShort(lookout::battery::savedName,lookout::battery::toSaved(size))==sizeof(uint16_t);
    store.end();
    largeKept=size==Size::Large || (largeKept && !ok);
    unsaved=failed=!ok;triedAt=millis();
    Serial.printf("BATTERY_SIZE,saved=%d,large=%d\n",ok,size==Size::Large);
}
// The chip is asked for a few times, as without it nothing can be told; if it stays silent, onBus goes on asking.
static void begin() {
    // A read of the chip that failed has nothing more to come, but its library would wait a second for it, holding the
    // bus the touch panel is on. Nothing else on this bus reads in that way.
    Wire.setTimeout(0);
    uint16_t kept=0;const bool known=readKept(kept);
    size=lookout::battery::fromSaved(kept);largeKept=!known || size==Size::Large;
    wanted.store(lookout::battery::milliamps(size));
    bool there=look();
    for(int i=0;i<3 && !there;++i){delay(100);there=look();}
    tell(there?5:1);
    // The page will say SMALL, and somebody may fit a small battery on the strength of it. So SMALL is what is kept from
    // here on: a LARGE that could not be read must not come back at the next start.
    if(!known){Serial.println("BATTERY_SIZE,unreadable=1");save();}
}
// From whichever task has the bus. Only when there is something to tell. A chip that has not answered yet is asked for
// again first. That one is not there is known at once; one that loses its reads takes three of them, 50 ms each at the
// most, about as long as a read of the GPS holds the bus.
static void onBus(uint32_t now) {
    static uint32_t toldAt=0;
    if(!lookout::battery::due(rate(),wanted.load(),now-toldAt))return;
    tell(WsC5_35::Battery::present() || look()?3:1);toldAt=now;
}
static void step() {
    static uint32_t picks=0;
    const auto& page=theScreen().settings();
    if(page.batteryPicks()!=picks) {
        picks=page.batteryPicks();size=page.batterySize();
        wanted.store(lookout::battery::milliamps(size));    // At once; the flash comes after.
        unsaved=true;failed=false;
    }
    if(unsaved && (!failed || millis()-triedAt>=10000))save();
    theScreen().battery({size,rate(),failed,largeKept});
}
}
