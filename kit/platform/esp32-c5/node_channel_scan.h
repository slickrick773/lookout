#pragma once
#include <esp_wifi.h>
#include <cstdint>

namespace skateboard::platform::esp32c5 {
// A zero-AP result is a successful visit. A driver failure provides no channel
// coverage evidence, and any partial AP list is released before continuing.
inline bool scanNodeChannel(uint8_t channel, bool active, uint16_t dwellMs,
                            wifi_ap_record_t* records, uint16_t capacity,
                            uint16_t& count, uint32_t& truncated) {
    wifi_scan_config_t config{};
    config.channel=channel;config.show_hidden=true;
    config.scan_type=active?WIFI_SCAN_TYPE_ACTIVE:WIFI_SCAN_TYPE_PASSIVE;
    config.scan_time.active.min=dwellMs/2;config.scan_time.active.max=dwellMs;config.scan_time.passive=dwellMs;
    count=0;
    if(esp_wifi_scan_start(&config,true)!=ESP_OK)return false;
    uint16_t available=0,got=capacity;
    if(esp_wifi_scan_get_ap_num(&available)!=ESP_OK || esp_wifi_scan_get_ap_records(&got,records)!=ESP_OK) {
        esp_wifi_clear_ap_list();
        return false;
    }
    count=got;
    if(available>got)truncated+=available-got;
    return true;
}
}
