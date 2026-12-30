// CHARGE MODE on the board. Included by main.cpp after loop(); the page is src/charge_app.h.
//
// Holding BOOT for three seconds asks for it. A drive is ended first, as STOP ends it, and the
// board waits for its files to close. It waits too for BOOT to be let go: BOOT is a strapping
// pin, and a restart with it held starts the chip's download mode instead of Lookout. Then it
// restarts with a mark in memory a restart keeps, as SEND does.
//
// A board that starts with the mark clears it before anything else (a crash cannot loop) and
// starts nothing of Lookout: no scan, no Bluetooth, no node link, no GPS task, no card writer,
// no sound. It lights the screen with the charge page for fifteen seconds and then turns the
// backlight off, at 80 MHz. A tap on the dark screen shows the page again; on the lit page,
// BACK TO LOOKOUT, or a press of BOOT anywhere, restarts into Lookout.
//
// Serial: the battery figure and the charge state once a minute, and how long it lasted. Measured
// current, charge time and whether 80 MHz saves anything here: not measured.
#include "charge_app.h"
#include "settings_storage.h"

namespace charge {
static constexpr uint32_t markSet=0x43485247,holdMs=3000,litMs=15000,readEveryMs=2000;
static RTC_NOINIT_ATTR uint32_t bootMark;
static bool takeFlag() {const bool wanted=bootMark==markSet;bootMark=0;return wanted;}
static bool bootDown() {return digitalRead(WsC5_35::BOOT_BUTTON)==LOW;}

// ---- In Lookout: BOOT held for three seconds ----
static void watchBoot() {
    static uint32_t heldAt=0;static bool leaving=false;
    const bool down=bootDown();
    const uint32_t now=millis();
    if(!leaving) {
        if(!down){heldAt=0;return;}
        if(!heldAt){heldAt=now|1;return;}
        if(now-heldAt<holdMs)return;
        leaving=true;
        const bool wasRecording=theScreen().recording();
        if(wasRecording)theScreen().stopDrive();
        theScreen().tell("CHARGE MODE","LET GO OF BOOT");
        Serial.printf("CHARGE,asked=1,recording=%d\n",wasRecording);
        return;
    }
    // Restart only with BOOT up and every recording file closed.
    if(down || theScreen().recording() || matchlog::recording.load() || matchlog::recClosing.load() || matchlog::trackClosing.load())return;
    selfupdate::leaving();
    bootMark=markSet;
    Serial.println("CHARGE,restart=1");
    delay(300);
    ESP.restart();
}

// ---- After the restart: the charge page alone ----
static lookout::ChargeApp* app=nullptr;
static skateboard::Runtime* runtime=nullptr;
static uint8_t brightness=80;
static uint32_t began=0,litUntil=0,readAt=0,toldAt=0,asked=0;
static bool lit=false,revealed=false,bootWasDown=false;

static void restart(const char* why) {
    Serial.printf("CHARGE,leave=%s,minutes=%lu\n",why,static_cast<unsigned long>((millis()-began)/60000));
    board.brightness(0);
    delay(300);
    ESP.restart();
}
static void read() {
    WsC5_35::Battery::refresh();
    const bool cell=WsC5_35::Battery::batteryConnected();
    const int percent=cell?WsC5_35::Battery::percent():-1;
    cellcharge::onBus(millis());                               // No GPS task here: a rate the chip has not taken is told again from this loop.
    app->rate(cellcharge::rate());
    app->status(static_cast<int8_t>(percent<0?-1:percent>100?100:percent),WsC5_35::Battery::charging(),WsC5_35::Battery::vbusPresent(),(millis()-began)/60000);
}
static bool begin() {
    began=millis();
    // The owner's theme, brightness and way up, from the settings Lookout keeps.
    lookout::SettingsApp::Values values;
    {
        using namespace lookout::settings_storage;
        Preferences store;Saved saved{};
        const bool opened=store.begin("lookout",true);
        const size_t got=opened?store.getBytes("settings",&saved,sizeof saved):0;
        if(opened)store.end();
        if(!decode(&saved,got,values))values={};
    }
    brightness=values.brightness?values.brightness:80;
    const int way=values.portrait?0:1;
    board.rotate(way);
    display.begin(way,board.inverted);
    const size_t pixels=480*LOOKOUT_STRIP_ROWS;
    stripAt=static_cast<uint16_t*>(heap_caps_malloc(pixels*sizeof(uint16_t),MALLOC_CAP_INTERNAL));
    void* room=heap_caps_aligned_alloc(8,sizeof(lookout::ChargeApp),MALLOC_CAP_SPIRAM);
    alignas(skateboard::Runtime) static uint8_t runtimeRoom[sizeof(skateboard::Runtime)];
    if(!stripAt || !room){Serial.println("CHARGE,no_memory=1");return false;}
    app=new(room) lookout::ChargeApp(input,board.screen());
    app->palette(*lookout::themeChoices[values.theme%lookout::themeChoices.size()].theme);
    read();
    runtime=new(runtimeRoom) skateboard::Runtime(*app,board.screen(),stripAt,pixels,LOOKOUT_STRIP_ROWS);
    runtime->start();
    setCpuFrequencyMhz(80);
    lit=true;litUntil=millis()+litMs;bootWasDown=bootDown();asked=app->wantsLookout();
    Serial.printf("CHARGE,start=1,percent=%d,charging=%d,usb=%d,cpu_mhz=%lu\n",WsC5_35::Battery::percent(),WsC5_35::Battery::charging(),
                  WsC5_35::Battery::vbusPresent(),static_cast<unsigned long>(getCpuFrequencyMhz()));
    return true;
}
static void step() {
    if(!runtime){delay(100);return;}
    const uint32_t now=millis();
    if(now-readAt>=readEveryMs){readAt=now;read();}
    if(!toldAt || now-toldAt>=60000) {
        toldAt=now|1;
        Serial.printf("CHARGE,percent=%d,charging=%d,usb=%d,minutes=%lu\n",WsC5_35::Battery::percent(),WsC5_35::Battery::charging(),
                      WsC5_35::Battery::vbusPresent(),static_cast<unsigned long>((now-began)/60000));
    }
    // BOOT, pressed and let go: back to Lookout. Only on letting go (see the top of this file).
    const bool down=bootDown();
    if(bootWasDown && !down)restart("boot");
    bootWasDown=down;
    // A touch on the dark screen only lights it; on the lit page it reaches the page.
    skateboard::PointerEvent event{};
    if(readPointer(event)) {
        if(lit){runtime->pointer(event);litUntil=now+litMs;}
        else if(event.phase==skateboard::PointerPhase::Down){lit=true;litUntil=now+litMs;if(revealed)board.brightness(brightness);}
    }
    if(app->wantsLookout()!=asked)restart("button");
    if(runtime->step(now,display).reveal){revealed=true;if(lit)board.brightness(brightness);}
    if(lit && static_cast<int32_t>(now-litUntil)>=0){lit=false;board.brightness(0);}
    delay(lit?10:50);
}
}
