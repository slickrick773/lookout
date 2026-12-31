// FIND on a Bluetooth device by a board's one listener (src/ble_follow.h), and the page's three seconds with it. What the
// 4.3" board's loop calls is BleFind, run here against the page itself. Made-up device.
#include "alerts_app.h"
#include "ble_follow.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using lookout::BleFind;using lookout::BleFollow;using A=lookout::AlertsApp;
namespace {
constexpr uint8_t near[6]={0x02,0,0,0,1,1},other[6]={0x02,0,0,0,1,2};
constexpr uint16_t quarter=64,all=256;                         // Of an interval of 256, each 0.625 ms.
skateboard::core::BleHeard report(const uint8_t address[6],int8_t signal) {skateboard::core::BleHeard one;std::memcpy(one.address,address,6);one.signal=signal;return one;}
struct Heard {unsigned readings=0,lostMs=0;};
// Two minutes with a device on the table that says something every `everyMs` and up to 10 ms more, as Bluetooth has it, on
// a board that listens for the first part of each interval: what the board's own use of the follower asks for, or a
// quarter whatever it asks. How long the page called it lost.
Heard listen(uint32_t everyMs,bool asked) {
    skateboard::Input input;A app(input,{800,480});BleFind find;
    app.live(nullptr,0);app.huntClock(1000);app.huntDevice("MADE UP",near,-60,1000);
    find.step(1000,app);find.heard(report(near,-60),1000,app);     // Heard as the page opens, either way.
    uint32_t chance=1,next=1000+everyMs;Heard got;
    for(uint32_t now=1001;now<121000;++now) {
        const bool wanted=find.step(now,app);assert(wanted);
        const uint16_t window=asked?find.window(quarter):quarter;
        if(now==next) {
            chance=chance*1103515245u+12345u;next+=everyMs+(chance>>16)%11;
            if(now*8/5%all<window)find.heard(report(near,-60),now,app);
        }
        got.lostMs+=app.huntLevel()<0;
    }
    got.readings=find.readings();
    return got;
}
// The same page opened from an alert, with a node that hands the device over loud every two seconds beside it: what the meter shows
// after a minute, the board itself hearing it once a second or never.
void besideNode(bool own) {
    skateboard::Input input;A app(input,{800,480});BleFind find;
    A::LiveAlert a{};a.key=7;std::snprintf(a.name,sizeof a.name,"MADE UP");std::snprintf(a.why,sizeof a.why,"TRACKER");a.kind="BLE";a.evidence=2;a.ble=true;
    std::memcpy(a.address,near,6);a.signal=-45;a.heardAtMs=1000;
    app.huntClock(1000);app.live(&a,1);assert(!find.step(1000,app));app.hunt(0);
    for(uint32_t now=1001;now<61000;++now) {
        assert(find.step(now,app) && find.window(quarter)==all);
        if(now%2000==0){a.heardAtMs=now;app.live(&a,1);}
        if(now%700==0)find.heard(report(other,-30),now,app);                               // Somebody else's, nearer: never taken for it.
        if(own && now%1000==400)find.heard(report(near,-85),now,app);
        if(now>5000)assert(app.huntLevel()==(own?20:-1) && app.huntLost()==!own);
    }
    assert(find.readings()==(own?60u:0u) && !std::strcmp(app.finderModel().subject,"TRACKER"));
    app.open(A::Alerts);assert(!find.step(61000,app) && find.window(quarter)==quarter);     // The page left: its usual share again.
}
}
int main() {
    {   // Only the one address, only a real reading, smoothed as the handheld's scan smooths it.
        BleFollow f;assert(!f.following() && !f.heard(near,-60) && f.window(quarter,all)==quarter);
        f.target(near);assert(f.following() && f.window(quarter,all)==all);
        assert(!f.heard(other,-40) && !f.heard(near,skateboard::core::unavailableBleSignal) && !f.readings());
        assert(f.heard(near,-60) && f.dbm()==-60);
        assert(f.heard(near,-80) && f.dbm()==-65 && f.heard(near,-80) && f.dbm()==-68 && f.readings()==3);
        f.target(near);assert(f.readings()==3);                // The same one at every turn of the loop: it goes on.
        f.target(other);assert(!f.readings() && !f.heard(near,-60) && f.heard(other,-50) && f.dbm()==-50);     // Another: nothing of the last is in it.
        f.target(nullptr);assert(!f.following() && !f.heard(other,-50) && f.window(quarter,all)==quarter);
        f.target(other);assert(f.heard(other,-90) && f.dbm()==-90);    // The page opened again: anew.
    }
    {   // The board's use of it, with the page: nothing from the list, a reading keeps it, the meter moves with it, three seconds without one and it is lost, the next brings it back.
        static_assert(BleFind::interval==all);
        skateboard::Input input;A app(input,{800,480});BleFind find;
        app.live(nullptr,0);assert(!find.step(1000,app) && find.window(quarter)==quarter);
        app.huntClock(1000);app.huntDevice("MADE UP",near,-80,1000);
        const auto say=[&](uint32_t now,int8_t dbm) {assert(find.step(now,app));find.heard(report(near,dbm),now,app);};
        assert(app.huntLevel()<0 && find.step(1100,app) && find.window(quarter)==all);
        say(3900,-60);assert(app.huntLevel()==70);find.step(6899,app);assert(app.huntLevel()==70);
        find.step(6900,app);assert(app.huntLevel()<0 && app.huntLost());
        say(9000,-60);assert(app.huntLevel()==70 && !app.huntLost());
        say(9100,-80);assert(app.huntLevel()==60);               // -65, smoothed.
        // A Wi-Fi target is another radio's: this one is not kept listening for it.
        app.findWifi("MADE UP",near,6,-60,9100);assert(!find.step(9200,app) && find.window(quarter)==quarter && app.huntLevel()==70);
        find.heard(report(near,-90),9200,app);assert(app.huntLevel()==70);
    }
    besideNode(false);besideNode(true);
    // Something near, every one and every two seconds. By a quarter of the time the page calls it lost for much of it; by all of it, never.
    for(const uint32_t every:{1000u,2000u}) {
        const Heard part=listen(every,false),whole=listen(every,true);
        std::printf("ble follow: one in %u ms: a quarter of the time %u readings, lost %u ms of 120000; all of it %u readings, lost %u ms\n",
                    unsigned(every),part.readings,part.lostMs,whole.readings,whole.lostMs);
        assert(part.lostMs>12000 && !whole.lostMs && whole.readings>=119000/(every+10));
    }
    std::puts("ble follow: pass");
}
