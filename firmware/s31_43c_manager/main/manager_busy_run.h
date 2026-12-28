// How busy each Wi-Fi channel is, for CHANNELS' FRAMES/S view on the 4.3" board: the handheld's own keeping
// (src/channel_activity.h), fed by the Activity frames of the nodes this board has dealt with. Included by
// manager.cpp before the radio's receivers. The radio's task adds, the page's task reads; both are short, so a
// critical section guards it. Made at a start in external memory: without the memory the page is given no
// source, shows no such view, and the rest goes on.
//
// This board's own radio adds nothing here. It never leaves the meeting channel and is given management
// frames only (the kit's node_radio.h), where a node counts every frame its listener is called for: its
// figure would not be the nodes' figure. The meeting channel's is theirs too: each scans it at every visit.
//
// The cable says counts: frames taken, frames refused, how many channels have a figure.
#pragma once
#include "channel_activity.h"
#include <atomic>
#include <cstdio>
#include <new>

namespace busy {
static lookout::ChannelActivity* at=nullptr;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static std::atomic<uint32_t> fromNodes{0},refused{0};
static void begin() {
    if(void* room=heap_caps_aligned_alloc(16,sizeof(lookout::ChannelActivity),MALLOC_CAP_SPIRAM))at=new(room) lookout::ChannelActivity;
}
// In the radio's task: one node's Activity, read.
static void add(const skateboard::core::ChannelCount* counts,size_t count) {
    if(!at || !count)return;
    const uint32_t now=millis();
    portENTER_CRITICAL(&guard);
    for(size_t i=0;i<count;++i)at->add(counts[i],now);
    at->counted();
    portEXIT_CRITICAL(&guard);
    fromNodes.fetch_add(1,std::memory_order_relaxed);
}
// The page's source (ReconApp::Busy): false for a channel no node has listened to lately.
static bool of(void*,uint8_t channel,uint16_t& framesPerSecond,int8_t& strongest) {
    if(!at)return false;
    portENTER_CRITICAL(&guard);const auto one=at->at(channel,millis());portEXIT_CRITICAL(&guard);
    framesPerSecond=one.framesPerSecond;strongest=one.strongest;
    return one.known;
}
static unsigned known() {
    unsigned n=0;uint16_t rate;int8_t loud;
    for(unsigned c=1;c<=skateboard::core::ChannelTally::highest;++c)n+=of(nullptr,static_cast<uint8_t>(c),rate,loud);
    return n;
}
static void line() {
    std::printf("S31BUSY,there=%d,activity_frames=%lu,refused=%lu,channels_known=%u\n",at!=nullptr,(unsigned long)fromNodes.load(),(unsigned long)refused.load(),known());
}
}
