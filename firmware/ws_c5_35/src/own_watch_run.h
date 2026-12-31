// The holder's own watch names on the board: read from the card into the list the scans compare with. What a line
// may say, when the file is looked at and what a failed look leaves is src/own_watch.h, tested at the desk; this
// gives it memory, the card's own task and a line for SETTINGS. docs/WATCH_NAMES.md is the page for the holder.
//
// The list is 2.3 KB of external memory, asked for once, at the start. Without it there is no such list, SETTINGS
// says so, and everything else goes on. The file is read in one turn of the card's task, 256 bytes at a time and
// 2,048 at most, holding nothing that a scan or the page waits for: the scans go on with the list before.
//
// The serial port gets one line of counts for each look: no name and no address.
#pragma once
#include "own_watch.h"

namespace ownwatch {
namespace own=lookout::ownwatch;
static own::FromCard reader;                                  // The card's task's own.
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;       // Around `found`: the card's task writes it, the loop reads it.
static own::Shown found;
static std::atomic<uint32_t> asked{0};
// Before any scan: the list, empty until the card has been read.
static void begin(lookout::recon::Watchlist& to) {
    void* const room=heap_caps_aligned_alloc(8,sizeof(own::OwnWatch),MALLOC_CAP_SPIRAM);
    if(room)to.own=new(room) own::OwnWatch;
    reader.begin(room?static_cast<own::OwnWatch*>(room):nullptr);
    found=reader.shown();
}
// The file was put on the card by the cable (card_put_run.h).
[[maybe_unused]] static void lookAgain() {asked.fetch_add(1);}
// In the card's task.
static void cardService() {
    if(::uploadOnly)return;                                   // Nor in a start that only updates the nodes, which sets this too.
    const uint32_t began=millis();
    if(!reader.step(matchlog::cardMounted.load(),matchlog::cardGeneration.load(),asked.load(),"/sd/lookout_watch.txt",began))return;
    const own::Shown now=reader.shown();
    portENTER_CRITICAL(&guard);found=now;portEXIT_CRITICAL(&guard);
    Serial.printf("OWNLIST,read=%d,file=%d,entries=%u,unread=%u,over=%u,longer=%d,took_ms=%lu\n",reader.last()!=own::Look::Failed,reader.last()==own::Look::Read,
                  unsigned(now.counts.entries),unsigned(now.counts.unread),unsigned(now.counts.over),now.counts.longer,static_cast<unsigned long>(millis()-began));
}
// From the loop: SETTINGS, ALERTS says what there is.
static void step() {
    portENTER_CRITICAL(&guard);const own::Shown now=found;portEXIT_CRITICAL(&guard);
    theScreen().ownList(now);                                 // The same again changes nothing.
}
}
