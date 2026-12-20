#pragma once
#include "skateboard/core/ieee802154_frame.h"
#include <Arduino.h>
#include <esp_ieee802154.h>

namespace skateboard::platform::esp32c5 {
// The C5's 802.15.4 radio, listening only: every frame it hears with a good check, on the one
// channel it is set to (11 to 26). The driver hands frames over in an interrupt; the start of
// each (its header, which is all core/ieee802154_frame.h reads) is copied into a small queue
// there and nothing else is done. A frame that finds the queue full is counted and let go.
class Ieee802154Listen {
public:
    static constexpr std::size_t kept=48,queued=64;
    struct Heard {uint8_t psdu[kept];uint8_t length;uint8_t channel;int8_t signal;uint8_t lqi;};
    static bool begin() {
        esp_ieee802154_event_cb_list_t calls{};calls.rx_done_cb=received;
        if(esp_ieee802154_event_callback_list_register(calls)!=ESP_OK)return false;
        if(esp_ieee802154_enable()!=ESP_OK)return false;
        esp_ieee802154_set_promiscuous(true);esp_ieee802154_set_rx_when_idle(true);
        return channel(11);
    }
    static bool channel(uint8_t number) {
        if(number<11 || number>26)return false;
        if(esp_ieee802154_set_channel(number)!=ESP_OK)return false;
        return esp_ieee802154_receive()==ESP_OK;
    }
    // From a task: each frame queued since the last call, oldest first.
    template<class Take> static void take(Take use) {
        for(;;) {
            Heard one;bool got=false;
            portENTER_CRITICAL(&guard());
            if(tail()!=head()){one=ring()[tail()%queued];tail()=tail()+1;got=true;}
            portEXIT_CRITICAL(&guard());
            if(!got)return;
            use(one);
        }
    }
    static uint32_t lost() {return lost_();}
private:
    static portMUX_TYPE& guard(){static portMUX_TYPE g=portMUX_INITIALIZER_UNLOCKED;return g;}
    static Heard* ring(){static Heard r[queued];return r;}
    static volatile uint32_t& head(){static volatile uint32_t h=0;return h;}
    static volatile uint32_t& tail(){static volatile uint32_t t=0;return t;}
    static volatile uint32_t& lost_(){static volatile uint32_t l=0;return l;}
    static void IRAM_ATTR received(uint8_t* frame,esp_ieee802154_frame_info_t* info) {
        // frame[0] is the length, check bytes included; the check is replaced by signal and quality.
        const uint8_t total=frame[0],length=total>=2?uint8_t(total-2):0;
        portENTER_CRITICAL_ISR(&guard());
        if(head()-tail()<queued) {
            Heard& h=ring()[head()%queued];
            const uint8_t n=length<kept?length:uint8_t(kept);
            for(uint8_t i=0;i<n;++i)h.psdu[i]=frame[1+i];
            h.length=length;h.channel=info?info->channel:0;h.signal=info?info->rssi:0;h.lqi=info?info->lqi:0;
            head()=head()+1;
        } else lost_()=lost_()+1;
        portEXIT_CRITICAL_ISR(&guard());
        esp_ieee802154_receive_handle_done(frame);
    }
};
}
