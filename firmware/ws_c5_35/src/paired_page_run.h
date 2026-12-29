// SETTINGS > NODES + PHONE > PAIRING on the handheld (src/pairing_app.h), and the cable's words for it. In the loop, included by main.cpp.
#pragma once
namespace paired {
static lookout::PairingApp* page=nullptr;static lookout::PairingDesk desk;
// Once, with the screen made. Its page is in external memory; without that the cable's words are all there is.
static void begin() {
    void* room=heap_caps_aligned_alloc(16,sizeof(lookout::PairingApp),MALLOC_CAP_SPIRAM);
    if(!room)return;
    page=new(room) lookout::PairingApp(input,skateboard::navBarContent(board.screen()));
    if(page->valid())theScreen().pairing(page);else page=nullptr;
}
static bool notPaired() {return desk.notPaired();}
static void step() {
    const uint32_t now=millis();
    run.step(now);
    if(!page)return;
    desk.step(run.board(),*page,run.seen(),false,now);
    theScreen().pairingState(run.board().state(),desk.notPaired());
}
}
