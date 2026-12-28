// SPECTRUM on this board (-DS31_SPECTRUM=1, with sdkconfig.spectrum added to the defaults): the radio side of
// src/manager_spectrum.h. The chip's 802.15.4 receiver reads energy at sixteen places, 2405 to 2480 MHz, and
// the page draws them. A first pass.
//
// The Wi-Fi radio is never moved: it stays on the nodes' meeting channel. But both receivers are one radio
// shared by the chip's coexistence, and what a reading costs the node link is NOT MEASURED. So readings are
// taken as a sweep would be (src/own_radio.h): in turns the arbiter gives, each followed by a rest twice as
// long, none while the radio is kept or FIND holds it, and what the board would say to handhelds is held for
// the length of a turn. The driver is switched on when the page opens and off when it is left, so with the
// page shut this build's radio is as a build without the option.
//
// A turn is one pass and no more (src/manager_spectrum_turn.h): S31_SPECTRUM_READINGS readings of each place,
// 3 unless the build says otherwise (1 to 4). On the bench probe four of each took 48 ms; three should be
// about 36 ms against the arbiter's turn of 40 ms, by arithmetic and not measured. A pass ends at 40 ms
// whatever it has read (`cut_short`), when a reading is not answered in 5 ms (`late`), and when the page is
// left, put on HOLD or the radio is kept; each pass begins one place on from the last, so one cut short
// starves no one place. How long the radio was away at a stretch is `longest_ms` on the S31RADIO line.
// Beside this board's own Bluetooth and a phone's link nothing has been tried.
//
// The cable gets counts and times only. Included by manager.cpp after manager_radio_run.h.
#pragma once
#include "manager_spectrum.h"
#include "manager_spectrum_turn.h"
#include "esp_ieee802154.h"
#include <new>
#if !CONFIG_IEEE802154_ENABLED
#error "S31_SPECTRUM needs sdkconfig.spectrum in SDKCONFIG_DEFAULTS: the 802.15.4 driver is not in this build"
#endif
#ifndef S31_SPECTRUM_READINGS
#define S31_SPECTRUM_READINGS 3
#endif
#ifndef S31_SPECTRUM_SYMBOLS
#define S31_SPECTRUM_SYMBOLS 32                          // One reading's length, 16 microseconds a symbol: the probe's.
#endif

namespace energyrun {
namespace energy=lookout::manager::energy;
constexpr int readingsMost=4;
constexpr int readingsAPlace=S31_SPECTRUM_READINGS<1?1:S31_SPECTRUM_READINGS>readingsMost?readingsMost:S31_SPECTRUM_READINGS;
constexpr uint32_t turnUs=40000;                         // The arbiter's turn (own_radio.h, Limits::turnMs).
constexpr uint32_t answerMs=5;                           // A reading is about two thirds of a millisecond: one not answered by now is late.
enum Asked : uint8_t {Nothing,Pass,Down};
static energy::Taker taker;

static SemaphoreHandle_t answered=nullptr;static TaskHandle_t task=nullptr;
static volatile int8_t power=0;static volatile bool refusedNow=false;
static std::atomic<uint8_t> asked{Nothing};
static std::atomic<bool> busy{false},ready{false},radioUp{false},noRadio{false},stop{false};   // `stop`: the pass in hand is to end now.
static int8_t taken[energy::places][readingsMost];static uint8_t got[energy::places];   // The task's while busy, the loop's once ready.
static lookout::manager::EnergyApp* page=nullptr;
// Counts for the cable.
static std::atomic<uint32_t> passes{0},readings{0},refused{0},failed{0},late{0},cutShort{0},stopped{0},sumMs{0},longestUs{0},enables{0},enableFailed{0},disables{0},stackLeft{0};
static uint32_t opens=0,rows=0,dropped=0,openMs=0,framesOpen=0,reportsOpen=0,missedOpen=0;
static bool wasOpen=false;static uint32_t openedAt=0,framesAt=0,reportsAt=0,missedAt=0;
}
// The driver answers from its interrupt.
extern "C" void IRAM_ATTR esp_ieee802154_energy_detect_done(int8_t power) {
    BaseType_t woke=pdFALSE;
    energyrun::power=power;energyrun::refusedNow=false;
    if(energyrun::answered)xSemaphoreGiveFromISR(energyrun::answered,&woke);
    if(woke)portYIELD_FROM_ISR();
}
extern "C" void IRAM_ATTR esp_ieee802154_ed_failed(uint16_t) {
    BaseType_t woke=pdFALSE;
    energyrun::refusedNow=true;
    if(energyrun::answered)xSemaphoreGiveFromISR(energyrun::answered,&woke);
    if(woke)portYIELD_FROM_ISR();
}
namespace energyrun {
// One pass: each place read readingsAPlace times, beginning one place on from the last pass. It ends early
// at the turn's time, at a reading not answered, and when told to stop. In the task: the loop goes on drawing.
static void pass() {
    const int64_t began=esp_timer_get_time();
    const int from=energy::Taker::first(passes.load(std::memory_order_relaxed),energy::places);
    for(int place=0;place<energy::places;++place)got[place]=0;
    bool over=false;
    for(int n=0;n<energy::places && !over;++n) {
        const int place=(from+n)%energy::places;
        if(esp_ieee802154_set_channel(static_cast<uint8_t>(11+place))!=ESP_OK){refused.fetch_add(1,std::memory_order_relaxed);continue;}
        for(int i=0;i<readingsAPlace;++i) {
            if(stop.load(std::memory_order_relaxed)){stopped.fetch_add(1,std::memory_order_relaxed);over=true;break;}
            if(esp_timer_get_time()-began>=turnUs){cutShort.fetch_add(1,std::memory_order_relaxed);over=true;break;}
            xSemaphoreTake(answered,0);                     // Nothing of an earlier reading is this one's answer.
            if(esp_ieee802154_energy_detect(S31_SPECTRUM_SYMBOLS)!=ESP_OK){refused.fetch_add(1,std::memory_order_relaxed);continue;}
            if(xSemaphoreTake(answered,pdMS_TO_TICKS(answerMs))!=pdTRUE) {
                // Not answered: the reading is ended in the driver, its answer if it comes after all thrown away, and
                // the pass with it, so that no late answer is taken for another place's.
                late.fetch_add(1,std::memory_order_relaxed);esp_ieee802154_sleep();xSemaphoreTake(answered,0);over=true;break;
            }
            if(refusedNow){failed.fetch_add(1,std::memory_order_relaxed);continue;}
            taken[place][got[place]++]=power;readings.fetch_add(1,std::memory_order_relaxed);
        }
    }
    // The 802.15.4 receiver put to sleep for the rest: after a reading the driver leaves its side of the radio
    // switched on (read in ESP-IDF 6.1's driver, not measured), and the rest is the node link's.
    esp_ieee802154_sleep();
    const uint32_t took=static_cast<uint32_t>(esp_timer_get_time()-began);
    passes.fetch_add(1,std::memory_order_relaxed);sumMs.fetch_add((took+500)/1000,std::memory_order_relaxed);
    if(took>longestUs.load(std::memory_order_relaxed))longestUs.store(took,std::memory_order_relaxed);
}
static void serve(void*) {
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        const uint8_t what=asked.exchange(Nothing);
        if(what==Down && radioUp.load()) {
            esp_ieee802154_sleep();                         // Nothing left open in the driver when it is switched off.
            esp_ieee802154_disable();radioUp.store(false);disables.fetch_add(1,std::memory_order_relaxed);
        } else if(what==Pass) {
            if(!radioUp.load()) {                           // The first turn of an opening switches the driver on.
                if(esp_ieee802154_enable()==ESP_OK){radioUp.store(true);enables.fetch_add(1,std::memory_order_relaxed);}
                else {esp_ieee802154_disable();enableFailed.fetch_add(1,std::memory_order_relaxed);noRadio.store(true);}   // Not left half on.
            }
            if(radioUp.load()){pass();ready.store(true);}
        }
        stackLeft.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),std::memory_order_relaxed);
        busy.store(false);
    }
}
// Once the pages are made. False, and SPECTRUM stays out of the menu, without the memory or the task.
static bool start(lookout::LookoutApp& app,skateboard::Input& input,skateboard::Size size) {
    auto* room=static_cast<lookout::manager::EnergyRoom*>(heap_caps_calloc(1,sizeof(lookout::manager::EnergyRoom),MALLOC_CAP_SPIRAM));
    auto* held=static_cast<lookout::manager::EnergyApp*>(heap_caps_calloc(1,sizeof(lookout::manager::EnergyApp),MALLOC_CAP_SPIRAM));
    answered=xSemaphoreCreateBinary();
#ifdef S31_BURST
    // Its stack (roomy, manager.cpp) in external memory. The driver's interrupt gives the semaphore and writes two
    // fixed words: it touches nothing of the stack.
    if(!room || !held || !answered || roomy::task(serve,"spectrum",4096,nullptr,3,&task)!=pdPASS){task=nullptr;return false;}
#else
    if(!room || !held || !answered || xTaskCreate(serve,"spectrum",4096,nullptr,3,&task)!=pdPASS){task=nullptr;return false;}
#endif
    new(room) lookout::manager::EnergyRoom();
    page=new(held) lookout::manager::EnergyApp(input,skateboard::navBarContent(size),*room);
    app.spectrumGuest(page);
    return true;
}
// In the loop's task, every pass, after ownradio::step. `frames`, `reports` and `missed`: the node link's counts
// as they stand, for what went by while the page was open.
static void step(uint32_t now,lookout::LookoutApp& app,uint32_t frames,uint32_t reports,uint32_t missed) {
    if(!page)return;
    const bool open=app.spectrumOpen();
    if(open && !wasOpen){++opens;openedAt=now;framesAt=frames;reportsAt=reports;missedAt=missed;noRadio.store(false);page->trouble(nullptr);}
    if(!open && wasOpen){openMs+=now-openedAt;framesOpen+=frames-framesAt;reportsOpen+=reports-reportsAt;missedOpen+=missed-missedAt;}
    wasOpen=open;
    if(open && noRadio.load())page->trouble("THIS RADIO GAVE NO ENERGY READING");
    const bool wanted=open && page->wanted();
    ownradio::sweepWanted=wanted;
    stop.store(!wanted || ownradio::keptNow,std::memory_order_relaxed);     // Left, on HOLD, or the radio kept: the pass in hand ends.
    const bool working=busy.load();
    // The arbiter has been told of the pass at least once (it steps before this): now that it is over, say so.
    if(!working)ownradio::guestBusy.store(false,std::memory_order_relaxed);
    if(ready.load() && !working) {
        if(wanted) {
            for(int place=0;place<energy::places;++place)for(int i=0;i<got[place];++i)page->reading(place,taken[place][i]);
            page->rowOver(now);++rows;
        } else ++dropped;                                   // Left, or put on HOLD, while it was being read.
        ready.store(false);
    }
    if(!task)return;
    switch(taker.step(open,wanted,ownradio::turnGranted,working,radioUp.load())) {
    case energy::Taker::Do::Pass:
        // The radio is the guest's from here: said to the arbiter, and what the board would tell handhelds is held
        // from this moment, not from the loop's next pass.
        stop.store(false,std::memory_order_relaxed);busy.store(true);
        ownradio::guestBusy.store(true,std::memory_order_relaxed);ownradio::awayNow.store(true,std::memory_order_relaxed);
        asked.store(Pass);xTaskNotifyGive(task);break;
    case energy::Taker::Do::Down:                           // The driver off: no turn, and nothing said to the arbiter.
        busy.store(true);asked.store(Down);xTaskNotifyGive(task);break;
    default: break;
    }
}
// What the readings cost, as far as this board can count it. `frames`, `reports`, `missed` as for step().
static void line(uint32_t now,uint32_t frames,uint32_t reports,uint32_t missed) {
    const uint32_t done=passes.load();
    std::printf("S31SPECTRUM,there=%d,open=%d,opens=%lu,radio=%d,enables=%lu,enable_failed=%lu,disables=%lu,readings_a_place=%d,turns=%lu,kept_to_one=%lu,readings=%lu,refused=%lu,failed=%lu,late=%lu,"
                "cut_short=%lu,stopped=%lu,turn_ms_mean=%lu,turn_us_longest=%lu,rows=%lu,rows_dropped=%lu,open_ms=%lu,link_frames_open=%lu,reports_open=%lu,reports_missed_open=%lu,stack_left=%lu\n",
                page!=nullptr,wasOpen,(unsigned long)opens,radioUp.load(),(unsigned long)enables.load(),(unsigned long)enableFailed.load(),(unsigned long)disables.load(),readingsAPlace,
                (unsigned long)done,(unsigned long)taker.counts().keptToOne,(unsigned long)readings.load(),(unsigned long)refused.load(),(unsigned long)failed.load(),(unsigned long)late.load(),
                (unsigned long)cutShort.load(),(unsigned long)stopped.load(),(unsigned long)(done?sumMs.load()/done:0),(unsigned long)longestUs.load(),(unsigned long)rows,(unsigned long)dropped,
                (unsigned long)(openMs+(wasOpen?now-openedAt:0)),(unsigned long)(framesOpen+(wasOpen?frames-framesAt:0)),(unsigned long)(reportsOpen+(wasOpen?reports-reportsAt:0)),
                (unsigned long)(missedOpen+(wasOpen?missed-missedAt:0)),(unsigned long)stackLeft.load());
}
}
