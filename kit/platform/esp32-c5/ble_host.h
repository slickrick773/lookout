#pragma once
#include <Arduino.h>
#include <BLEDevice.h>
#include <host/ble_hs.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>

namespace skateboard::platform::esp32c5 {
// One caller owns host startup. On a timeout the host may still sync later.
// A retry waits for that same host. Never launch a second host task.
inline bool beginBleHost(void (*hook)()=nullptr) {
    static bool started=false;
    if(!started) {
        (void)BLEDevice::getInitialized();  // Retain the framework controller startup on C5.
        if(nimble_port_init()!=ESP_OK)return false;
        ble_svc_gap_init();
        ble_svc_gatt_init();
        if(hook)hook();
        nimble_port_freertos_init([](void*){nimble_port_run();nimble_port_freertos_deinit();});
        started=true;
    }
    const uint32_t from=millis();
    while(!ble_hs_synced()) {
        if(millis()-from>=20000)return false;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return true;
}
}
