#pragma once
// A network's name and password stay in memory, never in the flash.
//
// The Arduino core starts the Wi-Fi driver keeping what it is told in the flash (its `_persistent`
// begins true, and the driver's own default is the flash). WiFi.persistent(false) after the first
// WiFi.mode() changes nothing: the choice was made when the driver started. A network joined after
// that had its name and password written to the saved settings, where they stayed if the join was
// cut short, and from where an installer's backup of the first 64 KB would carry them off the board.
//
// Call once, after the first WiFi.mode() of a start. It clears what an earlier build left there,
// then tells the driver to keep everything in memory. False if the driver would not: join nothing.
// True does not say the flash is clean: wifiClearingOwed() does, and the start-up line.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>

namespace skateboard::platform::esp32c5 {
struct WifiRam {
    bool inMemory=false,foundLeft=false,clearedLeft=false;
    bool inspected=false;       // The flash's copy could be looked at.
    bool owed=false;            // Something may still be in the flash: the clearing is tried again before every join.
};
inline WifiRam& wifiRamState() {static WifiRam state;return state;}
inline bool wifiKeepInMemory() {
    WifiRam& s=wifiRamState();
    wifi_config_t kept{};
    s.inspected=esp_wifi_get_config(WIFI_IF_STA,&kept)==ESP_OK;
    s.foundLeft=s.inspected && (kept.sta.ssid[0] || kept.sta.password[0]);
    // What could not be looked at is cleared as if something were there: not being able to ask is not "nothing
    // there". A clearing that fails is owed, and said.
    if(s.foundLeft || !s.inspected) {
        wifi_config_t blank{};
        s.clearedLeft=esp_wifi_set_config(WIFI_IF_STA,&blank)==ESP_OK;      // Still the flash's turn: this is what wipes it there.
        s.owed=!s.clearedLeft;
    }
    memset(&kept,0,sizeof kept);
    s.inMemory=esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK;
    WiFi.persistent(false);
    Serial.printf("WIFI,in_memory=%d,left_in_flash=%d,cleared=%d,looked=%d,clearing_owed=%d\n",s.inMemory,s.foundLeft,s.clearedLeft,s.inspected,s.owed);
    return s.inMemory;
}
// Asked again just before a join: true only if the driver has been told, and takes being told again.
// A clearing still owed is tried first, with the flash as the driver's store for just that write.
inline bool wifiInMemory() {
    WifiRam& s=wifiRamState();
    if(s.owed) {
        if(esp_wifi_set_storage(WIFI_STORAGE_FLASH)==ESP_OK) {
            wifi_config_t blank{};
            if(esp_wifi_set_config(WIFI_IF_STA,&blank)==ESP_OK){s.owed=false;s.clearedLeft=true;}
        }
        Serial.printf("WIFI,clearing_tried_again,owed=%d\n",s.owed);
    }
    return s.inMemory && esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK;
}
// Whether the flash may still hold a network's name and password from an earlier build.
inline bool wifiClearingOwed() {return wifiRamState().owed;}
}
