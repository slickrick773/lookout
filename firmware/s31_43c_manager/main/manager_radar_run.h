// RADAR on the 4.3" board: the handheld's page (src/radar.h, src/radar_screen.h, a page of ALERTS), given its
// room and its readings by this board. Included by manager.cpp before its pages, which make the few calls.
//
// WHERE IT DIFFERS FROM THE HANDHELD. A handheld gives RADAR every reading of its one radio. This board's
// readings are its nodes', each where it sits, and its own radio's beside them: every network and Bluetooth
// device a node hands over, at the level that node heard it; what the board's own Bluetooth scan reports;
// and the beacons and answers to probes its own Wi-Fi hears on the meeting channel, the one channel it is
// ever on. So a mark lies by the radio that hears the thing loudest, whichever that is (src/manager_radar.h,
// tested at the desk), and the page says so where the handheld's says RANGE ONLY. How near the middle a mark
// is says how near the thing is to the nearest radio hearing it, not to this board.
//
// NOT HERE: which way a thing is. On the handheld a holder turning with a directional antenna places a mark
// (src/radar.h's fit, firmware/ws_c5_35/src/turn_run.h and radar_hop_run.h). That needs this board's own
// radio on the thing's channel while it is turned, and a reading of the turn: the radio is held to the
// meeting channel by the node link, has no 5 GHz at all, and nothing reads the board's motion chip. Nothing
// here says a turn was made, so the page never tries a fit and never places a mark.
//
// As on the handheld, nothing is taken while the page is shut, and what was there is let go each time it is
// opened. The room is in external memory. The cable gets counts only: never a name or an address.
#pragma once
#include "manager_radar.h"
#include "radar.h"
#include <atomic>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <new>

namespace radar {
using Ears=lookout::manager::RadarEars;
static constexpr uint32_t ringSize=128;                     // The board's own Wi-Fi readings between two turns of the loop.
static lookout::Radar* room=nullptr;static Ears* ears=nullptr;
static Ears::Beacon* ring=nullptr;static uint32_t head=0,tail=0;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static std::atomic<bool> open{false};
static std::atomic<uint32_t> ownDropped{0};

// In the radio's task, for every management frame on the meeting channel. With the page shut it returns at once.
[[maybe_unused]] static void airFrame(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {
    if(!open.load(std::memory_order_relaxed))return;
    Ears::Beacon one;
    if(!Ears::beacon(frame,length,signal,channel,one))return;
    bool kept=false;
    portENTER_CRITICAL(&guard);
    if(open.load(std::memory_order_relaxed) && head-tail<ringSize){ring[head%ringSize]=one;++head;kept=true;}
    portEXIT_CRITICAL(&guard);
    if(!kept)ownDropped.fetch_add(1,std::memory_order_relaxed);
}
// Once, with the pages made. Without the memory there is no RADAR: no tile in the menu, and the rest goes on.
static void start(lookout::LookoutApp& app) {
    void* contacts=heap_caps_aligned_alloc(16,sizeof(lookout::Radar),MALLOC_CAP_SPIRAM);
    void* heard=heap_caps_aligned_alloc(16,sizeof(Ears),MALLOC_CAP_SPIRAM);
    void* own=heap_caps_calloc(ringSize,sizeof(Ears::Beacon),MALLOC_CAP_SPIRAM);
    if(!contacts || !heard || !own) {
        heap_caps_free(contacts);heap_caps_free(heard);heap_caps_free(own);
        std::printf("S31RADAR,start,room=0\n");
        return;
    }
    room=new(contacts) lookout::Radar;ears=new(heard) Ears;ring=static_cast<Ears::Beacon*>(own);
    ears->to([](void* to,const uint8_t address[6],bool ble,int8_t dbm,uint32_t ms,const char* name,uint8_t channel) {
        static_cast<lookout::LookoutApp*>(to)->radarHeard(address,ble,dbm,ms,name,channel);
    },&app);
    app.radarManyRadios(true);
    app.radarRoom(room);
    std::printf("S31RADAR,start,room=1,bytes=%u,psram_free=%u\n",static_cast<unsigned>(sizeof(lookout::Radar)+sizeof(Ears)+ringSize*sizeof(Ears::Beacon)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
// In the page's task, every turn of its loop, before the frames of that turn are taken: whether the page is
// open, and the board's own Wi-Fi readings since the last turn.
static void step(lookout::LookoutApp& app,uint32_t now) {
    if(!room)return;
    const bool want=app.radarOpen();
    if(want!=open.load(std::memory_order_relaxed)) {
        portENTER_CRITICAL(&guard);head=tail=0;open.store(want,std::memory_order_relaxed);portEXIT_CRITICAL(&guard);
        ears->clear();
    }
    if(!want)return;
    for(;;) {
        Ears::Beacon one;bool got=false;
        portENTER_CRITICAL(&guard);if(tail!=head){one=ring[tail%ringSize];++tail;got=true;}portEXIT_CRITICAL(&guard);
        if(!got)break;
        ears->heard(one,now);
    }
}
// In the page's task: a frame a node handed over, beside the lists' own taking of it.
static void take(const uint8_t* frame,size_t length,uint8_t network,uint32_t now) {
    if(open.load(std::memory_order_relaxed))ears->take(frame,length,network,now);
}
// In the page's task: a device the board's own Bluetooth scan reported.
[[maybe_unused]] static void heard(const skateboard::core::BleHeard& one,uint32_t now) {
    if(open.load(std::memory_order_relaxed))ears->heard(one,now);
}
// The page is there to be watched: while it is open the screen stays lit, as the handheld's does.
static bool watched() {return open.load(std::memory_order_relaxed);}
// Every five seconds while the page is open: counts only.
static void line(lookout::LookoutApp& app,uint32_t now) {
    if(!room || !open.load(std::memory_order_relaxed))return;
    static uint32_t framesTold=0,wholeTold=0;
    const uint32_t frames=app.radarFrames(),whole=app.radarWholeFrames();
    const auto& c=ears->counts();
    std::printf("S31RADAR,open=1,reports=%lu,bluetooth=%lu,bad=%lu,networks=%lu,devices=%lu,own_bluetooth=%lu,own_wifi=%lu,own_wifi_dropped=%lu,told=%lu,quieter=%lu,took_over=%lu,no_room=%lu,"
                "followed=%u,by_own=%u,contacts=%u,on_glass=%u,placed=%u,frames_5s=%lu,whole_5s=%lu\n",
                (unsigned long)c.reports,(unsigned long)c.bluetooth,(unsigned long)c.bad,(unsigned long)c.networks,(unsigned long)c.devices,(unsigned long)c.ownBluetooth,
                (unsigned long)c.ownWifi,(unsigned long)ownDropped.load(),(unsigned long)c.told,(unsigned long)c.quieter,(unsigned long)c.tookOver,(unsigned long)c.noRoom,
                static_cast<unsigned>(ears->followed(now)),static_cast<unsigned>(ears->byOwn(now)),static_cast<unsigned>(room->count()),
                static_cast<unsigned>(app.radarView().count),app.radarView().placed,(unsigned long)(frames-framesTold),(unsigned long)(whole-wholeTold));
    framesTold=frames;wholeTold=whole;
}
}
