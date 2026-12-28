#pragma once
// Platform, ESP32-S31 under ESP-IDF: the radio link between a handheld and its radio nodes. The same link
// as platform/esp32-c5/node_radio.h, the same frames (core/node_link.h) and the same calls, so what is
// written over one is written over the other; it knows nothing of what is in a frame.
//
// The link is ESP-NOW: no access point and no joining, a frame of up to 250 bytes to whoever is in range
// and on the same channel. Both ends must be on one channel to hear each other, so a handheld stays on
// the meeting channel and a node comes to it to speak. A frame to everyone is not acknowledged; one to a
// board by its address is (peer, deliver), and the sender can send again what was not.
//
// Two things here that the C5's has not. wifi() brings the station up, which under Arduino a sketch does
// for itself. And overhear() gives the frames one board sent to another, for a board that watches a fleet
// and is nobody's handheld: it asks nothing of the boards it hears, and they cannot tell it is there.
//
// The receivers are called in the Wi-Fi task: they must be quick and must not block.
#include "now_overheard.h"
#include "../node_door.h"
#include <atomic>
#include <cstring>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_now.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <nvs_flash.h>
namespace skateboard::platform::esp32s31 {
class NodeRadio {
    // How the door waits here, and keeps others out.
    struct Port {
        class Turn {
        public:
            Turn():held(xSemaphoreCreateMutexStatic(&room)) {}
            void begin() {xSemaphoreTake(held,portMAX_DELAY);}
            void end() {xSemaphoreGive(held);}
        private:
            StaticSemaphore_t room;SemaphoreHandle_t held;
        };
        class Moment {
        public:
            void enter() {portENTER_CRITICAL(&held);}
            void leave() {portEXIT_CRITICAL(&held);}
        private:
            portMUX_TYPE held=portMUX_INITIALIZER_UNLOCKED;
        };
        static void rest() {vTaskDelay(1);}
    };
public:
    using Door=NodeDoor<Port>;                                   // Its room() says how much to give it for so many boards.
    using Receive=void(*)(const uint8_t* frame,size_t length,int8_t signal,const uint8_t from[6]);
    using Overhear=void(*)(const uint8_t* frame,size_t length,int8_t signal,const uint8_t from[6],const uint8_t to[6]);
    using OnAir=void(*)(const NowOverheard& frame,int8_t signal);            // Every sending of one, the radio's own again included.
    using Answered=void(*)(const uint8_t to[6],int8_t signal);                // A radio's acknowledgement, and whom it is for.
    using Management=void(*)(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel);   // Without its four check bytes.
    // The station interface up, nothing of it kept in flash. `alwaysListening` also stops the radio saving
    // power between frames, for a board that only listens; a node that speaks in visits ran without that on
    // the bench and is left as it was. Once: asking again says what the first time said.
    static bool wifi(bool alwaysListening=false) {
        State& s=state();
        if(s.wifiAsked)return s.wifi;
        s.wifiAsked=true;
        const esp_err_t e=nvs_flash_init();
        if(e==ESP_ERR_NVS_NO_FREE_PAGES || e==ESP_ERR_NVS_NEW_VERSION_FOUND){nvs_flash_erase();nvs_flash_init();}
        esp_netif_init();
        esp_event_loop_create_default();
        esp_netif_create_default_wifi_sta();
        const wifi_init_config_t c=WIFI_INIT_CONFIG_DEFAULT();
        bool up=esp_wifi_init(&c)==ESP_OK;
        esp_wifi_set_storage(WIFI_STORAGE_RAM);
        up=up && esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK && esp_wifi_start()==ESP_OK;
        if(up && alwaysListening)esp_wifi_set_ps(WIFI_PS_NONE);
        return s.wifi=up;
    }
    // This board's own address, as the link's frames carry it. False before wifi().
    static bool address(uint8_t out[6]) {return state().wifi && esp_wifi_get_mac(WIFI_IF_STA,out)==ESP_OK;}
    // False if the link could not be brought up. Asking again once it is up changes only the receiver.
    static bool begin(Receive receive) {
        State& s=state();
        s.receive=receive;
        if(s.up)return true;
        if(!s.wifi || esp_now_init()!=ESP_OK)return false;
        esp_now_peer_info_t everyone{};
        std::memset(everyone.peer_addr,0xFF,6);
        everyone.channel=0;everyone.ifidx=WIFI_IF_STA;everyone.encrypt=false;     // Channel nought: whichever the radio is on.
        if(esp_now_add_peer(&everyone)!=ESP_OK){esp_now_deinit();return false;}
        esp_now_register_recv_cb(received);
        esp_now_register_send_cb(sent);
        s.up=true;
        return true;
    }
    static bool up() {return state().up;}
    // Where the frames are locked and opened, once the product has given it the set's key (platform/node_door.h). With no
    // key every frame goes in the clear. A locked frame is up to 282 bytes, which the link carries only between two
    // boards whose ESP-NOW is of version 2.
    static Door& door() {return state().door;}
    // What one board sent to another on this channel, from here on. A frame to everyone is not given
    // twice: that one comes by the link. False if the radio would not listen so.
    static bool overhear(Overhear overheard) {
        State& s=state();
        s.overhear=overheard;
        if(s.overhearing || !overheard)return s.overhearing;
        if(!s.wifi)return false;
        const wifi_promiscuous_filter_t only{WIFI_PROMIS_FILTER_MASK_MGMT};
        s.overhearing=esp_wifi_set_promiscuous_filter(&only)==ESP_OK && esp_wifi_set_promiscuous_rx_cb(heard)==ESP_OK && esp_wifi_set_promiscuous(true)==ESP_OK;
        return s.overhearing;
    }
    // Every management frame heard on the channel the radio is on, whoever sent it, for a product that tells
    // things from the air: beacons, probe requests, frames that throw a client off. With overhear() or
    // without; null stops it. Called in the Wi-Fi task for every such frame: it must be quick.
    static bool management(Management every) {
        State& s=state();
        s.management.store(every,std::memory_order_release);
        if(s.overhearing || !every)return s.overhearing;
        if(!s.wifi)return false;
        const wifi_promiscuous_filter_t only{WIFI_PROMIS_FILTER_MASK_MGMT};
        s.overhearing=esp_wifi_set_promiscuous_filter(&only)==ESP_OK && esp_wifi_set_promiscuous_rx_cb(heard)==ESP_OK && esp_wifi_set_promiscuous(true)==ESP_OK;
        return s.overhearing;
    }
    // Every data frame heard on that channel too, for which device is on which network: `every` is given the whole
    // frame and reads its header (core/client_link.h). There are many of them: it must be quicker still. Null stops it.
    static bool data(Management every) {
        State& s=state();
        s.data.store(every,std::memory_order_release);
        if(!s.wifi)return false;
        const wifi_promiscuous_filter_t kinds{static_cast<uint32_t>(every?WIFI_PROMIS_FILTER_MASK_MGMT|WIFI_PROMIS_FILTER_MASK_DATA:WIFI_PROMIS_FILTER_MASK_MGMT)};
        if(esp_wifi_set_promiscuous_filter(&kinds)!=ESP_OK)return false;
        if(!s.overhearing && every)s.overhearing=esp_wifi_set_promiscuous_rx_cb(heard)==ESP_OK && esp_wifi_set_promiscuous(true)==ESP_OK;
        return s.overhearing;
    }
    // For measuring the link from beside it: every sending of a frame one board sent another, said to be a
    // first or the radio's own again, and every acknowledgement on the channel. Both or neither; with
    // overhear() or without. Acknowledgements are many: `answered` must be quicker still.
    static bool onAir(OnAir sending,Answered answered) {
        State& s=state();
        s.onAir=sending;s.answered=answered;
        if(!s.wifi || !sending || !answered)return false;
        const wifi_promiscuous_filter_t both{WIFI_PROMIS_FILTER_MASK_MGMT|WIFI_PROMIS_FILTER_MASK_CTRL},acks{WIFI_PROMIS_CTRL_FILTER_MASK_ACK};
        s.overhearing=esp_wifi_set_promiscuous_filter(&both)==ESP_OK && esp_wifi_set_promiscuous_ctrl_filter(&acks)==ESP_OK
            && esp_wifi_set_promiscuous_rx_cb(heard)==ESP_OK && esp_wifi_set_promiscuous(true)==ESP_OK;
        return s.overhearing;
    }
    // Send to everyone on the channel the radio is on now. False if the link refused it.
    static bool send(const uint8_t* frame,size_t length) {
        State& s=state();
        if(!s.up || !length || length>250)return false;
        static const uint8_t everyone[6]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
        esp_err_t result=ESP_FAIL;                               // And that is what is kept of one the door would not say.
        const bool ok=s.door.send(everyone,frame,length,[&](const uint8_t* bytes,size_t size){return (result=esp_now_send(everyone,bytes,size))==ESP_OK;});
        if(!ok)s.lastRefusal.store(result,std::memory_order_relaxed);
        (ok?s.sent:s.refused).fetch_add(1,std::memory_order_relaxed);
        return ok;
    }
    // One board to send to by name, so that its radio says whether each frame arrived.
    static bool peer(const uint8_t to[6]) {
        if(!state().up)return false;
        if(esp_now_is_peer_exist(to))return true;
        esp_now_peer_info_t one{};
        std::memcpy(one.peer_addr,to,6);one.channel=0;one.ifidx=WIFI_IF_STA;one.encrypt=false;
        return esp_now_add_peer(&one)==ESP_OK;
    }
    static void forget(const uint8_t to[6]) {if(state().up)esp_now_del_peer(to);}
    // Send to that one board and wait to learn whether it acknowledged. True only if it did.
    // A board whose radio is elsewhere for a moment does not: ask again. Not for a receiver: it waits.
    static bool deliver(const uint8_t to[6],const uint8_t* frame,size_t length,uint32_t waitMs=40) {
        State& s=state();
        if(!s.up || !length || length>250)return false;
        const uint32_t before=s.done.load(std::memory_order_relaxed);
        esp_err_t result=ESP_FAIL;
        if(!s.door.send(to,frame,length,[&](const uint8_t* bytes,size_t size){return (result=esp_now_send(to,bytes,size))==ESP_OK;})){s.lastRefusal.store(result,std::memory_order_relaxed);s.refused.fetch_add(1,std::memory_order_relaxed);return false;}
        s.sent.fetch_add(1,std::memory_order_relaxed);
        const int64_t began=esp_timer_get_time();
        while(s.done.load(std::memory_order_relaxed)==before && esp_timer_get_time()-began<static_cast<int64_t>(waitMs)*1000)vTaskDelay(1);
        return s.done.load(std::memory_order_relaxed)!=before && s.lastArrived.load(std::memory_order_relaxed);
    }
    // Go to a channel, to speak or to listen there. False if the radio would not.
    static bool channel(uint8_t to) {return esp_wifi_set_channel(to,WIFI_SECOND_CHAN_NONE)==ESP_OK;}
    static uint32_t framesSent() {return state().sent.load(std::memory_order_relaxed);}
    static uint32_t framesRefused() {return state().refused.load(std::memory_order_relaxed);}
    static uint32_t framesNotDelivered() {return state().failed.load(std::memory_order_relaxed);}   // Handed to the radio and not sent.
    // The link's own number for why it last refused a frame, or 0 if it never has.
    static int lastRefusal() {return state().lastRefusal.load(std::memory_order_relaxed);}
    static uint32_t framesReceived() {return state().received.load(std::memory_order_relaxed);}
    static uint32_t framesOverheard() {return state().overheard.load(std::memory_order_relaxed);}   // One board's to another, of the link's kind.
    static bool overhearing() {return state().overhearing;}

private:
    struct State {
        Door door;
        Receive receive=nullptr;Overhear overhear=nullptr;OnAir onAir=nullptr;Answered answered=nullptr;bool up=false,wifi=false,wifiAsked=false,overhearing=false;
        std::atomic<uint32_t> sent{0},refused{0},failed{0},received{0},overheard{0},done{0};
        std::atomic<bool> lastArrived{false};std::atomic<int> lastRefusal{0};std::atomic<Management> management{nullptr},data{nullptr};
    };
    static State& state() {static State s;return s;}
    static void received(const esp_now_recv_info_t* info,const uint8_t* data,int length) {
        State& s=state();
        s.received.fetch_add(1,std::memory_order_relaxed);
        if(!s.receive || !info || !data || length<=0)return;
        const int8_t signal=info->rx_ctrl?static_cast<int8_t>(info->rx_ctrl->rssi):0;
        s.door.hear(data,static_cast<size_t>(length),info->src_addr,info->des_addr,[&](const uint8_t* frame,size_t size){s.receive(frame,size,signal,info->src_addr);});
    }
    static void sent(const esp_now_send_info_t*,esp_now_send_status_t status) {
        State& s=state();
        if(status!=ESP_NOW_SEND_SUCCESS)s.failed.fetch_add(1,std::memory_order_relaxed);
        s.lastArrived.store(status==ESP_NOW_SEND_SUCCESS,std::memory_order_relaxed);
        s.done.fetch_add(1,std::memory_order_relaxed);
    }
    static void heard(void* buffer,wifi_promiscuous_pkt_type_t type) {
        State& s=state();
        if(!buffer)return;
        const auto* packet=static_cast<const wifi_promiscuous_pkt_t*>(buffer);
        if(type==WIFI_PKT_CTRL) {
            const uint8_t* to=nullptr;
            if(s.answered && acknowledgement(packet->payload,static_cast<size_t>(packet->rx_ctrl.sig_len),to))s.answered(to,static_cast<int8_t>(packet->rx_ctrl.rssi));
            return;
        }
        if(type==WIFI_PKT_DATA) {
            if(const Management every=s.data.load(std::memory_order_acquire);every && packet->rx_ctrl.sig_len>=28)
                every(packet->payload,static_cast<size_t>(packet->rx_ctrl.sig_len)-4u,static_cast<int8_t>(packet->rx_ctrl.rssi),static_cast<uint8_t>(packet->rx_ctrl.channel));
            return;
        }
        if(type!=WIFI_PKT_MGMT)return;
        if(const Management every=s.management.load(std::memory_order_acquire);every && packet->rx_ctrl.sig_len>=28)
            every(packet->payload,static_cast<size_t>(packet->rx_ctrl.sig_len)-4u,static_cast<int8_t>(packet->rx_ctrl.rssi),static_cast<uint8_t>(packet->rx_ctrl.channel));
        if(!s.overhear && !s.onAir)return;
        NowOverheard o;
        if(!nowOverheard(packet->payload,static_cast<size_t>(packet->rx_ctrl.sig_len),o) || o.toEveryone())return;
        if(s.onAir)s.onAir(o,static_cast<int8_t>(packet->rx_ctrl.rssi));
        if(!s.overhear)return;
        s.overheard.fetch_add(1,std::memory_order_relaxed);
        s.overhear(o.body,o.length,static_cast<int8_t>(packet->rx_ctrl.rssi),o.from,o.to);
    }
};
} // namespace skateboard::platform::esp32s31
