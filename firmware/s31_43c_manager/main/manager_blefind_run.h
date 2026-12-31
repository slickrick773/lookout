// FIND on a Bluetooth device on the 4.3" board, by the board's own Bluetooth (src/ble_follow.h, whose BleFind is all that is
// done here and is run at the desk): each advertisement of the device is a reading for the page's meter and beep as the loop
// takes it from the listener, as on the handheld. Included by manager.cpp before its own listening (ownble), which makes the calls.
//
// Only this board's own radio: a device that only a node hears is shown as not heard. While the page has a device the
// board listens all the time in place of a quarter of it. That costs some of the nodes' reports, and a handheld's place is
// heard less often: so it is only for as long as the page is open. While nodes fetch an image or a drive is being sent the
// board does not listen at all, and the page says NOT HEARD, which is so.
// The cable gets counts only.
#pragma once
#include "ble_follow.h"
#include "lookout_app.h"

namespace blefind {
static lookout::BleFind find;
// In the loop's task, every turn, before the reports waiting are taken.
static void step(uint32_t now,lookout::LookoutApp& app) {
    if(!find.step(now,app))return;
    static uint32_t told=0;
    if(now-told>=5000){told=now;std::printf("S31FIND,bluetooth=1,readings=%lu,lost=%d\n",(unsigned long)find.readings(),app.huntLevel()<0);}
}
static void heard(const skateboard::core::BleHeard& one,uint32_t now,lookout::LookoutApp& app) {find.heard(one,now,app);}
static uint16_t window(uint16_t usual) {return find.window(usual);}
}
