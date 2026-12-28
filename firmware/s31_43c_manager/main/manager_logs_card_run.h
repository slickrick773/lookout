// The four diagnostic files on the 4.3" board's card, the card task's half (src/manager_logs.h): included by
// manager.cpp before the task that writes the card. The loop's half is manager_logs_run.h.
//
// They are a writer of the card's task like its others (manager_mount_run.h), numbered 5: nothing is sent to a
// card that is not usable, a file the card refuses marks it lost for every writer, a file that cannot be
// begun is an error to show and no more, and when the card is let go the four are forgotten, never closed.
// Lines made while there is no card wait in their queues, and are counted once those are full.
#pragma once
#include "manager_logs.h"
#include <atomic>

namespace logs {
static constexpr unsigned writer=5;
static std::atomic<lookout::manager::Logs*> files{nullptr};   // Made by the loop's task once the pages are (manager_logs_run.h).
// What the loop last knew, for a pass's row: bit 0 NODES on, 1 a handheld heard, 2 its fix, 3 its date; from bit 8 its satellites.
static std::atomic<uint32_t> said{1};
static std::atomic<uint32_t> stackLeft{0};                    // Of the card's task, the least it has had: read here because this is its deepest new path.
// One thing at the card a turn, the files taking turns to be first: this task also empties the queue of the
// nodes' frames, one a turn, and a burst of channel lines is not to hold that up. How the card took it is
// read before anything more is sent, and a card that refused is sent nothing more.
static void cardService(uint32_t now) {
    stackLeft.store(static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)),std::memory_order_relaxed);
    lookout::manager::Logs* all=files.load(std::memory_order_acquire);
    if(!all || !cardmount::usable())return;
    static unsigned first=0;
    using lookout::manager::Logs;
    for(unsigned i=0;i<Logs::fileCount;++i) {
        const unsigned file=(first+i)%Logs::fileCount;
        const uint32_t safe=all->synced();
        const bool worked=all->serviceOne(file,now);
        int error=0;
        const unsigned stage=all->refusalOf(file,error);
        if(stage==3)cardmount::notBegun(writer);
        else if(stage)cardmount::refused(writer,stage,error);
        else if(all->synced()!=safe)cardmount::took(writer,now);
        if(!cardmount::usable())return;
        if(worked || stage){first=(file+1)%Logs::fileCount;return;}
    }
}
static void cardLost() {if(lookout::manager::Logs* all=files.load(std::memory_order_acquire))all->forget();}
static bool openNow(const char* page) {lookout::manager::Logs* all=files.load(std::memory_order_acquire);return all && all->writing(page);}
}
