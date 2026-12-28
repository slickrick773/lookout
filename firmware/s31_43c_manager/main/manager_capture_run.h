// CAPTURE on the 4.3" board (src/manager_capture.h): a pcap file of what the board's own radio hears, written
// as the handheld writes its own and where it writes it, Lookout/Logs/Captures/lookout_capture_NNN.pcap. The
// handheld's logic, this board's radio, clock and card behind it. Included by manager.cpp before the card's
// task, which asks here whether a file is being written (FILES). The rest is a tap in the radio's task, a
// call a turn of the loop, and a task of its own that moves what the tap gathered to the card.
//
// What it holds is what Skateboard's S31 radio hands over (platform/esp32-s31/node_radio.h, `management`):
// every management frame of 24 bytes and more on the channel the radio is on, which is the meeting channel,
// 1, unless something else has moved the radio: with no node held, its own scan does, over 2.4 GHz. No data frame: the kit asks the radio for management frames
// only, where the handheld's listener takes data frames too. The node link's frames to this board are left
// out, as the handheld leaves out those to itself; what one board says to another, or to everyone, is kept,
// as the handheld keeps a stranger's.
//
// The card is the record's too. Both write through the one file system, which lets one in at a time; this
// task runs under the record's. It takes one of the card's eight open files while a capture runs.
// The card can be pulled, put in late or swapped (manager_mount_run.h): this task goes in by the card's gate
// for each turn at the card, and a file opened on one mount is forgotten, not closed, once that card is gone.
// A write the card refuses here is counted here; the card is found lost by its own task's asks and writers.
// In external memory: 384 KB between the radio and the card, and the writer. In internal memory: the task's
// stack.
//
// The cable says counts only (S31CAPTURE): never an address, a name or a byte of a frame.
#pragma once
#include "manager_capture.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <strings.h>
#include <sys/time.h>
#include <new>

namespace capture {
namespace mc=lookout::manager::capture;
constexpr uint32_t stackBytes=8192,lineEveryMs=10000;
static mc::CardFile* file=nullptr;static mc::Run* run=nullptr;
static std::atomic<bool> ready{false};static TaskHandle_t task=nullptr;
static bool carded() {return task && cardmount::in();}        // A card is in now, and there is a task to write to it.

// In the radio's task, for every management frame the kit hands over: without its four check bytes.
static void tap(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {
    if(ready.load(std::memory_order_acquire) && run->on())run->tap(frame,length,signal,channel,esp_timer_get_time());
}
// For the CAPTURE page, in the loop's task: its START and STOP, and what it shows.
static void turn(void*,bool start) {if(ready.load(std::memory_order_acquire))run->turn(start && carded());}
static lookout::ReconApp::CaptureStatus status(void*) {
    if(!ready.load(std::memory_order_acquire))return {};
    return mc::shown<lookout::ReconApp::CaptureStatus>(run->status(millis(),carded()));
}
// Once a turn of the loop: REC CAPTURE as the settings have it, whether this board is keeping a drive on
// its card, and how many times its clock has been set.
static void step(bool withRecording,bool recording,uint32_t clockSets) {
    if(!task || !ready.load(std::memory_order_acquire))return;
    run->clockSets(clockSets);
    run->recording(recording,withRecording);
}
// For FILES, in the card's task: whether the page's `path` is the file being written now.
static bool openNow(const char* path) {return ready.load(std::memory_order_acquire) && mc::writingNow(*file,path);}
// Counts only. `word`: "began", "ended", or none for the line every ten seconds while a capture runs.
static void line(const char* word) {
    const mc::Counts c=run->counts();
    std::printf("S31CAPTURE%s%s,running=%d,closing=%d,file=%d,frames=%lu,bytes=%lu,no_room=%lu,write_failures=%lu,clock_reads=%lu,dated=%d,node_link_left_out=%lu,"
                "written=%lu,waiting=%lu,files=%lu,files_joined=%lu,files_removed=%lu,stop_tries=%lu,captures=%lu,with_recording=%lu,stack_left=%u\n",
                word?",":"",word?word:"",c.running,c.closing,c.file,(unsigned long)c.frames,(unsigned long)c.bytes,(unsigned long)c.noRoom,(unsigned long)c.writeFailures,
                (unsigned long)c.clockReads,c.dated,(unsigned long)c.linkLeftOut,(unsigned long)c.written,(unsigned long)c.waiting,(unsigned long)file->files(),
                (unsigned long)c.filesJoined,(unsigned long)file->removed(),(unsigned long)c.stopTries,(unsigned long)c.captures,(unsigned long)c.withRecording,
                static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
}
// The capture's own task: every 20 ms while a capture runs or closes, ten times a second otherwise.
static void serve(void*) {
    uint32_t told=0,mount=cardmount::gate.generation();
    for(;;) {
        timeval wall{};gettimeofday(&wall,nullptr);
        const int64_t timer=esp_timer_get_time();
        // Inside the gate the card is not unmounted. A file from another mount is let go of first.
        const bool in=cardmount::gate.enter();
        if(const uint32_t now=cardmount::gate.generation();now!=mount){mount=now;file->card(false);}
        file->card(in);
        const mc::Run::Did did=run->service(millis(),timer,static_cast<int64_t>(wall.tv_sec)*1000000+wall.tv_usec,in);
        if(in)cardmount::gate.leave();
        const bool busy=run->on() || run->closing();
        if(did==mc::Run::Did::Started){told=millis();line("began");}
        else if(did==mc::Run::Did::Stopped)line("ended");
        else if(busy && millis()-told>=lineEveryMs){told=millis();line(nullptr);}
        vTaskDelay(pdMS_TO_TICKS(busy?20:100));
    }
}
// Once, at a start, when the radio is up: the capture's memory and its task, card or no card, since one may
// be put in later. True when there is the memory, which is when the page may offer CAPTURE; with no card in
// it then says NO CARD.
static bool start(bool card) {
    auto* frameRoom=static_cast<uint8_t*>(heap_caps_malloc(mc::Run::frameRingBytes,MALLOC_CAP_SPIRAM));
    auto* queueRoom=static_cast<uint8_t*>(heap_caps_malloc(mc::Run::queueBytes,MALLOC_CAP_SPIRAM));
    void* fileRoom=heap_caps_aligned_alloc(16,sizeof(mc::CardFile),MALLOC_CAP_SPIRAM);
    void* runRoom=heap_caps_aligned_alloc(16,sizeof(mc::Run),MALLOC_CAP_SPIRAM);
    const bool room=frameRoom && queueRoom && fileRoom && runRoom;
    if(room) {
        file=new(fileRoom) mc::CardFile("/card");
        run=new(runRoom) mc::Run(frameRoom,mc::Run::frameRingBytes,queueRoom,mc::Run::queueBytes,*file);
        uint8_t mine[6]{};
        if(esp_wifi_get_mac(WIFI_IF_STA,mine)==ESP_OK)run->own(mine);
        ready.store(true,std::memory_order_release);
#ifdef S31_BURST
        if(roomy::task(serve,"capture",stackBytes,nullptr,2,&task)!=pdPASS)task=nullptr;   // Its stack in external memory (roomy, manager.cpp).
#else
        if(xTaskCreate(serve,"capture",stackBytes,nullptr,2,&task)!=pdPASS)task=nullptr;
#endif
    } else for(void* each:{static_cast<void*>(frameRoom),static_cast<void*>(queueRoom),fileRoom,runRoom})if(each)heap_caps_free(each);
    std::printf("S31CAPTURE,start,room=%d,card=%d,task=%d,bytes=%u,psram_free=%u\n",room,card,task!=nullptr,
                static_cast<unsigned>(room?mc::Run::frameRingBytes+mc::Run::queueBytes+sizeof(mc::CardFile)+sizeof(mc::Run):0),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    return room;
}
}
