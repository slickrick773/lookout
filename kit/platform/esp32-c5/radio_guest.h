#pragma once
// Platform, ESP32-C5: a guest on the one radio. Something that is neither the Wi-Fi scan nor
// the Bluetooth scan (a raw capture of what is on the air, say) borrows the radio for a few
// tens of milliseconds at a time, between two Wi-Fi channel scans, and gives it back as it
// found it. The scans go on; each of the guest's turns is time they do not listen.
//
// The guest asks (begin). The Wi-Fi scan finishes the channel it is on and then waits; the
// Bluetooth scan is asked to stop through RadioTurns, as it is for a Wi-Fi turn. While the
// guest is inside, frames the radio hands over are not to be believed (it is on no channel
// the scans know of, and what it wrote may have been disturbed): the listeners look at
// inside() and drop them, and nothing is sent. A guest that only listens on a channel may ask
// for the frames of its own turn (hear).
//
// open(true) says a guest means to take turns from now on, so the Bluetooth scan listens in
// stretches it can stop quickly (ble_scan.h). With no guest open nothing here costs anything.
//
// Plain C++ atomics, so the desk can run it. The scan sets its flag before it reads the
// guest's and the guest sets its own before it reads the scan's, so with sequentially
// consistent atomics both are never on the air at once, unless the scan's wait runs out: then
// it goes ahead, and that is counted.
#include "radio_turns.h"
#include <atomic>
#include <cstdint>
namespace skateboard::platform::esp32c5 {
class RadioGuest {
public:
    static constexpr uint32_t scanWaitMs=400;          // The longest the Wi-Fi scan waits for a guest to leave.

    void open(bool yes) {open_.store(yes);}
    bool isOpen() const {return open_.load(std::memory_order_relaxed);}
    // True between a begin() that was let in and its end(): what is heard then is not to be used.
    bool inside() const {return inside_.load(std::memory_order_relaxed);}

    // The Wi-Fi scan's side, round each use of the radio. `pause1ms` waits about a millisecond.
    template<class Pause> void scanBegin(Pause pause1ms) {
        for(uint32_t waited=0;;++waited) {
            scanning_.store(true);
            if(!wants_.load())return;
            if(waited>=scanWaitMs){late_.fetch_add(1,std::memory_order_relaxed);return;}
            scanning_.store(false);
            pause1ms();
        }
    }
    void scanEnd() {scanning_.store(false);}

    // The guest's side. Waits up to `waitMs` for the Wi-Fi scan to leave the channel it is on and
    // for the Bluetooth scan to stop. False: not this time, and the scans were not held.
    template<class Pause> bool begin(RadioTurns& turns,uint32_t waitMs,Pause pause1ms) {
        wants_.store(true);
        for(uint32_t waited=0;scanning_.load();++waited) {
            if(waited>=waitMs){wants_.store(false);refused_.fetch_add(1,std::memory_order_relaxed);return false;}
            pause1ms();
        }
        if(!turns.wifiBegin(pause1ms)){turns.wifiEnd();wants_.store(false);refused_.fetch_add(1,std::memory_order_relaxed);return false;}
        turns_=&turns;
        inside_.store(true);
        return true;
    }
    // After the radio is back on the scans' channel. `tookMs` is how long it was away.
    void end(uint32_t tookMs) {
        inside_.store(false);
        if(turns_)turns_->wifiEnd();
        turns_=nullptr;
        awayMs_.fetch_add(tookMs,std::memory_order_relaxed);visits_.fetch_add(1,std::memory_order_relaxed);
        wants_.store(false);
    }

    // A guest that put the radio on a channel of its own choosing, with the scans' own call, may want what is
    // heard there: between hear(call) and hear(nullptr) the frames of its turn go to `call` and to nobody else
    // (the scans' listeners still drop them). Set once begin() has let it in, cleared before end(). `packet` and
    // `type` are as the radio hands them over.
    using Hear=void(*)(void* packet,int type);
    void hear(Hear call) {hear_.store(call,std::memory_order_release);}
    Hear hearing() const {return hear_.load(std::memory_order_acquire);}

    // Since the start: turns taken, the milliseconds they took together, turns not given, and
    // how often the Wi-Fi scan's wait ran out.
    uint32_t visits() const {return visits_.load(std::memory_order_relaxed);}
    uint32_t awayMs() const {return awayMs_.load(std::memory_order_relaxed);}
    uint32_t refused() const {return refused_.load(std::memory_order_relaxed);}
    uint32_t late() const {return late_.load(std::memory_order_relaxed);}

    static RadioGuest& shared() {static RadioGuest g;return g;}
private:
    std::atomic<bool> open_{false},wants_{false},scanning_{false},inside_{false};
    std::atomic<uint32_t> visits_{0},awayMs_{0},refused_{0},late_{0};
    std::atomic<Hear> hear_{nullptr};
    RadioTurns* turns_=nullptr;                         // The guest's own: one guest, one task.
};
}
