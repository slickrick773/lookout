// What a drone says of itself, as another board heard it, for its alert's page on the 4.3" board: a node of this
// board's hands it on (Skateboard's Drone frame; the node's side is src/drone_relay.h), and so does a handheld beside
// it that is its node. And said on, for a drone this board has told its holder of, to those handhelds, whose own nodes
// hand everything to this board (src/drone_sayer.h). Included by manager.cpp after manager_alerts_run.h, whose store of
// drones' words it fills.
//
//   node()    in the radio's task: a frame one of its own nodes handed to it, with what its radio has and how far apart its last two visits were.
//   other()   in the radio's task: any other board's. It waits for the loop, which lets go of all but a handheld's.
//   told()    in the loop: each alert this board tells its holder.
//   step()    every turn of the loop.
//
// It raises no alert: that comes of the mark the other frames carry. Nothing of it goes to the card or to a phone, and
// the cable gets counts only.
#pragma once
#include "drone_facts.h"
#include "drone_sayer.h"
#include "manager_page.h"
#include "told_alerts.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <esp_mac.h>

namespace dronerun {
static std::atomic<uint32_t> fromNodes{0},refused{0};       // The radio's task counts; the loop's reads.
static uint32_t fromHands=0,notHands=0,sendRefused=0;static uint8_t self[3]{};
// In external memory, made once. Without either there is none of what it is for, and the rest goes on.
static std::atomic<lookout::DroneSayer*> sayer{nullptr};static std::atomic<lookout::DroneInbox*> inbox{nullptr};
static portMUX_TYPE inboxGuard=portMUX_INITIALIZER_UNLOCKED;
// What was read, for the page here and to be said on. A node's was heard some seconds ago and a handheld's may be older, so
// neither takes the place of what this board's own radios just heard, nor a handheld's of a node's, nor one node's of
// another's (src/drone_age.h).
static bool take(const uint8_t* frame,std::size_t length,lookout::DroneFrom from) {
    const uint32_t now=millis();nodelink::DroneSaid said;
    if(!nodelink::readDrone(frame,length,said))return false;
    const lookout::DroneWho who(from,frame+5);                 // Which board: its own three bytes, in every frame.
    alertrun::drones->heard(said.address,said.pack,said.size,now,who);
    if(auto* on=sayer.load(std::memory_order_acquire))on->heard(said.address,said.pack,said.size,now,who);
    return true;
}
static void node(const uint8_t* frame,std::size_t length,uint8_t radio,uint32_t apartMs) {
    if(!alertrun::drones)return;
    (take(frame,length,lookout::DroneAge::fromNode(radio,apartMs))?fromNodes:refused).fetch_add(1,std::memory_order_relaxed);
}
static void other(const uint8_t* frame,std::size_t length) {
    auto* waits=inbox.load(std::memory_order_acquire);
    if(!waits)return;
    portENTER_CRITICAL(&inboxGuard);waits->put(frame,length);portEXIT_CRITICAL(&inboxGuard);
}
// Once, after alertrun::begin.
static void begin() {
    if(!alertrun::drones)return;
    uint8_t mac[6]{};if(esp_read_mac(mac,ESP_MAC_WIFI_STA)==ESP_OK)std::memcpy(self,mac+3,3);
    inbox.store(alertrun::make<lookout::DroneInbox>(),std::memory_order_release);
    sayer.store(alertrun::make<lookout::DroneSayer>(),std::memory_order_release);
    if(sayer.load())skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,std::size_t size) {
        const uint32_t now=millis();
        alertrun::drones->heard(address,messages,size,now);
        sayer.load(std::memory_order_acquire)->heard(address,messages,size,now);
    };
}
static void told(const nodelink::Alert& alert) {
    if(auto* on=sayer.load(std::memory_order_acquire);on && !(alert.marks&nodelink::AlertOffList))on->told(alert.address,lookout::told::hisAlone(alert));
}
// `maySay`: this board says its alerts to the handhelds, and the radio is where they hear it.
static void step(uint32_t now,const lookout::manager::Heard& page,bool maySay) {
    if(auto* waits=inbox.load(std::memory_order_acquire))for(;;) {
        lookout::DroneInbox::One one;
        portENTER_CRITICAL(&inboxGuard);const bool any=waits->next(one);portEXIT_CRITICAL(&inboxGuard);
        if(!any)break;
        if(!page.hand(one.from,now)){++notHands;continue;}  // Another board that manages, saying its own on.
        if(take(one.frame,one.length,lookout::DroneFrom::Hand))++fromHands;else refused.fetch_add(1,std::memory_order_relaxed);
    }
    auto* on=sayer.load(std::memory_order_acquire);
    if(!on || !maySay)return;
    uint8_t out[lookout::DroneInbox::frameMost];
    if(const std::size_t size=on->step(out,sizeof out,network,self,now))
        if(!Radio::send(out,size)){on->notSent();++sendRefused;}
}
static void line() {
    const auto* on=sayer.load(std::memory_order_acquire);
    std::printf("S31DRONES,from_nodes=%lu,from_hands=%lu,not_hands=%lu,refused=%lu,said_on=%lu,send_refused=%lu\n",(unsigned long)fromNodes.load(std::memory_order_relaxed),(unsigned long)fromHands,
                (unsigned long)notHands,(unsigned long)refused.load(std::memory_order_relaxed),(unsigned long)(on?on->frames():0),(unsigned long)sendRefused);
}
} // namespace dronerun
