#pragma once
// Platform, ESP32-C5 under the Arduino framework: short tones to an I2S
// speaker codec, from Core's tone generator. It owns the I2S port and one
// small task; it knows no board and no codec. The product starts its board,
// calls begin() with the board's I2S pins, then sets its codec up (most codecs
// want the bit clock running first), and from then on calls play().
//
// play() may be called from any task and does not wait: it leaves the pattern
// for the tone task, and a pattern asked for while another plays replaces it.
// The samples are worked out in whole numbers, a buffer at a time, in the tone
// task; nothing is allocated after begin().
#include "skateboard/core/tone.h"
#include <Arduino.h>
#include <ESP_I2S.h>
#include <atomic>
namespace skateboard::platform::esp32c5 {
struct ToneOutConfig {
    int bclk=-1,lrck=-1,dout=-1,mclk=-1;
    uint32_t sampleRate=16000;
    int16_t peak=6000;            // The largest sample at volume 100: what the amplifier takes without clipping.
};
class ToneOut {
public:
    // Opens the I2S port (16-bit stereo) and starts the tone task. False if either fails.
    static bool begin(const ToneOutConfig& config,uint32_t stackBytes=3072,UBaseType_t priority=3) {
        State& s=state();
        if(s.ready)return true;
        s.config=config;
        s.i2s.setPins(config.bclk,config.lrck,config.dout,-1,config.mclk);
        if(!s.i2s.begin(I2S_MODE_STD,config.sampleRate,I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO))return false;
        if(xTaskCreate(run,"tone",stackBytes,nullptr,priority,&s.task)!=pdPASS){s.i2s.end();return false;}
        s.ready=true;
        return true;
    }
    static bool ready() {return state().ready;}
    // volume: 0 to 100; 0 plays nothing. False if begin() has not succeeded.
    static bool play(core::TonePattern pattern,uint8_t volume) {
        State& s=state();
        if(!s.ready)return false;
        if(!volume || !pattern.count)return true;
        s.wanted.store(pattern.steps,std::memory_order_relaxed);
        s.wantedCount.store(pattern.count,std::memory_order_relaxed);
        s.wantedVolume.store(volume,std::memory_order_relaxed);
        s.asked.fetch_add(1,std::memory_order_release);
        xTaskNotifyGive(s.task);
        return true;
    }
    static bool playing() {return state().busy.load(std::memory_order_relaxed);}
    static uint32_t played() {return state().played.load(std::memory_order_relaxed);}            // Patterns begun.
    static uint32_t shortWrites() {return state().shortWrites.load(std::memory_order_relaxed);}  // Buffers the port did not take whole.
    static uint32_t stackLeft() {return state().task?uxTaskGetStackHighWaterMark(state().task):0;}

private:
    static constexpr size_t frames=256;
    struct State {
        I2SClass i2s;
        ToneOutConfig config{};
        TaskHandle_t task=nullptr;
        bool ready=false;
        std::atomic<const core::ToneStep*> wanted{nullptr};
        std::atomic<uint8_t> wantedCount{0},wantedVolume{0};
        std::atomic<uint32_t> asked{0},played{0},shortWrites{0};
        std::atomic<bool> busy{false};
        int16_t pcm[frames*2]{};
    };
    static State& state() {static State s;return s;}
    static void run(void*) {
        State& s=state();
        core::ToneGenerator tone(s.config.sampleRate,s.config.peak);
        uint32_t seen=0;
        for(;;) {
            if(!tone.playing())ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            const uint32_t asked=s.asked.load(std::memory_order_acquire);
            if(asked!=seen) {
                seen=asked;
                tone.start({s.wanted.load(std::memory_order_relaxed),s.wantedCount.load(std::memory_order_relaxed)},s.wantedVolume.load(std::memory_order_relaxed));
                if(tone.playing()){s.played.fetch_add(1,std::memory_order_relaxed);s.busy.store(true,std::memory_order_relaxed);}
            }
            if(!tone.playing()){s.busy.store(false,std::memory_order_relaxed);continue;}
            const size_t made=tone.fill(s.pcm,frames);
            // The last buffer is padded with silence, and one more of silence follows it, so
            // the port's own buffers end on zero and not on the last thing played.
            for(size_t i=made*2;i<frames*2;++i)s.pcm[i]=0;
            if(s.i2s.write(reinterpret_cast<const uint8_t*>(s.pcm),sizeof s.pcm)!=sizeof s.pcm)s.shortWrites.fetch_add(1,std::memory_order_relaxed);
            if(!tone.playing() && s.asked.load(std::memory_order_acquire)==seen) {
                for(size_t i=0;i<frames*2;++i)s.pcm[i]=0;
                for(int i=0;i<4;++i)s.i2s.write(reinterpret_cast<const uint8_t*>(s.pcm),sizeof s.pcm);
                s.busy.store(false,std::memory_order_relaxed);
            }
        }
    }
};
} // namespace skateboard::platform::esp32c5
