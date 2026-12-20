#pragma once
// Platform, ESP32-C5: Wi-Fi and Bluetooth scans taking turns on the one radio, instead of
// sharing it under the chip's coexistence.
//
// Why: beside a Bluetooth scan the Wi-Fi sweep takes 2.4 times as long, though its own dwell
// is the same (measured on a handheld, 2026-11-12: 4.66 s a pass alone, 9.75 s with
// Bluetooth; Lookout's pass is 11.2 s now). The coexistence library splits the radio between
// the two on its own schedule; a Wi-Fi channel scan then lasts far longer than its dwell.
//
// Built with SKATEBOARD_PLATFORM_RADIO_TURNS (default off: no code). Before each channel
// scan the Wi-Fi task asks the Bluetooth scan to stop listening and waits, for a bounded time,
// until it has; after the scan it lets Bluetooth listen again and gives it
// SKATEBOARD_PLATFORM_RADIO_TURN_BLE_MS before the next channel. A Bluetooth pass keeps its
// length in time and listens in the gaps. Staying on one channel takes no turns.
//
// Plain C++ atomics, so the desk can run it. Both flags are set before they are read on the
// other side (each side writes its own, then reads the other's), so with sequentially
// consistent atomics both can never go on at once, unless the wait runs out: then Wi-Fi goes
// ahead and coexistence shares as before, and it is counted.
#include <atomic>
#include <cstdint>
#ifndef SKATEBOARD_PLATFORM_RADIO_TURNS
#define SKATEBOARD_PLATFORM_RADIO_TURNS 0
#endif
#ifndef SKATEBOARD_PLATFORM_RADIO_TURN_BLE_MS
#define SKATEBOARD_PLATFORM_RADIO_TURN_BLE_MS 120    // Bluetooth's turn between two Wi-Fi channel scans.
#endif
#ifndef SKATEBOARD_PLATFORM_RADIO_TURN_WAIT_MS
#define SKATEBOARD_PLATFORM_RADIO_TURN_WAIT_MS 40    // The longest Wi-Fi waits for Bluetooth to stop.
#endif
namespace skateboard::platform::esp32c5 {
class RadioTurns {
public:
    static constexpr bool on=SKATEBOARD_PLATFORM_RADIO_TURNS!=0;
    static constexpr uint32_t bleMs=SKATEBOARD_PLATFORM_RADIO_TURN_BLE_MS,waitMs=SKATEBOARD_PLATFORM_RADIO_TURN_WAIT_MS;

    // Wi-Fi's side. `pause1ms` waits about a millisecond. True if Bluetooth stopped in time.
    template<class Pause> bool wifiBegin(Pause pause1ms) {
        wifiWants_.store(true);
        for(uint32_t waited=0;;++waited) {
            if(!bleListening_.load()) {waitedMs_.fetch_add(waited,std::memory_order_relaxed);return true;}
            if(waited>=waitMs) {waitedMs_.fetch_add(waited,std::memory_order_relaxed);late_.fetch_add(1,std::memory_order_relaxed);return false;}
            pause1ms();
        }
    }
    void wifiEnd() {wifiWants_.store(false);turns_.fetch_add(1,std::memory_order_relaxed);}

    // Bluetooth's side. Before starting to listen: false means Wi-Fi has the radio, wait.
    bool bleMayListen() {
        bleListening_.store(true);
        if(wifiWants_.load()) {bleListening_.store(false);return false;}
        return true;
    }
    bool bleShouldStop() const {return wifiWants_.load();}
    void bleStopped() {bleListening_.store(false);}

    // For a bench: Wi-Fi scans that took a turn, the milliseconds Wi-Fi waited for Bluetooth to
    // stop, and how often the wait ran out. Since the start.
    uint32_t turns() const {return turns_.load(std::memory_order_relaxed);}
    uint32_t waitedMs() const {return waitedMs_.load(std::memory_order_relaxed);}
    uint32_t late() const {return late_.load(std::memory_order_relaxed);}

    static RadioTurns& shared() {static RadioTurns t;return t;}
private:
    std::atomic<bool> wifiWants_{false},bleListening_{false};
    std::atomic<uint32_t> turns_{0},waitedMs_{0},late_{0};
};
}
