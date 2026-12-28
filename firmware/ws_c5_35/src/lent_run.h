// This handheld lent to the board it is a node of (src/hand_over.h): a node's part (src/node_lend.h) done with a
// handheld's radio. Included by main.cpp after spectrum_live.h, whose task takes the radio for it.
//
// A node leaves the meeting channel to sit and comes back to visit. Here the Wi-Fi scan is held while the
// lend lasts, and the radio is taken from the meeting channel a turn at a time: a turn at the sweep, or a stay on the channel asked, then
// home, where this says what came of it. So the board hears it several times a second and it hears the board. The Wi-Fi
// sweep waits meanwhile; the phone's link is put down for a sweep, as it is for this board's own SPECTRUM.
// Its own SPECTRUM, RADAR or FIND comes first: the board is then told it is busy. Counts only on the cable.
#pragma once
#include "node_lend.h"
namespace lentrun {
namespace link=skateboard::core::nodelink;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;       // Round `sitter`: the radio's task hands frames in.
static lookout::lend::Sitter* sitter=nullptr;                 // In external memory.
static uint32_t said=0,notSaid=0;
static std::atomic<uint32_t> rows{0},delivered{0},again{0},lost{0};
// One frame to everyone, with the radio at home. `holdMs`: how long no turn is begun after it, for it to go and be answered.
static bool say(const uint8_t* frame,size_t length,uint32_t holdMs) {
    if(!spectrumlive::takeAir(0))return false;
    const bool ok=!c5::RadioGuest::shared().inside() && c5::NodeRadio::send(frame,length);
    if(ok)vTaskDelay(pdMS_TO_TICKS(holdMs));
    spectrumlive::air.store(false);
    return ok;
}
// In the sweeping task, a row just whole and the radio at home: to that board and no other, which acknowledges it, and
// again if it does not. Said to everyone with three milliseconds to go in, four rows of ten were lost (2026-12-27).
static void rowWhole() {
    static lookout::lend::Row row;static uint8_t frame[link::maxFrame];static uint8_t to[6]{};   // Not on that task's small stack.
    if(spectrumlive::work->taking.bandIndex()!=1)return;
    xSemaphoreTake(spectrumlive::lock,portMAX_DELAY);
    const auto& s=spectrumlive::work->taking;const size_t cells=std::min<size_t>(s.band().cells(),link::rowPlacesMost);
    row.band=1;row.count=static_cast<uint8_t>(cells);row.gain=static_cast<uint8_t>(spectrumlive::work->gain.value());
    row.bursts=static_cast<uint8_t>(std::min<unsigned>(s.burstsTaken(),255));row.clipped=static_cast<uint8_t>(std::min<unsigned>(s.burstsClipped(),255));
    row.quietTenths=static_cast<int16_t>(s.quietTenths());
    for(size_t c=0;c<cells;++c)row.levels[c]=s.live(c);
    xSemaphoreGive(spectrumlive::lock);
    rows.fetch_add(1);
    portENTER_CRITICAL(&lock);sitter->row(row);const size_t size=sitter->writeRow(frame,sizeof frame,nodes::network,nodes::ownEnd);portEXIT_CRITICAL(&lock);
    if(!size)return;
    uint8_t board[6];
    portENTER_CRITICAL(&nodes::guard);memcpy(board,nodes::manager,6);portEXIT_CRITICAL(&nodes::guard);
    if(memcmp(board,to,6)){c5::NodeRadio::forget(to);memcpy(to,board,6);}
    if(!c5::NodeRadio::peer(to) || !spectrumlive::takeAir(60)){lost.fetch_add(1);return;}
    bool arrived=false;
    for(int i=0;i<3 && !arrived;++i){if(i)again.fetch_add(1);arrived=c5::NodeRadio::deliver(to,frame,size,25);}
    (arrived?delivered:lost).fetch_add(1);
    nodes::handAlerts(frame);nodes::handOne(frame);                                    // And some of the Bluetooth waiting, whose way out, the Wi-Fi scan, is held.
    spectrumlive::air.store(false);
}
static void heard(void* buffer,int type) {
    if(type!=WIFI_PKT_MGMT && type!=WIFI_PKT_DATA)return;
    const auto* packet=static_cast<const wifi_promiscuous_pkt_t*>(buffer);
    const size_t length=packet->rx_ctrl.sig_len;const uint32_t at=millis();
    portENTER_CRITICAL(&lock);sitter->frame(packet->payload,length,static_cast<int8_t>(packet->rx_ctrl.rssi),at);portEXIT_CRITICAL(&lock);
}
static void stayed(uint32_t ms) {portENTER_CRITICAL(&lock);sitter->listened(ms);portEXIT_CRITICAL(&lock);}
static void step() {
    if(!sitter) {
        if(!nodes::asNode.load())return;
        void* room=heap_caps_malloc(sizeof(lookout::lend::Sitter),MALLOC_CAP_SPIRAM);
        if(!room)return;
        sitter=new(room) lookout::lend::Sitter;spectrumlive::lentHeard=heard;spectrumlive::lentStayed=stayed;spectrumlive::lentRow=rowWhole;
    }
    const uint32_t now=millis();
    const bool busy=theScreen().spectrumOpen() || theScreen().radarOpen() || matchlog::finder::channel.load() || uploads::running.load();
    link::LendAsk ask;bool fresh=false;
    portENTER_CRITICAL(&nodes::guard);if(nodes::lendNew){ask=nodes::lendAsked;nodes::lendNew=false;fresh=true;}portEXIT_CRITICAL(&nodes::guard);
    lookout::lend::Has has;has.radio=link::radioBefore;has.busy=busy;has.sweeps=spectrumlive::room!=nullptr;
    using Do=lookout::lend::Sitter::Do;
    portENTER_CRITICAL(&lock);
    if(!nodes::asNode.load())sitter->lost();
    if(fresh)sitter->asked(ask,has,now);
    if(busy)sitter->cannot(link::LentBusy);
    const auto what=sitter->step(now);const bool is=sitter->lent();const link::LendAsk held=sitter->asking();
    portEXIT_CRITICAL(&lock);
    const bool sweep=is && held.purpose==link::LendSpectrum;
    static bool was=false;static uint32_t toldAt=0;
    if(is!=was || (is && now-toldAt>=5000)) {
        toldAt=now;
        Serial.printf("NODES,lent=%d,sweep=%d,rows=%lu,delivered=%lu,again=%lu,lost=%lu,said=%lu,not_said=%lu,bursts_missed=%lu,refused=%lu,stack_left=%lu\n",is,sweep,static_cast<unsigned long>(rows.load()),
                      static_cast<unsigned long>(delivered.load()),static_cast<unsigned long>(again.load()),static_cast<unsigned long>(lost.load()),static_cast<unsigned long>(said),static_cast<unsigned long>(notSaid),
                      static_cast<unsigned long>(spectrumlive::missed.load()),static_cast<unsigned long>(spectrumlive::refusedTurns.load()),static_cast<unsigned long>(spectrumlive::stackLeft.load()));
    }
    // The Wi-Fi scan is held for as long as the lend lasts: of every 1.3 seconds it had 0.3, and the rows waited for it. An
    // upload holds it for itself, and lets it go itself.
    if(is!=was){was=is;if(is || !uploads::running.load())c5::WifiScan::pause(is);}
    nodes::lentHere.store(is);spectrumlive::lentSweep.store(sweep);spectrumlive::lentSit.store(is && !sweep?held.channel:0);
    if(c5::RadioGuest::shared().inside())return;              // Said when the radio is home again: a turn is a tenth of a second.
    uint8_t frame[link::maxFrame];
    const auto out=[&](size_t size){if(!size)return;if(say(frame,size,3))++said;else ++notSaid;};
    static uint32_t wordAt=0;static bool wordWas=false;
    link::LentNow word;
    portENTER_CRITICAL(&lock);const bool any=sitter->toSay(word);portEXIT_CRITICAL(&lock);
    if(any && (!wordWas || now-wordAt>=400)) {                // That it sits, or how it ended: nobody acknowledges, so an ending is said three times.
        const uint32_t before=said;
        out(link::writeLent(frame,sizeof frame,nodes::network,nodes::ownEnd,word));
        if(said!=before){wordAt=now;portENTER_CRITICAL(&lock);sitter->said(false);portEXIT_CRITICAL(&lock);}
    }
    wordWas=any;
    if(what.what==Do::Visit) {
        portENTER_CRITICAL(&lock);const size_t size=sitter->write(frame,sizeof frame,nodes::network,nodes::ownEnd,millis());sitter->visited(millis());portEXIT_CRITICAL(&lock);
        out(size);
    }
}
}
