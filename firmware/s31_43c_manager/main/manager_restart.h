#pragma once
// Restarting the 4.3" board so that its glass comes back. A plain restart (esp_restart, a crash, a watchdog of
// the main part) left the glass lit with no picture, three times of three (2026-12-27); a reset of the whole
// chip by the low-power watchdog brought the picture back. So the board restarts the whole chip when it means
// to restart, and at its start turns any plain restart it finds itself after into a whole one.
#include <cstdint>
#include <cstdio>
#include <esp_system.h>
#include <esp_rom_sys.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <hal/wdt_hal.h>
#include <soc/rtc.h>
#include <soc/reset_reasons.h>
namespace restart {
// Never returns. Falls back to the plain restart if the watchdog has not fired in two seconds.
[[noreturn]] inline void whole() {
    wdt_hal_context_t dog=RWDT_HAL_CONTEXT_DEFAULT();
    wdt_hal_init(&dog,WDT_RWDT,0,false);
    const uint32_t ticks=static_cast<uint32_t>(200ull*rtc_clk_slow_freq_get_hz()/1000ull);
    wdt_hal_write_protect_disable(&dog);
    wdt_hal_config_stage(&dog,WDT_STAGE0,ticks,WDT_STAGE_ACTION_RESET_RTC);
    wdt_hal_enable(&dog);
    wdt_hal_write_protect_enable(&dog);
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
    for(;;){}
}
// True for the restarts that reset less than the whole chip. The whole-chip one is not among them, so the
// board cannot go round on this.
inline bool plain(soc_reset_reason_t why) {
    switch(why) {
        case RESET_REASON_CORE_SW: case RESET_REASON_CPU_SW: case RESET_REASON_CORE_DEEP_SLEEP:
        case RESET_REASON_CORE_MWDT0: case RESET_REASON_CORE_MWDT1: case RESET_REASON_CORE_RWDT:
        case RESET_REASON_CPU_MWDT: case RESET_REASON_CPU_RWDT: case RESET_REASON_CPU_LOCKUP:
            return true;
        default: return false;
    }
}
// Called first thing: after a plain restart, say so and restart the whole chip.
inline void atStart() {
    const soc_reset_reason_t why=esp_rom_get_reset_reason(0);
    std::printf("S31RESTART,reason=%d,plain=%d\n",static_cast<int>(why),plain(why));
    if(!plain(why))return;
    std::fflush(stdout);vTaskDelay(pdMS_TO_TICKS(50));
    whole();
}
}
