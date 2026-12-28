// What the card holds that no flasher wrote, read on the 4.3" board: the makers' names and each kind of
// node's image, by the small reads a handheld makes of its own card (src/manager_holds.h reads them and says
// when; src/card_holds.h says what each file says of itself), for ABOUT and for NODE UPDATE before START.
// What this follows on the handheld is firmware/ws_c5_35/src/card_holds_run.h. Included by manager.cpp
// before the task that writes the card, after manager_mount_run.h and manager_cardput_run.h.
//
// Looked at in the card's own task, once for each time a card is mounted, a file a turn with a pause between:
// the names file's first eight bytes and its length, a description of a few hundred bytes, an image's length.
// A file that could not be opened because the card's eight open files were all taken, or for want of memory,
// is asked for again at the next turns, eight times at most.
// Looked at again when a file has come through the cable (manager_cardput_run.h), since that writes the card's
// top folder with no card taken out, and when anything calls lookAgain(). Each read goes in by the card's gate
// (manager_mount_run.h), as any use of the card does that is not one of the task's own open files.
//
// No file is read through here. Whether an image is the one described, and whose signature it carries, is
// found when UPDATE is opened and started (manager_update_run.h); the makers' names are read whole by the
// loop, apart from this (manager.cpp, makers). A build with no card task (no S31_RECORD) does not look, and
// its pages are as they were.
//
// The port gets one line of states, builds and counts for each whole look: no name and no address.
#pragma once
#include "manager_holds.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <atomic>
#include <cstdio>

namespace cardholds {
namespace said=lookout::cardholds;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;       // Around `found`: the card's task writes it, the loop reads it.
static said::Holds found;
static std::atomic<uint32_t> moved{0},asked{0};
// The card's top folder was written by something other than a hand at a reader: look again without waiting
// for the card to be taken out.
[[maybe_unused]] static void lookAgain() {asked.fetch_add(1);}

// In the card's task, every turn. A turn reads one file at most.
static void cardService(uint32_t now) {
    static lookout::manager::holds::Look look;
    static char* text=nullptr;                       // Room for a description, in external memory, made at the first look and kept.
    static uint32_t refusals=0;static int lastError=0;
    if(!text)text=static_cast<char*>(heap_caps_malloc(lookout::manager::holds::descriptionRoom,MALLOC_CAP_SPIRAM));
    // A read that finds the card gone on its way in is not looked at; the next turn says there is no card.
    const auto names=[&]() {
        said::Names got;
        if(!cardmount::gate.enter())return got;
        int error=0;got=lookout::manager::holds::readNames(cardmount::root,&error);
        cardmount::gate.leave();
        if(error){++refusals;lastError=error;}
        return got;
    };
    const auto image=[&](uint8_t board) {
        said::Image got;
        if(!text || !cardmount::gate.enter())return got;      // No memory for it now: not looked at, and said so.
        int error=0;got=lookout::manager::holds::readImage(cardmount::root,board,text,lookout::manager::holds::descriptionRoom,&error);
        cardmount::gate.leave();
        if(error){++refusals;lastError=error;}
        return got;
    };
    const uint32_t wanted=asked.load()+cardput::filesDone.load(std::memory_order_relaxed);
    if(!look.step(cardmount::usable(),cardmount::gate.generation(),wanted,now,names,image))return;   // This task holds the card's watch.
    const said::Holds told=look.found();
    portENTER_CRITICAL(&guard);found=told;portEXIT_CRITICAL(&guard);
    moved.fetch_add(1);
    if(!look.whole())return;
    // File states as card_holds.h numbers them: 0 not looked at, 1 none, 2 a bad file, 3 not the same, 4 there.
    std::printf("S31HOLDS,card=1,names=%u,prefixes=%lu",static_cast<unsigned>(told.names.state),static_cast<unsigned long>(told.names.prefixes));
    for(size_t b=0;b<said::boards;++b)
        std::printf(",image%u=%u,build%u=%u",static_cast<unsigned>(b+1),static_cast<unsigned>(told.image[b].state),static_cast<unsigned>(b+1),static_cast<unsigned>(told.image[b].build));
    std::printf(",looks=%lu,took_ms=%lu,again=%lu,refused=%lu,last_errno=%d\n",static_cast<unsigned long>(look.looks()),static_cast<unsigned long>(look.tookMs()),
                static_cast<unsigned long>(look.again()),static_cast<unsigned long>(refusals),lastError);
}
// From the loop: the pages are told when what was found has changed.
template<class App> static void step(App& app) {
    static uint32_t shown=0;
    const uint32_t now=moved.load();
    if(now==shown)return;
    shown=now;
    said::Holds holds;
    portENTER_CRITICAL(&guard);holds=found;portEXIT_CRITICAL(&guard);
    app.cardHolds(holds);
}
}
