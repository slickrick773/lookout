// This board's own radio away from the node link's meeting channel: FIND on a Wi-Fi target, as the handheld's
// (firmware/ws_c5_35/src/main.cpp, matchlog::finder). While FIND's page shows a network, a client or a Wi-Fi
// alert the radio sits on the channel it was heard on, and every frame that address sends is a reading for the
// page. Who has the radio and what being away cost are src/own_radio.h, tested at the desk; this moves the
// radio, hears the target, and passes words between the page and the radio. Included by manager.cpp before its
// pages, whose radio and clock it uses.
//
// WHAT IT COSTS. The radio is the one the nodes meet on. While it holds another channel no node's frame is
// acknowledged and no Hello is answered: nothing is listed, recorded or told from what the nodes hear until the
// page is left, as on a handheld with its FIND open. What the board itself would say meanwhile is said where
// nobody listens, so manager.cpp holds its alerts for the handhelds until the radio is back (away()). A target
// on the meeting channel costs nothing: the radio stays.
//
// WHERE IT DIFFERS FROM THE HANDHELD. This chip has 2.4 GHz alone: a target heard on 5 GHz is not followed, and
// the page says so (LookoutApp::findNo5Ghz). And the kit's radio gives this board management frames only, where
// the handheld's listener gives data frames too: a network is found by its beacons as on the handheld, about
// ten a second, but a client only by what it sends to manage its link, which is seldom. The radio never leaves
// while nodes are fetching an image over it.
//
// The cable gets counts only: how often and how long the radio was away, never a channel, a name or an address.
#pragma once
#include "own_radio.h"
#include "lookout_app.h"
#ifdef S31_BURST
#include "manager_burst.h"
#endif

namespace ownradio {
namespace own=lookout::ownradio;
#ifdef S31_BURST
static_assert(nodelink::reportChannel==1,"the sweep's channels cover the band only with the meeting channel 1");
#endif
static own::Arbiter arbiter(nodelink::reportChannel);        // Its limits as they come: this radio's highest channel is 14.
static own::Tap tap;static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;   // Round `tap`: the radio's task fills it, the loop empties it.
static std::atomic<bool> finding{false},awayNow{false};      // Looked at in the radio's task before the guard is taken.
static uint8_t where=nodelink::reportChannel;                // The channel the radio was last put on.
// The board's own scan (manager_solo_run.h): the channel it asks to listen on next, the one it has been given
// now, and whether the radio would not go there. The loop's task alone.
static uint8_t listenAsked=0,listeningOn=0;static bool listenRefused=false;
// A guest that takes the radio in turns (SPECTRUM's energy readings, manager_spectrum_run.h): whether it wants
// turns, whether the arbiter has given one at the last pass, whether the radio is kept, and whether the guest
// has the radio now. The guest sets `guestBusy` and `awayNow` itself in the moment it takes the radio, and
// clears `guestBusy` once its pass is over. No guest in a build without one: nothing asks, and nothing below differs.
[[maybe_unused]] static bool sweepWanted=false,turnGranted=false,keptNow=false;static std::atomic<bool> guestBusy{false};
#ifdef S31_BURST
// A second guest, the bursts' sweep (manager_burst_run.h), which moves the Wi-Fi radio itself in its
// turn. The same words again, its own. A turn is one guest's from the pass it is given to its end: SPECTRUM's
// if SPECTRUM wanted one then, else the sweep's, and the other is not told of it (burst::Share). What the sweep
// asks and when it has the radio is burst::Guest (src/manager_burst.h, tested at the desk): the arbiter is asked
// for nothing unless a sweep is due and wanted, and `burstUnused`, set by the sweep's task when it was handed a
// turn and found nothing to do with it, takes the radio back before the arbiter is told it ever left.
[[maybe_unused]] static bool burstGranted=false;static std::atomic<bool> burstBusy{false},burstUnused{false};
static lookout::manager::burst::Guest burstGuest;static lookout::manager::burst::Share burstShare;
#endif

// In the radio's task, for every management frame on the channel the radio is on. Quick, and nothing that waits.
static void frame(const uint8_t* heard,size_t length,int8_t signal) {
    if(!finding.load(std::memory_order_relaxed))return;
    const uint32_t at=millis();
    portENTER_CRITICAL(&guard);tap.frame(heard,length,signal,at);portEXIT_CRITICAL(&guard);
}
// The radio is off the meeting channel: what is sent now is heard by no node and no handheld.
static bool away() {return awayNow.load(std::memory_order_relaxed);}
// Off it for something that is not to be cut short: the board's own scan gives the radio up when asked.
static bool taken() {return away() && !listeningOn;}
// The loop's: the radio back from the board's own scan now, for something that needs it on the meeting channel
// in this same turn. False if something else has it, or it would not come.
static bool home() {
    if(listeningOn && Radio::channel(nodelink::reportChannel)){where=nodelink::reportChannel;listeningOn=0;awayNow.store(false,std::memory_order_relaxed);}
    return !away();
}
// In the loop's task, every pass. `kept`: the radio is not to leave now.
static void step(uint32_t now,lookout::LookoutApp& app,bool kept) {
    static bool said=false;
    if(!said){said=true;app.findNo5Ghz(true);}
    uint8_t target[6];uint8_t channel=0;
    const bool wanted=app.findWifiTarget(target,channel);     // Never one on 5 GHz: the page keeps that to itself.
    if(wanted){portENTER_CRITICAL(&guard);tap.follow(target);portEXIT_CRITICAL(&guard);finding.store(true,std::memory_order_relaxed);}
    else if(finding.load(std::memory_order_relaxed)){finding.store(false,std::memory_order_relaxed);portENTER_CRITICAL(&guard);tap.stop();portEXIT_CRITICAL(&guard);}
    own::Ask ask;ask.hold=wanted?channel:0;ask.kept=kept;ask.turns=sweepWanted;ask.listen=listenAsked;keptNow=kept;
#ifdef S31_BURST
    burstGuest.unused(burstUnused.exchange(false));
    burstBusy.store(burstGuest.busy(),std::memory_order_relaxed);
    ask.turns=burstGuest.asks() || sweepWanted;
    const bool guest=guestBusy.load(std::memory_order_relaxed) || burstBusy.load(std::memory_order_relaxed);
#else
    const bool guest=guestBusy.load(std::memory_order_relaxed);
#endif
    const own::Want want=arbiter.step(ask,now,guest?0:where);  // 0: a guest has it.
    turnGranted=want.use==own::Use::Turn;
#ifdef S31_BURST
    burstGranted=burstShare.second(turnGranted,sweepWanted);   // Whose turn it is, settled at the pass it is given.
    if(burstGranted)turnGranted=false;
#endif
    static uint32_t triedAt=0;static bool tried=false;        // A radio that will not move is not asked at every pass.
#ifdef S31_BURST
    if(!burstBusy.load(std::memory_order_relaxed))            // The sweep is moving the radio itself: not moved under it.
#endif
    if(want.use!=own::Use::Turn && want.channel!=where && (!tried || now-triedAt>=50)) {
        tried=true;triedAt=now;
        if(Radio::channel(want.channel)){where=want.channel;tried=false;}
        else if(want.use==own::Use::Hold)arbiter.refused(now);
        else if(want.use==own::Use::Listen){arbiter.refused(now);listenRefused=true;}
        else arbiter.notBack();
    }
    listeningOn=want.use==own::Use::Listen && where==want.channel?where:0;
    awayNow.store(guest || where!=arbiter.meeting(),std::memory_order_relaxed);
    for(int i=0;i<16;++i) {
        own::Tap::Heard h{};
        portENTER_CRITICAL(&guard);const bool got=tap.next(h);portEXIT_CRITICAL(&guard);
        if(!got)break;
        app.huntSignal(h.dbm,h.at,h.steady);
    }
}
// What the turns cost, and while FIND follows something how many readings it has had: counts only.
static void line() {
    const own::Counts& c=arbiter.counts();
    std::printf("S31RADIO,away=%d,holds=%lu,turns=%lu,listens=%lu,away_ms=%lu,longest_ms=%lu,set_aside=%lu,beyond=%lu,not_reached=%lu,not_back=%lu\n",away(),(unsigned long)c.holds,
                (unsigned long)c.turns,(unsigned long)c.listens,(unsigned long)c.awayMs,(unsigned long)c.longestMs,(unsigned long)c.setAside,(unsigned long)c.beyond,(unsigned long)c.notReached,(unsigned long)c.notBack);
    if(!finding.load(std::memory_order_relaxed))return;
    portENTER_CRITICAL(&guard);const uint32_t readings=tap.frames(),dropped=tap.dropped();portEXIT_CRITICAL(&guard);
    std::printf("S31FIND,wifi=1,readings=%lu,dropped=%lu\n",(unsigned long)readings,(unsigned long)dropped);
}
}
