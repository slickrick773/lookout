#pragma once
// Platform, ESP32-C5 under the Arduino framework: the radio link between a handheld and its
// radio nodes. It carries Core's node-link frames (core/node_link.h) and knows nothing of what
// is in them.
//
// The link is ESP-NOW: no access point and no joining, a frame of up to 250 bytes to whoever
// is in range and on the same channel. That last part shapes everything: both ends must be on
// one channel to hear each other, so the handheld stays on the meeting channel and a node
// comes to it to speak. Frames go to everyone (the broadcast address); what tells a handheld's
// nodes from a stranger's is in the frame, not in the link.
//
// A broadcast is not acknowledged, so the sender cannot know it was heard. Once a node knows
// its handheld's address it sends to that address instead (peer, deliver): the radio then
// reports whether the frame was acknowledged, and the node can send again what was not.
//
// Wi-Fi must be started (station mode) before begin(). The receiver is called in the Wi-Fi
// task: it must be quick and must not block.
#include <Arduino.h>
#include <atomic>
#include <esp_now.h>
#include <esp_wifi.h>
#include "radio_guest.h"
#include "../node_door.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
namespace skateboard::platform::esp32c5 {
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
    // False if the link could not be brought up. Asking again once it is up changes only the receiver.
    static bool begin(Receive receive) {
        State& s=state();
        s.receive=receive;
        if(s.up)return true;
        if(esp_now_init()!=ESP_OK)return false;
        esp_now_peer_info_t everyone{};
        memset(everyone.peer_addr,0xFF,6);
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
    // Send to everyone on the channel the radio is on now. False if the link refused it.
    static bool send(const uint8_t* frame,size_t length) {
        State& s=state();
        if(!s.up || !length || length>250)return false;
        if(RadioGuest::shared().inside()){s.refused.fetch_add(1,std::memory_order_relaxed);return false;}   // The radio is elsewhere, its sender off.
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
        memcpy(one.peer_addr,to,6);one.channel=0;one.ifidx=WIFI_IF_STA;one.encrypt=false;
        return esp_now_add_peer(&one)==ESP_OK;
    }
    static void forget(const uint8_t to[6]) {if(state().up)esp_now_del_peer(to);}
    // Send to that one board and wait to learn whether it acknowledged. True only if it did.
    // A board whose radio is elsewhere for a moment (on Bluetooth, say) does not: ask again.
    // Not for the receiver: it waits.
    static bool deliver(const uint8_t to[6],const uint8_t* frame,size_t length,uint32_t waitMs=40) {
        State& s=state();
        if(!s.up || !length || length>250)return false;
        if(RadioGuest::shared().inside()){s.refused.fetch_add(1,std::memory_order_relaxed);return false;}
        const uint32_t before=s.done.load(std::memory_order_relaxed);
        esp_err_t result=ESP_FAIL;
        if(!s.door.send(to,frame,length,[&](const uint8_t* bytes,size_t size){return (result=esp_now_send(to,bytes,size))==ESP_OK;})){s.lastRefusal.store(result,std::memory_order_relaxed);s.refused.fetch_add(1,std::memory_order_relaxed);return false;}
        s.sent.fetch_add(1,std::memory_order_relaxed);
        const uint32_t began=millis();
        while(s.done.load(std::memory_order_relaxed)==before && millis()-began<waitMs)delay(1);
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

private:
    struct State {
        Door door;
        Receive receive=nullptr;bool up=false;
        std::atomic<uint32_t> sent{0},refused{0},failed{0},received{0},done{0};
        std::atomic<bool> lastArrived{false};std::atomic<int> lastRefusal{0};
    };
    static State& state() {static State s;return s;}
    static void received(const esp_now_recv_info_t* info,const uint8_t* data,int length) {
        State& s=state();
        s.received.fetch_add(1,std::memory_order_relaxed);
        if(RadioGuest::shared().inside())return;                 // Heard while a guest had the radio: not to be believed.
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
};
} // namespace skateboard::platform::esp32c5
