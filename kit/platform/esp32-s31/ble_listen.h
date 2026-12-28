#pragma once
// Platform, ESP32-S31 under ESP-IDF: Bluetooth advertisers heard by a board that listens all the time
// beside its Wi-Fi, each report read as it comes (core/ble_report.h) and left in a line for the board's own
// loop to take. No pass is kept here: the taker joins an advertisement to its scan response (mergeBle).
//
// One Bluetooth controller, so one listener: the class is all static. The line is in external memory where
// there is any. Active asks each advertiser for its scan response, where most names are; nothing is
// connected to. Passive is receive only. It starts the one Bluetooth host there is: a bridge to a phone
// (ble_bridge.h) hands its service over through beforeHost(), and advertises beside the listening.
//
// The report is read in the Bluetooth host's task; next() is for one other task.
#include "skateboard/core/ble_report.h"
#include <algorithm>
#include <atomic>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
namespace skateboard::platform::esp32s31 {
class BleListen {
public:
    struct Counts {
        bool host=false,ready=false,listening=false,active=false;
        uint32_t reports=0,over=0,refused=0;               // Reports read; reports the line had no room for; starts the host would not take.
    };
    // The host brought up and a line of `room` reports made. `window` and `interval` in units of 0.625 ms:
    // how long of each interval the radio listens for Bluetooth, the rest left to Wi-Fi. Once.
    static bool begin(bool active,std::size_t room=256,uint16_t interval=0x0100,uint16_t window=0x0100) {
        State& s=state();
        if(s.asked)return s.host;
        s.asked=true;s.wantActive.store(active);s.interval=interval;s.wantWindow.store(window);
        void* storage=heap_caps_malloc(room*sizeof(core::BleHeard),MALLOC_CAP_SPIRAM);
        if(!storage)storage=heap_caps_malloc(room*sizeof(core::BleHeard),MALLOC_CAP_DEFAULT);
        if(!storage)return false;
        s.line=xQueueCreateStatic(room,sizeof(core::BleHeard),static_cast<uint8_t*>(storage),&s.lineRoom);
        if(!s.line || nimble_port_init()!=ESP_OK)return false;
        ble_hs_cfg.sync_cb=synced;
        if(s.hostHook)s.hostHook();
        nimble_port_freertos_init(host);
        return s.host=true;
    }
    // Before begin(): called once the host is made and before it runs, for whoever shares the one host there
    // is and has a service to make known to it (ble_bridge.h).
    static void beforeHost(void(*hook)()) {state().hostHook=hook;}
    static void active(bool yes) {state().wantActive.store(yes);}
    // How long of each interval to listen from now on; none stops the listening and leaves the radio to Wi-Fi.
    static void window(uint16_t units) {state().wantWindow.store(units);}
    // Once a turn of the board's loop: start listening once the host is ready, and again when told to listen
    // another way or for another share of the time.
    static void step() {
        State& s=state();
        if(!s.host || !s.ready.load())return;
        const bool want=s.wantActive.load();const uint16_t window=std::min(s.wantWindow.load(),s.interval);
        if(s.listening && (want!=s.isActive || window!=s.window)){ble_gap_disc_cancel();s.listening=false;}
        if(s.listening || !window)return;
        struct ble_gap_disc_params how{};
        how.passive=want?0:1;how.itvl=s.interval;how.window=window;how.filter_duplicates=0;
        uint8_t own=0;
        if(ble_hs_id_infer_auto(0,&own) || ble_gap_disc(own,BLE_HS_FOREVER,&how,report,nullptr)){s.refused.fetch_add(1,std::memory_order_relaxed);return;}
        s.listening=true;s.isActive=want;s.window=window;
    }
    // The next report waiting, oldest first. False when there is none.
    static bool next(core::BleHeard& out) {State& s=state();return s.line && xQueueReceive(s.line,&out,0)==pdTRUE;}
    static Counts counts() {
        State& s=state();
        Counts c;c.host=s.host;c.ready=s.ready.load();c.listening=s.listening;c.active=s.isActive;
        c.reports=s.reports.load(std::memory_order_relaxed);c.over=s.over.load(std::memory_order_relaxed);c.refused=s.refused.load(std::memory_order_relaxed);
        return c;
    }
private:
    struct State {
        bool asked=false,host=false,listening=false,isActive=false;
        uint16_t interval=0x0100,window=0x0100;
        std::atomic<bool> ready{false},wantActive{false};std::atomic<uint16_t> wantWindow{0x0100};
        std::atomic<uint32_t> reports{0},over{0},refused{0};
        QueueHandle_t line=nullptr;StaticQueue_t lineRoom{};
        void(*hostHook)()=nullptr;
    };
    static State& state() {static State s;return s;}
    static void synced() {ble_hs_util_ensure_addr(0);state().ready.store(true);}
    static void host(void*) {nimble_port_run();nimble_port_freertos_deinit();}
    static int report(struct ble_gap_event* event,void*) {
        if(event->type!=BLE_GAP_EVENT_DISC)return 0;
        State& s=state();
        const auto& d=event->disc;
        uint8_t address[6];
        for(int i=0;i<6;++i)address[i]=d.addr.val[5-i];          // The host has it last byte first; the maker's bytes go first here.
        // An advertisement that takes connections says so by its kind; a scan response says nothing either way.
        const bool connectable=d.event_type==BLE_HCI_ADV_RPT_EVTYPE_ADV_IND || d.event_type==BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
        const core::BleHeard heard=core::bleFromReport(address,d.addr.type==BLE_ADDR_RANDOM || d.addr.type==BLE_ADDR_RANDOM_ID,d.rssi,connectable,d.data,d.length_data);
        s.reports.fetch_add(1,std::memory_order_relaxed);
        if(xQueueSend(s.line,&heard,0)!=pdTRUE)s.over.fetch_add(1,std::memory_order_relaxed);
        return 0;
    }
};
} // namespace skateboard::platform::esp32s31
