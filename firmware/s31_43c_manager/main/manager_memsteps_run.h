// Bench only, with -DS31_MEMSTEPS=1: what is left of memory after each step of the start, so that the board
// says which step takes the main internal memory. One line a step:
//
//   S31MEMSTEP,at=<step>,dma_free=,dma_largest=,int_free=,int_largest=,psram_free=,regions=<heaps>[,stack=<bytes>]
//
// dma_* is the internal memory a DMA can use (the main memory); int_* is all internal memory, which counts
// the chip's low-power memory too; `regions` is how many heaps there are. A task made has at=task_<its name>
// and its stack's bytes. At the top of app_main each heap is said once:
//
//   S31MEMREGION,n=,start=0x,size=,free=,largest=,blocks=,dma=,internal=,general=,rtc=,psram=
//
// With S31_BURST also, once: S31MEMFIXED,page_external=,strip_external=,way_external=  (1: had from external memory).
// And once the loop begins: S31MEMMOVED,queues=,queues_external=,stacks=,stacks_external=  (asked of external memory
// for Bluetooth's room, and had from it; a task made so has its at=task_<its name> line as any other). The
// record's own queue has a line to itself there, at=record_queue.
//
// `start` is where the heap is in the chip's memory, not a radio's address; `general` is whether a plain
// malloc may be given it. Counts only otherwise.
//
// The steps inside the kit's and ESP-IDF's own calls (the panel, the radio's start, Bluetooth's) are had by
// the linker's --wrap (main/CMakeLists.txt): the call is made as it was and a line said after it. Nothing of
// the kit is changed. A task made with its stack asked for by name (xTaskCreateWithCaps) or in fixed memory
// is not seen by the wrap; the two the start makes so are said where they are made.
//
// -DS31_MEMSTEPS_FLOOR=<bytes>: with less than that of the DMA's memory free when Bluetooth is to start,
// Bluetooth is not started and at=ble_skipped is said, so the count is whole on a build Bluetooth's start
// stops. 0, the default, never skips.
#pragma once
#ifdef S31_MEMSTEPS
#include <driver/i2c_master.h>
#include <driver/uart.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_ops.h>
#include <esp_memory_utils.h>
#include <esp_lcd_panel_rgb.h>
#include <esp_netif.h>
#include <esp_now.h>
#include <esp_vfs_fat.h>
#include <esp_wifi.h>
#include <esp_wifi_default.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <atomic>
#include <cstdio>
#ifndef S31_MEMSTEPS_FLOOR
#define S31_MEMSTEPS_FLOOR 0
#endif
namespace memsteps {
static std::atomic<bool> telling{false};                   // From the top of app_main: nothing is said before the port is up.
static std::atomic<bool> starting{false};                  // Until the loop: calls the loop makes again and again are said at the start only.
static constexpr uint32_t dmaCaps=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
static bool countHeap(walker_heap_into_t,walker_block_info_t,void* count) {++*static_cast<unsigned*>(count);return false;}   // One block of each heap is enough.
static unsigned heaps() {unsigned count=0;heap_caps_walk_all(countHeap,&count);return count;}
// `stack`: a task's, in bytes; under nought for a step that is no task.
static void step(const char* at,long stack=-1) {
    if(!telling.load(std::memory_order_relaxed))return;
    char task[24]="";
    if(stack>=0)std::snprintf(task,sizeof task,",stack=%ld",stack);
    std::printf("S31MEMSTEP,at=%s,dma_free=%u,dma_largest=%u,int_free=%u,int_largest=%u,psram_free=%u,regions=%u%s\n",at,
                static_cast<unsigned>(heap_caps_get_free_size(dmaCaps)),static_cast<unsigned>(heap_caps_get_largest_free_block(dmaCaps)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),heaps(),task);
}
// A step the loop repeats: said at the start only.
static void atStart(const char* at) {if(starting.load(std::memory_order_relaxed))step(at);}
static void task(const char* name,uint32_t stack) {
    char at[32];std::snprintf(at,sizeof at,"task_%s",name?name:"");
    step(at,static_cast<long>(stack));
}
// Each heap, once. A heap is told from another by where it begins.
struct Region {intptr_t start=0,end=0;uint32_t free=0,largest=0,blocks=0;bool dma=false,internal=false,general=false,rtc=false,psram=false;};
struct Regions {static constexpr unsigned most=12;Region each[most];unsigned count=0,over=0;};
static Region* regionOf(Regions& all,walker_heap_into_t heap,bool add) {
    for(unsigned i=0;i<all.count;++i)if(all.each[i].start==heap.start)return &all.each[i];
    if(!add)return nullptr;
    if(all.count==Regions::most){++all.over;return nullptr;}
    Region& made=all.each[all.count++];made.start=heap.start;made.end=heap.end;
    return &made;
}
static bool sum(walker_heap_into_t heap,walker_block_info_t block,void* to) {
    Region* r=regionOf(*static_cast<Regions*>(to),heap,true);
    if(!r)return false;
    ++r->blocks;
    if(!block.used){r->free+=static_cast<uint32_t>(block.size);if(block.size>r->largest)r->largest=static_cast<uint32_t>(block.size);}
    return true;
}
struct Mark {Regions* all;bool Region::*which;};
static bool mark(walker_heap_into_t heap,walker_block_info_t,void* to) {
    auto* m=static_cast<Mark*>(to);
    if(Region* r=regionOf(*m->all,heap,false))r->*(m->which)=true;
    return false;
}
static void regions() {
    static Regions all;
    all.count=all.over=0;
    heap_caps_walk_all(sum,&all);
    const struct {uint32_t caps;bool Region::*which;} asked[]={{MALLOC_CAP_DMA,&Region::dma},{MALLOC_CAP_INTERNAL,&Region::internal},{MALLOC_CAP_DEFAULT,&Region::general},
                                                              {MALLOC_CAP_RTCRAM,&Region::rtc},{MALLOC_CAP_SPIRAM,&Region::psram}};
    for(const auto& one:asked){Mark m{&all,one.which};heap_caps_walk(one.caps,mark,&m);}
    for(unsigned i=0;i<all.count;++i) {
        const Region& r=all.each[i];
        std::printf("S31MEMREGION,n=%u,start=0x%08lx,size=%lu,free=%lu,largest=%lu,blocks=%lu,dma=%d,internal=%d,general=%d,rtc=%d,psram=%d\n",i,static_cast<unsigned long>(r.start),
                    static_cast<unsigned long>(r.end-r.start),(unsigned long)r.free,(unsigned long)r.largest,(unsigned long)r.blocks,r.dma,r.internal,r.general,r.rtc,r.psram);
    }
    if(all.over)std::printf("S31MEMREGION,over=%u\n",all.over);
}
// The top of app_main: the heaps, then the first count.
static void begin() {
    telling.store(true);starting.store(true);
    regions();
    step("top");
}
// Whether Bluetooth may start: not with less than the floor of the DMA's memory free.
static bool bleMay() {
    if(S31_MEMSTEPS_FLOOR<=0 || heap_caps_get_free_size(dmaCaps)>=static_cast<size_t>(S31_MEMSTEPS_FLOOR))return true;
    step("ble_skipped");
    return false;
}
}
// The calls made as they were, and a line after each (the linker's --wrap).
#define S31_MEMSTEP_WRAP(result,name,at,parameters,arguments) \
    extern "C" result __real_##name parameters; \
    extern "C" result __wrap_##name parameters {result made=__real_##name arguments;memsteps::step(at);return made;}
#define S31_MEMSTEP_WRAP_AT_START(result,name,at,parameters,arguments) \
    extern "C" result __real_##name parameters; \
    extern "C" result __wrap_##name parameters {result made=__real_##name arguments;memsteps::atStart(at);return made;}
S31_MEMSTEP_WRAP(esp_err_t,esp_lcd_new_rgb_panel,"panel_new",(const esp_lcd_rgb_panel_config_t* config,esp_lcd_panel_handle_t* panel),(config,panel))
S31_MEMSTEP_WRAP(esp_err_t,esp_lcd_panel_init,"panel_init",(esp_lcd_panel_handle_t panel),(panel))
S31_MEMSTEP_WRAP(esp_err_t,i2c_new_master_bus,"touch_bus",(const i2c_master_bus_config_t* config,i2c_master_bus_handle_t* bus),(config,bus))
S31_MEMSTEP_WRAP(esp_err_t,nvs_flash_init,"nvs",(void),())
S31_MEMSTEP_WRAP(esp_err_t,esp_netif_init,"netif",(void),())
S31_MEMSTEP_WRAP(esp_err_t,esp_event_loop_create_default,"event_loop",(void),())
S31_MEMSTEP_WRAP(esp_netif_t*,esp_netif_create_default_wifi_sta,"netif_sta",(void),())
S31_MEMSTEP_WRAP(esp_err_t,esp_wifi_init,"wifi_init",(const wifi_init_config_t* config),(config))
S31_MEMSTEP_WRAP(esp_err_t,esp_wifi_start,"wifi_start",(void),())
S31_MEMSTEP_WRAP(esp_err_t,esp_now_init,"node_link",(void),())
S31_MEMSTEP_WRAP_AT_START(esp_err_t,esp_wifi_set_promiscuous,"promiscuous",(bool on),(on))
S31_MEMSTEP_WRAP_AT_START(esp_err_t,esp_vfs_fat_sdmmc_mount,"card_mount",
                          (const char* path,const sdmmc_host_t* host,const void* slot,const esp_vfs_fat_mount_config_t* mount,sdmmc_card_t** card),(path,host,slot,mount,card))
S31_MEMSTEP_WRAP(esp_err_t,uart_driver_install,"cable_uart",(uart_port_t port,int receive,int send,int queue,QueueHandle_t* events,int flags),(port,receive,send,queue,events,flags))
#if defined(S31_PAGES) && defined(S31_SOUND)
#include <driver/i2s_std.h>
S31_MEMSTEP_WRAP(esp_err_t,i2s_new_channel,"sound_i2s_new",(const i2s_chan_config_t* config,i2s_chan_handle_t* out,i2s_chan_handle_t* in),(config,out,in))
S31_MEMSTEP_WRAP(esp_err_t,i2s_channel_init_std_mode,"sound_i2s_std",(i2s_chan_handle_t channel,const i2s_std_config_t* config),(channel,config))
S31_MEMSTEP_WRAP(esp_err_t,i2s_channel_enable,"sound_i2s_on",(i2s_chan_handle_t channel),(channel))
#endif
#if defined(S31_PAGES) && defined(S31_SPECTRUM)
#include "esp_ieee802154.h"
S31_MEMSTEP_WRAP(esp_err_t,esp_ieee802154_enable,"802154_enable",(void),())    // Whenever SPECTRUM is opened: the driver takes its memory only then.
#endif
#if defined(S31_PAGES) && defined(S31_BLE)
#include <esp_bt.h>
#include <nimble/nimble_port.h>
S31_MEMSTEP_WRAP(esp_err_t,esp_bt_controller_init,"ble_controller_init",(esp_bt_controller_config_t* config),(config))
S31_MEMSTEP_WRAP(esp_err_t,esp_bt_controller_enable,"ble_controller_on",(esp_bt_mode_t mode),(mode))
S31_MEMSTEP_WRAP(esp_err_t,nimble_port_init,"ble_host_init",(void),())         // The controller's two lines are said inside it: what is taken since them is the host's.
#endif
extern "C" BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t code,const char* name,uint32_t stack,void* with,UBaseType_t priority,TaskHandle_t* made,BaseType_t core);
extern "C" BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t code,const char* name,uint32_t stack,void* with,UBaseType_t priority,TaskHandle_t* made,BaseType_t core) {
    const BaseType_t result=__real_xTaskCreatePinnedToCore(code,name,stack,with,priority,made,core);
    memsteps::task(name,stack);
    return result;
}
#define S31_MEMSTEP(at) memsteps::step(at)
#define S31_MEMSTEP_TASK(name,stack) memsteps::task(name,stack)
#else
#define S31_MEMSTEP(at) ((void)0)
#define S31_MEMSTEP_TASK(name,stack) ((void)0)
#endif
