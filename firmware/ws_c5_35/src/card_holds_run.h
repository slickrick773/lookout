// What the card holds that no flasher wrote, read on the board: the makers' names and each
// node image's description. What they say of themselves is src/card_holds.h, tested at the
// desk; this opens the files in the card's own task and hands the page what it read, for
// ABOUT and for NODE UPDATE before START. tools/card_pack.py is what puts the files there.
// Included by main.cpp after node_update_run.h.
//
// Looked at once for each time a card is mounted, a file a turn with a pause between, so the
// display, which shares the card's bus, never waits on more than one small read: the names
// file's first eight bytes and its length, a description of a few hundred bytes, an image's
// length. No file is read through here: whether an image is the one described, and whose
// signature it carries, is found when an update is started (node_update_run.h).
//
// Not in a start that only sends recordings or only updates the nodes: there the card is
// asked for by that work alone, and the update's own page says what it found.
//
// The serial port gets one line of states, builds and counts: no name and no address.
#pragma once
#include "card_holds.h"

namespace cardholds {
namespace said=lookout::cardholds;
namespace plan=lookout::nodeupdate;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;       // Around `found`: the card's task writes it, the loop reads it.
static said::Holds found;
static std::atomic<uint32_t> moved{0},asked{0};
// The card's top folder was written by something other than a hand at a reader (a file sent
// over the cable, say): look again without waiting for the card to be taken out.
[[maybe_unused]] static void lookAgain() {asked.fetch_add(1);}

static void publish(const said::Holds& now) {
    portENTER_CRITICAL(&guard);found=now;portEXIT_CRITICAL(&guard);
    moved.fetch_add(1);
}
static said::Names readNames() {
    File file=SD.open("/vendors.bin",FILE_READ);
    if(file)file.setBufferSize(matchlog::fileBufferBytes);     // Outside internal memory.
    if(!file)return {said::File::None,0};
    uint8_t head[8];
    const size_t got=file.read(head,sizeof head);
    return said::readNames(head,got,file.size());
}
static said::Image readImage(uint8_t board) {
    static constexpr size_t room=1024;              // As the update itself allows a description.
    char path[32];
    plan::descriptionPath(path,sizeof path,board);
    File file=SD.open(path,FILE_READ);
    if(file)file.setBufferSize(matchlog::fileBufferBytes);     // Outside internal memory.
    if(!file)return {said::File::None,0};
    if(file.size()>room)return {said::File::BadFile,0};
    char* text=static_cast<char*>(heap_caps_malloc(room,MALLOC_CAP_SPIRAM));
    if(!text)return {};                             // No memory for it now: not looked at, and said so.
    const size_t got=file.read(reinterpret_cast<uint8_t*>(text),room);
    file.close();
    plan::imagePath(path,sizeof path,board);
    File image=SD.open(path,FILE_READ);
    if(image)image.setBufferSize(matchlog::fileBufferBytes);     // Outside internal memory.
    const said::Image result=said::readImage(board,text,got,static_cast<bool>(image),image?image.size():0);
    heap_caps_free(text);
    return result;
}
// In the card's task. A turn does one file at most.
static void cardService() {
    enum : uint8_t {Idle=0,NamesNext=1,Done=NamesNext+1+said::boards,NoCard};
    static uint8_t step=Idle;static uint32_t card=0,ask=0,turnAt=0,began=0;static said::Holds now;
    if(::uploadOnly)return;                         // And a start that only updates the nodes, which sets this too.
    if(!matchlog::cardMounted.load()) {
        if(step!=NoCard){step=NoCard;said::Holds none;none.looked=true;publish(none);}
        return;
    }
    const uint32_t generation=matchlog::cardGeneration.load(),wanted=asked.load(),at=millis();
    if(step==Idle || step==NoCard || generation!=card || wanted!=ask) {
        card=generation;ask=wanted;step=NamesNext;turnAt=began=at;
        now=said::Holds{};now.looked=now.card=true;
        publish(now);                               // A card, and nothing read yet: CHECKING.
        return;
    }
    if(step>=Done || at-turnAt<250)return;
    turnAt=at;
    if(step==NamesNext)now.names=readNames();
    else now.image[step-NamesNext-1]=readImage(static_cast<uint8_t>(step-NamesNext));
    if(++step<Done)return;
    publish(now);
    Serial.printf("HOLDS,card=1,names=%u,prefixes=%lu",static_cast<unsigned>(now.names.state),static_cast<unsigned long>(now.names.prefixes));
    for(size_t b=0;b<said::boards;++b)Serial.printf(",image%u=%u,build%u=%u",static_cast<unsigned>(b+1),static_cast<unsigned>(now.image[b].state),static_cast<unsigned>(b+1),static_cast<unsigned>(now.image[b].build));
    Serial.printf(",took_ms=%lu\n",static_cast<unsigned long>(millis()-began));
}
// From the loop: the pages are told when what was found has changed.
static void step() {
    static uint32_t shown=0;
    const uint32_t now=moved.load();
    if(now==shown)return;
    shown=now;
    said::Holds holds;
    portENTER_CRITICAL(&guard);holds=found;portEXIT_CRITICAL(&guard);
    theScreen().cardHolds(holds);
}
}
