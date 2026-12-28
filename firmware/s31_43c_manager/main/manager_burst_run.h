// SPECTRUM (S31_BURST): bursts of raw receiver samples taken on this board beside
// the running node link, its own Bluetooth and the pages, and from them the handheld's own SPECTRUM page
// (src/spectrum_app.h), swept the handheld's way. No burst is kept.
//
// THE BURST. The steps are a bench probe's, as it measured
// them on an S31-Zero: Espressif's own routine for a burst written out register by register, Lookout's own code.
// 512 samples at 20 MS/s, the other core held with esp_ipc_isr_stall_other_cpu, interrupts off on this one, the
// whole quarter from 0x2F060000 kept out of the heap, a marker word in every word beforehand and every word
// looked at afterwards, the task's stack in the program's fixed memory. Left out: the receiver's tap register
// (it stopped the chip on the probe's build).
//
// A BURST IS NOT TAKEN (and `skipped` counts it):
//   - while nodes are given an image, the board's access point for it is up, or the card's images are checked;
//   - while a drive is sent (the node link aside, or a run on);
//   - while the radio is off the meeting channel: FIND holding it, or SPECTRUM's readings having a turn.
// A FLASH WRITE DOES NOT KEEP A BURST OUT, and a burst can land in one (a setting saved, say). Read in this
// build's sdkconfig and ESP-IDF 6.1's spi_flash_os_func_app.c: the program runs from external memory, so a
// write takes a lock and leaves both cores and the cache running, unless a piece of flash is mapped then,
// and nothing here maps one. Thought harmless (design intent, not measured): during a burst the other core
// is held and this one is in take(), so neither reads the ROM's flash words at the quarter's top; the flash
// chip times its own write, and only the asking whether it is done comes late.
//
// BURSTS STOP BY THEMSELVES after three in a row that the radio never said it finished: each of those holds
// both cores, interrupts off, for a whole millisecond, and the Bluetooth controller and Wi-Fi run on this
// core. `gave_up` counts it and `on` reads 0; BURST,ON begins again, and so does the page opened anew.
//
// ON AND OFF. With the card's task in the build (S31_RECORD) the board reads lines from its cable, and these
// are taken there: BURST,ON  BURST,OFF  BURST,RATE,n (1 to 100 a second). Off until asked: bursts by the clock of
// whatever the receiver is on, the radio never moved, for what a burst costs. Without that task the board reads
// nothing, and bursts begin by themselves thirty seconds after the start.
//
// THE SWEEP, as the handheld's (firmware/ws_c5_35/src/spectrum_live.h), and what differs here.
//   - The same: the pure arithmetic and the page (src/spectrum_sweep.h, spectrum_page.h, spectrum_app.h). A step
//     is a tuning, a wait (2000 us; BURST,SETTLE,us), then four bursts (BURST,SWEEP,N,k, 1 to 8), the receiver's
//     gain held at one step for the whole sweep and steered by how many bursts hit the converter's end stop
//     (spectrum::Gain). A turn takes as many steps as fit it and never more than one sweep; a sweep no turn holds
//     goes on in the next. The arithmetic is done once the radio is back. Not beside a phone (below).
//   - Tuning. This radio is so far tuned to Wi-Fi channels' centres alone (esp_wifi_set_channel): the steps are
//     channels 1, 3, 5 to 13, 10 MHz apart, and of each burst 5 MHz either side of the centre is kept, so every
//     place is one step's as on the handheld (12 apart and 6 there). The first step is kept 9 MHz down and the
//     last 9 MHz up, for the band's ends (this radio passes about 11 at Wi-Fi's own filter setting, measured on
//     the probe; BURST,EDGE,n, 5 to 9, for another). So the page's band is heard from 2403 to 2481 MHz and its
//     last 3 MHz at each end are left unheard. BURST,STEPS,13 takes all thirteen channels, 5 MHz apart and 2.5
//     kept either side, which is two turns a sweep; BURST,STEPS,7 goes back.
//   - The turn is the arbiter's (src/own_radio.h, manager_radio_run.h), asked as SPECTRUM's readings ask one: 40 ms
//     at its longest, counted from the pass that gave it, and a rest on the meeting channel after it of twice the
//     time away, 60 ms at the least. BURST,RATE,n (1 to 10) is the turns asked a second, 5 unless the build says
//     (-DS31_BURST_SWEEPS_PER_S). Before each step what is still to do, the move back with it, must fit in what
//     is left of the turn; if not the turn ends there. For the whole of it the board says it is away, and what it
//     would tell handhelds is held. The meeting channel is put back on every path once a move was tried: three
//     tries (`set_failed` counts a move that did not go), and if none took (`not_back`) the arbiter's own step is
//     told the radio is nowhere and goes on trying, the board saying it is away until it is back.
//   - The gain. Held and let go by the writes this chip's force_rx_gain makes with its third argument 0, as the
//     handheld calls it (read in ESP-IDF 6.1's librftest.a for this chip, phy_test.o: the step into the top byte
//     of 0x2010702C, bit 23 cleared, 5 us, bit 23 set to hold; step 0 and bit 23 clear to let go). The library is
//     not linked: the same writes are made here. The table's last step is read where the handheld reads it, bits 8
//     to 14 of that register; a reading of 0 or of 90 and over is taken as 71, the probe's. Let go before every
//     move, the move back too. BURST,GAIN,step (1 to 71) holds that step and steers nothing; BURST,GAIN,0 steers.
//     Whether the step asked is the step in use is not known: nothing here reads it back.
//   - Bluetooth. The handheld stops its Bluetooth scan for a turn. Here the loop stops this board's listening
//     (the kit's BleListen, window 0, which cancels the scan from the loop's task as it is cancelled while nodes
//     fetch an image) in the pass that takes the turn, before the task is told to go, and lets it start again in
//     the pass after the turn is over. BURST,BLE,RUN leaves it listening; BURST,BLE,PAUSE (the start) stops it.
//     `ble_paused` counts the turns it was stopped for, `ble_pause_us_longest` the longest the stopping took,
//     which is part of the turn. Whether that ends the radio's own hump is not known (a third of bursts had one
//     4 MHz wide at their centre): `narrow` goes on counting them
//     (burst::shape, src/manager_burst.h), and BURST,NARROW,DROP leaves them out of the sweep (KEEP at the start).
//   - Not beside a phone, the handheld's rule and its words: a Bluetooth link, or the advertising for one, has
//     the radio booked at set moments, and a turn across one stopped a handheld. While the page is open the phone
//     link is switched off (manager.cpp, phone::step), the page says PHONE LINK CLOSING until a phone has gone and
//     PHONE LINK PAUSED where the setting is on, and no turn is asked until link and advertising are both down.
//     The link comes back when the page is left.
//   - The task is the burst's own, its stack in fixed internal memory, at its own priority for a turn and at
//     the loop's for the arithmetic. In a turn only what must be is done: the burst, its own words looked at,
//     and a copy of it to external memory once both cores run again. The words beyond the bursts are looked at
//     once the radio is back (`wrote_outside`).
//   - 2.4 GHz alone: the page's 5 GHz button is shown and cannot be pressed.
// The page sweeps while it shows and is not held. BURST,SWEEP,ON with BURST,ON sweeps with no page, for the counts.
//
// THE ROOMS. The sweep's working room (`Work`) and the page's (`SpectrumRoom`), both large and in external
// memory, are had only while the page is open or the cable's sweeps are asked, and given back after: the rest
// of the board has that memory otherwise. Who takes and frees them, the two words between the loop and the
// task that keep a room from being freed under the task, and why no order of them goes wrong, are at
// burst::Rooms (src/manager_burst.h); the loop's half is rooms() below and the task's is the top of serve().
//   - Both together, for the page or for the cable: the cable's sweeps need the working room alone, and the
//     page's is taken with it so that there is one state and not two. Nothing of the page's is read by them.
//   - Taken in the loop's task, at the first pass in which no frame is being drawn and the radio is on the
//     meeting channel in nobody's turn, so the page's first frame is drawn without (LISTENING, as before its
//     first sweep). The taking is two askings of the heap and the filling of the sweeps' tables: thought
//     a few milliseconds (design intent, not measured), and the loop does nothing else for it.
//   - One of the two not to be had: the other is freed, the page says NO MEMORY across its plots, the phone
//     link is left alone, `room_refused` counts it, and it is tried again when the page is opened anew.
//   - Left: what the page held is gone with its room (the held peaks, the sweeps drawn, the place picked),
//     and the gain is steered from its start again at the next opening.
//
// THE CABLE gets counts and times only: never a sample. S31BURST every ten seconds; S31SWEEP every ten seconds
// while sweeps are wanted, the page is open or the rooms are had, and once more after. In S31SWEEP `sweeps`,
// `not_back`, `set_failed`, `rows` and the rooms' three counts are since the start; the rest are since the line
// before. `rooms`: the two rooms are had now; `room_takes`, `room_gives`, `room_refused`: times they were
// taken, given back, and not to be had. With no rooms the sweep's own figures (clipped, gain, quiet, loudest,
// steps_a_sweep) read nought.
// Included by manager.cpp after the pages' radio, the node update and the sending, whose words it reads.
#pragma once
#include "manager_row_pace.h"
#include "manager_burst.h"
#include "spectrum_app.h"
#include "heap_memory_layout.h"
#include "esp_ipc_isr.h"
#include "esp_cpu.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include <freertos/semphr.h>
#include <new>
#if !defined(S31_PAGES)
#error "S31_BURST needs S31_PAGES: it reads the pages' radio to know when the board is off the meeting channel"
#endif
#if !CONFIG_ESP_IPC_ISR_ENABLE
#error "S31_BURST needs both cores and ESP-IDF's IPC interrupt: one core holds the other with it"
#endif
#ifdef S31_BLE
#include "esp32-s31/ble_listen.h"
#include "esp32-s31/ble_bridge.h"
#endif
#ifndef S31_BURST_PER_S
#define S31_BURST_PER_S 10
#endif
#ifndef S31_BURST_SWEEPS_PER_S
#define S31_BURST_SWEEPS_PER_S 5
#endif

// The quarter of internal memory the radio is handed for a burst, kept out of the heap whole: for those
// microseconds all of it is dark to both cores, and Wi-Fi went deaf when its own memory lay in it. Above
// 0x2F07F170 the chip's ROM keeps its own data, which the heap already leaves alone.
#define S31_BURST_KEEP_FROM 0x2F060000
#define S31_BURST_KEEP_TO   0x2F07F170
SOC_RESERVE_MEMORY_REGION(S31_BURST_KEEP_FROM,S31_BURST_KEEP_TO,lookout_burst);

namespace burstrun {
namespace burst=lookout::manager::burst;
namespace sp=lookout::spectrum;
constexpr uint32_t samples=512;                          // The handheld's burst.
constexpr uint32_t clockArgument=6;                      // 20 MS/s: the field is the argument halved, and field 3 is 20 (measured on the probe).
constexpr uint32_t handOver=0xFF000000u;                 // A byte of ones hands the radio a quarter; the top byte, the one from 0x2F060000.
constexpr uint32_t giveUpUs=1000;                        // A burst takes 27 us: one not finished by now is given up. The probe waited 5 ms and never had to.
constexpr uint32_t keptWords=(S31_BURST_KEEP_TO-S31_BURST_KEEP_FROM)/4u;
static volatile uint32_t* const kept=reinterpret_cast<volatile uint32_t*>(S31_BURST_KEEP_FROM);   // Samples land from its first word.

static inline volatile uint32_t& reg(uint32_t at) {return *reinterpret_cast<volatile uint32_t*>(at);}
enum : uint32_t {
    dumpControl =0x20109004,   // Low 17 bits: how many. Bit 31: run. Bit 18: finished. Bit 19: begin again.
    dumpSource  =0x20109008,   // Bits 17 to 20: what is copied. Bits 21 to 24: the rate.
    dumpBus     =0x20109018,
    dumpGate    =0x20109C04,   // MODEM_SYSCON_CLK_CONF_REG: the dump's clock (bit 31) and its source (bit 21).
    radioClock  =0x20100800,
    memorySwitch=0x20586114,   // HP_SYSTEM_TCM_DATA_DUMP_CTRL_REG.
    gainHold    =0x2010702C,   // Top byte: the step. Bit 23: hold it. As the probe had it.
};
// The receiver's gain held at one step and let go (see the top of this file). Both are called by the bursts'
// task alone. -DS31_BURST_GAIN=step is BURST,GAIN,step from the start.
#ifdef S31_BURST_GAIN
constexpr int gainStep=S31_BURST_GAIN;
static_assert(gainStep>=1 && gainStep<=static_cast<int>(lookout::manager::burst::gainMost),"S31_BURST_GAIN is a step from 1 to 71");
#else
constexpr int gainStep=0;
#endif
static std::atomic<int> gainAsked{gainStep};
static bool gainIsHeld=false;
static unsigned gainTableMost() {const unsigned last=(reg(gainHold)>>8)&0x7Fu;return last && last<90?last:burst::gainMost;}
static void gainHeld(unsigned step) {
    reg(gainHold)=(reg(gainHold)&0x00FFFFFFu)|(static_cast<uint32_t>(step)<<24);
    reg(gainHold)=reg(gainHold)&~(1u<<23);
    esp_rom_delay_us(5);
    reg(gainHold)=reg(gainHold)|(1u<<23);
    gainIsHeld=true;
}
static void gainFree() {
    if(!gainIsHeld)return;
    gainIsHeld=false;
    reg(gainHold)=reg(gainHold)&0x00FFFFFFu;
    reg(gainHold)=reg(gainHold)&~(1u<<23);
}
static portMUX_TYPE alone=portMUX_INITIALIZER_UNLOCKED;
// How far the last burst got, kept across a restart: a step that stops the chip is named at the next start.
static RTC_NOINIT_ATTR volatile uint32_t reached;

struct Took {bool finished=false;uint32_t stoppedTicks=0;};
// One burst. In fixed memory, as is the stack it runs on: nothing of it is read from the quarter or through a cache.
static void IRAM_ATTR __attribute__((noinline)) take(Took& t) {
    const uint32_t limit=giveUpUs*esp_rom_get_cpu_ticks_per_us();
    portENTER_CRITICAL(&alone);
    const uint32_t t0=esp_cpu_get_cycle_count();
    reached=101;
    esp_ipc_isr_stall_other_cpu();                       // The other core held in a high interrupt, as flash writes hold it. It waits until it is.
    reached=102;
    reg(dumpSource)=(reg(dumpSource)&~0x01E00000u)|(((clockArgument>>1)<<21)&0x01E00000u);
    reached=103;
    reg(dumpGate)=reg(dumpGate)|0x80200000u;
    reached=104;
    reg(radioClock)=reg(radioClock)|4u;
    reached=106;
    reg(dumpControl)=(reg(dumpControl)&~0x1FFFFu)|(samples&0x1FFFFu);
    reached=107;
    reg(dumpControl)=reg(dumpControl)&~(1u<<17);
    reached=108;
    reg(dumpBus)=(reg(dumpBus)&~0x00FFFFFFu)|(27u<<18)|(26u<<12)|(25u<<6)|24u;
    reached=109;
    reg(dumpBus)=reg(dumpBus)|(1u<<24);
    reached=110;
    reg(memorySwitch)=handOver;
    reached=111;
    reg(dumpControl)=reg(dumpControl)&~0x00300000u;
    reached=113;
    reg(dumpSource)=reg(dumpSource)|0x001E0000u;
    const uint32_t t1=esp_cpu_get_cycle_count();
    reached=114;
    reg(dumpControl)=reg(dumpControl)|(1u<<31);
    reached=115;
    reg(dumpControl)=reg(dumpControl)|(1u<<19);
    reached=116;
    reg(dumpControl)=reg(dumpControl)&~(1u<<19);
    reached=117;
    uint32_t finished;
    while(!(finished=reg(dumpControl)&(1u<<18)) && esp_cpu_get_cycle_count()-t1<limit) {}
    reached=119;
    reg(dumpControl)=reg(dumpControl)&~(1u<<31);
    reached=120;
    reg(memorySwitch)=0;                                 // The quarter is the cores' again. The rest is left as the burst left it, as on the probe.
    reached=121;
    esp_ipc_isr_release_other_cpu();
    const uint32_t t3=esp_cpu_get_cycle_count();
    reached=199;
    portEXIT_CRITICAL(&alone);
    t.finished=finished!=0;t.stoppedTicks=t3-t0;
}

static std::atomic<bool> on{false},made{false},clearAsked{false};
static std::atomic<uint32_t> rateAsked{S31_BURST_PER_S},rateNow{S31_BURST_PER_S};
static std::atomic<uint32_t> taken{0},whole{0},unfinished{0},gaveUp{0},markerLeft{0},wroteOutside{0},stopLongest{0},stopLast{0},skipped{0},stackLeft{0};
static std::atomic<int> bandPeak{-1};
static burst::Bands* bands=nullptr;                      // In external memory: the transform is done after the burst, with both cores running.
static StackType_t stack[4096];static StaticTask_t taskRoom;   // In the program's fixed memory, below the quarter.

// Something else has the radio or is being given the board's whole attention: no burst now.
#ifdef S31_OTA_RUN
static_assert(burst::marker==otarun::borrow::markerWord,"the lent piece is given back as the marker");
static_assert(otarun::borrow::from>=S31_BURST_KEEP_FROM+samples*4u && otarun::borrow::from+otarun::borrow::bytes<=S31_BURST_KEEP_TO,"the lent piece lies in the quarter, beyond a burst");
constexpr uint32_t lentFrom=(otarun::borrow::from-S31_BURST_KEEP_FROM)/4u,lentTo=lentFrom+otarun::borrow::bytes/4u;
static inline bool lentOut() {return otarun::borrow::held.load(std::memory_order_relaxed);}
#else
constexpr uint32_t lentFrom=0,lentTo=0;
static inline bool lentOut() {return false;}
#endif
static bool held() {
    if(lentOut())return true;                            // The board's own update has a piece of the quarter.
    if(ownradio::away() || linkAside.load(std::memory_order_relaxed))return true;
#ifdef S31_UPDATES
    if(nodeupdate::quiet.load(std::memory_order_relaxed) || nodeupdate::hostUp.load(std::memory_order_relaxed) ||
       nodeupdate::checkAsked.load()!=nodeupdate::checkDone.load())return true;
#endif
#ifdef S31_SENDING
    if(sending::sendingNow.load(std::memory_order_relaxed))return true;
#endif
    return false;
}
// The page's side: whether it wants sweeps, and that the bursts stopped by themselves while it did.
static std::atomic<bool> pageWants{false},pageGaveUp{false};
// The page is this build's, on the menu for good: the task and the lock were made.
static std::atomic<bool> offered{false};
static std::atomic<uint32_t> outsideLookUs{0};
// Every word kept beyond the burst looked at, each written one counted and made the marker again.
// Of the first eight: which word, the top twelve bits of what was there, when, and whether a turn found it (1)
// or the loop with no burst since its last look (0). Places and kinds, for the bench: no value whole.
static std::atomic<uint32_t> strayAt[8],strayKind[8],strayMs[8],strayBy[8],strayNoted{0},wroteIdle{0};
static void outside(uint32_t turn=1) {
    const uint32_t from=static_cast<uint32_t>(esp_timer_get_time());
    uint32_t found=0;
    for(uint32_t i=samples;i<keptWords;++i)if(kept[i]!=burst::marker){
        if(i>=lentFrom && i<lentTo && lentOut())continue;    // The update's stack and buffer: not the radio's writing, and not to be written over.
        const uint32_t was=kept[i];const uint32_t n=strayNoted.load(std::memory_order_relaxed);
        if(n<8){strayAt[n].store(i);strayKind[n].store(was>>20);strayMs[n].store(static_cast<uint32_t>(esp_timer_get_time()/1000));strayBy[n].store(turn);strayNoted.store(n+1);}
        ++found;kept[i]=burst::marker;}
    if(turn!=1){if(found)wroteIdle.fetch_add(found,std::memory_order_relaxed);return;}
    const uint32_t took=static_cast<uint32_t>(esp_timer_get_time())-from;
    if(took>outsideLookUs.load(std::memory_order_relaxed))outsideLookUs.store(took,std::memory_order_relaxed);
    if(found)wroteOutside.fetch_add(found,std::memory_order_relaxed);
}
// One burst of whatever the receiver is on, and what it left: counted as every burst is. True if whole. With
// `beyond` every word kept is looked at; without, the burst's own alone, and the rest is the caller's to look at.
static bool one(burst::Patience& patience,uint32_t ticksPerUs,bool beyond) {
    for(uint32_t i=0;i<samples;++i)kept[i]=burst::marker;
    Took t;
    take(t);
    reached=0;
    const burst::Left left=burst::look(kept,samples,samples);
    if(beyond)outside();
    const uint32_t stopUs=t.stoppedTicks/ticksPerUs;
    stopLast.store(stopUs,std::memory_order_relaxed);
    if(stopUs>stopLongest.load(std::memory_order_relaxed))stopLongest.store(stopUs,std::memory_order_relaxed);
    taken.fetch_add(1,std::memory_order_relaxed);
    if(patience.spent(t.finished)) {                        // No more until asked again, by the cable or by the page opened anew.
        on.store(false,std::memory_order_relaxed);gaveUp.fetch_add(1,std::memory_order_relaxed);
        if(pageWants.load(std::memory_order_relaxed))pageGaveUp.store(true,std::memory_order_relaxed);
    }
    if(!t.finished)unfinished.fetch_add(1,std::memory_order_relaxed);
    else if(left.inside)markerLeft.fetch_add(1,std::memory_order_relaxed);
    else {whole.fetch_add(1,std::memory_order_relaxed);return true;}
    return false;
}

// THE SWEEP. Between the task and the loop: `sweepAsk`, the task wants a turn; `sweepGo`, the loop has taken one
// from the arbiter for it; `sweepOver`, the task has put the radio back; `turnDone`, the task is through with the
// turn, moved or not; `sweepStop`, the loop wants the radio back now; `notBack`, it would not go back. And
// ownradio::burstUnused: the task was handed a turn and never moved the radio.
constexpr uint32_t turnUs=lookout::ownradio::Limits{}.turnMs*1000u;   // The arbiter's turn at its longest, as it has it.
constexpr uint32_t moveUs=1000;                          // Room left for a move: 0.65 ms at the longest measured, and no less than this turn's last.
constexpr uint32_t burstUs=giveUpUs+200;                 // Room left for a burst: one never finished, and its words looked at.
constexpr int backTries=3;
constexpr UBaseType_t turnPriority=5,mathPriority=1;     // Above the loop and the card and under the radio's tasks for a turn; the loop's for the arithmetic.
// What a turn gathers and what is made of it, in external memory: the page's own transform, the sweep as it is
// taken, the gain, and the bursts of one turn until the radio is back.
// Bursts kept of one turn, at most: seven steps of eight, or thirteen of four. A turn that would hold more ends
// there and the sweep goes on in the next.
constexpr size_t keptMost=56;
struct Work {
    sp::Transform transform;
    sp::Sweep taking;
    sp::Gain gain;
    uint32_t kept[keptMost][samples];
    uint8_t got[burst::stepsMost];                       // Bursts that arrived, step by step.
};
// The loop's own, both: written by it alone, and `work` read by the task only in a round in which it holds
// (see `lent` and `taskHolds`).
static Work* work=nullptr;static lookout::SpectrumRoom* room=nullptr;
static SemaphoreHandle_t lock=nullptr;                   // Round `taking`: the task writes it, the loop copies it. Made once and kept.
// The two words between the loop and the task (burst::Rooms): `lent`, the loop's, the task may use `work`;
// `taskHolds`, the task's, it may be using it. Each is written whole and read whole, in the order all tasks
// see (the default of std::atomic): the proof at burst::Rooms leans on that. `roomsTaken` counts the
// takings, so that the task knows a new room from the one it had; `roomsHad` is for the cable's lines.
static std::atomic<bool> lent{false},taskHolds{false},roomsHad{false};
static std::atomic<uint32_t> roomsTaken{0};
static burst::Rooms roomsNow;                            // The loop's.
static std::atomic<bool> sweepOn{false},sweepAsk{false},sweepGo{false},sweepOver{false},turnDone{false},sweepStop{false},notBack{false},sweepSaid{false};
static std::atomic<bool> narrowDrop{false},blePause{true},bridgeHeld{false};
static std::atomic<uint32_t> sweepEach{burst::eachUnlessSaid},settleUs{burst::settleUnlessSaid},stepsAsked{burst::planOdd.count},edgeAsked{burst::edgeMost};
static std::atomic<uint32_t> sweepRateAsked{burst::sweepRate(S31_BURST_SWEEPS_PER_S)},sweepRateNow{burst::sweepRate(S31_BURST_SWEEPS_PER_S)},grantedAt{0};
static std::atomic<uint32_t> forgets{0},rows{0},rowsTaken{0};          // Sweeps finished, and the last of them the page took to draw.
// Counts for the cable. Since the start: the first three. Since the line before: the rest.
static std::atomic<uint32_t> notBackCount{0},setFailed{0},hopLongest{0};
static std::atomic<uint32_t> turns{0},refused{0},turnSumUs{0},turnWorstUs{0},sweepBursts{0},missed{0},stepsTaken{0},narrow{0},stopped{0},mathSumUs{0},blePaused{0},blePauseUsLongest{0};
static size_t stepAt=0,heldBursts=0,heldSteps=0;         // The next step to tune to; bursts and steps gathered and not yet reckoned.
// The cable asked for sweeps with no page.
static bool cableWants() {return on.load(std::memory_order_relaxed) && sweepOn.load(std::memory_order_relaxed);}
// Sweeps are wanted: by the cable's words, or by the page showing. For whoever has the rooms: the task in a
// round in which it holds, and the loop through wanting().
static bool wanted() {return cableWants() || (pageWants.load(std::memory_order_relaxed) && !pageGaveUp.load(std::memory_order_relaxed));}
// The loop's: wanted, and the rooms lent for it.
static bool wanting() {return roomsNow.lent() && wanted();}
static inline uint32_t us() {return static_cast<uint32_t>(esp_timer_get_time());}
// One move of the Wi-Fi radio, timed. True if it went.
static bool move(uint8_t channel,uint32_t& took) {
    const uint32_t from=us();
    const bool went=esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)==ESP_OK;
    took=us()-from;
    if(took>hopLongest.load(std::memory_order_relaxed))hopLongest.store(took,std::memory_order_relaxed);
    return went;
}
// One turn on the radio, in the task, the turn already given and the board already saying it is away: as many
// steps of the sweep as fit, and never more than one sweep. Only gathered here; reckon() makes the sweep of them.
static void turn(burst::Patience& patience,uint32_t ticksPerUs) {
    const uint32_t each=burst::sweepEach(sweepEach.load(std::memory_order_relaxed)),began=grantedAt.load(),settle=settleUs.load(std::memory_order_relaxed);
    const uint8_t meeting=ownradio::arbiter.meeting();
    const size_t count=work->taking.stepCount();
    const int fixed=gainAsked.load(std::memory_order_relaxed);
    const auto ended=[] {return sweepStop.load(std::memory_order_relaxed) || !wanted();};
    uint8_t at=meeting;bool left=false,over=false;uint32_t hop=moveUs;
    heldBursts=heldSteps=0;
    while(!over && heldSteps<count && heldSteps<burst::stepsMost) {
        const uint8_t channel=burst::channelOf(work->taking.centerAt(stepAt));
        const bool moves=channel!=at;
        if(ended()){stopped.fetch_add(1,std::memory_order_relaxed);break;}
        if(heldBursts+each>keptMost)break;
        if(!burst::fits(us()-began,(moves?hop:0)+settle+each*burstUs+hop,turnUs))break;
        uint8_t got=0;bool there=true;
        if(moves) {
            gainFree();                                      // Let go of the old step: the library sets the receiver up for each channel.
            left=true;
            uint32_t took;
            there=move(channel,took);
            hop=took>moveUs?took:moveUs;at=there?channel:0;
            if(!there)setFailed.fetch_add(1,std::memory_order_relaxed);
        }
        if(there) {
            const unsigned most=gainTableMost();
            work->gain.limits(most);
            gainHeld(std::min<unsigned>(fixed>0?static_cast<unsigned>(fixed):work->gain.value(),most));
            const uint32_t tuned=us();
            for(uint32_t gone=0;gone<settle;gone=us()-tuned) {
                if(settle-gone>=1500)vTaskDelay(1);else esp_rom_delay_us(settle-gone);
            }
            for(uint32_t i=0;i<each;++i) {
                if(ended() || !burst::fits(us()-began,burstUs+hop,turnUs)){over=true;break;}
                const bool whole=one(patience,ticksPerUs,false);
                sweepBursts.fetch_add(1,std::memory_order_relaxed);
                if(!whole){missed.fetch_add(1,std::memory_order_relaxed);continue;}
                uint32_t* to=work->kept[heldBursts++];       // Both cores run again: external memory may be written.
                for(uint32_t w=0;w<samples;++w)to[w]=kept[w];
                ++got;
            }
        }
        work->got[heldSteps++]=got;                          // Heard or not, the step is done.
        stepAt=(stepAt+1)%count;
    }
    // Back as it was found: the library's own gain, and the meeting channel on every path that tried a move.
    gainFree();
    if(left) {
        bool back=false;
        for(int i=0;i<backTries && !back;++i) {
            uint32_t took;
            back=move(meeting,took);
            if(!back)vTaskDelay(1);
        }
        if(!back){notBack.store(true);notBackCount.fetch_add(1,std::memory_order_relaxed);}   // The arbiter's own step goes on trying, and the board stays away.
    }
    const uint32_t took=us()-began;
    turns.fetch_add(1,std::memory_order_relaxed);turnSumUs.fetch_add(took,std::memory_order_relaxed);stepsTaken.fetch_add(heldSteps,std::memory_order_relaxed);
    if(took>turnWorstUs.load(std::memory_order_relaxed))turnWorstUs.store(took,std::memory_order_relaxed);
    // The turn given back: the loop says so to the arbiter at its next pass. One in which the radio was never
    // moved is handed back as not used, and the arbiter is not told the radio left.
    if(left)sweepOver.store(true);else ownradio::burstUnused.store(true);
    turnDone.store(true);
    outside();                                               // The words beyond the bursts, looked at once for the whole turn.
}
// The arithmetic for what the last turn gathered, in the order it was taken, at the loop's own priority.
static void reckon() {
    if(!heldSteps)return;
    const uint32_t from=us();
    vTaskPrioritySet(nullptr,mathPriority);
    const bool drop=narrowDrop.load(std::memory_order_relaxed),steer=gainAsked.load(std::memory_order_relaxed)<=0;
    size_t at=0;
    for(size_t step=0;step<heldSteps;++step) {
        for(uint8_t i=0;i<work->got[step];++i,++at) {
            const uint32_t* words=work->kept[at];
            const bool clipped=work->transform.run([words](size_t k,int& re,int& im){burst::sample(words[k],re,im);});
            const bool hump=burst::shape(work->transform).narrow;
            if(hump)narrow.fetch_add(1,std::memory_order_relaxed);
            if(hump && drop)continue;
            xSemaphoreTake(lock,portMAX_DELAY);
            work->taking.add(work->transform,clipped);
            xSemaphoreGive(lock);
        }
        xSemaphoreTake(lock,portMAX_DELAY);
        const bool row=work->taking.next();
        if(row && steer)work->gain.swept(work->taking.burstsTaken(),work->taking.burstsClipped());
        xSemaphoreGive(lock);
        if(row)rows.fetch_add(1);
    }
    heldBursts=heldSteps=0;
    vTaskPrioritySet(nullptr,turnPriority);
    mathSumUs.fetch_add(us()-from,std::memory_order_relaxed);
}
// The loop's own, between its passes: the page as last seen, and whether this board's Bluetooth listening is
// stopped for a turn (manager.cpp's ownble::step reads it, and starts the listening again once it is not).
static bool pageOpen=false,bleStopped=false,phoneNow=false,advertisingNow=false;static uint32_t rowsShown=0,pageRows=0;
[[maybe_unused]] static bool bleHeld() {return bleStopped;}
// The page is open: the phone link is off until it is left (manager.cpp, phone::step).
[[maybe_unused]] static bool holdsBridge() {return bridgeHeld.load(std::memory_order_relaxed);}
// It is there to be watched: the screen stays lit while it sweeps.
static std::atomic<bool> highNow{false};static uint32_t highRows=0;   // The page is on the band a node sweeps; rows of it taken.
static uint8_t highSaid() {
#ifdef S31_LENDING
    return lendrun::high::say.load(std::memory_order_relaxed);
#else
    return 0;
#endif
}
static bool watched() {return pageOpen && (pageWants.load(std::memory_order_relaxed) || highNow.load(std::memory_order_relaxed));}
// In the loop's task, every pass, after ownradio::step and SPECTRUM's: the page's side, then the sweep's side of
// the arbiter (burst::Guest, which ownradio::step asks for what the arbiter is told).
// The rooms had and given back, in the loop's task alone (burst::Rooms has the rule). Taken: both, the page told
// of its room before it draws again. Given: the page told its room is gone, then both freed.
static uint32_t sweptBefore=0;                           // Sweeps finished in rooms since given back: `sweeps` on the cable is since the start.
static bool takeRooms(lookout::LookoutApp& app) {
    void* workRoom=heap_caps_aligned_alloc(8,sizeof(Work),MALLOC_CAP_SPIRAM);
    void* pageRoom=heap_caps_aligned_alloc(8,sizeof(lookout::SpectrumRoom),MALLOC_CAP_SPIRAM);
    if(!workRoom || !pageRoom){heap_caps_free(workRoom);heap_caps_free(pageRoom);return false;}   // Not half.
    work=new(workRoom) Work;work->taking.plan(burst::plan(stepsAsked.load(std::memory_order_relaxed),edgeAsked.load(std::memory_order_relaxed)));
    room=new(pageRoom) lookout::SpectrumRoom;
    roomsTaken.fetch_add(1);
    app.spectrumRoom(room);
    return true;
}
static void giveRooms(lookout::LookoutApp& app) {
    app.spectrumRoom(nullptr);                               // First: the page keeps nothing that points into it.
    sweptBefore+=work->taking.sweeps();
    room->~SpectrumRoom();work->~Work();
    heap_caps_free(room);heap_caps_free(work);
    room=nullptr;work=nullptr;
}
static void rooms(lookout::LookoutApp& app,bool open,bool painting) {
    burst::Rooms::Now n;
    n.page=open;n.cable=made.load(std::memory_order_relaxed) && cableWants();
    n.turn=ownradio::burstBusy.load(std::memory_order_relaxed) || sweepGo.load() || sweepAsk.load(std::memory_order_relaxed) || ownradio::burstGuest.busy();
    n.taskHolds=taskHolds.load();                            // Read after the pass that said "lent no more": the store is at this function's end.
    n.painting=painting;n.away=ownradio::away();
    switch(roomsNow.step(n)) {
    case burst::Rooms::Do::Take: roomsNow.took(takeRooms(app));break;
    case burst::Rooms::Do::Give: giveRooms(app);break;
    default: break;
    }
    lent.store(roomsNow.lent());                             // After `work` is there, and passes before it is freed.
    roomsHad.store(roomsNow.had(),std::memory_order_relaxed);
}
static void step(uint32_t now,lookout::LookoutApp& app,bool painting) {
    (void)now;
    if(offered.load(std::memory_order_relaxed)) {
        auto& page=app.spectrum();
        const bool open=app.spectrumOpen();
        rooms(app,open,painting);
        const bool none=!roomsNow.had() && roomsNow.refused();                 // Asked for at this opening and not to be had.
        if(open && !pageOpen){pageGaveUp.store(false,std::memory_order_relaxed);rowsShown=rows.load();rowsTaken.store(rowsShown);}   // Opened anew: tried again, and sweeps from an earlier visit are not this one's.
        pageOpen=open;
        // The phone link first (see the top of this file).
        bool connected=false,advertising=false,bridgeSet=false;
#ifdef S31_BLE
        {const auto link=skateboard::platform::esp32s31::BleBridge::stats();connected=link.connected;advertising=link.enabled;bridgeSet=app.settings().bridge();}
#endif
        phoneNow=connected;advertisingNow=advertising;
        bridgeHeld.store((open && !none) || ownradio::burstBusy.load(std::memory_order_relaxed),std::memory_order_relaxed);   // Held till a turn in hand is over. Not for a page with no room.
        bool high=false;
#ifdef S31_LENDING
        // The other band: no burst of this board's, a node's rows. Its own Sweep, in external memory, had once.
        high=open && !none && page.band()==1;
        static sp::Sweep* highSweep=nullptr;static bool wasHigh=false,highFresh=false;static uint32_t highForgot=0;
        if(high && !highSweep){if(void* at=heap_caps_calloc(1,sizeof(sp::Sweep),MALLOC_CAP_SPIRAM))highSweep=new(at) sp::Sweep(1);}
        if(high && !wasHigh && highSweep){highSweep->start(1);highFresh=false;highForgot=page.forgets();lendrun::high::Row gone;while(lendrun::high::next(gone)){}}
        wasHigh=high;
        lendrun::high::wanted.store(high && highSweep && !page.onHold(),std::memory_order_relaxed);
        highNow.store(high && highSweep && !page.onHold(),std::memory_order_relaxed);
        if(high && highSweep) {
            if(const uint32_t f=page.forgets();f!=highForgot){highForgot=f;highSweep->forgetHeld();highFresh=true;}
            // One at a time, spaced as they come (src/manager_row_pace.h).
            static uint32_t highDrawnAt=0;static lookout::manager::RowPace highPace;
            highPace.came(lendrun::high::taken.load(std::memory_order_relaxed),now);
            const uint32_t gap=highPace.gap(lendrun::high::waiting());
            lendrun::high::Row r;
            if(now-highDrawnAt>=gap && lendrun::high::next(r)) {
                highDrawnAt=now;
                if(highSweep->row(r.levels,0,r.count,r.quietTenths)){highFresh=true;++highRows;}
            }
            if(highFresh && roomsNow.had() && !painting){highFresh=false;page.row(*highSweep);++pageRows;}
        }
#endif
        if(open) {
            const char* highWords=nullptr;
#ifdef S31_LENDING
            {using Say=lookout::lend::Follow::Say;const auto said=static_cast<Say>(highSaid());
             if(high && !page.onHold())highWords=said==Say::NoNode?"NO NODE TO LEND":said==Say::GivenBack?"NODE GIVEN BACK: LEAVE AND OPEN AGAIN":said==Say::Sitting?nullptr:"ASKING A NODE";}
#endif
            page.trouble(none?"NO MEMORY":high?highWords:pageGaveUp.load(std::memory_order_relaxed)?"THE RADIO GAVE NO BURST":connected?"PHONE LINK CLOSING":nullptr);
            page.note(high?"SWEPT BY A NODE":bridgeSet?"PHONE LINK PAUSED":"ALERTS STAY ON");
        } else page.trouble(nullptr);                        // Nothing said of the last visit at the next one's first frame.
        forgets.store(page.forgets(),std::memory_order_relaxed);
        pageWants.store(open && !high && !connected && !advertising && !page.onHold() && made.load(std::memory_order_relaxed),std::memory_order_relaxed);
        // A finished sweep to the page. Not while a frame is being drawn: its strips would not agree.
        if(const uint32_t n=rows.load();open && roomsNow.had() && !painting && n!=rowsShown) {
            rowsShown=n;
            xSemaphoreTake(lock,portMAX_DELAY);
            page.row(work->taking);
            xSemaphoreGive(lock);
            rowsTaken.store(n);++pageRows;
        }
    }
    const bool over=sweepOver.exchange(false);
    if(over && notBack.exchange(false))ownradio::where=0;   // Nowhere known: the arbiter's step puts it back, and counts it.
    if(turnDone.exchange(false))bleStopped=false;           // The listening begins again at the loop's next look at it.
    const bool stop=ownradio::keptNow || ownradio::finding.load(std::memory_order_relaxed);
    sweepStop.store(stop,std::memory_order_relaxed);         // Kept, or FIND is following something: the turn in hand ends, and none begins.
    const bool may=!stop && !ownradio::sweepWanted && !ownradio::guestBusy.load(std::memory_order_relaxed);             // And SPECTRUM's readings first.
    // Asked of the arbiter only while a turn is due and still wanted: with sweeps off, nothing.
    // Never beside a phone link or its advertising, whoever wants the sweep: the cable too.
    const bool wants=wanting() && sweepAsk.load(std::memory_order_relaxed) && !held() && !phoneNow && !advertisingNow;
    if(!ownradio::burstGuest.step(wants,ownradio::burstGranted,may,over))return;
    // The radio is the sweep's from here: said to the arbiter at its next pass, and what the board would tell
    // handhelds is held from this moment, before the task has moved anything.
    const uint32_t granted=us();
    ownradio::awayNow.store(true,std::memory_order_relaxed);
#ifdef S31_BLE
    // This board's own Bluetooth listening stopped for the turn, here in the loop's task where it is always
    // started and stopped, and before the task is told to go: part of the turn's time, and counted.
    if(blePause.load(std::memory_order_relaxed)) {
        using skateboard::platform::esp32s31::BleListen;
        const bool was=BleListen::counts().listening;
        BleListen::window(0);BleListen::step();
        bleStopped=true;
        if(was) {
            blePaused.fetch_add(1,std::memory_order_relaxed);
            if(const uint32_t took=us()-granted;took>blePauseUsLongest.load(std::memory_order_relaxed))blePauseUsLongest.store(took,std::memory_order_relaxed);
        }
    }
#endif
    // Busy said first: the task, which may run between these two, must not see neither and ask again.
    ownradio::burstBusy.store(true,std::memory_order_relaxed);
    sweepAsk.store(false,std::memory_order_relaxed);
    grantedAt.store(granted);sweepGo.store(true);
}
static void serve(void*) {
    burst::Pace pace(rateAsked.load()),sweepPace(sweepRateAsked.load());
    burst::Patience patience;
    const uint32_t ticksPerUs=esp_rom_get_cpu_ticks_per_us();
    for(uint32_t i=0;i<keptWords;++i)kept[i]=burst::marker;
    bool was=false,wasSweeping=false,waiting=false;uint32_t forgot=0,waitFrom=0,planSteps=burst::planOdd.count,planEdge=burst::edgeMost,roomsKnown=0;
    for(;;) {
        vTaskDelay(1);
        // The rooms (burst::Rooms). Here the task has no turn in hand, is outside the arithmetic and has no
        // lock: it says it holds, THEN reads whether they are lent, and only then may this round touch `work`.
        // Not lent: it says it holds nothing, and from that word on the loop may free them.
        bool holds=false;
        if(lent.load()){taskHolds.store(true);holds=lent.load();}
        if(!holds)taskHolds.store(false);
        if(holds) {
            // Another room than the last: its sweep begins at its first step, nothing is owed it from the page's
            // CLEAR, and its plan is given it anew below, before a turn is asked for it.
            if(const uint32_t taken=roomsTaken.load();taken!=roomsKnown) {
                roomsKnown=taken;stepAt=0;heldBursts=heldSteps=0;forgot=forgets.load(std::memory_order_relaxed);planSteps=0;
            }
        }
#ifndef S31_RECORD
        {static bool begun=false;if(!begun && esp_timer_get_time()>=30000000){begun=true;on.store(true);}}   // Nothing reads the cable in this build.
#endif
        const bool now=on.load(std::memory_order_relaxed);
        if(now && !was){pace.rest();patience.rest();}
        was=now;
        if(const uint32_t rate=rateAsked.load(std::memory_order_relaxed);rate!=pace.rate()){pace.rate(rate);rateNow.store(pace.rate(),std::memory_order_relaxed);}
        if(const uint32_t rate=sweepRateAsked.load(std::memory_order_relaxed);rate!=sweepPace.rate()){sweepPace.rate(rate);sweepRateNow.store(sweepPace.rate(),std::memory_order_relaxed);}
        const bool sweeping=holds && wanted();
        if(sweeping && !wasSweeping){sweepPace.rest();patience.rest();}
        if(!sweeping && wasSweeping)pace.rest();
        wasSweeping=sweeping;
        if(sweepGo.exchange(false)) {                       // A turn given: used, or given straight back as not used.
            if(sweeping){turn(patience,ticksPerUs);reckon();}
            else {ownradio::burstUnused.store(true);turnDone.store(true);}
            stackLeft.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),std::memory_order_relaxed);
            continue;
        }
        if(sweeping) {
            // Between turns: the steps the cable asked for, and CLEAR on the page.
            if(const uint32_t n=stepsAsked.load(std::memory_order_relaxed),r=edgeAsked.load(std::memory_order_relaxed);n!=planSteps || r!=planEdge) {
                planSteps=n;planEdge=r;
                xSemaphoreTake(lock,portMAX_DELAY);work->taking.plan(burst::plan(n,r));xSemaphoreGive(lock);
                stepAt=0;
            }
            if(const uint32_t f=forgets.load(std::memory_order_relaxed);f!=forgot){forgot=f;xSemaphoreTake(lock,portMAX_DELAY);work->taking.forgetHeld();xSemaphoreGive(lock);}
            // No turn is asked that would end a sweep the page could not draw: it waits here, half a second at
            // the most, until the page has taken the last one.
            if(pageWants.load(std::memory_order_relaxed) && rows.load()!=rowsTaken.load()) {
                if(!waiting){waiting=true;waitFrom=us();}
                if(us()-waitFrom<500000)continue;
            } else waiting=false;
            if(!sweepPace.due(esp_timer_get_time()))continue;
            // Not begun: the last asking never given, or something else has the radio or the board's attention.
            if(sweepAsk.load(std::memory_order_relaxed) || ownradio::burstBusy.load(std::memory_order_relaxed)){refused.fetch_add(1,std::memory_order_relaxed);continue;}
            if(held()){refused.fetch_add(1,std::memory_order_relaxed);skipped.fetch_add(1,std::memory_order_relaxed);continue;}
            sweepAsk.store(true);
            continue;
        }
        sweepAsk.store(false,std::memory_order_relaxed);
        if(!now || !pace.due(esp_timer_get_time()))continue;
        if(held()){skipped.fetch_add(1,std::memory_order_relaxed);continue;}
        if(const int step=gainAsked.load(std::memory_order_relaxed);step>0)gainHeld(static_cast<unsigned>(step));
        const bool whole=one(patience,ticksPerUs,true);
        gainFree();
        if(whole && bands) {
            if(clearAsked.exchange(false))bands->clear();
            bands->add(kept,samples);
            bandPeak.store(bands->peak(),std::memory_order_relaxed);
        }
        stackLeft.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),std::memory_order_relaxed);
    }
}
static unsigned dma(int what) {
    const uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
    return static_cast<unsigned>(what==0?heap_caps_get_free_size(caps):what==1?heap_caps_get_minimum_free_size(caps):heap_caps_get_largest_free_block(caps));
}
// Once the radio is up and the pages are made. `linked`: the node link is listening. With the task made and its
// memory had, SPECTRUM in the menu is the handheld's page, swept from here.
static void start(bool linked,lookout::LookoutApp& app) {
    const uint32_t before=reached;reached=0;
    if(linked) {
        if(void* at=heap_caps_calloc(1,sizeof(burst::Bands),MALLOC_CAP_SPIRAM)){bands=new(at) burst::Bands;bands->begin();}
        // The lock for good. The sweep's and the page's rooms are had when the page is opened (rooms(), above).
        lock=xSemaphoreCreateMutex();
        // On the core the probe's ran on, the radio's own; above the loop and the card, under the radio's tasks.
        made.store(xTaskCreateStaticPinnedToCore(serve,"burst",sizeof stack,nullptr,turnPriority,stack,&taskRoom,0)!=nullptr);
        if(made.load() && lock) {
            offered.store(true);
#ifdef S31_LENDING
            app.spectrum().lowOnly(false);                  // This chip has 2.4 GHz alone, and 5 GHz is swept by a node lent for it (manager_lend_run.h).
#else
            app.spectrum().lowOnly(true);                   // This chip has 2.4 GHz alone.
#endif
            app.spectrum().roomLater(true);                 // On the menu with no room yet.
            app.spectrumRoom(nullptr);                      // And the menu made again with it.
        }
    }
#ifdef S31_RECORD
    const int cable=1;
#else
    const int cable=0;
#endif
    std::printf("S31BURST,start,made=%d,kept_bytes=%u,samples=%u,per_s=%lu,bands=%d,cable=%d,reset=%d,reached=%lu,dma_free=%u,dma_low=%u,dma_largest=%u\n",made.load(),
                static_cast<unsigned>(S31_BURST_KEEP_TO-S31_BURST_KEEP_FROM),static_cast<unsigned>(samples),(unsigned long)rateNow.load(),bands!=nullptr,cable,
                static_cast<int>(esp_reset_reason()),(unsigned long)before,dma(0),dma(1),dma(2));
    std::printf("S31SWEEP,start,page=%d,room_bytes=%u,work_bytes=%u,picture_wide=%d,steps_a_sweep=%u,edge_mhz=%lu,bursts_a_step=%lu,settle_us=%lu,turns_per_s=%lu,gain_fixed=%d,ble_pause=%d\n",offered.load(),
                static_cast<unsigned>(sizeof(lookout::SpectrumRoom)),static_cast<unsigned>(sizeof(Work)),lookout::SpectrumTerrain::mostWide,static_cast<unsigned>(stepsAsked.load()),
                (unsigned long)edgeAsked.load(),(unsigned long)sweepEach.load(),(unsigned long)settleUs.load(),(unsigned long)sweepRateNow.load(),gainAsked.load(),blePause.load());
}
// Every ten seconds, from the loop. `band_peak`: the loudest of 32 bands over the whole bursts taken by the clock since the last line, -1 with none.
static void line() {
    std::printf("S31BURST,on=%d,taken=%lu,whole=%lu,unfinished=%lu,gave_up=%lu,marker_left=%lu,wrote_outside=%lu,stop_us_longest=%lu,stop_us_last=%lu,skipped=%lu,band_peak=%d,"
                "rate=%lu,dma_free=%u,dma_low=%u,dma_largest=%u,stack_left=%lu,outside_look_us=%lu\n",on.load(),(unsigned long)taken.load(),(unsigned long)whole.load(),(unsigned long)unfinished.load(),(unsigned long)gaveUp.load(),
                (unsigned long)markerLeft.load(),(unsigned long)wroteOutside.load(),(unsigned long)stopLongest.load(),(unsigned long)stopLast.load(),(unsigned long)skipped.load(),
                bandPeak.exchange(-1),(unsigned long)rateNow.load(),dma(0),dma(1),dma(2),(unsigned long)stackLeft.load(),(unsigned long)outsideLookUs.load());
    if(made.load() && !ownradio::burstBusy.load(std::memory_order_relaxed))outside(0);   // With no burst in hand: what something else wrote.
    {const uint32_t n=strayNoted.load();std::printf("S31STRAY,idle=%lu,noted=%lu",(unsigned long)wroteIdle.load(),(unsigned long)n);
     for(uint32_t i=0;i<n;++i)std::printf(",w%lu=%lu/k%03lx/t%lu/b%lu",(unsigned long)i,(unsigned long)strayAt[i].load(),(unsigned long)strayKind[i].load(),(unsigned long)strayMs[i].load(),(unsigned long)strayBy[i].load());
     std::printf("\n");}
    clearAsked.store(true,std::memory_order_relaxed);
    // The sweep's own line, while sweeps are wanted or the page is open and once more after: counts and times only.
    // With no rooms the sweep's own figures read nought; `sweeps` is since the start whatever rooms they were in.
    const bool sweeping=wanting(),asked=sweeping || pageOpen || cableWants() || roomsNow.had();
    if(!offered.load(std::memory_order_relaxed) || (!asked && !sweepSaid.load()))return;
    sweepSaid.store(asked);
    unsigned swept=sweptBefore,clipped=0,of=0,mhz=0,db=0,count=0,gainNow=0;int quiet=0;
    if(work) {
        xSemaphoreTake(lock,portMAX_DELAY);
        const auto& s=work->taking;
        size_t best=0;for(size_t c=0;c<s.band().cells();++c)if(s.held(c)>s.held(best))best=c;
        swept+=s.sweeps();clipped=s.burstsClipped();of=s.burstsTaken();mhz=s.band().cellMHz(best);db=s.held(best);count=static_cast<unsigned>(s.stepCount());quiet=s.quietTenths();
        xSemaphoreGive(lock);
        gainNow=work->gain.value();
    }
    const uint32_t n=turns.exchange(0),sum=turnSumUs.exchange(0),stepped=stepsTaken.exchange(0);
    const auto& guest=ownradio::burstGuest.counts();
    std::printf("S31SWEEP,open=%d,sweeping=%d,sweeps=%u,turns=%lu,refused=%lu,turn_ms=%lu,turn_worst_ms=%lu,bursts=%lu,missed=%lu,clipped=%u/%u,gain=%u,gain_most=%u,gain_fixed=%d,quiet=%d,"
                "loudest_mhz=%u,loudest_db=%u,not_back=%lu,set_failed=%lu,away_ms=%lu,hop_us_longest=%lu,steps_a_turn_tenths=%lu,steps_a_sweep=%u,edge_mhz=%lu,bursts_a_step=%lu,settle_us=%lu,turns_per_s=%lu,"
                "ble_pause=%d,ble_paused=%lu,ble_pause_us_longest=%lu,narrow=%lu,narrow_drop=%d,stopped=%lu,math_ms=%lu,rows=%lu,rows_shown=%lu,phone=%d,advertising=%d,bridge_held=%d,gave_up=%d,"
                "turns_taken=%lu,turns_lapsed=%lu,turns_unused=%lu,rooms=%d,room_takes=%lu,room_gives=%lu,room_refused=%lu\n",
                pageOpen,sweeping,swept,(unsigned long)n,(unsigned long)refused.exchange(0),(unsigned long)(n?sum/n/1000:0),(unsigned long)(turnWorstUs.exchange(0)/1000),
                (unsigned long)sweepBursts.exchange(0),(unsigned long)missed.exchange(0),clipped,of,gainNow,gainTableMost(),gainAsked.load(),quiet,mhz,db,
                (unsigned long)notBackCount.load(),(unsigned long)setFailed.load(),(unsigned long)(sum/1000),(unsigned long)hopLongest.exchange(0),(unsigned long)(n?stepped*10/n:0),count,
                (unsigned long)edgeAsked.load(),(unsigned long)sweepEach.load(),(unsigned long)settleUs.load(),(unsigned long)sweepRateNow.load(),blePause.load(),(unsigned long)blePaused.exchange(0),
                (unsigned long)blePauseUsLongest.exchange(0),(unsigned long)narrow.exchange(0),narrowDrop.load(),(unsigned long)stopped.exchange(0),(unsigned long)(mathSumUs.exchange(0)/1000),
                (unsigned long)rows.load(),(unsigned long)pageRows,phoneNow,advertisingNow,holdsBridge(),pageGaveUp.load(),
                (unsigned long)guest.taken,(unsigned long)guest.lapsed,(unsigned long)guest.unused,
                roomsNow.had(),(unsigned long)roomsNow.counts().takes,(unsigned long)roomsNow.counts().gives,(unsigned long)roomsNow.counts().refused);
}
}
