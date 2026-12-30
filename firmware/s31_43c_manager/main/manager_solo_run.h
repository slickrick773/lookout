// The 4.3" board's own Wi-Fi scan while it holds no node that sweeps Wi-Fi (src/manager_solo.h has the rule, own_radio.h the
// radio). This file carries the beacons from the radio's task to the loop and hands each stay's networks on:
// to the card's rows as the stay ends, so that a row has the place it was heard at, and to the pages a whole
// round at a time, so that networks of one name on two channels are in one pass. Included by manager.cpp after
// the radio's own file and before its pages. The room is in external memory; without it there is no such scan.
//
// A drone's broadcast goes the same way whether the scan is on or not: this radio hears the meeting channel with
// nodes beside it too, and what it heard there of a drone was kept for the drone's own page and never told.
//
// It listens only. 2.4 GHz alone. FIND, SPECTRUM, a drive being sent and nodes being updated come before it.
// The cable gets counts only.
#pragma once
#include "manager_solo.h"
#include <atomic>
#include <esp_heap_caps.h>
#include <new>

namespace solo {
using skateboard::core::BeaconNetwork;
using List=lookout::manager::SoloList;
static lookout::manager::Solo plan;
static constexpr uint32_t ringSize=256;                      // Beacons between two turns of the loop.
static constexpr size_t heldMost=96;                         // Report frames of one round waiting for the pages.
struct Held {uint16_t length;uint8_t frame[nodelink::maxFrame];};
struct Room {
    BeaconNetwork ring[ringSize];
    BeaconNetwork awayRows[List::most],homeRows[List::most];uint16_t awayPlaces[List::slots],homePlaces[List::slots];
    Held held[heldMost];
};
static Room* room=nullptr;static List away,home;static uint8_t self[3]{};
static uint32_t head=0,tail=0;static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;   // Round the ring and its two ends.
static std::atomic<bool> listening{false};static std::atomic<uint32_t> ringDropped{0};
static size_t heldCount=0;static bool roundOver=false;
static std::atomic<uint32_t> dronesHeard{0};static constexpr uint32_t dronesEveryMs=2000;    // A pass of the pages' lists.
static uint32_t networks=0,frames=0,heldOver=0;

static void start() {
    void* memory=heap_caps_aligned_alloc(16,sizeof(Room),MALLOC_CAP_SPIRAM);
    uint8_t mac[6]{};
    if(memory && esp_read_mac(mac,ESP_MAC_WIFI_STA)==ESP_OK) {
        room=new(memory) Room;std::memcpy(self,mac+3,3);
        away.attach(room->awayRows,room->awayPlaces);home.attach(room->homeRows,room->homePlaces);
    } else heap_caps_free(memory);
    std::printf("S31SOLO,start,room=%d,bytes=%u\n",room!=nullptr,static_cast<unsigned>(sizeof(Room)));
}
// In the radio's task, for every management frame. `drone`: it is a drone's broadcast (alertrun::frame).
static void airFrame(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel,bool drone) {
    if(!room)return;
    BeaconNetwork one;
    if(!lookout::manager::ownRow(frame,length,channel,signal,listening.load(std::memory_order_relaxed),drone,one))return;
    if(drone)dronesHeard.fetch_add(1,std::memory_order_relaxed);
    bool kept=false;
    portENTER_CRITICAL(&guard);if(head-tail<ringSize){room->ring[head%ringSize]=one;++head;kept=true;}portEXIT_CRITICAL(&guard);
    if(!kept)ringDropped.fetch_add(1,std::memory_order_relaxed);
}
// One list's networks, as frames: to the card's rows now, and to wait for the pages. With no room to wait, the
// pages are given what there is at the next turn (roundOver), and this frame reaches the card alone.
static void give(List& list) {
    networks+=static_cast<uint32_t>(list.give(network,self,[](const uint8_t* frame,size_t length) {
        ++frames;
#ifdef S31_RECORD
        rec::offer(frame,length);
#endif
        if(heldCount<heldMost){room->held[heldCount].length=static_cast<uint16_t>(length);std::memcpy(room->held[heldCount].frame,frame,length);++heldCount;}
        else {roundOver=true;++heldOver;}
    }));
}
// In the loop's task, every pass, before ownradio::step. `nodes`: nodes held now that sweep Wi-Fi. `may`: nothing else needs the radio.
static void step(uint32_t now,unsigned nodes,bool may) {
    if(!room)return;
    for(uint32_t i=0;i<ringSize;++i) {
        BeaconNetwork one;bool got=false;
        portENTER_CRITICAL(&guard);if(tail!=head){one=room->ring[tail%ringSize];++tail;got=true;}portEXIT_CRITICAL(&guard);
        if(!got)break;
        // By the channel it says it is on: one on the meeting channel is heard in every rest, and handed on once a round.
        (one.channel==nodelink::reportChannel?home:away).heard(one);
    }
    static uint8_t was=0;
    const uint8_t at=ownradio::listeningOn;
    if(ownradio::listenRefused){ownradio::listenRefused=false;if(plan.refused()){give(home);roundOver=true;}was=0;}
    else {
        if(was && at!=was){give(away);if(plan.stayed()){give(home);roundOver=true;}}
        was=at;
    }
    const bool before=plan.on();
    ownradio::listenAsked=plan.step(nodes,may,now,ownradio::listeningOn!=0);
    if(before && !plan.on()){give(away);give(home);roundOver=true;}          // A node has come: what was heard is not lost.
    listening.store(plan.on() && may,std::memory_order_relaxed);
    // With no scan of its own, or with one that must wait (FIND, SPECTRUM, a node update), no round ends: a drone heard
    // meanwhile is handed on by the clock.
    static uint32_t gaveAt=0;
    if((!plan.on() || !may || ownradio::keptNow) && now-gaveAt>=dronesEveryMs && away.count()+home.count()){gaveAt=now;give(away);give(home);roundOver=true;}
}
// The followed handheld's word of its place, as the radio's task stamped it: the next is a second on.
static void word(uint32_t at,uint16_t sequence) {plan.word(at,sequence);}
static bool on() {return plan.on();}
static uint32_t rounds() {return plan.counts().rounds;}
// To the pages' lists, when a round is over: each frame as if a node had handed it over.
template<class To> static void round(To to) {
    if(!roundOver)return;
    for(size_t i=0;i<heldCount;++i)to(static_cast<const uint8_t*>(room->held[i].frame),static_cast<size_t>(room->held[i].length));
    heldCount=0;roundOver=false;
}
static void line() {
    const auto& c=plan.counts();
    std::printf("S31SOLO,on=%d,begun=%lu,rounds=%lu,stays=%lu,refused=%lu,networks=%lu,frames=%lu,ring_dropped=%lu,no_room=%lu,held_over=%lu,drones=%lu\n",plan.on(),(unsigned long)c.begun,(unsigned long)c.rounds,
                (unsigned long)c.stays,(unsigned long)c.refused,(unsigned long)networks,(unsigned long)frames,(unsigned long)ringDropped.load(),(unsigned long)(away.over()+home.over()),(unsigned long)heldOver,(unsigned long)dronesHeard.load());
}
}
