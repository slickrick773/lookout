#pragma once
// CHARGE MODE on the 4.3" board, as the handheld has it (firmware/ws_c5_35/src/charge_mode.h): BOOT held for three
// seconds restarts the board into the charge page alone (src/charge_app.h). No radio is started, no node is
// served, the card is not touched. The page is lit for fifteen seconds, then the light goes out; a tap lights it
// again. BACK TO LOOKOUT, or a press of BOOT, restarts into Lookout.
//
// WHERE IT DIFFERS FROM THE HANDHELD. A recording is not ended for it: the hold is refused and the page says why,
// as it is while nodes or this board are being updated or a drive is sent. The mark for the next start is one
// byte in the saved settings' part of the flash, since this board restarts its whole chip (manager_restart.h) and
// memory is not kept through that. It is taken away before anything else is done: a crash here starts Lookout.
//
// Included by manager.cpp. Serial: S31CHARGE lines. Not measured: whether a cell charges faster this way.
#include <new>
#include "charge_app.h"
#include "charge_hold.h"
namespace chargerun {
static constexpr gpio_num_t bootPin=GPIO_NUM_61;
static constexpr char space[]="lookout_charge",name[]="next";
static void button() {
    static bool made=false;if(made)return;
    gpio_config_t pin{};pin.pin_bit_mask=1ull<<bootPin;pin.mode=GPIO_MODE_INPUT;pin.pull_up_en=GPIO_PULLUP_ENABLE;
    made=gpio_config(&pin)==ESP_OK;
}
static bool down() {return gpio_get_level(bootPin)==0;}
static bool mark(uint8_t value) {
    nvs_handle_t held=0;
    if(nvs_open(space,NVS_READWRITE,&held)!=ESP_OK)return false;
    const bool ok=nvs_set_u8(held,name,value)==ESP_OK && nvs_commit(held)==ESP_OK;
    nvs_close(held);
    return ok;
}
// First thing at a start: whether it was asked for, once. A mark that cannot be taken away is not obeyed.
static bool take() {
    if(nvs_flash_init()!=ESP_OK)return false;              // The settings' own load deals with a store like that.
    nvs_handle_t held=0;uint8_t asked=0;
    if(nvs_open(space,NVS_READONLY,&held)!=ESP_OK)return false;
    const bool read=nvs_get_u8(held,name,&asked)==ESP_OK;
    nvs_close(held);
    return read && asked==1 && mark(0);
}
// In Lookout, each turn of the loop. `busy`: something a restart would cut.
static void watch(uint32_t now,bool busy) {
    static lookout::charge::Hold hold;
    button();
    using Say=lookout::charge::Hold::Say;
    switch(hold.step(down(),now,busy)) {
        case Say::Nothing: return;
        case Say::Refused: std::printf("S31CHARGE,refused=busy\n");pages::app->tell("CHARGE MODE","NOT NOW: STILL WORKING");return;
        case Say::LetGo: std::printf("S31CHARGE,asked=1\n");pages::app->tell("CHARGE MODE","LET GO OF BOOT");return;
        case Say::Restart: break;
    }
    if(!mark(1)){std::printf("S31CHARGE,refused=store\n");pages::app->tell("CHARGE MODE","COULD NOT START");return;}
    std::printf("S31CHARGE,restart=1\n");std::fflush(stdout);
    board.brightness(0);vTaskDelay(pdMS_TO_TICKS(300));
    restart::whole();
}
// ---- After the restart: the charge page alone. Never returns. ----
[[noreturn]] static void leave(const char* why,uint32_t began) {
    std::printf("S31CHARGE,leave=%s,minutes=%lu\n",why,(unsigned long)((millis()-began)/60000));std::fflush(stdout);
    board.brightness(0);vTaskDelay(pdMS_TO_TICKS(300));
    restart::whole();
}
[[noreturn]] static void run() {
    constexpr uint32_t litMs=15000,readEveryMs=2000;
    const uint32_t began=millis();
    button();
    lookout::settings_storage::Saved saved{};lookout::settings_storage::Values set{};
    if(!pages::keepRead(saved) || !lookout::settings_storage::decode(&saved,pages::keepBytes,set))set={};
    display.attach(board.panel(),board.screen());
    auto* page=pages::make<lookout::ChargeApp>(input,Board::initialScreen);
    if(!page)leave("no_memory",began);
    page->palette(*lookout::themeChoices[set.theme%lookout::themeChoices.size()].theme);
    auto* host=pages::make<skateboard::Runtime>(*page,Board::initialScreen,strip,800*stripRows,stripRows);
    if(!host)leave("no_memory",began);
    const auto tell=[&] {page->status(gauge::percent(),gauge::charging(),lookout::charge::cableIn(gauge::now.milliamps),(millis()-began)/60000);};
    gauge::step(began);tell();
    host->start();
    const uint8_t level=set.brightness?set.brightness:80;
    bool lit=true,revealed=false,wasDown=down();
    uint32_t litUntil=began+litMs,readAt=began,toldAt=began;
    const uint32_t asked=page->wantsLookout();
    std::printf("S31CHARGE,start=1,heap=%u\n",static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));gauge::line();
    for(;;) {
        const uint32_t now=millis();
        if(gauge::setting())gauge::step(now);                  // The cell's size being set: a step at a pass.
        if(now-readAt>=readEveryMs){readAt=now;gauge::step(now);tell();}
        if(now-toldAt>=10000){toldAt=now;std::printf("S31CHARGE,on=1,lit=%d,minutes=%lu\n",lit,(unsigned long)((now-began)/60000));gauge::line();}
        const bool isDown=down();
        if(wasDown && !isDown)leave("boot",began);             // On letting go: held through a restart it is the download mode.
        wasDown=isDown;
        skateboard::PointerEvent event{};
        static bool waking=false;                              // The touch that lights a dark screen does nothing else, to its end.
        if(board.touchEvent(now,input.generation(),event)) {
            using P=skateboard::PointerPhase;
            if(event.phase==P::Down && !lit){lit=true;waking=true;if(revealed)board.brightness(level);board.show();}
            litUntil=now+litMs;
            if(!waking)host->pointer(event);
            if(event.phase!=P::Down && event.phase!=P::Move)waking=false;
        }
        if(page->wantsLookout()!=asked)leave("button",began);
        if(host->step(now,display).reveal){revealed=true;board.brightness(level);board.show();}
        if(lit && revealed && static_cast<int32_t>(now-litUntil)>=0){lit=false;board.brightness(0);}
        vTaskDelay(pdMS_TO_TICKS(lit?5:40));
    }
}
}
