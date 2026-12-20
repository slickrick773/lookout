// Bench only (env node_ble_bench): a XIAO that does nothing but listen for Bluetooth, with
// Wi-Fi off, through the same platform scan the handheld uses and set the same way (active,
// passes of three seconds, the whole interval). One HEAR line a pass (src/ble_hearing.h), to
// set beside a handheld's on the same desk. Counts only. Not a radio node: it joins no handheld.
#ifdef LOOKOUT_NODE_BLE_BENCH
#include <Arduino.h>
#include <WiFi.h>
#include <BLEDevice.h>
#include <esp_heap_caps.h>
#include <new>
#include "skateboard/core/device_kinds.h"
#include "esp32-c5/ble_scan.h"
#include "ble_hearing.h"
#ifndef LOOKOUT_BUILD
#define LOOKOUT_BUILD "DEV"
#endif
namespace c5=skateboard::platform::esp32c5;namespace core=skateboard::core;
static lookout::BleHearing hearing;
static void before(void*,core::DeviceTracker::Sighting* heard,size_t kept,uint32_t) {
    hearing.startPass();
    for(size_t i=0;i<kept;++i)hearing.note(heard[i].address,heard[i].signal);
}
static void after(void*,const c5::BlePassReport& r) {
    static char line[420];
    if(r.quarantined){Serial.printf("HEAR,board=node,pass=%lu,quarantined=1\n",static_cast<unsigned long>(r.pass));return;}
    hearing.line(line,sizeof line,"node",r.pass,r.kept,r.random,r.named,r.over,r.reportsAdmitted);
    Serial.printf("%s,published=%d,build=%s,internal_free=%u\n",line,r.published,LOOKOUT_BUILD,
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}
void setup() {
    Serial.begin(115200);Serial.setTxTimeoutMs(0);delay(300);
    WiFi.mode(WIFI_OFF);
    void* room=heap_caps_aligned_alloc(8,sizeof(core::DeviceTracker),MALLOC_CAP_SPIRAM);
    auto* seen=static_cast<uint64_t*>(heap_caps_calloc(lookout::BleHearing::room,sizeof(uint64_t),MALLOC_CAP_SPIRAM));
    bool up=false;
    if(room && seen) {
        hearing.begin(seen);
        c5::BleScanConfig config;
        config.active=true;config.seconds=3;config.window=256;
        c5::BleScan::begin(*new(room) core::DeviceTracker,config,before,after);
        up=c5::BleScan::start();
    }
    Serial.printf("HEAR,start,board=node,build=%s,up=%d,active=1,seconds=3,window=256,wifi=0\n",LOOKOUT_BUILD,up);
}
void loop() {delay(1000);}
#endif
