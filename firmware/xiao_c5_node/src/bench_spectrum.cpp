// Bench only (env node_spectrum_bench): a XIAO alone, sweeping 5 GHz as the handheld's SPECTRUM does
// (firmware/ws_c5_35/src/iq_capture.cpp, src/spectrum_sweep.h), to time a step and a whole row at several
// settles and bursts a step. One SWEEP line a setting: milliseconds, counts and levels, nothing from the air
// by name. The first setting (2 ms, four bursts, the handheld's) is the one the others are held against.
#ifdef LOOKOUT_NODE_SPECTRUM_BENCH
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <heap_memory_layout.h>
#include <new>
#include "iq_capture.h"
#include "spectrum_sweep.h"
SOC_RESERVE_MEMORY_REGION(0x40830000,0x40830800,lookout_iq);
namespace sp=lookout::spectrum;
namespace {
constexpr size_t burstsMost=4,sweepsASetting=24;
struct Work {
    sp::Transform transform;sp::Sweep taking{1};sp::Gain gain;
    uint32_t kept[burstsMost][sp::burstSamples];
    uint8_t reference[sp::mostCells];bool haveReference=false;
};
Work* work=nullptr;
struct Setting {uint16_t settleUs;uint8_t bursts;};
constexpr Setting settings[]={{2000,4},{2000,2},{1000,2},{500,2},{250,2},{100,2},{0,2},{500,1},{250,1},{0,1}};
void run(const Setting& s) {
    static portMUX_TYPE shut=portMUX_INITIALIZER_UNLOCKED;
    auto& sweep=work->taking;sweep.start(1);
    const sp::Band& b=sweep.band();
    uint32_t tuneUs=0,tuneWorstUs=0,takeUs=0,mathUs=0,missed=0,bursts=0,steps=0,rows=0;
    uint32_t sum[sp::mostCells]={};int low=0,high=0;
    const uint32_t began=millis();
    while(rows<sweepsASetting) {
        const uint32_t t0=micros();
        iq::tune(sweep.centerMHz(),work->gain.value());
        work->gain.limits(iq::gainMost());
        const uint32_t t1=micros();tuneUs+=t1-t0;if(t1-t0>tuneWorstUs)tuneWorstUs=t1-t0;
        if(s.settleUs)delayMicroseconds(s.settleUs);
        uint8_t got=0;
        const uint32_t t2=micros();
        for(size_t i=0;i<s.bursts;++i) {
            portENTER_CRITICAL(&shut);const bool arrived=iq::take(sp::burstSamples);portEXIT_CRITICAL(&shut);
            ++bursts;
            if(arrived)iq::keep(work->kept[got++],sp::burstSamples);else ++missed;
            if(arrived)for(size_t k=0;k<sp::burstSamples;k+=8){int re=0,im=0;iq::sample(work->kept[got-1][k],re,im);if(re<low)low=re;if(re>high)high=re;}
        }
        const uint32_t t3=micros();takeUs+=t3-t2;
        for(size_t i=0;i<got;++i) {
            const uint32_t* words=work->kept[i];
            const bool clipped=work->transform.run([words](size_t k,int& re,int& im){iq::sample(words[k],re,im);});
            sweep.add(work->transform,clipped);
        }
        mathUs+=micros()-t3;++steps;
        if(sweep.next()) {
            work->gain.swept(sweep.burstsTaken(),sweep.burstsClipped());
            if(rows>=4)for(size_t c=0;c<b.cells();++c)sum[c]+=sweep.live(c)==sp::Sweep::unheard?0:sweep.live(c);   // The first four let the gain find its place.
            ++rows;
            if((rows&7)==0)delay(1);                                     // The watchdog's due.
        }
    }
    const uint32_t tookMs=millis()-began;
    iq::release();
    // The mean row of this setting, its loudest place, and how far it lies from the first setting's.
    size_t best=0;uint32_t apart=0,unheard=0;uint8_t mean[sp::mostCells];
    for(size_t c=0;c<b.cells();++c) {
        mean[c]=static_cast<uint8_t>(sum[c]/(sweepsASetting-4));
        if(mean[c]>mean[best])best=c;
        if(sweep.live(c)==sp::Sweep::unheard)++unheard;
        if(work->haveReference)apart+=static_cast<uint32_t>(abs(int(mean[c])-int(work->reference[c])));
    }
    if(!work->haveReference){memcpy(work->reference,mean,sizeof mean);work->haveReference=true;}
    Serial.printf("SWEEP,settle_us=%u,bursts=%u,rows=%lu,steps_a_row=%u,row_ms=%lu,rows_a_second_x10=%lu,tune_us=%lu,tune_worst_us=%lu,take_us_a_step=%lu,math_us_a_step=%lu,"
                  "missed=%lu/%lu,clipped=%u/%u,gain=%u,quiet=%d,loudest_mhz=%u,loudest_db=%u,apart_tenths_a_cell=%lu,unheard=%lu,sample_low=%d,sample_high=%d,heap=%u\n",
        s.settleUs,s.bursts,(unsigned long)rows,unsigned(b.steps()),(unsigned long)(tookMs/rows),(unsigned long)(rows*10000ul/tookMs),(unsigned long)(tuneUs/steps),(unsigned long)tuneWorstUs,
        (unsigned long)(takeUs/steps),(unsigned long)(mathUs/steps),(unsigned long)missed,(unsigned long)bursts,sweep.burstsClipped(),sweep.burstsTaken(),work->gain.value(),sweep.quietTenths(),
        b.cellMHz(best),mean[best],(unsigned long)(apart*10/b.cells()),(unsigned long)unheard,low,high,unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}
void task(void*) {
    for(;;) {
        for(const Setting& s:settings){run(s);delay(200);}
        Serial.println("SWEEP,round_done");
        work->haveReference=false;delay(3000);
    }
}
// Memory the radio's block does not reach: the low-power memory first, else wherever the heap has some.
void* outside(size_t bytes) {
    constexpr uintptr_t shutFrom=0x40820000,shutTo=0x40840000;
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
}
void setup() {
    Serial.begin(115200);delay(1500);
    WiFi.mode(WIFI_STA);WiFi.disconnect();delay(200);
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_promiscuous(true);                                     // The receiver kept on, as a node's is.
    esp_wifi_set_channel(36,WIFI_SECOND_CHAN_NONE);delay(50);
    constexpr size_t stackBytes=6144;
    void* room=heap_caps_malloc(sizeof(Work),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    auto* stack=static_cast<StackType_t*>(outside(stackBytes));
    auto* control=static_cast<StaticTask_t*>(outside(sizeof(StaticTask_t)));
    Serial.printf("SWEEP,ready=%d,work_bytes=%u,heap=%u\n",room && stack && control,unsigned(sizeof(Work)),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    if(!room || !stack || !control)return;
    work=new(room) Work;
    xTaskCreateStatic(task,"sweep",stackBytes,nullptr,1,stack,control);
}
void loop() {delay(1000);}
#endif
