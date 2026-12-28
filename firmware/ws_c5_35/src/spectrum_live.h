// SPECTRUM while Lookout runs: the radio side of src/spectrum_app.h. Included by main.cpp after
// the run loop.
//
// The radio is the one the scans use. While the page is open a task of its own borrows it for a
// few tens of milliseconds at a time (Skateboard's radio_guest.h): the Wi-Fi scan finishes the
// channel it is on and waits, the Bluetooth scan stops, the sweep takes a few steps, and the
// radio goes back to the channel it was on. So alerts, the recording and the nodes carry on,
// each hearing a little less while the page is open; with the page closed nothing here runs.
//
// Not beside a phone. A Bluetooth link, or the advertising for one, has the radio booked at set
// moments, and a turn taken across one stops the board (seen on a handheld, 2026-12-17: twice within
// half a minute of the page opening with a phone connected). So the page sweeps only with the
// phone link down and its advertising off: while it is open the bridge is switched off, which stops
// the advertising and ends a phone's link (2026-12-18: no waiting on the phone).
// It sweeps once both are down, and the bridge comes back when the page is left.
//
// For the 0.1 ms of a burst the radio shuts everything out of 0x40820000 to 0x40840000. So the
// burst is taken with interrupts off, by a task whose stack and control block lie outside that
// block (in the chip's low-power memory when it has room), and the 2 KB the samples land in are
// kept out of the heap. A turn only gathers bursts; the arithmetic is done on the copies after the
// radio has been given back.
#include "iq_capture.h"
#include <heap_memory_layout.h>
SOC_RESERVE_MEMORY_REGION(0x40830000,0x40830800,lookout_iq);

namespace spectrumlive {
namespace sp=lookout::spectrum;
constexpr size_t burstsMost=4,stepsMost=16;             // The most bursts of a step, and steps of a turn.
constexpr uintptr_t shutFrom=0x40820000,shutTo=0x40840000;
// A turn's length. With nodes the radio must be back on their channel before they give up on a
// frame (six tries, about 90 ms): well under that. Alone, only the scan's own pass is lengthened.
static uint16_t turnWithNodesMs=40,turnAloneMs=80,settleUs=2000;
static uint16_t restLeastMs=60;
static uint8_t burstsAStep=4,backWay=1;
static bool pace=true;
// Lent to a board that manages (lent_run.h): the same task sweeps 5 GHz for it, or sits on one channel and listens. Nothing
// but that board is waited for on the meeting channel then and the Wi-Fi scan is held, so a turn follows the last one's
// arithmetic at once. One burst a step, where a lent node takes two: a row in half the time, for about 0.4 dB more spread
// a place (measured on a node). No settle to speak of, as on the node.
static std::atomic<bool> lentSweep{false};static std::atomic<uint8_t> lentSit{0};
static std::atomic<bool> air{false};                    // Whose the radio is while lent: a turn's, or a frame's on its way out. Never both.
static void (*lentRow)()=nullptr;                   // A row is whole: hand it over, from this task.
constexpr uint16_t lentTurnMs=60,lentRestMs=30,lentStayMs=120,lentSettleUs=250;constexpr uint8_t lentBursts=1;
static void (*lentHeard)(void* packet,int type)=nullptr;static void (*lentStayed)(uint32_t ms)=nullptr;
static bool takeAir(uint32_t waitMs) {for(uint32_t i=0;air.exchange(true);++i){if(i>=waitMs)return false;vTaskDelay(1);}return true;}

struct Work {
    sp::Transform transform;
    sp::Sweep taking;
    sp::Gain gain;
    uint32_t kept[stepsMost*burstsMost][sp::burstSamples];
    uint8_t got[stepsMost*burstsMost];                   // Bursts that arrived, step by step.
};
static Work* work=nullptr;static lookout::SpectrumRoom* room=nullptr;
static SemaphoreHandle_t lock=nullptr;                   // Round `taking`: the task writes it, the run loop copies it.
static std::atomic<bool> wanted{false},hold{false};
static bool bridgeHeld=false;                           // The page is open: the bridge is off until it is left.
static bool holdsBridge() {return bridgeHeld;}
static std::atomic<uint8_t> band{0};
static std::atomic<uint32_t> forgets{0},rows{0},taken{0};   // Sweeps finished, and the last of them the page took to draw.
// Counts for the serial line, since it was last printed.
static std::atomic<uint32_t> turns{0},refusedTurns{0},missed{0},bursts{0},worstShutUs{0},turnSumMs{0},worstTurnMs{0},notBack{0},stackLeft{0};
static std::atomic<uint32_t> mathLeastUs{0},mathSumMs{0},waitedMs{0};   // A burst's arithmetic at its quickest; a sweep's arithmetic and its wait for the page, summed.
static size_t stepAt=0,held=0,heldSteps=0;             // The next step to tune to; bursts and steps gathered and not yet reckoned.
static uintptr_t stackAt=0;

// The arithmetic for what the last turn gathered, in the order it was taken.
static void reckon() {
    size_t burst=0;const uint32_t began=millis();
    for(size_t step=0;step<heldSteps;++step) {
        for(size_t i=0;i<work->got[step];++i,++burst) {
            const uint32_t* words=work->kept[burst];const uint32_t from=micros();
            const bool clipped=work->transform.run([words](size_t k,int& re,int& im){iq::sample(words[k],re,im);});
            xSemaphoreTake(lock,portMAX_DELAY);
            work->taking.add(work->transform,clipped);
            xSemaphoreGive(lock);
            if(const uint32_t took=micros()-from,least=mathLeastUs.load();!least || took<least)mathLeastUs.store(took);
        }
        xSemaphoreTake(lock,portMAX_DELAY);
        const bool row=work->taking.next();
        if(row)work->gain.swept(work->taking.burstsTaken(),work->taking.burstsClipped());
        xSemaphoreGive(lock);
        if(row)rows.fetch_add(1);
    }
    held=heldSteps=0;mathSumMs.fetch_add(millis()-began);
}
// One turn on the radio: as many steps of the sweep as fit, and never more than one sweep.
// Returns the milliseconds the radio was away from the scans.
static uint32_t turn(bool withNodes,bool lent) {
    static portMUX_TYPE shut=portMUX_INITIALIZER_UNLOCKED;
    auto& guest=c5::RadioGuest::shared();
    if(!guest.begin(c5::RadioTurns::shared(),1500,[]{vTaskDelay(1);})){refusedTurns.fetch_add(1);vTaskDelay(pdMS_TO_TICKS(20));return 0;}
    const uint32_t from=millis(),budget=lent?lentTurnMs:withNodes?turnWithNodesMs:turnAloneMs,settle=lent?lentSettleUs:settleUs;
    const uint8_t each=lent?lentBursts:burstsAStep;
    uint8_t channel=0;wifi_second_chan_t second=WIFI_SECOND_CHAN_NONE;esp_wifi_get_channel(&channel,&second);
    const sp::Band& b=work->taking.band();
    const size_t most=std::min<size_t>(lent?stepsMost*burstsMost/each:stepsMost,b.steps());
    do {
        iq::tune(b.centerMHz(stepAt),work->gain.value());
        work->gain.limits(iq::gainMost());
        const uint32_t tuned=micros();
        for(uint32_t gone=0;gone<settle;gone=micros()-tuned) {
            if(settle-gone>=1500)vTaskDelay(1);else delayMicroseconds(settle-gone);
        }
        uint8_t got=0;
        for(size_t i=0;i<each;++i) {
            portENTER_CRITICAL(&shut);
            const uint32_t at=micros();const bool arrived=iq::take(sp::burstSamples);const uint32_t took=micros()-at;
            portEXIT_CRITICAL(&shut);
            bursts.fetch_add(1);
            if(took>worstShutUs.load())worstShutUs.store(took);
            if(arrived){iq::keep(work->kept[held++],sp::burstSamples);++got;}else missed.fetch_add(1);
        }
        work->got[heldSteps++]=got;                      // Heard or not, the step is done.
        stepAt=(stepAt+1)%b.steps();
    } while(heldSteps<most && millis()-from<budget);
    // Back as it was found: the library's own gain, and the channel the scans left the radio on.
    iq::release();
    const uint8_t home=channel && !lent?channel:1;         // Lent: the meeting channel, whatever the scan was held on.
    if(backWay==2)esp_wifi_set_channel(home==1?6:1,WIFI_SECOND_CHAN_NONE);
    if(esp_wifi_set_channel(home,WIFI_SECOND_CHAN_NONE)!=ESP_OK)notBack.fetch_add(1);
    const uint32_t took=millis()-from;
    guest.end(took);
    turns.fetch_add(1);turnSumMs.fetch_add(took);
    if(took>worstTurnMs.load())worstTurnMs.store(took);
    return took;
}
// One stay on another channel, listening, for the board this one is lent to.
static void stay(uint8_t channel) {
    auto& guest=c5::RadioGuest::shared();
    if(!guest.begin(c5::RadioTurns::shared(),1500,[]{vTaskDelay(1);})){refusedTurns.fetch_add(1);vTaskDelay(pdMS_TO_TICKS(20));return;}
    const uint32_t from=millis();
    guest.hear(lentHeard);
    if(esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)==ESP_OK){vTaskDelay(pdMS_TO_TICKS(lentStayMs));if(lentStayed)lentStayed(lentStayMs);}
    guest.hear(nullptr);
    if(esp_wifi_set_channel(1,WIFI_SECOND_CHAN_NONE)!=ESP_OK)notBack.fetch_add(1);
    guest.end(millis()-from);
}
static void task(void*) {
    bool was=false;uint32_t forgot=0;
    for(;;) {
        const uint8_t sit=lentSit.load();
        const bool go=sit || (wanted.load() && !hold.load());
        if(go!=was){c5::RadioGuest::shared().open(go);was=go;}
        if(!go){vTaskDelay(pdMS_TO_TICKS(50));continue;}
        if(sit){if(takeAir(60)){stay(sit);air.store(false);}vTaskDelay(pdMS_TO_TICKS(lentRestMs));continue;}
        if(const uint8_t b=band.load();b!=work->taking.bandIndex()) {
            xSemaphoreTake(lock,portMAX_DELAY);work->taking.start(b);xSemaphoreGive(lock);
            stepAt=0;
        }
        if(const uint32_t f=forgets.load();f!=forgot){forgot=f;xSemaphoreTake(lock,portMAX_DELAY);work->taking.forgetHeld();xSemaphoreGive(lock);}
        const bool withNodes=nodes::on,lent=lentSweep.load();
        if(lent && !takeAir(60))continue;
        const uint32_t away=turn(withNodes,lent),back=millis(),had=rows.load();
        if(lent)air.store(false);
        reckon();
        if(lent && rows.load()!=had){if(lentRow)lentRow();taken.store(rows.load());}
        stackLeft.store(uxTaskGetStackHighWaterMark(nullptr));
        // The scans' turn, the arithmetic above being part of it. With nodes the radio sits on
        // their channel between the scan's short passes, and they get twice as long there as the
        // sweep took; alone, the next channel scan is the rest, and it is let in first.
        const uint32_t rest=lent?lentRestMs:withNodes?std::max<uint32_t>(restLeastMs,2*away):15,gone=millis()-back;
        vTaskDelay(pdMS_TO_TICKS(gone<rest?rest-gone:1));
        // No sweep is begun that the page could not draw: it waits here until the page has taken
        // the last one, so every sweep is seen, they come evenly, and the radio is left alone meanwhile.
        const uint32_t waitFrom=millis();
        while(pace && rows.load()!=taken.load() && wanted.load() && !hold.load() && millis()-waitFrom<500)vTaskDelay(2);
        waitedMs.fetch_add(millis()-waitFrom);
    }
}
// Memory the radio's block does not reach: the low-power memory first, else wherever the heap has some.
static void* outside(size_t bytes) {
    if(void* p=heap_caps_malloc(bytes,MALLOC_CAP_RTCRAM))return p;
    void* tried[24];size_t n=0;void* found=nullptr;
    while(!found && n<24) {
        void* p=heap_caps_malloc(bytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);if(!p)break;
        const auto at=reinterpret_cast<uintptr_t>(p);
        if(at>=shutTo || at+bytes<=shutFrom)found=p;else tried[n++]=p;
    }
    while(n)heap_caps_free(tried[--n]);
    return found;
}
// Once, with Wi-Fi up. Without all of it the menu has no SPECTRUM.
static void begin() {
    static constexpr size_t stackBytes=4096;
    lock=xSemaphoreCreateMutex();
    void* workRoom=heap_caps_aligned_alloc(8,sizeof(Work),MALLOC_CAP_SPIRAM);
    void* pageRoom=heap_caps_aligned_alloc(8,sizeof(lookout::SpectrumRoom),MALLOC_CAP_SPIRAM);
    auto* stack=static_cast<StackType_t*>(outside(stackBytes));
    auto* control=static_cast<StaticTask_t*>(outside(sizeof(StaticTask_t)));
    const bool ok=lock && workRoom && pageRoom && stack && control;
    stackAt=reinterpret_cast<uintptr_t>(stack);
    Serial.printf("SPECTRUM,ready=%d,stack=%08x,control=%08x,internal_free=%u\n",ok,unsigned(stackAt),
                  unsigned(reinterpret_cast<uintptr_t>(control)),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    if(!ok)return;
    work=new(workRoom) Work;room=new(pageRoom) lookout::SpectrumRoom;
    if(!xTaskCreateStatic(task,"spectrum",stackBytes,nullptr,1,stack,control))return;
    theScreen().spectrumRoom(room);
}
#ifdef LOOKOUT_SPECTRUM_BENCH
// Bench only: the page opened and closed by itself, so the scans' lines can be read with it open
// and shut and nobody at the board. A minute shut, a minute on 2.4 GHz, a minute on 5 GHz.
static void bench() {
    using K=lookout::LookoutApp;
    static int was=-1;
    const int stage=static_cast<int>((millis()/60000)%3);
    if(stage==was || theRuntime().busy())return;
    was=stage;
    if(stage==0){if(theScreen().spectrumOpen())theRuntime().apply(K::BarHome);}
    else {
        if(!theScreen().spectrumOpen()){theRuntime().apply(K::BarHome);theRuntime().apply(K::OpenMenu);theRuntime().apply(K::MenuBase+3);}
        theRuntime().apply(stage==2?lookout::SpectrumPage::High:lookout::SpectrumPage::Low);
    }
    Serial.printf("SPECTRUM,bench_stage=%d,open=%d,stack=%08x,low_power_free=%u,low_power_low=%u\n",stage,theScreen().spectrumOpen(),unsigned(stackAt),
                  unsigned(heap_caps_get_free_size(MALLOC_CAP_RTCRAM)),unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_RTCRAM)));
}
// `spec turn MS`, `spec alone MS`, `spec settle US`, `spec bursts N`, `spec back 1|2`, `spec rest MS`, `spec nodes 0|1`.
static void commands() {
    static char line[32];static size_t have=0;
    for(unsigned budget=0;budget<32 && Serial.available();++budget) {
        const int c=Serial.read();
        if(c!='\n'){if(c!='\r' && have<sizeof line-1)line[have++]=static_cast<char>(c);continue;}
        line[have]=0;have=0;
        int n=0;
        if(std::sscanf(line,"spec turn %d",&n)==1 && n>0)turnWithNodesMs=static_cast<uint16_t>(n);
        else if(std::sscanf(line,"spec alone %d",&n)==1 && n>0)turnAloneMs=static_cast<uint16_t>(n);
        else if(std::sscanf(line,"spec settle %d",&n)==1 && n>=0)settleUs=static_cast<uint16_t>(n);
        else if(std::sscanf(line,"spec bursts %d",&n)==1 && n>0)burstsAStep=static_cast<uint8_t>(std::min<int>(n,burstsMost));
        else if(std::sscanf(line,"spec back %d",&n)==1 && n>0)backWay=static_cast<uint8_t>(n);
        else if(std::sscanf(line,"spec rest %d",&n)==1 && n>0)restLeastMs=static_cast<uint16_t>(n);
        else if(std::sscanf(line,"spec pace %d",&n)==1)pace=n!=0;
        else if(std::sscanf(line,"spec bridge %d",&n)==1){lookout::SettingsApp::Values v=theScreen().settings().values();v.bridge=n!=0;theScreen().loadSettings(v);}
        else if(std::sscanf(line,"spec nodes %d",&n)==1){lookout::SettingsApp::Values v=theScreen().settings().values();v.nodes=n!=0;theScreen().loadSettings(v);}
        else continue;
        Serial.printf("SPECTRUM,set,turn=%u,alone=%u,settle_us=%u,bursts=%u,back=%u,rest=%u\n",turnWithNodesMs,turnAloneMs,settleUs,burstsAStep,backWay,restLeastMs);
    }
}
#endif
// Every pass of the run loop: what the page asks for to the task, and each finished sweep to the page.
static void step() {
    if(!room)return;
#ifdef LOOKOUT_SPECTRUM_BENCH
    bench();commands();
#endif
    auto& page=theScreen().spectrum();
    const bool open=theScreen().spectrumOpen();
    static bool was=false;static uint32_t shown=0,told=0;
    if(open && !was){shown=rows.load();taken.store(shown);}   // Sweeps from an earlier visit are not this one's.
    was=open;
    const bool lent=!open && lentSweep.load();
    // The phone link first (see the top of this file).
    const auto link=c5::BleBridge::stats();
    bridgeHeld=open || lent;
    const bool clear=!link.connected && !link.enabled;
    if(open) {
        page.trouble(link.connected?"PHONE LINK CLOSING":nullptr);
        page.note(theScreen().settings().bridge()?"PHONE LINK PAUSED":"ALERTS STAY ON");
    }
    band.store(lent?1:page.band());hold.store(!lent && page.onHold());forgets.store(page.forgets());wanted.store((open || lent) && clear);
    if(!open)return;
    if(!page.onHold())backlight.wake(millis());          // It is there to be watched: the screen stays lit.
    if(const uint32_t now=rows.load();now!=shown && !theRuntime().busy()) {
        shown=now;
        xSemaphoreTake(lock,portMAX_DELAY);
        page.row(work->taking);
        xSemaphoreGive(lock);
        taken.store(now);
    }
    if(millis()-told<2000)return;
    told=millis();
#ifdef LOOKOUT_SPECTRUM_BENCH
    uint32_t makeUs=0;                                   // Working the picture out, at its quickest of three: between frames only.
    if(!theRuntime().busy())for(int i=0;i<3;++i){const uint32_t from=micros();theScreen().beginFrame();const uint32_t took=micros()-from;if(!makeUs || took<makeUs)makeUs=took;}
    Serial.printf("SPECTRUM,cost,make_us=%lu,math_least_us=%lu,math_ms=%lu,waited_ms=%lu,pace=%d,phone=%d,bridge_on=%d,bridge_held=%d,sweeping=%d\n",static_cast<unsigned long>(makeUs),
                  static_cast<unsigned long>(mathLeastUs.exchange(0)),static_cast<unsigned long>(mathSumMs.exchange(0)),static_cast<unsigned long>(waitedMs.exchange(0)),pace,
                  link.connected,link.enabled,bridgeHeld,wanted.load());
#endif
    xSemaphoreTake(lock,portMAX_DELAY);
    const auto& s=work->taking;
    size_t best=0;for(size_t c=0;c<s.band().cells();++c)if(s.held(c)>s.held(best))best=c;
    const unsigned sweeps=s.sweeps(),clipped=s.burstsClipped(),taken=s.burstsTaken(),mhz=s.band().cellMHz(best),db=s.held(best);const int quiet=s.quietTenths();
    xSemaphoreGive(lock);
    const uint32_t n=turns.exchange(0),sum=turnSumMs.exchange(0);
    auto& guest=c5::RadioGuest::shared();
    Serial.printf("SPECTRUM,band=%u,sweeps=%u,turns=%lu,refused=%lu,turn_ms=%lu,turn_worst_ms=%lu,bursts=%lu,missed=%lu,shut_worst_us=%lu,clipped=%u/%u,gain=%u,quiet=%d,"
                  "loudest_mhz=%u,loudest_db=%u,not_back=%lu,away_ms=%lu,scan_late=%lu,ble_late=%lu,nodes=%d,stack_left=%lu,internal_free=%u\n",
        page.band(),sweeps,static_cast<unsigned long>(n),static_cast<unsigned long>(refusedTurns.exchange(0)),static_cast<unsigned long>(n?sum/n:0),
        static_cast<unsigned long>(worstTurnMs.exchange(0)),static_cast<unsigned long>(bursts.exchange(0)),static_cast<unsigned long>(missed.exchange(0)),
        static_cast<unsigned long>(worstShutUs.exchange(0)),clipped,taken,work->gain.value(),quiet,mhz,db,static_cast<unsigned long>(notBack.load()),
        static_cast<unsigned long>(guest.awayMs()),static_cast<unsigned long>(guest.late()),static_cast<unsigned long>(c5::RadioTurns::shared().late()),
        nodes::on?1:0,static_cast<unsigned long>(stackLeft.load()),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}
}
