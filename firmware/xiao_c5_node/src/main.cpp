// Lookout is free software under the GNU General Public License, version 3, with an additional permission
// under section 7 for Espressif's compiled libraries. The terms are in LICENSE and README.md.
#include <algorithm>
#include <atomic>
// A Lookout radio node. One board, one radio, one job: sweep the Wi-Fi channels the handheld
// is not on, and bring what was heard to the channel where the handheld waits. Or, if the
// handheld asks it to (src/node_roles.h), listen for Bluetooth and nothing else, and bring that.
//
//   scan a couple of seconds' worth of channels
//   go to the meeting channel and scan it too: it is as busy as any, and no plan covers it
//   say how things are (Hello), hand over the networks (Report)
//   wait a moment there for the handheld's word on what to cover (Assign)
//   carry on from the channel after the last one scanned
//
// And it takes a new image of this firmware from its handheld when one is offered (the Update
// frame, below; docs/NODE_UPDATES.md): fetched into the flash's other place, checked, started
// on trial, and kept once the handheld has answered it.
//
// And a board that manages may borrow it (the Lend frame; src/node_lend.h): it leaves its round, sits on one
// channel keeping the strength of every frame one address sends, and visits as ever to hand those over, until
// the board says stop or says nothing for the lease's seconds. No scan runs meanwhile.
//
// It keeps nothing: no card, no list of what it has seen. The handheld does the remembering.
// The serial port is told counts only.
#include <Arduino.h>
#include <WiFi.h>
#include <BLEDevice.h>           // Named so the build finds the framework library the scan header uses.
#include <esp_heap_caps.h>
#include <new>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <driver/temperature_sensor.h>
#include "skateboard/core/node_link.h"
#include "esp32-c5/node_radio.h"
#include "esp32-c5/node_update.h"
#include "node_update_key.h"
#include "esp32-c5/node_scan_listener.h"
#include "esp32-c5/node_channel_scan.h"
#include "esp32-c5/node_sweep.h"
#include "skateboard/core/network_evidence.h"
#include "esp32-c5/wifi_scan.h"
#include "esp32-c5/ble_scan.h"
#include "skateboard/core/ble_heard.h"
#include "ble_relay.h"
#include "drone_relay.h"
#include "told_alerts.h"
#include "flock_probe.h"
#include "node_kept_handheld.h"
#include "node_board_choice.h"
#include "node_lend.h"
#include "pairing_run.h"
#include "card_put.h"                    // Its line reader, for the cable.
#include "iq_capture.h"
#include "spectrum_sweep.h"
#include <heap_memory_layout.h>
SOC_RESERVE_MEMORY_REGION(0x40830000,0x40830800,lookout_iq);          // Where the radio writes a burst: kept out of the heap.
#ifdef LOOKOUT_NODE_LED_DATA
#include "node_led.h"
#endif
#ifdef LOOKOUT_NODE_SCREEN_DC
#include "node_screen.h"
extern "C" const uint8_t boot_art_160x80[];
#endif

#ifdef LOOKOUT_RETURN_BENCH
#include "bench_return_io.h"
#endif

#ifndef LOOKOUT_BUILD
#define LOOKOUT_BUILD "DEV"
#endif
#ifndef LOOKOUT_NODE_NETWORK
#define LOOKOUT_NODE_NETWORK 0   // 0 is open: any Lookout handheld takes this node's reports.
#endif

namespace nodelink=skateboard::core::nodelink;
namespace c5=skateboard::platform::esp32c5;

// Which board this is built for: 1 the XIAO ESP32-C5, 2 the T-Dongle C5. A node takes only an
// image made for its own board.
#ifndef LOOKOUT_NODE_BOARD
#define LOOKOUT_NODE_BOARD 1
#endif
#ifndef LOOKOUT_NODE_BUILD
#define LOOKOUT_NODE_BUILD 32               // A bench build may claim a later number, to be offered over the air.
#endif
#define LOOKOUT_TEXT_OF(x) #x
#define LOOKOUT_TEXT(x) LOOKOUT_TEXT_OF(x)
// What tools/node_image.py reads out of a built image, so that what it signs is what the image is.
extern const char nodeImageMark[];
const char nodeImageMark[]="LOOKOUT-NODE-IMAGE build=" LOOKOUT_TEXT(LOOKOUT_NODE_BUILD) " board=" LOOKOUT_TEXT(LOOKOUT_NODE_BOARD);
// What the installer reads before writing: whose program, for which board, from which commit (web/flasher).
extern const char imageMark[];
#if LOOKOUT_NODE_BOARD==2
const char imageMark[]="LOOKOUT-IMAGE kind=tdongle build=" LOOKOUT_BUILD;
#else
const char imageMark[]="LOOKOUT-IMAGE kind=xiao build=" LOOKOUT_BUILD;
#endif
// The framework would keep a new image the moment it starts. This one is kept when its handheld has answered it.
extern "C" bool verifyRollbackLater() {return true;}
static constexpr uint16_t nodeBuild=LOOKOUT_NODE_BUILD;     // 32: a frame in the clear is refused by the name in it too, and a fetch has a limit in all. 31: it hands on what a drone says of itself (the Drone frame, src/drone_relay.h; a board from before that refuses the frame and carries on). 30: it tells of a deauth flood or a Pwnagotchi on its round, and keeps Bluetooth over a missed visit. 29: it can be given its owner's key by cable, and then says and takes nothing unlocked (src/pairing.h). 28: lent, it also sweeps a band for its board and hands over rows (LendSpectrum; lent::sweeping, below). 27: it takes a Lend from the board it works for: off its round to sit on one channel and hand over one address's signal (src/node_lend.h). 26: it goes by a board's standing, and takes no Assign from a board that is not its own (src/node_board_choice.h). 25: nothing new again; the number the fetch from a handheld's own flash ran under. 24: nothing new; the number build 23's proof ran under, so the source is level with the nodes. 23: the board it works for is kept through a restart, so an update does not leave it to whoever answers first (src/node_kept_handheld.h). 22: nothing new in the node; a later number to prove an update served by the S31 board. 21: it says how warm its chip is, about every ten seconds (the Chip frame; a handheld from before that refuses the frame and deals as it did). 12: of each Bluetooth device it says whether it advertised that it takes connections, and its name whole, up to 29 characters where 12 was the most (a handheld from before that refuses the frame). 11: it takes a new image of itself from its handheld, checked and on trial. 10: in the Bluetooth role it visits the handheld between two passes, the scan held for the visit. 9: when asked, it listens for Bluetooth and not Wi-Fi, and hands over the devices it hears. 8: the meeting channel is scanned at each visit; the Detail carries the networks a visit had no room to return. 7: per-channel driver scan totals. 6: after the Detail an Activity (frames heard on each channel and how long it listened) and Devices (clients and probes heard). 5: after each Hello a Detail: the plan in force, the queue, drops and deliveries. 4: Remote ID; sweeps count complete successful plans.
// Kept through a restart, lost when power really goes: how many times this node has started.
RTC_NOINIT_ATTR static uint32_t startsMark;
RTC_NOINIT_ATTR static uint16_t startsKept;
static uint8_t resetWhy=0;
static constexpr uint32_t sliceMs=2000;          // How long to scan between visits to the meeting channel.
static constexpr size_t mostHeld=160,mostPerChannel=32;

static uint8_t nodeId[3];
static nodelink::Plan plan;                      // What to cover. Until the handheld says, every channel but the meeting one.
#ifdef LOOKOUT_PRODUCTIVE_BENCH
#include "bench_productive.h"
static productive::Recent recentHigh;
static bool bonusDue=false;
#endif
static nodelink::Network held[mostHeld];static size_t heldCount=0;
static wifi_ap_record_t records[mostPerChannel];
static c5::NodeSweep sweep;
static uint32_t networksSent=0,overHeld=0;
static uint16_t sequence=0;
static bool listenerReady=false;
static uint32_t truncatedAps=0;
static uint32_t ridSeen=0,ridOver=0,ridIncomplete=0;

static nodelink::Network* hold(const uint8_t address[6],bool remoteId) {
    const auto slot=skateboard::core::networkSlot(held,heldCount,mostHeld,address,remoteId);
    if(slot.index==mostHeld){++overHeld;return nullptr;}
    auto& row=held[slot.index];
    if(!slot.existing) {
        if(slot.displaced)++overHeld;
        else ++heldCount;
        row={};memcpy(row.bssid,address,6);
    }
    return &row;
}
static void holdRemoteId(const c5::remoteid::Observation& observed) {
    ++ridSeen;
#ifdef LOOKOUT_PRODUCTIVE_BENCH
    if(productive::directHigh(observed.address,"",skateboard::core::networkRemoteId))
        recentHigh.observe(plan,observed.channel,millis());
#endif
    auto* row=hold(observed.address,true);
    if(!row){++ridOver;return;}
    row->flags|=skateboard::core::networkRemoteId;
    row->channel=observed.channel;row->signal=observed.signal;
}

// The handheld's word, taken in the Wi-Fi task and acted on in the loop.
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
// `asked` and `askedFrom` are under `guard`. The flag that says there is one is looked at outside it, and the
// count is written in one task and read in another: both are atomics.
static nodelink::Plan asked;static uint8_t askedFrom[6];static std::atomic<bool> askedNew{false};
static std::atomic<uint32_t> assignsHeard{0};
// A board's standing, as last said to this node: taken by the loop at the end of a visit, before any Assign.
// A standing said: one place for this node's own board's and one for any other's, so that neither puts the other
// out within a visit. Whose board it is the loop says at the start of each visit (ownBoard): a word read while it
// changes is one frame misfiled, at the visit a node changes boards.
static uint8_t standingSaid[2]={0,0},standingFrom[2][6];static std::atomic<bool> standingNew[2]={{false},{false}};
static uint8_t ownBoard[6];static std::atomic<bool> ownBoardHeld{false};static std::atomic<uint32_t> assignsElse{0};
static std::atomic<uint32_t> standingsHeard{0};
// An image on offer, taken in the Wi-Fi task likewise and acted on in the loop (update::step, below).
namespace update {
static nodelink::Offer asked;static uint8_t askedFrom[6];static std::atomic<bool> askedNew{false};
}
// A board's asking to borrow this node, likewise (lent::take, below).
namespace lent {
static nodelink::LendAsk asked;static uint8_t askedFrom[6];static std::atomic<bool> askedNew{false};
static std::atomic<uint32_t> asksHeard{0};
}

#ifdef LOOKOUT_NODE_TUNE_BENCH
// Bench only: how fast one node by itself finds the networks around it at a given stay per
// channel. Every distinct access point address is counted once; a line every five seconds.
namespace tune {
static uint64_t seen[4096];static uint32_t distinct=0,records=0,distinctMeeting=0,meetingScans=0,meetingScanMs=0;
static void heard(const uint8_t* a,bool meeting) {
    uint64_t key=0;for(int i=0;i<6;++i)key=key<<8|a[i];
    key|=uint64_t(1)<<48;
    for(uint32_t at=static_cast<uint32_t>((key*0x9E3779B97F4A7C15ull)>>52),tries=0;tries<4096;at=(at+1)&4095,++tries) {
        if(seen[at]==key)return;
        if(!seen[at]){seen[at]=key;++distinct;if(meeting)++distinctMeeting;return;}
    }
}
}
#endif
// The owner's key, given by cable (src/pairing.h; tools/pair.py). A node says six digits that stand for it and never the key.
// With one it says and takes nothing unlocked; without, all is as it was. The loop alone has this.
namespace paired {
static void say(const char* line) {char out[lookout::pairing::answerRoom+2];const int n=snprintf(out,sizeof out,"\n%s\n",line);if(n>0)Serial.write(reinterpret_cast<const uint8_t*>(out),static_cast<size_t>(n));}
static lookout::pairing::Run<c5::NodeRadio> run(lookout::pairing::Kind::Node,say);
// Once a round: what the cable has said since the last. A computer that asks waits a round or two for its answer.
static void cable() {
#ifndef LOOKOUT_RETURN_BENCH                                          // A bench build that reads the port itself keeps it.
    static char text[lookout::pairing::wordMost];static lookout::cardput::Lines lines(text,sizeof text);
    for(unsigned most=0;most<1024 && Serial.available();++most) {
        const int c=Serial.read();
        if(c<0)break;
        if(lines.byte(static_cast<uint8_t>(c))!=lookout::cardput::Lines::Got::Line)continue;
        if(run.heard(lines.text(),lines.size()))run.step(millis());
        lookout::pairing::wipe(text,sizeof text);
    }
#endif
}
}
static void defaultPlan() {
    static constexpr uint8_t all[]={1,2,3,4,5,6,7,8,9,10,11,12,13,36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,144,
                                    149,153,157,161,165};
    plan=nodelink::Plan{};
    plan.active=false;            // Until a handheld says otherwise a node only listens: its own choice is never to ask.
    for(const uint8_t channel:all)if(channel!=nodelink::reportChannel && plan.count<nodelink::Plan::most)plan.channels[plan.count++]=channel;
#ifdef LOOKOUT_NODE_TUNE_BENCH
    plan.dwellMs=LOOKOUT_NODE_TUNE_DWELL;plan.active=LOOKOUT_NODE_TUNE_ACTIVE;
#ifdef LOOKOUT_NODE_TUNE_CHANNEL
    plan.count=1;plan.channels[0]=LOOKOUT_NODE_TUNE_CHANNEL;                 // One channel, visited over and over.
#endif
#endif
}
static void onFrame(const uint8_t* frame,size_t length,int8_t,const uint8_t* from) {
    nodelink::Header header;
    if(!nodelink::read(frame,length,LOOKOUT_NODE_NETWORK,header) || (header.kind!=nodelink::Assign && header.kind!=nodelink::Update && header.kind!=nodelink::Standing && header.kind!=nodelink::Lend))return;
    // For this node, or for every node (an address of all ones).
    const bool mine=!memcmp(header.node,nodeId,3),everyone=header.node[0]==0xFF && header.node[1]==0xFF && header.node[2]==0xFF;
    if(header.kind==nodelink::Standing) {                                  // A board's standing: the loop weighs it against the board this node has.
        nodelink::StandingNow now;
        if((!mine && !everyone) || !nodelink::readStanding(frame,length,now))return;
        const int which=ownBoardHeld.load() && !memcmp(from,ownBoard,6)?0:1;
        portENTER_CRITICAL(&guard);standingSaid[which]=now.standing;memcpy(standingFrom[which],from,6);standingNew[which]=true;portEXIT_CRITICAL(&guard);
        standingsHeard.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==nodelink::Lend) {                                      // To this node by name, and only its own board's: the loop asks again whose it is.
        nodelink::LendAsk ask;
        if(!mine || !nodelink::readLend(frame,length,ask) || !ownBoardHeld.load() || memcmp(from,ownBoard,6))return;
        portENTER_CRITICAL(&guard);lent::asked=ask;memcpy(lent::askedFrom,from,6);lent::askedNew=true;portEXIT_CRITICAL(&guard);
        lent::asksHeard.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==nodelink::Update) {                                    // An image on offer: to this node by name, never to all.
        nodelink::Offer offer;
        if(!mine || !nodelink::readUpdate(frame,length,offer))return;
        portENTER_CRITICAL(&guard);update::asked=offer;memcpy(update::askedFrom,from,6);update::askedNew=true;portEXIT_CRITICAL(&guard);
        return;
    }
    nodelink::Plan read;
    if((!mine && !everyone) || !nodelink::readAssign(frame,length,read) || (!read.count && !read.bluetooth))return;
    // With a board of its own, another board's plan is not kept: it would take the place of its own board's, heard
    // a moment before, and the visit would count as unanswered (a board that deals every Hello it overhears).
    if(ownBoardHeld.load() && memcmp(from,ownBoard,6)){assignsElse.fetch_add(1,std::memory_order_relaxed);return;}
    portENTER_CRITICAL(&guard);asked=read;memcpy(askedFrom,from,6);askedNew=true;portEXIT_CRITICAL(&guard);
    assignsHeard.fetch_add(1,std::memory_order_relaxed);
}
// One channel: listen, and add what is there to what is held. A network already held keeps
// its place and takes the newer reading.
static nodelink::ScanTotalsLog scanTotals;
static bool scanChannel(uint8_t channel) {
    uint16_t got=0;
    const bool ok=c5::scanNodeChannel(channel,plan.active,plan.dwellMs,records,mostPerChannel,got,truncatedAps);
    scanTotals.record(channel,ok,got);
    if(!ok)return false;
#ifdef LOOKOUT_RETURN_BENCH
    returnio::tick();
    returnio::capture.visit(channel);
#endif
    for(uint16_t i=0;i<got;++i) {
        const wifi_ap_record_t& r=records[i];
#ifdef LOOKOUT_RETURN_BENCH
        if(channel==r.primary)returnio::capture.returned(channel,r.bssid);
#endif
#ifdef LOOKOUT_PRODUCTIVE_BENCH
        if(r.primary==channel && productive::directHigh(r.bssid,reinterpret_cast<const char*>(r.ssid),0))
            recentHigh.observe(plan,channel,millis());
#endif
#ifdef LOOKOUT_NODE_TUNE_BENCH
        tune::heard(r.bssid,r.primary==nodelink::reportChannel);++tune::records;
#endif
        auto* saved=hold(r.bssid,false);
        if(!saved)continue;
        nodelink::Network& n=*saved;
        snprintf(n.name,sizeof n.name,"%s",reinterpret_cast<const char*>(r.ssid));
        n.channel=r.primary;n.signal=r.rssi;
        n.security=c5::WifiScan::securityOf(r.authmode);n.cipher=c5::WifiScan::cipherOf(r.pairwise_cipher);
        n.modes=static_cast<uint8_t>((r.phy_11b?1:0)|(r.phy_11g?2:0)|(r.phy_11n?4:0)|(r.phy_11a?8:0)|(r.phy_11ac?16:0)|(r.phy_11ax?32:0));
        n.flags=(n.flags & skateboard::core::networkRemoteId) | (r.wps?skateboard::core::networkWps:0) | (r.ftm_responder?skateboard::core::networkFtm:0);
        n.widthMhz=r.bandwidth==WIFI_BW80?80:r.bandwidth>=WIFI_BW160?160:r.second==WIFI_SECOND_CHAN_NONE?20:40;
        const char a=r.country.cc[0],b=r.country.cc[1];const bool letters=a>='A' && a<='Z' && b>='A' && b<='Z';
        n.country[0]=letters?a:0;n.country[1]=letters?b:0;
    }
    return true;
}
// The handheld, once it has spoken: frames go to it by address, so each is known to have arrived or not.
static uint8_t handheld[6];static bool haveHandheld=false;static uint8_t silentVisits=0;
// Which board that is, kept through a restart but not through a loss of power (src/node_kept_handheld.h).
RTC_NOINIT_ATTR static lookout::nodekept::Kept keptHandheld;static bool startedWithHandheld=false;
// Which board it is to be, where more than one is in reach: by their standing (src/node_board_choice.h).
static lookout::nodeboard::Choice choice;static uint32_t looksSent=0,assignsNotMine=0,boardsMoved=0;
// Visits since the handheld itself last answered. A hello that was acknowledged is not an answer: the radio of
// a handheld that is powered acknowledges whatever is sent to its address, with its node link switched off as
// well as on (NODES switched off, a node that went by it would go on as it was, asking,
// without end). The handheld answers every hello with what it wants done; that is what counts.
static uint8_t unanswered=0;
static uint32_t delivered=0,notDelivered=0,retries=0,detailsSent=0,activitySent=0;
// Where the time goes, in milliseconds since start: on channels listening, and away at the meeting channel.
static uint32_t listenMs=0,visitMs=0,channelVisits=0,meetings=0,meetingScans=0;
// What the last slice heard on each channel, for the next visit.
static skateboard::core::ChannelCount activity[nodelink::activityMost];static size_t activityCount=0;
// Clients and probes the last slice heard, likewise.
static skateboard::core::HeardDevice devices[32];static size_t deviceCount=0;static uint32_t devicesSent=0,devicesOver=0;
// One frame to the handheld, asked again a few times if it does not acknowledge: its radio is
// often on Bluetooth for a moment.
static bool toHandheld(const uint8_t* frame,size_t length,uint32_t until) {
    for(int attempt=0;attempt<6 && static_cast<int32_t>(until-millis())>0;++attempt) {
        if(c5::NodeRadio::deliver(handheld,frame,length)){++delivered;return true;}
        ++retries;
        delay(10);
    }
    ++notDelivered;
    return false;
}
// Frames that throw clients off a network, counted as this node goes round, and a run of them told to its board at the
// next visit and at every visit after while it goes on (src/air_alerts.h, Passing). Nothing of the round is given up for it.
// A Pwnagotchi's beacon is told the same way. The serial port is told counts only.
namespace kicks {
static lookout::airalert::Passing run;
static lookout::airalert::Beacons beacons;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;                   // Round `run` and `beacons`: the radio's task hands frames in, the loop does the rest.
static uint32_t said=0,lost=0;
// In the radio's task, for every frame: all but the few these are about are let go before the lock.
static void frame(const uint8_t* heard,size_t length,int8_t signal,uint8_t channel) {
    const bool beacon=lookout::airalert::pwnagotchi(heard,length);
    if(!beacon && !lookout::airalert::throwsOff(heard,length))return;
    const uint32_t at=millis();
    portENTER_CRITICAL(&lock);if(beacon)beacons.frame(signal,channel,at);else run.frame(heard,length,signal,at);portEXIT_CRITICAL(&lock);
}
static void stay(uint8_t channel) {const uint32_t at=millis();portENTER_CRITICAL(&lock);run.stay(channel,at);portEXIT_CRITICAL(&lock);}
static void left() {const uint32_t at=millis();portENTER_CRITICAL(&lock);run.left(at);portEXIT_CRITICAL(&lock);}
static void visit(uint32_t until) {
    static uint16_t sequence=0;
    lookout::airalert::Passing::Run runs[lookout::airalert::Passing::slots];
    lookout::airalert::Passing::Run beacon{};
    portENTER_CRITICAL(&lock);const size_t count=run.take(runs,lookout::airalert::Passing::slots,millis());const bool heard=beacons.take(beacon,millis());portEXIT_CRITICAL(&lock);
    if(!count && !heard)return;
    uint8_t out[nodelink::maxFrame];nodelink::AlertsWriter writer(out,sizeof out);
    if(!writer.begin(LOOKOUT_NODE_NETWORK,nodeId,0,sequence++))return;
    for(size_t i=0;i<count;++i)writer.add(lookout::told::fromRun(runs[i],millis()));
    if(heard)writer.add(lookout::told::fromRun(beacon,millis(),lookout::told::Pwnagotchi));
    if(toHandheld(out,writer.size(),until)){++said;return;}
    ++lost;portENTER_CRITICAL(&lock);run.notSaid();beacons.notSaid();portEXIT_CRITICAL(&lock);
}
static void line() {
    static uint32_t was=0;
    portENTER_CRITICAL(&lock);const uint32_t frames=run.frames(),runs=run.runs(),pwn=beacons.heard();portEXIT_CRITICAL(&lock);
    if(frames+pwn==was)return;
    was=frames+pwn;Serial.printf("NODE_KICKS,frames=%lu,runs=%lu,pwnagotchi=%lu,said=%lu,lost=%lu\n",static_cast<unsigned long>(frames),static_cast<unsigned long>(runs),static_cast<unsigned long>(pwn),static_cast<unsigned long>(said),static_cast<unsigned long>(lost));
}
}
// What a drone says of itself, by Wi-Fi in the listener's task or by Bluetooth in the scan's, kept for the next visit and
// handed to the board (src/drone_relay.h). The serial port is told counts only.
namespace drones {
static lookout::DroneRelay* relay=nullptr;                               // In external memory. Without it there is none of this, and the rest goes on.
static void begin() {
    if(void* room=heap_caps_malloc(sizeof(lookout::DroneRelay),MALLOC_CAP_SPIRAM))relay=new(room) lookout::DroneRelay;
    if(relay)skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,size_t size){relay->heard(address,messages,size,millis());};
}
static void visit(uint32_t until) {
    if(!relay)return;
    uint8_t out[nodelink::droneSize(nodelink::droneMessagesMost)];
    relay->visit(out,sizeof out,LOOKOUT_NODE_NETWORK,nodeId,millis(),[until](const uint8_t* frame,size_t length){return toHandheld(frame,length,until);});
}
static void line() {
    static uint32_t was=0;
    if(!relay || relay->messages()+relay->missed()==was)return;
    was=relay->messages()+relay->missed();
    Serial.printf("NODE_DRONES,messages=%lu,handed=%lu,lost=%lu,old=%lu,missed=%lu\n",static_cast<unsigned long>(relay->messages()),static_cast<unsigned long>(relay->handed()),
                  static_cast<unsigned long>(relay->lost()),static_cast<unsigned long>(relay->old()),static_cast<unsigned long>(relay->missed()));
}
}
// The Bluetooth role. When the handheld asks, the Wi-Fi sweep stops, the radio stays on the
// meeting channel for the link alone, and the same scan a handheld runs listens for Bluetooth
// in passes of three seconds. What a pass heard that is due (src/ble_relay.h) waits in a queue
// for the next visit. The host is started the first time the role is given and stays up.
// Two settings of the Bluetooth role, as measured at the desk.
// A node that listens for Bluetooth while it sends to the handheld is asked again for most of
// its frames, so it visits between two passes with the scan held: 1. 0 is build 9's way,
// a visit every slice with the scan running, kept to compare against.
#ifndef LOOKOUT_NODE_BLE_VISIT_BETWEEN
#define LOOKOUT_NODE_BLE_VISIT_BETWEEN 1
#endif
// How much of every 160 ms it listens, in units of 0.625 ms: 256 is all of it. Less made the
// link cleaner too, and heard fewer devices.
#ifndef LOOKOUT_NODE_BLE_WINDOW
#define LOOKOUT_NODE_BLE_WINDOW 256
#endif
// For a trial on one node, and off: 1 has the scan hand over every advertisement and not one a device in a pass, so that a
// drone's messages, which Bluetooth carries one at a time, come faster. What it costs the rest of the scan is not measured.
#ifndef LOOKOUT_NODE_BLE_EVERY_REPORT
#define LOOKOUT_NODE_BLE_EVERY_REPORT 0
#endif
namespace blue {
namespace core=skateboard::core;
constexpr size_t queueMost=256;
// `role` and `up` are read by the scan's task and the loop alike, and how much is queued is read outside the
// lock for the status a node sends: atomics. The queue itself stays under `lock`.
static std::atomic<bool> role{false},up{false};static bool made=false;
static uint8_t startTries=0;static uint32_t startTriedAt=0;
static core::BleHeard *queue=nullptr,*sending=nullptr;static std::atomic<size_t> queued{0};      // The queue is under `lock`: the scan's task fills it, the loop empties it.
static SemaphoreHandle_t lock=nullptr;
static lookout::BleRelay relay;
static std::atomic<uint32_t> passes{0},quarantined{0},over{0},sent{0},dueTotal{0};
// Its place in the queue, or the next free one; queueMost with none.
static size_t placeOf(const uint8_t address[6]) {size_t at=0;while(at<queued && memcmp(queue[at].address,address,6))++at;return at;}
// Heard again before the visit, or, `older`, back from a visit that did not take it: one row that knows all of it.
static void put(const core::BleHeard& d,bool older=false) {
    const size_t at=placeOf(d.address);
    if(at==queueMost){over=over+1;return;}
    if(at==queued){++queued;queue[at]=d;}
    else queue[at]=older?core::bleJoined(queue[at],d):core::bleJoined(d,queue[at]);
}
static void before(void*,core::DeviceTracker::Sighting* heard,size_t kept,uint32_t) {
    if(!role)return;
    const uint32_t now=millis();uint32_t due=0;
    xSemaphoreTake(lock,portMAX_DELAY);
    // The role is asked again with the lock held: set() lays it down and empties the queue under this lock,
    // and a pass that was let in just before must not fill the queue again behind it (the one look before the lock left that gap).
    for(size_t i=0;role && i<kept;++i) {
        if(placeOf(heard[i].address)==queueMost){over=over+1;continue;}   // Before the relay is asked: what has no place was not handed over, and is due at the next pass.
        if(!relay.due(heard[i].address,heard[i].signal,lookout::BleRelay::evidence(heard[i]),now))continue;
        put(core::BleHeard::from(heard[i],c5::BleScan::ownServiceFromData(i)));++due;
    }
    xSemaphoreGive(lock);
    dueTotal=dueTotal+due;
}
static void after(void*,const c5::BlePassReport& r) {
    passes=passes+1;
    if(r.quarantined){quarantined=quarantined+1;return;}
    Serial.printf("NODE_BLE,pass=%lu,devices=%u,random=%u,named=%u,over=%lu,reports=%lu,waiting=%u,internal_free=%u\n",static_cast<unsigned long>(r.pass),
                  static_cast<unsigned>(r.kept),static_cast<unsigned>(r.random),static_cast<unsigned>(r.named),static_cast<unsigned long>(r.over),
                  static_cast<unsigned long>(r.reportsAdmitted),static_cast<unsigned>(queued),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}
// Take the role up or lay it down. False if the scan could not be started: the node then keeps sweeping.
static bool set(bool on,bool active) {
    if(on && !made) {
        void* table=heap_caps_aligned_alloc(8,sizeof(core::DeviceTracker),MALLOC_CAP_SPIRAM);
        queue=static_cast<core::BleHeard*>(heap_caps_calloc(queueMost,sizeof *queue,MALLOC_CAP_SPIRAM));
        sending=static_cast<core::BleHeard*>(heap_caps_calloc(queueMost,sizeof *sending,MALLOC_CAP_SPIRAM));
        auto* seen=static_cast<lookout::BleRelay::Entry*>(heap_caps_calloc(lookout::BleRelay::room,sizeof(lookout::BleRelay::Entry),MALLOC_CAP_SPIRAM));
        if(!lock)lock=xSemaphoreCreateMutex();
        if(table && queue && sending && seen && lock) {
            made=true;
            relay.begin(seen);
            c5::BleScanConfig config;config.active=active;config.seconds=3;config.window=LOOKOUT_NODE_BLE_WINDOW;config.everyReport=LOOKOUT_NODE_BLE_EVERY_REPORT;
            c5::BleScan::begin(*new(table) core::DeviceTracker,config,before,after);
            c5::BleScan::pause(true);
            up=c5::BleScan::start();
        } else {
            // Not made this time: given back, so that the next time the role is asked for it is tried again.
            // One failed try used to be the last.
            heap_caps_free(table);heap_caps_free(queue);heap_caps_free(sending);heap_caps_free(seen);
            queue=sending=nullptr;
        }
        Serial.printf("NODE_BLE,start,made=%d,up=%d,internal_free=%u\n",made,up.load(),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    }
    if(!made)return !on;
    // Queue revocation even while the task is down. A failed first start
    // has no role yet and must stay parked until a fresh assignment.
    const bool accept=on && (up || role);
    c5::BleScanConfig config;config.active=accept && active;config.seconds=3;config.window=LOOKOUT_NODE_BLE_WINDOW;config.everyReport=LOOKOUT_NODE_BLE_EVERY_REPORT;
    c5::BleScan::configure(config);
    xSemaphoreTake(lock,portMAX_DELAY);
    role=accept;if(!accept)queued=0;
    xSemaphoreGive(lock);
    c5::BleScan::pause(!accept);
    return !on || accept;
}
static size_t waiting() {return role?queued.load():0;}
// A task that was made is not a scan that runs. The kit says how the start went: out of memory, or no
// Bluetooth host. The scan is then down and said to be; it is started again, three times at most and half a
// minute apart. Called from the loop.
static void watch() {
    if(!made)return;
    const auto health=c5::BleScan::health();
    const bool dead=health==c5::BleScan::Health::NotStarted || health==c5::BleScan::Health::NoMemory || health==c5::BleScan::Health::NoHost;
    if(!dead){if(health==c5::BleScan::Health::Running && !up){up=true;Serial.println("NODE_BLE,health=running");}return;}
    if(up){up=false;Serial.printf("NODE_BLE,health=%d,down=1\n",static_cast<int>(health));}
    if(startTries<3 && millis()-startTriedAt>=30000) {
        startTriedAt=millis();++startTries;
        const bool again=c5::BleScan::start();
        Serial.printf("NODE_BLE,restart=%u,started=%d\n",startTries,again);
    }
}
}
// How warm the chip is, by its own sensor (the framework's driver/temperature_sensor.h). Set up once at start
// for -10 to 80 degrees, the range the chip's own table gives its least error in (one degree; outside it the
// reading is still given, and is worth less). Read at a visit and told the handheld about every ten seconds:
// it changes slowly, and every frame is one more for the handheld's radio to take.
namespace chip {
static constexpr uint32_t everyMs=10000;
static temperature_sensor_handle_t sensor=nullptr;
static bool told=false;static uint32_t toldAt=0,said=0,unread=0;static int8_t last=0;
static void begin() {
    temperature_sensor_config_t config{};
    config.range_min=-10;config.range_max=80;config.clk_src=TEMPERATURE_SENSOR_CLK_SRC_DEFAULT;
    if(temperature_sensor_install(&config,&sensor)!=ESP_OK){sensor=nullptr;return;}
    if(temperature_sensor_enable(sensor)!=ESP_OK){temperature_sensor_uninstall(sensor);sensor=nullptr;}
}
static bool due(uint32_t now) {return sensor && (!told || now-toldAt>=everyMs);}
// False if there is no sensor or it would not say: nothing is then sent, and the handheld shows none.
static bool read(nodelink::ChipNow& out) {
    float celsius=0;
    if(!sensor || temperature_sensor_get_celsius(sensor,&celsius)!=ESP_OK || !(celsius>-200 && celsius<200)){++unread;return false;}
    out.marks=nodelink::HasTemperature;out.celsius=last=nodelink::wholeCelsius(celsius);
    return true;
}
}
// Asking was a handheld's word. With that handheld gone the word is gone too: the node keeps its
// place and its channels and only listens, until a handheld says otherwise.
static void listenOnly() {
    if(!plan.active)return;
    plan.active=false;
    if(plan.bluetooth)blue::set(true,false);
    Serial.println("NODE,listen_only=1");
}
// A new image of this firmware, offered by the handheld (Skateboard's core/node_link.h, Update,
// and platform/esp32-c5/node_update.h; docs/NODE_UPDATES.md).
//
// An offer is taken only if it is for this board, of a later build than this one, small
// enough, and signed by the key whose public half is src/node_update_key.h. The image is then
// fetched from the handheld's own access point into the flash's other place and checked
// against the offer's size and SHA-256; only then does the node restart into it. It starts on
// trial: kept when the handheld has acknowledged a hello from it, given up after three minutes
// without one, and given up by the bootloader if it restarts first for any reason.
#ifndef LOOKOUT_NODE_TRIAL_MS
#define LOOKOUT_NODE_TRIAL_MS 180000
#endif
namespace update {
// Kept through a restart: that a new image was started, and which build it was to be.
RTC_NOINIT_ATTR static uint32_t trialMark;
RTC_NOINIT_ATTR static uint16_t trialBuild;
static constexpr uint32_t trialSet=0x54524C31u;
static bool onTrial=false;
static nodelink::UpdateState toSay;static bool haveToSay=false;          // One thing to tell the handheld, kept until it is acknowledged.
static volatile uint32_t received=0;
static uint32_t offers=0,refused=0,fetches=0;
static bool tell() {
    uint8_t frame[nodelink::updatedSize];
    if(!haveHandheld || !nodelink::writeUpdated(frame,sizeof frame,LOOKOUT_NODE_NETWORK,nodeId,toSay))return false;
    for(int attempt=0;attempt<6;++attempt){if(c5::NodeRadio::deliver(handheld,frame,sizeof frame))return true;delay(10);}
    return false;
}
static void say(uint8_t step,uint16_t build,uint32_t got=0) {
    toSay.board=LOOKOUT_NODE_BOARD;toSay.step=step;toSay.build=build;toSay.received=got;
    haveToSay=!tell();
}
// At start: is this image on trial, and did one that was started not keep?
static void begin() {
    onTrial=c5::NodeUpdate::onTrial();
    const bool marked=trialMark==trialSet;
    Serial.printf("NODE_UPDATE,start,trial=%d,marked=%d,room=%u\n",onTrial,marked,static_cast<unsigned>(c5::NodeUpdate::room()));
    if(!marked || onTrial)return;
    // A new image was started and this is not it on trial: it is the one before, back again;
    // or it is the new one and this chip's bootloader holds no trials, so it is simply kept.
    toSay.board=LOOKOUT_NODE_BOARD;toSay.step=trialBuild==nodeBuild?nodelink::Kept:nodelink::WentBack;toSay.build=nodeBuild;toSay.received=0;haveToSay=true;
    trialMark=0;
}
// The handheld has just acknowledged a hello: an image on trial is kept, and what there is to say is said.
static void handheldAnswered() {
    if(onTrial) {
#ifdef LOOKOUT_NODE_BENCH_NEVER_KEEP
        const bool kept=false;                                           // Bench only: an image that never keeps itself, to see it given up.
#else
        const bool kept=c5::NodeUpdate::keep();
#endif
        Serial.printf("NODE_UPDATE,kept=%d,after_ms=%lu\n",kept,static_cast<unsigned long>(millis()));
        if(kept){onTrial=false;trialMark=0;toSay.board=LOOKOUT_NODE_BOARD;toSay.step=nodelink::Kept;toSay.build=nodeBuild;toSay.received=0;haveToSay=true;}
    }
    if(haveToSay && tell())haveToSay=false;
}
// In the loop, after each visit: an image on trial too long is given up; an offer is weighed and, if good, taken.
static void step() {
    if(onTrial && millis()>=LOOKOUT_NODE_TRIAL_MS) {
        Serial.println("NODE_UPDATE,going_back=1");
        delay(100);
        c5::NodeUpdate::goBack();                                        // Restarts into the image before this one.
        ESP.restart();                                                   // It would not: a restart while on trial has the bootloader go back instead.
    }
    if(!askedNew)return;
    nodelink::Offer offer;uint8_t from[6];
    portENTER_CRITICAL(&guard);offer=asked;memcpy(from,askedFrom,6);askedNew=false;portEXIT_CRITICAL(&guard);
    if(onTrial || !haveHandheld || memcmp(from,handheld,6))return;       // Only from the handheld this node works for, and not while on trial.
    ++offers;
    const uint32_t began=millis();
    uint8_t why=0;
    if(offer.board!=LOOKOUT_NODE_BOARD)why=nodelink::WrongBoard;
    else if(offer.build<=nodeBuild)why=nodelink::NotNewer;
    else if(offer.size>c5::NodeUpdate::room())why=nodelink::TooLarge;
    else if(!c5::NodeUpdate::signedBy(offer,lookout::nodeUpdateKey))why=nodelink::BadSignature;
    Serial.printf("NODE_UPDATE,offer,board=%u,build=%u,bytes=%lu,refused=%u,weighed_ms=%lu,stack_left=%u\n",offer.board,offer.build,static_cast<unsigned long>(offer.size),why,
                  static_cast<unsigned long>(millis()-began),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    if(why){++refused;say(why,offer.build);return;}
    say(nodelink::Taken,offer.build);
    ++fetches;
    if(blue::up)c5::BleScan::pause(true);                                // Nothing else on the radio while it fetches.
    const uint32_t fetchFrom=millis();
    const nodelink::UpdateStep result=c5::NodeUpdate::fetch(offer,nodelink::reportChannel,received);
    Serial.printf("NODE_UPDATE,fetch,step=%u,received=%lu,ms=%lu,internal_free=%u,internal_low=%u,stack_left=%u\n",static_cast<unsigned>(result),static_cast<unsigned long>(received),
                  static_cast<unsigned long>(millis()-fetchFrom),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    say(result,offer.build,received);
    if(result==nodelink::Fetched) {
        trialMark=trialSet;trialBuild=offer.build;
        Serial.println("NODE_UPDATE,restarting=1");
        delay(200);
        ESP.restart();
    }
    if(blue::role)c5::BleScan::pause(false);
}
}
// Lent to the board it works for (Skateboard's core/node_link.h: Lend, Lent, Readings; src/node_lend.h, which
// decides everything and is tested at the desk). Here: the radio put where the Sitter says, the frames it
// hears there handed in, and its words carried at each visit. The sit is on the channel asked with nothing
// scanning: the listener hands over every frame (the kit's NodeScanListener::every), and the Sitter keeps the
// ones the address being found sent. The visit is the ordinary one, so the board hears the Hello it answers.
// Refused: a purpose this build has not got, a channel the radio will not go to, a node listening for
// Bluetooth, and one with an image on offer or on trial. The serial port is told counts only.
namespace lent {
static lookout::lend::Sitter sitter;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;                   // Round `sitter`: the radio's task hands frames in, the loop does the rest.
static std::atomic<bool> listening{false};                               // On the channel asked, and nowhere else.
static uint8_t board[6];                                                 // Whose asking is held.
static uint32_t sits=0,satMs=0,notReached=0,notOwn=0,said=0,saidLost=0,readingsLost=0,rowsLost=0;
// In the radio's task, for every frame while the node sits. Quick, and nothing that waits.
static void frame(const uint8_t* heard,size_t length,int8_t signal,uint8_t) {
    if(!listening.load(std::memory_order_relaxed))return;
    const uint32_t at=millis();
    portENTER_CRITICAL(&lock);sitter.frame(heard,length,signal,at);portEXIT_CRITICAL(&lock);
}
static bool held() {portENTER_CRITICAL(&lock);const bool is=sitter.lent();portEXIT_CRITICAL(&lock);return is;}
// Lent for a sweep (LendSpectrum): the band swept as the handheld's SPECTRUM sweeps it (its iq_capture.cpp,
// src/spectrum_sweep.h), each finished sweep handed to the Sitter as a row for the next visit. For the moment
// of a burst the radio shuts everything out of 0x40820000 to 0x40840000: so the bursts are taken with
// interrupts off by a task of its own whose stack lies outside that block, and the loop waits for it.
// Measured on a XIAO alone: 5 GHz in 62 steps, about 0.4 s a row at two bursts a step, and no
// settle between tuning and the burst made a row no worse than 2 ms did (bench_spectrum.cpp).
namespace sweeping {
namespace sp=lookout::spectrum;
constexpr size_t burstsAStep=2;constexpr uint32_t settleUs=250;
constexpr uintptr_t shutFrom=0x40820000,shutTo=0x40840000;
struct Work {sp::Transform transform;sp::Sweep taking{1};sp::Gain gain;uint32_t kept[burstsAStep][sp::burstSamples];};
static Work* work=nullptr;static TaskHandle_t task=nullptr;static SemaphoreHandle_t done=nullptr;
static volatile uint8_t bandAsked=1;static volatile uint32_t untilAsked=0;
static uint32_t rows=0,bursts=0,missed=0,turns=0;
static bool ready() {return task!=nullptr;}
static void serve(void*) {
    static portMUX_TYPE shut=portMUX_INITIALIZER_UNLOCKED;
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        auto& sweep=work->taking;
        if(sweep.bandIndex()!=bandAsked)sweep.start(bandAsked);
        ++turns;
        do {
            iq::tune(sweep.centerMHz(),work->gain.value());
            work->gain.limits(iq::gainMost());
            delayMicroseconds(settleUs);
            size_t got=0;
            for(size_t i=0;i<burstsAStep;++i) {
                portENTER_CRITICAL(&shut);const bool arrived=iq::take(sp::burstSamples);portEXIT_CRITICAL(&shut);
                ++bursts;
                if(arrived)iq::keep(work->kept[got++],sp::burstSamples);else ++missed;
            }
            for(size_t i=0;i<got;++i) {
                const uint32_t* words=work->kept[i];
                const bool clipped=work->transform.run([words](size_t k,int& re,int& im){iq::sample(words[k],re,im);});
                sweep.add(work->transform,clipped);
            }
            if(sweep.next()) {
                work->gain.swept(sweep.burstsTaken(),sweep.burstsClipped());
                static lookout::lend::Row row;                           // Not on this task's small stack.
                const size_t cells=sweep.band().cells();
                row.band=sweep.bandIndex();row.count=static_cast<uint8_t>(cells);row.gain=static_cast<uint8_t>(work->gain.value());
                row.bursts=static_cast<uint8_t>(std::min<unsigned>(sweep.burstsTaken(),255));row.clipped=static_cast<uint8_t>(std::min<unsigned>(sweep.burstsClipped(),255));
                row.quietTenths=static_cast<int16_t>(sweep.quietTenths());
                for(size_t c=0;c<cells;++c)row.levels[c]=sweep.live(c);
                portENTER_CRITICAL(&lock);sitter.row(row);portEXIT_CRITICAL(&lock);
                ++rows;
            }
        } while(static_cast<int32_t>(untilAsked-millis())>0);
        iq::release();                                                   // The library's own gain again, before the radio goes back to a channel.
        xSemaphoreGive(done);
    }
}
// The band `channel` lies in, for `ms`. The loop waits here.
static void run(uint8_t channel,uint32_t ms) {
    bandAsked=channel>=32?1:0;untilAsked=millis()+ms;
    xSemaphoreTake(done,0);xTaskNotifyGive(task);
    xSemaphoreTake(done,pdMS_TO_TICKS(ms+2000));
}
// Memory the radio's block does not reach: the low-power memory first, else wherever the heap has some.
static void* outside(size_t bytes) {
    if(void* p=heap_caps_malloc(bytes,MALLOC_CAP_RTCRAM))return p;
    void* tried[24];size_t n=0;void* found=nullptr;
    while(!found && n<24) {
        void* p=heap_caps_malloc(bytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);if(!p)break;
        const auto at=reinterpret_cast<uintptr_t>(p);
        if(at>=shutTo || at+bytes<=shutFrom)found=p;else tried[n++]=p;
    }
    while(n)heap_caps_free(tried[--n]);
    return found;
}
// Once, with the radio up. Without all of it this node says it does not know the purpose, and is lent for FIND as before.
static void begin() {
    constexpr size_t stackBytes=4096;
    void* room=heap_caps_malloc(sizeof(Work),MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    auto* stack=static_cast<StackType_t*>(outside(stackBytes));
    auto* control=static_cast<StaticTask_t*>(outside(sizeof(StaticTask_t)));
    done=xSemaphoreCreateBinary();
    const bool ok=room && stack && control && done;
    if(ok){work=new(room) Work;task=xTaskCreateStatic(serve,"sweep",stackBytes,nullptr,1,stack,control);}
    Serial.printf("NODE_SWEEP,ready=%d,work_bytes=%u,heap=%u\n",task!=nullptr,unsigned(sizeof(Work)),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}
}
// At the top of the loop. While lent: on the channel until a visit is due, then true, and the loop visits and
// scans nothing. False when not lent, or when the lease ran out during the sit: the round, as ever.
static bool sit() {
    using Do=lookout::lend::Sitter::Do;
    portENTER_CRITICAL(&lock);auto now=sitter.step(millis());portEXIT_CRITICAL(&lock);
    if(now.what==Do::Round)return false;
    // A sweep: the band swept until the visit is due, the rows held for it.
    while(now.what==Do::Sweep && sweeping::ready()) {
        // On a channel of the band first, as the sweep was measured: the receiver is kept on there, and the
        // way back to the meeting channel is then a real change of channel. Without it the radio could stay
        // where the last burst left it and the visit go out unheard.
        if(!c5::NodeRadio::channel(now.channel)){portENTER_CRITICAL(&lock);sitter.cannot(nodelink::LentNoChannel);portEXIT_CRITICAL(&lock);return false;}
        const uint32_t began=millis();
        sweeping::run(now.channel,now.leftMs);
        const uint32_t at=millis(),ms=at-began;satMs+=ms;++sits;
        portENTER_CRITICAL(&lock);sitter.listened(ms);now=sitter.step(at);portEXIT_CRITICAL(&lock);
    }
    if(now.what==Do::Sweep){portENTER_CRITICAL(&lock);sitter.cannot(nodelink::LentNotKnown);portEXIT_CRITICAL(&lock);return false;}   // Taken, and no sweeper after all.
    if(now.what==Do::Round)return false;
    uint8_t where=0;uint32_t from=millis();
    while(now.what==Do::Sit) {
        if(where!=now.channel) {
            if(!c5::NodeRadio::channel(now.channel)) {                   // The radio will not go there: said, and back to the round.
                ++notReached;
                portENTER_CRITICAL(&lock);sitter.cannot(nodelink::LentNoChannel);portEXIT_CRITICAL(&lock);
                return false;
            }
            where=now.channel;from=millis();
            listening.store(true,std::memory_order_relaxed);
        }
        delay(std::min<uint32_t>(now.leftMs,10));
        const uint32_t at=millis(),ms=at-from;from=at;satMs+=ms;
        portENTER_CRITICAL(&lock);sitter.listened(ms);now=sitter.step(at);portEXIT_CRITICAL(&lock);
    }
    listening.store(false,std::memory_order_relaxed);
    if(where)++sits;
    return now.what==Do::Visit;
}
// During a visit, once the board has acknowledged the Hello: what came of the asking, then what was heard.
// An ending or a refusal is said here too, by a node back at its round.
static void visit(uint32_t until);
// After a visit: the board's word taken, and the next sit begun from now.
static void take();
}
// At the meeting channel: how things are, then everything held, then a moment to be told.
// What the handheld did not acknowledge stays held for the next visit.
// This node has a board, or another one: frames go to it by address from here on.
static void boardIs(const uint8_t from[6]) {
    if(haveHandheld)c5::NodeRadio::forget(handheld);
    memcpy(handheld,from,6);haveHandheld=c5::NodeRadio::peer(handheld);silentVisits=0;unanswered=0;
    paired::run.worksFor(haveHandheld?handheld:nullptr);
    if(haveHandheld)lookout::nodekept::keep(keptHandheld,handheld);else{lookout::nodekept::forget(keptHandheld);choice.lost();}
    chip::told=false;                                                    // Another board has not been told how warm the chip is.
    Serial.printf("NODE,handheld_known=%d,standing=%u\n",haveHandheld,choice.standing());
}
static void report() {
    portENTER_CRITICAL(&guard);memcpy(ownBoard,handheld,6);ownBoardHeld=haveHandheld;portEXIT_CRITICAL(&guard);   // Whose frames this visit's are weighed by.
    assignsNotMine+=assignsElse.exchange(0);
    c5::NodeRadio::channel(nodelink::reportChannel);
    delay(4);
    const uint32_t until=millis()+700;                                   // The longest a visit may keep the node from scanning.
    uint8_t frame[nodelink::maxFrame];
    nodelink::Status status;
    status.build=nodeBuild;status.channels=plan.count;status.sweeps=sweep.completed+blue::passes;status.sent=networksSent;status.refused=notDelivered;
    status.reset=resetWhy;status.starts=startsKept;status.upSeconds=millis()/1000;
    const size_t hello=nodelink::writeHello(frame,sizeof frame,LOOKOUT_NODE_NETWORK,nodeId,status);
    bool heard=false;
    // Counted at every visit, with a handheld on the books or not: leave to ask runs out by itself, and does
    // not wait on the radio having the handheld as a peer.
    // A lent node visits several times as often as one on its round. Its visits count toward giving its board
    // up no faster than the round's would: one in every slice's length of time.
    static uint32_t countedAt=0;const bool lentVisit=lent::held();
    const bool counted=!lentVisit || millis()-countedAt>=sliceMs;
    if(counted)countedAt=millis();
    if(counted){if(unanswered<255)++unanswered;}
    if(haveHandheld) {
        heard=toHandheld(frame,hello,until);
        silentVisits=heard?0:static_cast<uint8_t>(silentVisits+(counted?1:0));
        // With the key, and its board not heard since this node was switched on: that board takes the Hello and nothing after it
        // (core/node_lock.h). What is held stays held until it has answered, by the next visit.
        if(heard && !paired::run.met(handheld))heard=false;
        if(heard) {
            update::handheldAnswered();
            lent::visit(until);                                          // First of what follows the Hello: a reading is worth less with every moment.
            kicks::visit(until);
            drones::visit(until);
            // The details, for the handheld's NODES page: once a visit, and not asked again if it does not arrive.
            nodelink::Diagnostics more;
            more.dwellMs=plan.dwellMs;more.active=plan.active;more.planSum=nodelink::planSum(plan);
            more.held=static_cast<uint16_t>(heldCount);more.heldMost=mostHeld;more.dropped=overHeld;more.delivered=delivered;more.retries=retries;
            if(plan.bluetooth){more.held=static_cast<uint16_t>(blue::waiting());more.heldMost=blue::queueMost;more.dropped=blue::over;}   // Its queue is the Bluetooth one.
            more.scanOver=truncatedAps;
            uint8_t detail[nodelink::detailSize];
            if(nodelink::writeDetail(detail,sizeof detail,LOOKOUT_NODE_NETWORK,nodeId,more) && c5::NodeRadio::deliver(handheld,detail,sizeof detail))++detailsSent;
            // How warm the chip is, when that is due: once, likewise, and due again at the next visit if it did not arrive.
            if(chip::due(millis())) {
                nodelink::ChipNow warm;uint8_t out[nodelink::chipSize];
                if(chip::read(warm) && nodelink::writeChip(out,sizeof out,LOOKOUT_NODE_NETWORK,nodeId,warm) && c5::NodeRadio::deliver(handheld,out,sizeof out)){chip::told=true;chip::toldAt=millis();++chip::said;}
            }
            // How busy each channel was, for the handheld's CHANNELS page: once, likewise.
            if(activityCount) {
                uint8_t busy[nodelink::maxFrame];
                const size_t size=nodelink::writeActivity(busy,sizeof busy,LOOKOUT_NODE_NETWORK,nodeId,activity,activityCount);
                if(size && c5::NodeRadio::deliver(handheld,busy,size))++activitySent;
            }
            // Clients and probes heard: once, likewise. What does not arrive is heard again if it is still there.
            for(size_t next=0;next<deviceCount;) {
                uint8_t out[nodelink::maxFrame];
                nodelink::DevicesWriter writer(out,sizeof out);
                if(!writer.begin(LOOKOUT_NODE_NETWORK,nodeId))break;
                while(next<deviceCount && writer.add(devices[next]))++next;
                if(!writer.count())break;
                if(c5::NodeRadio::deliver(handheld,out,writer.size()))devicesSent+=writer.count();
            }
        }
        if(silentVisits>=15 || unanswered>=15) {
            Serial.printf("NODE,handheld_lost,silent=%u,unanswered=%u\n",silentVisits,unanswered);
            c5::NodeRadio::forget(handheld);haveHandheld=false;silentVisits=0;unanswered=0;listenOnly();choice.lost();paired::run.worksFor(nullptr);
            lookout::nodekept::forget(keptHandheld);                     // Let go: the next to answer has this node, after a restart too.
            heard=false;ownBoardHeld=false;                              // Nothing more is handed to it this visit, and anyone's plan is taken.
        }
    } else if(plan.active && unanswered>=15) {
        // Asking on the word of a handheld the radio never took as a peer, and that word is now old.
        Serial.printf("NODE,word_expired,unanswered=%u\n",unanswered);
        unanswered=0;listenOnly();
    }
    if(!haveHandheld && drones::relay)drones::relay->clear();                // Nobody to hand it to, and the next board is not given old news.
    // To anyone, while it has no board: how a board first learns of this node. With one, a visit it misses is
    // not a reason to ask everyone: another board would count this node as its own and deal it a share.
    if(!heard && !haveHandheld)c5::NodeRadio::send(frame,hello);
    size_t at=0;
    if(heard) {
        nodelink::ReportWriter writer(frame,sizeof frame);
        while(at<heldCount) {
            const size_t first=at;
            if(!writer.begin(LOOKOUT_NODE_NETWORK,nodeId,sequence++))break;
            while(at<heldCount && writer.add(held[at]))++at;
            if(!writer.count())break;                                    // One that will not fit an empty frame: never.
            if(!toHandheld(frame,writer.size(),until)){at=first;break;}
            networksSent+=writer.count();
        }
    }
    // The Bluetooth devices waiting, likewise. What is not acknowledged goes back to wait, behind
    // anything heard since, and so does all of it at a visit the handheld missed, for as long as networks do
    // (below); with no handheld it is let go.
    if(blue::role) {
        xSemaphoreTake(blue::lock,portMAX_DELAY);
        const size_t count=blue::queued;
        std::copy(blue::queue,blue::queue+count,blue::sending);blue::queued=0;
        xSemaphoreGive(blue::lock);
        size_t next=0;
        while(heard && next<count) {
            const size_t first=next;
            nodelink::BluetoothWriter writer(frame,sizeof frame);
            if(!writer.begin(LOOKOUT_NODE_NETWORK,nodeId))break;
            while(next<count && writer.add(blue::sending[next]))++next;
            if(!writer.count())break;
            if(!toHandheld(frame,writer.size(),until)){next=first;break;}
            blue::sent=blue::sent+writer.count();
        }
        if((heard || (haveHandheld && silentVisits<3)) && next<count) {
            xSemaphoreTake(blue::lock,portMAX_DELAY);
            if(blue::role)for(;next<count;++next)blue::put(blue::sending[next],true);
            xSemaphoreGive(blue::lock);
        }
    }
    // Keep what was not handed over, but not for long: with no handheld, or one silent for three
    // visits, what is held is let go, so that nothing old is handed over later as if just heard.
    if(!heard && (!haveHandheld || silentVisits>=3))at=heldCount;
    if(at && at<heldCount)memmove(held,held+at,(heldCount-at)*sizeof held[0]);
    heldCount-=at;
    // One diagnostic frame after network delivery, within the existing wait for the assignment.
    const uint32_t waitFrom=millis();
    const int32_t remaining=static_cast<int32_t>(until-waitFrom);
    if(heard && remaining>0) {
        scanTotals.includePlan(plan);
        const size_t size=scanTotals.write(frame,sizeof frame,LOOKOUT_NODE_NETWORK,nodeId);
        if(size && c5::NodeRadio::deliver(handheld,frame,size,std::min<uint32_t>(40,remaining)))
            scanTotals.delivered(frame);
    }
    // Every so many visits, a look: one frame to everyone, saying the standing this node holds its board to have.
    // A board that stands higher answers with its own, and so does this node's own board if the node has it wrong
    // (a telling it missed). Sent after the frame above, whose wait would take this one's going out for its own
    // answer, and waited on for forty milliseconds whatever else has come.
    uint32_t lookedAt=0;bool looked=false;
    if(!lentVisit && choice.looks()) {                                   // Not while lent: the visit is kept short, and its board has work for it.
        uint8_t look[nodelink::lookingSize];nodelink::LookingNow looking;looking.standing=choice.standing();
        if(nodelink::writeLooking(look,sizeof look,LOOKOUT_NODE_NETWORK,nodeId,looking) && c5::NodeRadio::send(look,sizeof look)){++looksSent;looked=true;lookedAt=millis();}
    }
    const uint32_t waited=millis()-waitFrom;
    if(waited<60)delay(60-waited);
    if(looked){const uint32_t since=millis()-lookedAt;if(since<40)delay(40-since);}    // The clock read once: read twice, the difference could pass forty and wrap.
    using Did=lookout::nodeboard::Choice::Did;
    for(int which=0;which<2;++which)if(standingNew[which]) {      // Its own board's word first, then another's.
        uint8_t standing,from[6];
        portENTER_CRITICAL(&guard);standing=standingSaid[which];memcpy(from,standingFrom[which],6);standingNew[which]=false;portEXIT_CRITICAL(&guard);
        const bool own=haveHandheld && !memcmp(from,handheld,6);
        const Did did=choice.said(from,standing);
        if(did==Did::Took || did==Did::Moved){if(did==Did::Moved)++boardsMoved;boardIs(from);}
        else if(did==Did::LetGo) {                     // Its own board manages nothing now: let go at once, and the next to answer has this node.
            Serial.println("NODE,handheld_off");
            c5::NodeRadio::forget(handheld);haveHandheld=false;silentVisits=0;unanswered=0;listenOnly();paired::run.worksFor(nullptr);
            lookout::nodekept::forget(keptHandheld);
        } else if(own)unanswered=0;                    // Its own board has spoken.
    }
    if(askedNew) {
        nodelink::Plan next;uint8_t from[6];
        portENTER_CRITICAL(&guard);next=asked;memcpy(from,askedFrom,6);askedNew=false;portEXIT_CRITICAL(&guard);
        Did did=Did::Nothing;
        if(!choice.assigned(from,&did)){++assignsNotMine;return;}   // A board that is not this node's own: its plan is not for this node.
        unanswered=0;                                  // The handheld has spoken.
        if(did==Did::Took || !haveHandheld)boardIs(from);
        // Told to listen only: that is taken up first and by itself, whatever becomes of the rest of what was
        // asked. A Bluetooth role that will not change must not leave the node asking as it was before.
        if(!next.active)listenOnly();
        // The handheld answers every Hello. Only a change starts the sweep again.
        const bool same=next.bluetooth==plan.bluetooth && next.count==plan.count && next.dwellMs==plan.dwellMs && next.active==plan.active && !memcmp(next.channels,plan.channels,plan.count);
        if(same)return;
        // The Bluetooth role, taken up or laid down. If the scan will not start, the node carries on as it was.
        if((next.bluetooth || plan.bluetooth) && !blue::set(next.bluetooth,next.active)){Serial.println("NODE,bluetooth_refused");return;}
        plan=next;sweep.restartPlan();
        if(plan.bluetooth){heldCount=0;Serial.printf("NODE,assigned,bluetooth=1,active=%d\n",plan.active);return;}
#ifdef LOOKOUT_PRODUCTIVE_BENCH
        recentHigh={};bonusDue=false;
#endif
        Serial.printf("NODE,assigned,channels=%u,dwell_ms=%u,active=%d\n",plan.count,plan.dwellMs,plan.active);
    }
}
namespace lent {
static void visit(uint32_t until) {
    uint8_t frame[nodelink::maxFrame];
    nodelink::LentNow now;
    portENTER_CRITICAL(&lock);const bool word=sitter.toSay(now);portEXIT_CRITICAL(&lock);
    if(word) {
        const size_t size=nodelink::writeLent(frame,sizeof frame,LOOKOUT_NODE_NETWORK,nodeId,now);
        const bool arrived=size && toHandheld(frame,size,until);
        ++(arrived?said:saidLost);
        portENTER_CRITICAL(&lock);sitter.said(arrived);portEXIT_CRITICAL(&lock);
    }
    portENTER_CRITICAL(&lock);const size_t size=sitter.write(frame,sizeof frame,LOOKOUT_NODE_NETWORK,nodeId,millis());portEXIT_CRITICAL(&lock);
    if(size && !toHandheld(frame,size,until))++readingsLost;             // Not kept for the next visit: a reading is of its moment.
    for(;;) {                                                            // And a sweep's rows, likewise.
        portENTER_CRITICAL(&lock);const size_t row=sitter.writeRow(frame,sizeof frame,LOOKOUT_NODE_NETWORK,nodeId);portEXIT_CRITICAL(&lock);
        if(!row)break;
        if(!toHandheld(frame,row,until))++rowsLost;
    }
}
static void take() {
    // Its board gone or another, or work it cannot leave given since: nothing is owed, or it is said and over.
    if(held()) {
        if(!haveHandheld || memcmp(handheld,board,6)){portENTER_CRITICAL(&lock);sitter.lost();portEXIT_CRITICAL(&lock);}
        else if(plan.bluetooth){portENTER_CRITICAL(&lock);sitter.cannot(nodelink::LentBusy);portEXIT_CRITICAL(&lock);}
    }
    if(askedNew) {
        nodelink::LendAsk ask;uint8_t from[6];
        portENTER_CRITICAL(&guard);ask=asked;memcpy(from,askedFrom,6);askedNew=false;portEXIT_CRITICAL(&guard);
        if(!haveHandheld || memcmp(from,handheld,6))++notOwn;            // Only the board this node works for borrows it.
        else {
            lookout::lend::Has has;                                      // Its radio: both bands, as every node of this firmware.
            has.busy=plan.bluetooth || blue::role || update::onTrial || update::askedNew;
            has.sweeps=sweeping::ready();
            const uint32_t at=millis();
            portENTER_CRITICAL(&lock);
            const bool was=sitter.lent();sitter.asked(ask,has,at);const bool is=sitter.lent();
            portEXIT_CRITICAL(&lock);
            if(is)memcpy(board,from,6);
            if(was!=is)Serial.printf("NODE_LEND,lent=%d\n",is);
        }
    }
    portENTER_CRITICAL(&lock);sitter.visited(millis());portEXIT_CRITICAL(&lock);
}
}
#ifdef LOOKOUT_NODE_LED_DATA
// The board's one APA102, clocked out by hand: twelve bytes, once a visit. Its two lines are
// shared with a screen and a card slot this firmware does not use, so those are held deselected.
static void lineByte(uint8_t byte);
static void statusLed(bool handheldKnown,unsigned silent) {
    uint8_t bytes[lookout::NodeLed::frameBytes];
    lookout::NodeLed::frame(bytes,lookout::NodeLed::colour(handheldKnown,silent));
    for(const uint8_t byte:bytes)lineByte(byte);
}
// One byte onto the two lines the light, the screen and the card slot share, by hand: nothing
// here is in a hurry, and no bus driver then has to share the pins with the light.
static void lineByte(uint8_t byte) {
    for(int bit=7;bit>=0;--bit) {
        digitalWrite(LOOKOUT_NODE_LED_DATA,(byte>>bit)&1);
        digitalWrite(LOOKOUT_NODE_LED_CLOCK,HIGH);digitalWrite(LOOKOUT_NODE_LED_CLOCK,LOW);
    }
}
#ifdef LOOKOUT_NODE_SCREEN_DC
// The boot picture, once, at start. The light sees these bytes too and may show anything
// until its next setting, a visit later.
static void screenCommand(uint8_t command,const uint8_t* data,size_t count) {
    digitalWrite(LOOKOUT_NODE_SCREEN_DC,LOW);digitalWrite(LOOKOUT_NODE_HOLD_HIGH_A,LOW);
    lineByte(command);
    digitalWrite(LOOKOUT_NODE_SCREEN_DC,HIGH);
    for(size_t i=0;i<count;++i)lineByte(data[i]);
    digitalWrite(LOOKOUT_NODE_HOLD_HIGH_A,HIGH);
}
static void showBootPicture() {
    using lookout::NodeScreen;
    pinMode(LOOKOUT_NODE_SCREEN_DC,OUTPUT);pinMode(LOOKOUT_NODE_SCREEN_RESET,OUTPUT);pinMode(LOOKOUT_NODE_SCREEN_LIGHT,OUTPUT);
    digitalWrite(LOOKOUT_NODE_SCREEN_LIGHT,HIGH);                // Dark until the picture is there: the light is on when low.
    digitalWrite(LOOKOUT_NODE_SCREEN_RESET,LOW);delay(20);digitalWrite(LOOKOUT_NODE_SCREEN_RESET,HIGH);delay(120);
    for(const auto& step:NodeScreen::start){screenCommand(step.command,step.data,step.count);if(step.waitMs)delay(step.waitMs);}
    uint8_t columns[4],rows[4];NodeScreen::window(columns,rows);
    screenCommand(0x2A,columns,4);screenCommand(0x2B,rows,4);
    const uint32_t began=millis();
    screenCommand(0x2C,boot_art_160x80,NodeScreen::pictureBytes);
    digitalWrite(LOOKOUT_NODE_SCREEN_LIGHT,LOW);
    Serial.printf("NODE,screen,picture_ms=%lu\n",static_cast<unsigned long>(millis()-began));
}
#endif
static void statusLedBegin() {
#ifdef LOOKOUT_NODE_HOLD_HIGH_A
    pinMode(LOOKOUT_NODE_HOLD_HIGH_A,OUTPUT);digitalWrite(LOOKOUT_NODE_HOLD_HIGH_A,HIGH);
#endif
#ifdef LOOKOUT_NODE_HOLD_HIGH_B
    pinMode(LOOKOUT_NODE_HOLD_HIGH_B,OUTPUT);digitalWrite(LOOKOUT_NODE_HOLD_HIGH_B,HIGH);
#endif
    pinMode(LOOKOUT_NODE_LED_DATA,OUTPUT);pinMode(LOOKOUT_NODE_LED_CLOCK,OUTPUT);digitalWrite(LOOKOUT_NODE_LED_CLOCK,LOW);
#ifdef LOOKOUT_NODE_SCREEN_DC
    showBootPicture();
#endif
    statusLed(false,0);
}
#endif
void setup() {
    Serial.begin(115200);
    // Nothing waits on the cable: on a computer that is not reading it, every line otherwise held the loop
    // until it timed out, and a node lent for a sweep missed its visits and was called silent.
    Serial.setTxTimeoutMs(0);
#ifdef LOOKOUT_NODE_LED_DATA
    statusLedBegin();
#endif
#ifdef LOOKOUT_RETURN_BENCH
    Serial.setTxTimeoutMs(0);
    returnio::start();
#endif
    delay(300);
    resetWhy=static_cast<uint8_t>(esp_reset_reason());
    if(startsMark!=0x4C4B4F54u){startsMark=0x4C4B4F54u;startsKept=0;}   // The mark alone: a reset from the USB side reads as power coming on.
    ++startsKept;
    WiFi.mode(WIFI_STA);
    WiFi.disconnect();
    c5::wifiKeepInMemory();                                              // An update's network is joined from memory, never written to the flash.
    esp_wifi_set_ps(WIFI_PS_NONE);                                       // Awake always: a node that dozes misses what is said to it.
    uint8_t mac[6]{};
    esp_read_mac(mac,ESP_MAC_WIFI_STA);
    nodeId[0]=mac[3];nodeId[1]=mac[4];nodeId[2]=mac[5];
    defaultPlan();
    paired::run.start();                                                  // Before the link: a node with a key says nothing without it.
    const bool up=c5::NodeRadio::begin(onFrame);
    // The board this node had before a restart is the one its first Hellos go to. Unanswered, it is let go as ever.
    if(up && lookout::nodekept::held(keptHandheld,handheld))startedWithHandheld=haveHandheld=c5::NodeRadio::peer(handheld);
    if(haveHandheld){choice.kept(handheld);paired::run.worksFor(handheld);}else lookout::nodekept::forget(keptHandheld);
#ifndef LOOKOUT_NODE_LISTEN_DATA
#define LOOKOUT_NODE_LISTEN_DATA 1          // 0: management frames only (a bench's comparison).
#endif
    skateboard::core::probeKnown()=lookout::flockProbe;          // A Flock camera's way of asking reaches the handheld as the name asked for.
    drones::begin();                                             // Before a radio can hear one.
    listenerReady=c5::NodeScanListener::begin(LOOKOUT_NODE_LISTEN_DATA);
    kicks::run.first(static_cast<uint16_t>(esp_random()));kicks::beacons.first(static_cast<uint16_t>(esp_random()));
    c5::NodeScanListener::every([](const uint8_t* heard,size_t length,int8_t signal,uint8_t channel) {
        lent::frame(heard,length,signal,channel);                        // Heeded only while this node is lent and sitting.
        kicks::frame(heard,length,signal,channel);                       // A run counts only while it is on its round.
    });
    lent::sweeping::begin();                                             // The sweeper for a band asked of it while lent.
    Serial.println(imageMark);
    Serial.printf("NODE,start,reset=%u,starts=%u,build=%s,link=%d,rid_listener=%d,network=%d,channels=%u,meeting_channel=%u,kept_handheld=%d\n",resetWhy,startsKept,LOOKOUT_BUILD,up,listenerReady,LOOKOUT_NODE_NETWORK,plan.count,nodelink::reportChannel,startedWithHandheld);
    Serial.printf("NODE,image=%s\n",nodeImageMark+19);                   // Its build and board numbers, as the mark has them.
    update::begin();
    chip::begin();
    Serial.printf("NODE_CHIP,start,sensor=%d\n",chip::sensor!=nullptr);
}
void loop() {
#ifdef LOOKOUT_RETURN_BENCH
    returnio::poll();
#endif
    paired::cable();
    blue::watch();
    const bool lentNow=lent::sit();                                       // Lent: it has sat on the channel asked, and this pass is the visit alone.
    const uint32_t began=millis();
    const bool listening=!lentNow && listenerReady && !plan.bluetooth && c5::NodeScanListener::open();
#if LOOKOUT_NODE_BLE_VISIT_BETWEEN
    if(plan.bluetooth) {                                                  // The scan's own task is listening; this one only visits, between two passes.
        const uint32_t pass=blue::passes,from=millis();
        delay(1500);                                                      // The pass has begun by now: ask that no other follows it.
        c5::BleScan::pause(true);
        while(blue::passes==pass && millis()-from<6000)delay(5);          // A pass is 3 s; a scan that has stopped does not keep the node from visiting.
    }
#else
    if(plan.bluetooth)delay(sliceMs);                                     // The scan's own task is listening; this one only visits.
#endif
    while(!lentNow && millis()-began<sliceMs && plan.count) {
        uint8_t channel=plan.channels[sweep.next];
#ifdef LOOKOUT_PRODUCTIVE_BENCH
        const uint8_t bonus=bonusDue && returnio::adaptive?recentHigh.choose(plan,millis()):0;
        bonusDue=false;
        if(bonus)channel=bonus;
#endif
#ifdef LOOKOUT_NODE_VISIT_BENCH
        const uint32_t visitAt=millis();
#endif
        const uint32_t listenedFrom=millis();
        kicks::stay(channel);
        const bool ok=scanChannel(channel);
        kicks::left();
        if(ok && listening)c5::NodeScanListener::listened(channel,millis()-listenedFrom);
        listenMs+=millis()-listenedFrom;++channelVisits;
#ifdef LOOKOUT_PRODUCTIVE_BENCH
        if(bonus)Serial.printf("BONUS,channel=%u,ok=%u\n",unsigned(channel),unsigned(ok));
        else {
            sweep.record(ok,plan.count);
            bonusDue=sweep.next==0;
        }
#else
        sweep.record(ok,plan.count);
#endif
#ifdef LOOKOUT_NODE_VISIT_BENCH
        if(ok)returnio::capture.timedVisit(channel,visitAt);
        static uint32_t sequence=0;
        Serial.printf("VISIT,%lu,%lu,%u,%u\n",static_cast<unsigned long>(++sequence),
                      static_cast<unsigned long>(visitAt),unsigned(channel),unsigned(ok));
#endif
    }
#ifndef LOOKOUT_NODE_MEETING_SCAN
#define LOOKOUT_NODE_MEETING_SCAN 1         // 0: the meeting channel is left unscanned (a bench's comparison).
#endif
#if LOOKOUT_NODE_MEETING_SCAN
    // The meeting channel, once a visit, on the way in: outside the plan, so no sweep counts it.
    if(plan.count && !lentNow) {
        const uint32_t listenedFrom=millis();
        kicks::stay(nodelink::reportChannel);
        const bool ok=scanChannel(nodelink::reportChannel);
        kicks::left();
        if(ok && listening)c5::NodeScanListener::listened(nodelink::reportChannel,millis()-listenedFrom);
        listenMs+=millis()-listenedFrom;++meetingScans;
#ifdef LOOKOUT_NODE_TUNE_BENCH
        ++tune::meetingScans;tune::meetingScanMs+=millis()-listenedFrom;
#endif
    }
#endif
    activityCount=0;deviceCount=0;
    if(plan.bluetooth || lentNow){}                                      // Nothing was listening for Wi-Fi, or nothing was scanning.
    else if(!listening || !c5::NodeScanListener::drain(holdRemoteId,ridOver))++ridIncomplete;
    else {                                                               // Quiet: the slice's tally and devices can be read.
        activityCount=c5::NodeScanListener::takeActivity(activity,nodelink::activityMost);
        c5::NodeScanListener::takeDevices([](const skateboard::core::HeardDevice& d){if(deviceCount<sizeof devices/sizeof devices[0])devices[deviceCount++]=d;},devicesOver);
    }
    const size_t carried=heldCount;
    {const uint32_t from=millis();report();visitMs+=millis()-from;++meetings;}
    update::step();
    lent::take();
#if LOOKOUT_NODE_BLE_VISIT_BETWEEN
    if(blue::role)c5::BleScan::pause(false);                              // The visit is over: the next pass may begin.
#endif
#ifdef LOOKOUT_NODE_LED_DATA
    statusLed(haveHandheld,silentVisits);
#endif
#ifdef LOOKOUT_NODE_TUNE_BENCH
    {static uint32_t tuneTold=0;
     if(millis()-tuneTold>=5000){tuneTold=millis();Serial.printf("TUNE,up_ms=%lu,dwell=%u,active=%d,distinct=%lu,channel_visits=%lu,listen_ms=%lu,sweeps=%lu,records=%lu,devices_over=%lu,device_slots=%u,meeting_scans=%lu,meeting_scan_ms=%lu,distinct_meeting=%lu,truncated=%lu,meetings=%lu,meeting_ms=%lu\n",static_cast<unsigned long>(millis()),
         unsigned(plan.dwellMs),plan.active,static_cast<unsigned long>(tune::distinct),static_cast<unsigned long>(channelVisits),static_cast<unsigned long>(listenMs),static_cast<unsigned long>(sweep.completed),
         static_cast<unsigned long>(tune::records),static_cast<unsigned long>(devicesOver),static_cast<unsigned>(deviceCount),
         static_cast<unsigned long>(tune::meetingScans),static_cast<unsigned long>(tune::meetingScanMs),static_cast<unsigned long>(tune::distinctMeeting),static_cast<unsigned long>(truncatedAps),
         static_cast<unsigned long>(meetings),static_cast<unsigned long>(visitMs));}}
#endif
    static uint32_t told=0;
    if(millis()-told>=10000) {
        told=millis();
        kicks::line();drones::line();
        Serial.printf("NODE,sweeps=%lu,held=%u,sent=%lu,handheld=%d,delivered=%lu,not_delivered=%lu,retries=%lu,assigns=%lu,over=%lu,details=%lu,activity=%lu,devices=%lu,devices_over=%lu,free=%u,up_ms=%lu,listen_ms=%lu,meeting_ms=%lu,channel_visits=%lu,meetings=%lu,meeting_scans=%lu,standing=%u,standings=%lu,looks=%lu,moved=%lu,assigns_other=%lu\n",
                      static_cast<unsigned long>(sweep.completed),static_cast<unsigned>(carried),static_cast<unsigned long>(networksSent),haveHandheld,
                      static_cast<unsigned long>(delivered),static_cast<unsigned long>(notDelivered),static_cast<unsigned long>(retries),
                      static_cast<unsigned long>(assignsHeard),static_cast<unsigned long>(overHeld),static_cast<unsigned long>(detailsSent),static_cast<unsigned long>(activitySent),static_cast<unsigned long>(devicesSent),static_cast<unsigned long>(devicesOver),static_cast<unsigned>(ESP.getFreeHeap()),
                      static_cast<unsigned long>(millis()),static_cast<unsigned long>(listenMs),static_cast<unsigned long>(visitMs),static_cast<unsigned long>(channelVisits),static_cast<unsigned long>(meetings),static_cast<unsigned long>(meetingScans),
                      choice.has()?choice.standing():0xFFu,static_cast<unsigned long>(standingsHeard),static_cast<unsigned long>(looksSent),static_cast<unsigned long>(boardsMoved),static_cast<unsigned long>(assignsNotMine));
        if(blue::made) {
            xSemaphoreTake(blue::lock,portMAX_DELAY);
            const auto used=blue::relay.used,emptied=blue::relay.emptied;
            xSemaphoreGive(blue::lock);
            Serial.printf("NODE_BLE,role=%d,passes=%lu,quarantined=%lu,due=%lu,sent=%lu,over=%lu,remembered=%lu,emptied=%lu\n",blue::role.load(),
                      static_cast<unsigned long>(blue::passes),static_cast<unsigned long>(blue::quarantined),static_cast<unsigned long>(blue::dueTotal),
                      static_cast<unsigned long>(blue::sent),static_cast<unsigned long>(blue::over),static_cast<unsigned long>(used),static_cast<unsigned long>(emptied));
        }
        Serial.printf("NODE_UPDATE,offers=%lu,refused=%lu,fetches=%lu,trial=%d,to_say=%d\n",static_cast<unsigned long>(update::offers),static_cast<unsigned long>(update::refused),
                      static_cast<unsigned long>(update::fetches),update::onTrial,update::haveToSay);
        {char pair[decltype(paired::run)::lineRoom];paired::run.line(pair,sizeof pair);Serial.printf("NODE_PAIR,%s\n",pair);}
        {portENTER_CRITICAL(&lent::lock);const auto c=lent::sitter.counts();const bool is=lent::sitter.lent();portEXIT_CRITICAL(&lent::lock);
         Serial.printf("NODE_LEND,lent=%d,asks=%lu,taken=%lu,renewed=%lu,stopped=%lu,expired=%lu,refused=%lu,sits=%lu,sat_ms=%lu,heard=%lu,thinned=%lu,frames=%lu,readings_lost=%lu,said=%lu,said_lost=%lu,not_reached=%lu,not_own=%lu,rows=%lu,rows_let_go=%lu,row_frames=%lu,rows_lost=%lu,sweep_bursts=%lu,sweep_missed=%lu\n",is,
                       static_cast<unsigned long>(lent::asksHeard),static_cast<unsigned long>(c.taken),static_cast<unsigned long>(c.renewed),static_cast<unsigned long>(c.stopped),static_cast<unsigned long>(c.expired),
                       static_cast<unsigned long>(c.refused),static_cast<unsigned long>(lent::sits),static_cast<unsigned long>(lent::satMs),static_cast<unsigned long>(c.heard),static_cast<unsigned long>(c.thinned),
                       static_cast<unsigned long>(c.frames),static_cast<unsigned long>(lent::readingsLost),static_cast<unsigned long>(lent::said),static_cast<unsigned long>(lent::saidLost),
                       static_cast<unsigned long>(lent::notReached),static_cast<unsigned long>(lent::notOwn),static_cast<unsigned long>(c.rows),static_cast<unsigned long>(c.rowsLetGo),
                       static_cast<unsigned long>(c.rowFrames),static_cast<unsigned long>(lent::rowsLost),static_cast<unsigned long>(lent::sweeping::bursts),static_cast<unsigned long>(lent::sweeping::missed));}
        Serial.printf("NODE_CHIP,sensor=%d,celsius=%d,said=%lu,unread=%lu\n",chip::sensor!=nullptr,int(chip::last),static_cast<unsigned long>(chip::said),static_cast<unsigned long>(chip::unread));
        Serial.printf("NODE_SCAN,channels_ok=%lu,channels_failed=%lu,ap_over=%lu,rid_seen=%lu,rid_over=%lu,rid_incomplete=%lu\n",
                      static_cast<unsigned long>(sweep.successfulChannels),static_cast<unsigned long>(sweep.failedChannels),static_cast<unsigned long>(truncatedAps),
                      static_cast<unsigned long>(ridSeen),static_cast<unsigned long>(ridOver),static_cast<unsigned long>(ridIncomplete));
    }
}
