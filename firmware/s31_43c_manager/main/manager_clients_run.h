// The 4.3" board's own ears for CLIENTS and PROBES, beside what nodes and a handheld hand over: the Wi-Fi devices its one
// radio hears asking for a network, and those heard on one (Skateboard's heard_devices.h has the rule, the nodes' own).
// 2.4 GHz alone, on whatever channel the radio is on: the meeting channel, and the others while the board scans for itself.
// Included by manager.cpp before its pages. Nothing is sent, nothing of what a frame carries is read, and the cable gets
// counts only. The room is in external memory; without it the lists are the nodes' alone, as they were.
#pragma once
#include "skateboard/core/heard_devices.h"
#include <atomic>
#include <esp_heap_caps.h>
#include <new>
namespace ownclients {
using Heard=skateboard::core::HeardDevices<48>;
static Heard* heard=nullptr;static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;   // Between two turns of the loop.
static uint8_t self[3]{};static bool dataToo=false;
static std::atomic<uint32_t> dataFrames{0};static uint32_t clients=0,probes=0,over=0;
static void take(bool data,const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {
    if(!heard)return;
    portENTER_CRITICAL(&guard);heard->frame(data,frame,length,signal,channel);portEXIT_CRITICAL(&guard);
}
// In the radio's task, for every management frame, and for every data frame.
static void airFrame(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {if(length && (frame[0]&0xFC)==0x40)take(false,frame,length,signal,channel);}
static void dataFrame(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {dataFrames.fetch_add(1,std::memory_order_relaxed);take(true,frame,length,signal,channel);}
// `every`: given each data frame, and it hands them to dataFrame() here among others. Asked for whether or not the lists have their room.
static void start(skateboard::platform::esp32s31::NodeRadio::Management every) {
    void* memory=heap_caps_aligned_alloc(8,sizeof(Heard),MALLOC_CAP_SPIRAM);uint8_t mac[6]{};
    if(memory && esp_read_mac(mac,ESP_MAC_WIFI_STA)==ESP_OK) {
        skateboard::core::probeKnown()=lookout::flockProbe;     // A Flock camera's way of asking, as on the handheld and the nodes.
        std::memcpy(self,mac+3,3);heard=new(memory) Heard;
    } else heap_caps_free(memory);
    dataToo=skateboard::platform::esp32s31::NodeRadio::data(every);
    std::printf("S31CLIENTS,start,room=%d,data=%d\n",heard!=nullptr,dataToo);
}
// In the loop's task: what was heard since the last turn, as the frames a node would hand over.
template<class To> static void step(uint8_t network,To to) {
    if(!heard)return;
    static Heard now;
    portENTER_CRITICAL(&guard);const bool any=heard->count!=0;if(any){now=*heard;heard->clear();}portEXIT_CRITICAL(&guard);
    if(!any)return;
    over+=now.over;
    static uint8_t frame[nodelink::maxFrame];
    for(size_t next=0;next<now.count;) {
        nodelink::DevicesWriter writer(frame,sizeof frame);
        if(!writer.begin(network,self))break;
        while(next<now.count && writer.add(now.rows[next])){if(now.rows[next].probe)++probes;else ++clients;++next;}
        if(!writer.count())break;
        to(static_cast<const uint8_t*>(frame),writer.size());
    }
}
static void line() {
    std::printf("S31CLIENTS,data=%d,data_frames=%lu,clients=%lu,probes=%lu,over=%lu\n",dataToo,(unsigned long)dataFrames.load(),(unsigned long)clients,(unsigned long)probes,(unsigned long)over);
}
}
