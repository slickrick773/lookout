// The owner's key on the 4.3" board (src/pairing.h): with one, nothing on the node link is said or
// taken unlocked, but for what deals an open node while PAIRED ONLY is off. SETTINGS > NODES + PHONE > PAIRING
// (src/pairing_app.h), and the cable's words for it. All of it is the loop's, but heard(), which the card's task calls
// for the lines it reads. Included by manager.cpp.
#pragma once
#include "pairing_run.h"
namespace paired {
static void say(const char* line) {char out[lookout::pairing::answerRoom+2];const int n=std::snprintf(out,sizeof out,"\n%s\n",line);if(n>0){std::fwrite(out,1,static_cast<size_t>(n),stdout);std::fflush(stdout);}}
static lookout::pairing::Run<Radio> run(lookout::pairing::Kind::Manager,say);
static lookout::PairingApp* page=nullptr;static lookout::PairingDesk desk;
static bool heard(const char* text,size_t length) {return run.heard(text,length);}
// Once, with the pages made. Without its memory the cable's words are all there is.
static void begin(lookout::LookoutApp& app) {
    void* room=heap_caps_aligned_alloc(16,sizeof(lookout::PairingApp),MALLOC_CAP_SPIRAM);
    if(!room)return;
    page=new(room) lookout::PairingApp(input,skateboard::navBarContent(Board::initialScreen));
    if(page->valid())app.pairing(page);else page=nullptr;
}
static void step(lookout::LookoutApp& app,uint32_t now) {
    run.step(now);
    run.takeOpen(!run.board().pairedOnly());
    if(!page)return;
    desk.step(run.board(),*page,run.seen(),true,now);
    app.pairingState(run.board().state(),desk.notPaired());
}
}
