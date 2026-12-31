// With -DS31_LEND=1: FIND on a target this board's radio cannot follow (5 GHz), through a node lent to sit on the
// target's channel. The board's radio never leaves the meeting channel for it. Which node, what is said to it and
// when it is given back are src/manager_lend.h; what to ask at each pass and what the page says are
// src/manager_lend_follow.h; both tested at the desk. This carries their words: a Lend said after the Assign that
// answers the chosen node's Hello, that node's Lent and Readings taken, the readings handed to the page's own
// Finder as this board's radio hands its own (manager_radio_run.h), and the lent node left out of the dealing so
// the others cover its share. Included by manager.cpp before the dealing's receiver, whose lock and radio it uses.
//
// WHAT IT COSTS. One node's share of the round while it is lent, at most ten minutes for one FIND; the node comes
// back by itself ten seconds after this board's last word. A node listening for Bluetooth is never asked, one
// Wi-Fi node is always left sweeping, and none is asked while nodes are being given an image or the link is aside.
// 2.4 GHz targets are followed by this board's own radio, as before. CAPTURE is not carried.
//
// Off unless asked for. The cable gets counts and states only: never a channel, a name
// or an address; the node is named by its place in the dealing, from 1.
#pragma once
#include "manager_lend.h"
#include "manager_lend_follow.h"
#include "spectrum_sweep.h"
#include "lookout_app.h"

namespace lendrun {
namespace lend=lookout::lend;
static lend::Manager manager;                                 // Its limits as they come: sit 500 ms, lease 10 s, ten minutes at the most.
static lend::Follow follow;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;       // Round both: the radio's task takes the node's words, the loop asks.
static std::atomic<uint32_t> lendsSent{0},lendsRefused{0},lendsUnwritten{0},lentHeard{0},bad{0};
// SPECTRUM's other band, which this board's radio has not got: swept by a lent node and handed over a row a
// frame (LendSpectrum, Rows). The page's side (manager_burst_run.h, included after this) says when it is
// wanted, reads what is to be said, and takes the rows; FIND comes first when both want a node.
namespace high {
struct Row {uint8_t count=0;int16_t quietTenths=0;uint8_t levels[lookout::spectrum::mostCells]{};};
constexpr std::size_t room=3;
static std::atomic<bool> wanted{false};                      // The page is open on that band and not on HOLD.
#ifdef S31_BENCH
static std::atomic<bool> cableWants{false};                  // Bench: asked for from the cable, with no page.
static std::atomic<int8_t> aloneAsked{-1};                   // Bench: 1, a node alone may be lent; 0, one is left sweeping as ever.
#endif
static std::atomic<uint8_t> say{0};                          // A lend::Follow::Say, for the page's words.
static Row ring[room];static std::size_t first=0,held=0;     // Under `guard`.
static std::atomic<uint32_t> taken{0},letGo{0};
// In the radio's task, under `guard`.
static void put(const nodelink::RowHead& h,const uint8_t* levels) {
    if(h.first || h.count>lookout::spectrum::mostCells)return;
    if(held==room){first=(first+1)%room;--held;letGo.fetch_add(1,std::memory_order_relaxed);}
    Row& r=ring[(first+held)%room];r.count=h.count;r.quietTenths=h.quietTenths;std::memcpy(r.levels,levels,h.count);++held;
    taken.fetch_add(1,std::memory_order_relaxed);
}
// In the loop: how many wait.
static std::size_t waiting() {portENTER_CRITICAL(&guard);const std::size_t n=held;portEXIT_CRITICAL(&guard);return n;}
// In the loop: the next row, oldest first.
static bool next(Row& out) {
    portENTER_CRITICAL(&guard);
    const bool any=held!=0;
    if(any){out=ring[first];first=(first+1)%room;--held;}
    portEXIT_CRITICAL(&guard);
    return any;
}
}

// The handheld that works as this board's node (src/hand_over.h): it says no Hello, so its word of its place stands for
// one, and it can be lent once it has handed over a sweep (one from before this knows no Lend). Under `guard`.
namespace hand {
static uint8_t id[3]{};static uint32_t at=0;static int8_t signal=0;static bool any=false,gives=false;
constexpr uint32_t freshMs=20000;                            // Its longest sweep and room over: it is silent through one.
static void place(const uint8_t from[3],int8_t dbm,uint32_t now) {
    portENTER_CRITICAL(&guard);
    // The one followed until it is gone, and lent or not: a second handheld does not take its place.
    if(!any || !std::memcmp(id,from,3) || now-at>=freshMs){if(!any || std::memcmp(id,from,3)){std::memcpy(id,from,3);gives=false;}any=true;at=now;signal=dbm;}
    portEXIT_CRITICAL(&guard);
}
static void report(const uint8_t from[3]) {portENTER_CRITICAL(&guard);if(any && !std::memcmp(id,from,3))gives=true;portEXIT_CRITICAL(&guard);}
// Lent to this board now: it sweeps no Wi-Fi meanwhile, and what it says is said on the meeting channel.
static bool lent() {portENTER_CRITICAL(&guard);const bool is=any && manager.lentTo(id);portEXIT_CRITICAL(&guard);return is;}
}
// In the radio's task: the node that is out of the round for this board, for the dealing to leave out.
static bool out(uint8_t id[3]) {
    portENTER_CRITICAL(&guard);
    const bool is=manager.state()!=lend::State::Idle;
    if(is)std::memcpy(id,manager.node(),3);
    portEXIT_CRITICAL(&guard);
    return is;
}
// In the radio's task, after the Assign that answered this node's Hello: the Lend, if one is due to it.
static void afterAssign(const uint8_t node[3],uint32_t now) {
    nodelink::LendAsk say;
    portENTER_CRITICAL(&guard);const bool due=manager.hello(node,now,say);portEXIT_CRITICAL(&guard);
    if(!due)return;
    uint8_t frame[nodelink::lendSize];
    const size_t size=nodelink::writeLend(frame,sizeof frame,network,node,say);
    if(!size){lendsUnwritten.fetch_add(1,std::memory_order_relaxed);return;}
    (Radio::send(frame,size)?lendsSent:lendsRefused).fetch_add(1,std::memory_order_relaxed);
}
// In the radio's task: a node's Lent or Readings, handed to this board.
static void heard(const uint8_t* frame,size_t length,const nodelink::Header& h) {
    const uint32_t now=millis();
    if(h.kind==nodelink::Lent) {
        nodelink::LentNow said;
        if(!nodelink::readLent(frame,length,said)){bad.fetch_add(1,std::memory_order_relaxed);return;}
        lentHeard.fetch_add(1,std::memory_order_relaxed);
        portENTER_CRITICAL(&guard);manager.lent(h.node,said,now);portEXIT_CRITICAL(&guard);
        return;
    }
    if(h.kind==nodelink::Rows) {
        nodelink::RowHead head;const uint8_t* levels=nullptr;
        if(!nodelink::readRows(frame,length,head,levels)){bad.fetch_add(1,std::memory_order_relaxed);return;}
        portENTER_CRITICAL(&guard);
        manager.rows(h.node,head,levels,now,[](const nodelink::RowHead& got,const uint8_t* l){high::put(got,l);});
        portEXIT_CRITICAL(&guard);
        return;
    }
    nodelink::ReadingsReader reader;
    if(!reader.begin(frame,length)){bad.fetch_add(1,std::memory_order_relaxed);return;}
    portENTER_CRITICAL(&guard);
    manager.readings(h.node,reader,now,[](int8_t dbm,uint32_t at,bool steady){follow.reading(dbm,at,steady);});
    portEXIT_CRITICAL(&guard);
}
// In the loop's task, every pass, after the board's own radio has had its say (ownradio::step, which tells the
// page this radio has no 5 GHZ). `kept`: no node is to be asked now.
static void step(uint32_t now,lookout::LookoutApp& app,bool kept) {
    using Say=lend::Follow::Say;using Word=lookout::AlertsApp::FindLend;
    uint8_t target[6];uint8_t channel=0;
    lend::Want want;
    bool wanted=app.findBeyondTarget(target,channel);
    if(wanted){want.purpose=nodelink::LendFind;want.channel=channel;std::memcpy(want.target,target,6);}
    {nodelink::LendAsk ask;ask.purpose=want.purpose;ask.channel=want.channel;std::memcpy(ask.target,want.target,6);
     wanted=wanted && nodelink::lendHolds(ask);}                // A channel or an address no Lend could name: not asked for.
    // SPECTRUM's 5 GHz, when FIND wants no node: any channel of the band names it.
#ifdef S31_BENCH
    if(const int8_t alone=high::aloneAsked.exchange(-1);alone>=0){portENTER_CRITICAL(&guard);manager.leastLeft(alone?0:1);portEXIT_CRITICAL(&guard);}
    const bool swept=high::wanted.load(std::memory_order_relaxed) || high::cableWants.load(std::memory_order_relaxed);
#else
    const bool swept=high::wanted.load(std::memory_order_relaxed);
#endif
    const bool sweep=!wanted && swept;
    if(sweep){want=lend::Want{};want.purpose=nodelink::LendSpectrum;want.channel=36;wanted=true;}
    static lend::Candidate nodes[lookout::manager::Deal::most+1];std::size_t count=0;
    if(wanted && deal) {
        count=lookout::manager::Deal::most;
        portENTER_CRITICAL(&dealGuard);
        for(std::size_t i=0;i<count;++i) {
            const auto seen=deal->seen(i,now);
            lend::Candidate& c=nodes[i];c=lend::Candidate{};
            c.live=seen.live;c.bluetooth=seen.bluetooth;c.build=seen.build;c.radio=seen.radio;c.signal=seen.signal;std::memcpy(c.id,seen.id,3);
        }
        portEXIT_CRITICAL(&dealGuard);
        const bool keyed=Radio::door().hasKey();                 // With a key of its own, a node that has not said it is not asked: a Lend names what is being found.
        for(std::size_t i=0;i<count;++i)nodes[i].stranger=keyed && nodes[i].live && !Radio::door().knowsNode(nodes[i].id);
        portENTER_CRITICAL(&guard);
        if(hand::any && hand::gives && static_cast<int32_t>(now-hand::at)<static_cast<int32_t>(hand::freshMs)) {
            lend::Candidate& c=nodes[count++];c=lend::Candidate{};
            c.live=c.handheld=true;c.build=lend::firstSweepBuild;c.radio=nodelink::radioBefore;c.signal=hand::signal;std::memcpy(c.id,hand::id,3);
        }
        portEXIT_CRITICAL(&guard);
    }
    lend::Follow::Heard readings[16];std::size_t got=0;
    portENTER_CRITICAL(&guard);
    const Say say=follow.step(manager,wanted,want,nodes,count,now,kept);
    while(got<16 && follow.next(readings[got]))++got;
    portEXIT_CRITICAL(&guard);
    high::say.store(sweep?static_cast<uint8_t>(say):uint8_t(0),std::memory_order_relaxed);
    if(sweep){app.findLend(Word::None);return;}
    app.findLend(say==Say::Asking?Word::Asking:say==Say::Sitting?Word::Sitting:say==Say::NoNode?Word::NoNode:say==Say::GivenBack?Word::GivenBack:Word::None);
    if(say==Say::Sitting)for(std::size_t i=0;i<got;++i)app.huntSignal(readings[i].dbm,readings[i].at,readings[i].steady);
}
// Every ten seconds while a lend is in hand or has just ended: counts and states only.
static void line(uint32_t now) {
    static uint32_t told=0;static bool ever=false;
    if(ever && now-told<10000)return;
    portENTER_CRITICAL(&guard);
    const bool telling=follow.telling(manager,now);
    const lend::Counts c=manager.counts();const lend::Follow::Counts f=follow.counts();
    const unsigned state=static_cast<unsigned>(manager.state()),say=static_cast<unsigned>(follow.said()),refusal=manager.refusal();
    uint8_t node[3];std::memcpy(node,manager.node(),3);
    portEXIT_CRITICAL(&guard);
    if(!telling)return;
    ever=true;told=now;
    unsigned place=0;
    if(state && deal){portENTER_CRITICAL(&dealGuard);const std::size_t at=deal->place(node);portEXIT_CRITICAL(&dealGuard);if(at<lookout::manager::Deal::most)place=static_cast<unsigned>(at)+1;}
    using E=lend::End;const auto ended=[&f](E why){return (unsigned long)f.ends[static_cast<std::size_t>(why)];};
    std::printf("S31LEND,state=%u,page=%u,place=%u,wanted=%lu,asked=%lu,lends_said=%lu,lends_sent=%lu,lends_refused=%lu,stops=%lu,lent=%lu,lent_heard=%lu,frames=%lu,readings=%lu,missed=%lu,again=%lu,stale=%lu,"
                "node_heard=%lu,node_listened_ms=%lu,given_back=%lu,not_confirmed=%lu,refused=%lu,last_refusal=%u,silent=%lu,node_ended=%lu,timed_out=%lu,capped=%lu,no_node=%lu,reasked=%lu,strays=%lu,passed_over=%lu,bad=%lu,rows=%lu,rows_let_go=%lu\n",
                state,say,place,(unsigned long)f.wanted,(unsigned long)c.askings,(unsigned long)c.sayings,(unsigned long)lendsSent.load(),(unsigned long)(lendsRefused.load()+lendsUnwritten.load()),(unsigned long)c.stops,
                (unsigned long)f.lent,(unsigned long)lentHeard.load(),(unsigned long)c.frames,(unsigned long)c.readings,(unsigned long)c.missed,(unsigned long)c.again,(unsigned long)f.stale,
                (unsigned long)c.heard,(unsigned long)c.listenedMs,ended(E::GivenBack),ended(E::NotConfirmed),ended(E::Refused),refusal,ended(E::NodeSilent),ended(E::NodeEnded),ended(E::TimedOut),
                (unsigned long)f.capped,(unsigned long)f.noNode,(unsigned long)f.reasked,(unsigned long)c.strays,(unsigned long)f.passedOver,(unsigned long)bad.load(),(unsigned long)c.rows,(unsigned long)high::letGo.load());
}
}
