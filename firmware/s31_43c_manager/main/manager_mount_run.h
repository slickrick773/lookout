// The card's slot on the 4.3" board, mounted and let go as cards come and go (src/manager_mount.h): a card
// put in after a start, pulled, or swapped for another. Included by manager.cpp before the task that writes
// the card. app_main makes the first attempt, before that task exists; the task makes every one after it, and
// every unmount. A build with no such task (no S31_RECORD) mounts once at a start, as before.
//
// The slot is on the SD host, four data lines, its power switched (low for on) and left on. The maker's table
// gives it no card-detect line, and the host has no short question for an empty slot as the handheld's SPI
// slot has (card_question.h): every look is a whole mount attempt, at the backoff's pace, and a card that is
// in and idle is asked for its status (CMD13) every two seconds. How long an attempt on an empty slot takes
// is not known at the desk: the S31CARD line says how long the last and the longest took, for the bench.
//
// Any task but the card's own goes through `gate` to touch the card (CardGate): the loop for a map square
// and the makers' names, the node update's worker for an image. A writer added to the card's task forgets its
// files where that task forgets its own (rec::run's letGo: forgotten, not closed, since the unmount frees them
// and a lost card is sent nothing more), opens none while `watch.usable()` is false, and says of each write
// or sync the card refused `refused(writer,step,errno)`.
//
// A card with no room left refuses writes and is still there: that is an error to show (the header's card
// mark), not a card lost, so it is not unmounted and mounted again for it.
//
// The port says counts and times only.
#pragma once
#include "manager_mount.h"
#include <driver/gpio.h>
#include <driver/sdmmc_host.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_vfs_fat.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sdmmc_cmd.h>
#include <atomic>
#include <cerrno>
#include <cstdio>

namespace cardmount {
static constexpr gpio_num_t power=GPIO_NUM_56,clk=GPIO_NUM_24,cmd=GPIO_NUM_25,d0=GPIO_NUM_20,d1=GPIO_NUM_21,d2=GPIO_NUM_22,d3=GPIO_NUM_23;
static constexpr const char* root="/card";
static lookout::manager::CardGate gate;                    // Every task's.
static lookout::manager::CardWatch watch;                  // The card task's alone; app_main's until that task is made.
static sdmmc_card_t* theCard=nullptr;                      // The card mounted now. Used inside the gate, or by the card's task.
// For the header and the cable, written by whoever holds `watch`.
static std::atomic<bool> failing{false};                   // A card that was in cannot be mounted.
static std::atomic<uint32_t> attempts{0},mounts{0},asks{0},unanswered{0},lostToWrite{0},lostToAsk{0};
static std::atomic<uint32_t> attemptMs{0},attemptLongestMs{0},emptyLongestMs{0},letGoMs{0},lastCode{0},lossCause{0};
static std::atomic<int> lossBy{-1};
static std::atomic<uint32_t> fullRefusals{0};              // Writes refused for want of room on a card that is in.

static void say() {
    const auto& c=watch.counts();
    attempts.store(c.attempts);mounts.store(c.mounts);asks.store(c.asks);unanswered.store(c.unanswered);lostToWrite.store(c.lostToWrite);lostToAsk.store(c.lostToAsk);
    failing.store(watch.error());
}
// A card is in and may be used, as any task may ask. It can go the next moment: enter the gate to use it.
static bool in() {return gate.isOpen();}

// One whole mount attempt. `quiet`: without the driver's own words on the port for a slot found empty again.
static bool attempt(uint32_t now,bool quiet) {
    static bool powered=false;
    if(!powered) {
        gpio_config_t on{};on.pin_bit_mask=1ULL<<power;on.mode=GPIO_MODE_OUTPUT;
        gpio_config(&on);gpio_set_level(power,0);
        vTaskDelay(pdMS_TO_TICKS(150));
        powered=true;
    }
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    host.slot=SDMMC_HOST_SLOT_0;host.max_freq_khz=SDMMC_FREQ_HIGHSPEED;
    sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk=clk;slot.cmd=cmd;slot.d0=d0;slot.d1=d1;slot.d2=d2;slot.d3=d3;slot.width=4;
    slot.flags|=SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t mount{};mount.format_if_mount_failed=false;mount.max_files=2;
#ifdef S31_RECORD
    // Open at once at the most: a square being read, a drive's rows and its track, the match log, the clients'
    // file, a saved drive read for its page, CAPTURE's file, a node update's image and, within a turn, what was met on
    // earlier drives (manager_met_run.h): nine, none to spare.
    mount.max_files=9;
#ifdef S31_LOGS
    mount.max_files=14;                                    // And the four diagnostic files (manager_logs_run.h), with one to spare.
#endif
#endif
    // What the driver says of an empty slot is said once, at the start: after that the counts say it.
    static constexpr const char* tags[]={"vfs_fat_sdmmc","sdmmc_common","sdmmc_cmd","sdmmc_init","sdmmc_sd","sdmmc_mmc","sdmmc_io","sdmmc_req","sdmmc_periph","SD_HOST","SD_TRANS"};
    if(quiet)for(const char* tag:tags)esp_log_level_set(tag,ESP_LOG_NONE);
    const int64_t began=esp_timer_get_time();
    sdmmc_card_t* found=nullptr;
    const esp_err_t code=esp_vfs_fat_sdmmc_mount(root,&host,&slot,&mount,&found);
    const uint32_t took=static_cast<uint32_t>((esp_timer_get_time()-began)/1000);
    if(quiet)for(const char* tag:tags)esp_log_level_set(tag,static_cast<esp_log_level_t>(CONFIG_LOG_DEFAULT_LEVEL));
    const bool ok=code==ESP_OK && found;
    attemptMs.store(took);if(took>attemptLongestMs.load())attemptLongestMs.store(took);
    if(!ok && took>emptyLongestMs.load())emptyLongestMs.store(took);
    lastCode.store(static_cast<uint32_t>(code));
    if(ok){theCard=found;watch.mounted(now);gate.opened();}
    else watch.mountFailed(now);
    say();
    return ok;
}
// The card asked how it is: its status, one short command.
static void ask(uint32_t now) {
    watch.asked(theCard && sdmmc_get_status(theCard)==ESP_OK,now);
    if(!watch.usable()){lossBy.store(static_cast<int>(watch.loss().by()));lossCause.store(watch.loss().cause());}
    say();
}
// A writer of the card task's was refused a write or a sync: the card is lost for all of them, unless it only
// has no room left.
static void refused(unsigned writer,unsigned stage,int error) {
    if(!watch.usable())return;
    if(error==ENOSPC || (stage==1 && !error)){watch.notBegun(writer);fullRefusals.fetch_add(1,std::memory_order_relaxed);say();return;}   // A write cut short with no error is a card with no room, too: callers clear errno before they write.
    watch.refused(writer,stage,error);
    lossBy.store(static_cast<int>(watch.loss().by()));lossCause.store(watch.loss().cause());
    say();
}
// A writer could not begin its file on a card that is in.
static void notBegun(unsigned writer) {watch.notBegun(writer);say();}
// The card took a writer's write and its sync.
static void took(unsigned writer,uint32_t now) {watch.took(writer,now);say();}
static bool usable() {return watch.usable();}
// No other task is to come in from now on. Said first, so that they are out by the time this task's own files are let go.
static void shut() {gate.shut();}
// The card's task has let its own files go: once nobody else is in, the card is unmounted, and looked for again.
static void letGo() {
    const int64_t began=esp_timer_get_time();
    gate.shut();
    while(!gate.empty())vTaskDelay(1);
    if(theCard)esp_vfs_fat_sdcard_unmount(root,theCard);
    theCard=nullptr;
    watch.letGo();
    letGoMs.store(static_cast<uint32_t>((esp_timer_get_time()-began)/1000));
    say();
}
// Every five seconds. Counts and times only. loss_by is the writer first refused (1 a drive's rows, 2 its track,
// 3 the match log, 4 the clients' file, 5 the diagnostic files, 6 what was met on earlier drives, 7 the asking), loss_cause its step (1 a write, 2 a sync) times a
// thousand plus the system's error number (card_loss.h).
static void line() {
    std::printf("S31CARD,in=%d,error=%d,generation=%lu,attempts=%lu,mounts=%lu,asks=%lu,unanswered=%lu,lost_to_write=%lu,lost_to_ask=%lu,loss_by=%d,loss_cause=%lu,full=%lu,"
                "attempt_ms=%lu,attempt_longest_ms=%lu,empty_longest_ms=%lu,let_go_ms=%lu,last_code=%lu\n",in(),failing.load(),(unsigned long)gate.generation(),
                (unsigned long)attempts.load(),(unsigned long)mounts.load(),(unsigned long)asks.load(),(unsigned long)unanswered.load(),(unsigned long)lostToWrite.load(),
                (unsigned long)lostToAsk.load(),lossBy.load(),(unsigned long)lossCause.load(),(unsigned long)fullRefusals.load(),(unsigned long)attemptMs.load(),
                (unsigned long)attemptLongestMs.load(),(unsigned long)emptyLongestMs.load(),(unsigned long)letGoMs.load(),(unsigned long)lastCode.load());
}
}
