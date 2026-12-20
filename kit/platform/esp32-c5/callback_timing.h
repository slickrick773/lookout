#pragma once
#include <cstdint>
// How long a radio callback takes. With -DSKATEBOARD_PLATFORM_CALLBACK_TIMING every call is
// timed with the microsecond clock; without it nothing is timed and the figures stay zero.
// The clock is read twice a call, and that is part of what is measured: baseline() says what
// two reads cost, and what the two atomic operations of an admission guard would cost.
namespace skateboard::platform::esp32c5 {
struct CallbackTiming {uint32_t calls=0,totalUs=0,worstUs=0,over50Us=0;};
struct CallbackClock {
    volatile uint32_t calls=0,totalUs=0,worstUs=0,over50Us=0;
    void add(uint32_t us) {calls=calls+1;totalUs=totalUs+us;if(us>worstUs)worstUs=us;if(us>50)over50Us=over50Us+1;}
    // What has been timed since the last take.
    CallbackTiming take() {
        const CallbackTiming t{calls,totalUs,worstUs,over50Us};
        calls=0;totalUs=0;worstUs=0;over50Us=0;
        return t;
    }
};
}
#ifdef SKATEBOARD_PLATFORM_CALLBACK_TIMING
#include <atomic>
#include <esp_timer.h>
namespace skateboard::platform::esp32c5 {
struct TimingBaseline {int rounds;long twoClockReadsNs,guardEnterAndLeaveNs;};
inline TimingBaseline callbackBaseline() {
    constexpr int rounds=20000;
    int64_t sink=0;
    const int64_t a=esp_timer_get_time();
    for(int i=0;i<rounds;++i){sink+=esp_timer_get_time();sink-=esp_timer_get_time();}
    const int64_t b=esp_timer_get_time();
    // One compare-and-add to enter, one subtract to leave, nothing contending.
    static std::atomic<uint32_t> word{0};
    for(int i=0;i<rounds;++i) {
        uint32_t seen=word.load(std::memory_order_relaxed);
        while(!(seen&0x80000000u) && !word.compare_exchange_weak(seen,seen+1,std::memory_order_acquire,std::memory_order_relaxed)){}
        word.fetch_sub(1,std::memory_order_release);
    }
    const int64_t c=esp_timer_get_time();
    (void)sink;
    return {rounds,static_cast<long>((b-a)*1000/rounds),static_cast<long>((c-b)*1000/rounds)};
}
}
#endif
