// The holder's own watch names on the 4.3" board: /lookout_watch.txt on this board's card, by the handheld's rules
// (src/own_watch.h; docs/WATCH_NAMES.md). The loop reads it, inside the card's gate: 2,048 bytes at the most, once
// for each time a card is mounted. The list is 2.3 KB of external memory; without it there is no such list, and
// SETTINGS says so. Counts only on the cable. Included by manager.cpp before its pages.
#pragma once
#include "own_watch.h"
namespace ownlist {
namespace own=lookout::ownwatch;
static own::FromCard reader;static std::atomic<uint32_t> asked{0};
// Before anything is compared with the list `to` is.
static void begin(skateboard::core::Watchlist& to) {
    void* const room=heap_caps_aligned_alloc(16,sizeof(own::OwnWatch),MALLOC_CAP_SPIRAM);
    if(room)to.own=new(room) own::OwnWatch;
    reader.begin(room?static_cast<own::OwnWatch*>(room):nullptr);
}
// The file was put on the card by the cable (manager_cardput_run.h).
[[maybe_unused]] static void lookAgain() {asked.fetch_add(1);}
// Once a turn of the loop.
static void step(lookout::LookoutApp& app,uint32_t now) {
    const bool inside=cardmount::gate.enter();
    const bool looked=reader.step(inside,cardmount::gate.generation(),asked.load(),"/card/lookout_watch.txt",now);
    if(inside)cardmount::gate.leave();
    const own::Shown& shown=reader.shown();
    if(looked)std::printf("OWNLIST,read=%d,file=%d,entries=%u,unread=%u,over=%u,longer=%d,took_ms=%lu\n",reader.last()!=own::Look::Failed,reader.last()==own::Look::Read,
                          unsigned(shown.counts.entries),unsigned(shown.counts.unread),unsigned(shown.counts.over),shown.counts.longer,(unsigned long)(millis()-now));
    app.ownList(shown);                                    // The same again changes nothing.
}
}
