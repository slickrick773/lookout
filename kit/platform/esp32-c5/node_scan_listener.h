#pragma once
#include "wifi_remote_id.h"
#include "skateboard/core/admission.h"
#include "skateboard/core/channel_activity.h"
#include "skateboard/core/heard_devices.h"
#include <Arduino.h>
#include <atomic>
#include <esp_wifi.h>

namespace skateboard::platform::esp32c5 {
// One receiver per node radio. Its driver callback never touches the network
// report table. The node loop drains each scan slice before updating the table.
//
// It also counts, for each channel, every management and data frame the radio hands over
// (core/channel_activity.h). A data frame is counted and nothing of it is read. The loop says
// how long it listened on each channel, and takes the tally after a drain.
//
// And it keeps the Wi-Fi devices heard in the slice (core/heard_devices.h): from a data frame's
// header, which device is on which network; from a probe request, who asked for what.
//
// And a product may ask for every frame itself (every()): a node that sits on one channel to follow one
// address, say. Those are handed over whether or not a slice is open, since such a node runs no scan.
class NodeScanListener {
public:
    // Every management and data frame the radio hands over, from its first byte and without its check sum,
    // with its strength and the channel it was heard on. Called in the radio's task: it must be quick and
    // must not wait. Null, as at first: nobody is told. What it is given is the product's to keep or let go;
    // nothing here reads it.
    using Every = void (*)(const uint8_t* frame, size_t length, int8_t signal, uint8_t channel);
    static void every(Every take) { every_.store(take, std::memory_order_relaxed); }
    // `dataToo` false: management frames only, so no clients and no count of data frames.
    static bool begin(bool dataToo = true) {
        const wifi_promiscuous_filter_t management{dataToo ? WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA : WIFI_PROMIS_FILTER_MASK_MGMT};
        return esp_wifi_set_promiscuous_filter(&management) == ESP_OK &&
               esp_wifi_set_promiscuous_rx_cb(receive) == ESP_OK &&
               esp_wifi_set_promiscuous(true) == ESP_OK;
    }
    static bool open() {
        if (gate_.state() == core::Admission::State::Quarantined) {
            if (!gate_.recover()) return false;
            heard_.clear(); // Discard the incomplete slice after the writer leaves.
            core::ChannelCount gone[1]; tally_.take(gone, 0); devices_.clear();
        }
        return gate_.open();
    }
    template<class Take>
    static bool drain(Take take, uint32_t& over) {
        if (gate_.drain(20, [] { vTaskDelay(1); }) != core::Admission::Drained::Quiet) return false;
        over += heard_.over;
        for (size_t i = 0; i < heard_.count; ++i) take(heard_.rows[i]);
        heard_.clear();
        return true;
    }
    // From the loop: how long it has just listened on a channel.
    static void listened(uint8_t channel, uint32_t ms) { tally_.listened(channel, ms); }
    // After a drain that returned true, and before the next open(): the channels listened on
    // since the last take, lowest first.
    static size_t takeActivity(core::ChannelCount* out, size_t room) { return tally_.take(out, room); }
    // After a drain that returned true, and before the next open(): each device heard in the
    // slice, and how many found no room.
    template<class Take>
    static void takeDevices(Take take, uint32_t& over) {
        over += devices_.over;
        for (size_t i = 0; i < devices_.count; ++i) take(devices_.rows[i]);
        devices_.clear();
    }
private:
    static inline std::atomic<Every> every_{nullptr};
    static inline core::HeardDevices<32> devices_{};
    static inline core::ChannelTally tally_{};
    static inline core::Admission gate_{};
    static inline remoteid::Observations heard_{};
    static void receive(void* buffer, wifi_promiscuous_pkt_type_t type) {
        if (!buffer || (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA)) return;
        if (const Every take = every_.load(std::memory_order_relaxed)) {      // Before the gate: asked for outside a slice too.
            const auto& all = *static_cast<const wifi_promiscuous_pkt_t*>(buffer);
            if (all.rx_ctrl.sig_len >= 4) take(all.payload, all.rx_ctrl.sig_len - 4, static_cast<int8_t>(all.rx_ctrl.rssi), static_cast<uint8_t>(all.rx_ctrl.channel));
        }
        const core::Admission::Ticket inside(gate_);
        if (!inside) return;
        const auto& packet = *static_cast<const wifi_promiscuous_pkt_t*>(buffer);
        tally_.heard(static_cast<uint8_t>(packet.rx_ctrl.channel), static_cast<int8_t>(packet.rx_ctrl.rssi));
        const size_t length = packet.rx_ctrl.sig_len;
        if (length < 4) return;
        if (devices_.frame(type == WIFI_PKT_DATA, packet.payload, length - 4, static_cast<int8_t>(packet.rx_ctrl.rssi), static_cast<uint8_t>(packet.rx_ctrl.channel))) return;
        if (type != WIFI_PKT_MGMT) return;
        if (remoteid::heard(packet.payload, length - 4))
            heard_.add(packet.payload + 10, packet.rx_ctrl.rssi, packet.rx_ctrl.channel);
    }
};
}
