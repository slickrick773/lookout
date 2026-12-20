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
// It keeps nothing: no card, no list of what it has seen. The handheld does the remembering.
// The serial port is told counts only.
#include <Arduino.h>
#include <WiFi.h>
#include <BLEDevice.h>           // Named so the build finds the framework library the scan header uses.
#include <esp_heap_caps.h>
#include <new>
#include <esp_mac.h>
#include <esp_wifi.h>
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
#include "flock_probe.h"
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
#define LOOKOUT_NODE_BUILD 20               // A bench build may claim a later number, to be offered over the air.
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
static constexpr uint16_t nodeBuild=LOOKOUT_NODE_BUILD;     // 12: of each Bluetooth device it says whether it advertised that it takes connections, and its name whole, up to 29 characters where 12 was the most (a handheld from before that refuses the frame). 11: it takes a new image of itself from its handheld, checked and on trial. 10: in the Bluetooth role it visits the handheld between two passes, the scan held for the visit. 9: when asked, it listens for Bluetooth and not Wi-Fi, and hands over the devices it hears. 8: the meeting channel is scanned at each visit; the Detail carries the networks a visit had no room to return. 7: per-channel driver scan totals. 6: after the Detail an Activity (frames heard on each channel and how long it listened) and Devices (clients and probes heard). 5: after each Hello a Detail: the plan in force, the queue, drops and deliveries. 4: Remote ID; sweeps count complete successful plans.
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
// An image on offer, taken in the Wi-Fi task likewise and acted on in the loop (update::step, below).
namespace update {
static nodelink::Offer asked;static uint8_t askedFrom[6];static std::atomic<bool> askedNew{false};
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
    if(!nodelink::read(frame,length,LOOKOUT_NODE_NETWORK,header) || (header.kind!=nodelink::Assign && header.kind!=nodelink::Update))return;
    // For this node, or for every node (an address of all ones).
    const bool mine=!memcmp(header.node,nodeId,3),everyone=header.node[0]==0xFF && header.node[1]==0xFF && header.node[2]==0xFF;
    if(header.kind==nodelink::Update) {                                    // An image on offer: to this node by name, never to all.
        nodelink::Offer offer;
        if(!mine || !nodelink::readUpdate(frame,length,offer))return;
        portENTER_CRITICAL(&guard);update::asked=offer;memcpy(update::askedFrom,from,6);update::askedNew=true;portEXIT_CRITICAL(&guard);
        return;
    }
    nodelink::Plan read;
    if((!mine && !everyone) || !nodelink::readAssign(frame,length,read) || (!read.count && !read.bluetooth))return;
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
// Visits since the handheld itself last answered. A hello that was acknowledged is not an answer: the radio of
// a handheld that is powered acknowledges whatever is sent to its address, with its node link switched off as
// well as on (seen on a node, 2026-12-19: NODES switched off and the node went on as it was, asking, for three
// minutes and counting). The handheld answers every hello with what it wants done; that is what counts.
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
// The Bluetooth role. When the handheld asks, the Wi-Fi sweep stops, the radio stays on the
// meeting channel for the link alone, and the same scan a handheld runs listens for Bluetooth
// in passes of three seconds. What a pass heard that is due (src/ble_relay.h) waits in a queue
// for the next visit. The host is started the first time the role is given and stays up.
// Two settings of the Bluetooth role, as measured at the desk (2026-12-06).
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
static void put(const core::BleHeard& d) {
    size_t at=0;while(at<queued && memcmp(queue[at].address,d.address,6))++at;
    if(at==queued){if(queued==queueMost){over=over+1;return;}++queued;}
    queue[at]=d;
}
static void before(void*,core::DeviceTracker::Sighting* heard,size_t kept,uint32_t) {
    if(!role)return;
    const uint32_t now=millis();uint32_t due=0;
    xSemaphoreTake(lock,portMAX_DELAY);
    // The role is asked again with the lock held: set() lays it down and empties the queue under this lock,
    // and a pass that was let in just before must not fill the queue again behind it (the one look before the lock left that gap).
    for(size_t i=0;role && i<kept;++i) {
        if(!relay.due(heard[i].address,heard[i].signal,heard[i].name && heard[i].name[0],now))continue;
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
            c5::BleScanConfig config;config.active=active;config.seconds=3;config.window=LOOKOUT_NODE_BLE_WINDOW;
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
    c5::BleScanConfig config;config.active=accept && active;config.seconds=3;config.window=LOOKOUT_NODE_BLE_WINDOW;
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
// At the meeting channel: how things are, then everything held, then a moment to be told.
// What the handheld did not acknowledge stays held for the next visit.
static void report() {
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
    if(unanswered<255)++unanswered;
    if(haveHandheld) {
        heard=toHandheld(frame,hello,until);
        silentVisits=heard?0:static_cast<uint8_t>(silentVisits+1);
        if(heard) {
            update::handheldAnswered();
            // The details, for the handheld's NODES page: once a visit, and not asked again if it does not arrive.
            nodelink::Diagnostics more;
            more.dwellMs=plan.dwellMs;more.active=plan.active;more.planSum=nodelink::planSum(plan);
            more.held=static_cast<uint16_t>(heldCount);more.heldMost=mostHeld;more.dropped=overHeld;more.delivered=delivered;more.retries=retries;
            if(plan.bluetooth){more.held=static_cast<uint16_t>(blue::waiting());more.heldMost=blue::queueMost;more.dropped=blue::over;}   // Its queue is the Bluetooth one.
            more.scanOver=truncatedAps;
            uint8_t detail[nodelink::detailSize];
            if(nodelink::writeDetail(detail,sizeof detail,LOOKOUT_NODE_NETWORK,nodeId,more) && c5::NodeRadio::deliver(handheld,detail,sizeof detail))++detailsSent;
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
            c5::NodeRadio::forget(handheld);haveHandheld=false;silentVisits=0;unanswered=0;listenOnly();
        }
    } else if(plan.active && unanswered>=15) {
        // Asking on the word of a handheld the radio never took as a peer, and that word is now old.
        Serial.printf("NODE,word_expired,unanswered=%u\n",unanswered);
        unanswered=0;listenOnly();
    }
    if(!heard)c5::NodeRadio::send(frame,hello);                          // To anyone: how a handheld first learns of this node.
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
    // anything heard since; with no handheld it is let go.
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
        if(heard && next<count) {
            xSemaphoreTake(blue::lock,portMAX_DELAY);
            for(;next<count;++next) {
                size_t at=0;while(at<blue::queued && memcmp(blue::queue[at].address,blue::sending[next].address,6))++at;
                if(at==blue::queued)blue::put(blue::sending[next]);       // One heard again since keeps the newer reading.
            }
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
    const uint32_t waited=millis()-waitFrom;
    if(waited<60)delay(60-waited);
    if(askedNew) {
        nodelink::Plan next;uint8_t from[6];
        portENTER_CRITICAL(&guard);next=asked;memcpy(from,askedFrom,6);askedNew=false;portEXIT_CRITICAL(&guard);
        unanswered=0;                                  // The handheld has spoken.
        if(!haveHandheld || memcmp(from,handheld,6)) {
            if(haveHandheld)c5::NodeRadio::forget(handheld);
            memcpy(handheld,from,6);haveHandheld=c5::NodeRadio::peer(handheld);silentVisits=0;
            Serial.printf("NODE,handheld_known=%d\n",haveHandheld);
        }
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
    const bool up=c5::NodeRadio::begin(onFrame);
#ifndef LOOKOUT_NODE_LISTEN_DATA
#define LOOKOUT_NODE_LISTEN_DATA 1          // 0: management frames only (a bench's comparison).
#endif
    skateboard::core::probeKnown()=lookout::flockProbe;          // A Flock camera's way of asking reaches the handheld as the name asked for.
    listenerReady=c5::NodeScanListener::begin(LOOKOUT_NODE_LISTEN_DATA);
    Serial.println(imageMark);
    Serial.printf("NODE,start,reset=%u,starts=%u,build=%s,link=%d,rid_listener=%d,network=%d,channels=%u,meeting_channel=%u\n",resetWhy,startsKept,LOOKOUT_BUILD,up,listenerReady,LOOKOUT_NODE_NETWORK,plan.count,nodelink::reportChannel);
    Serial.printf("NODE,image=%s\n",nodeImageMark+19);                   // Its build and board numbers, as the mark has them.
    update::begin();
}
void loop() {
#ifdef LOOKOUT_RETURN_BENCH
    returnio::poll();
#endif
    const uint32_t began=millis();
    blue::watch();
    const bool listening=listenerReady && !plan.bluetooth && c5::NodeScanListener::open();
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
    while(millis()-began<sliceMs && plan.count) {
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
        const bool ok=scanChannel(channel);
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
    if(plan.count) {
        const uint32_t listenedFrom=millis();
        const bool ok=scanChannel(nodelink::reportChannel);
        if(ok && listening)c5::NodeScanListener::listened(nodelink::reportChannel,millis()-listenedFrom);
        listenMs+=millis()-listenedFrom;++meetingScans;
#ifdef LOOKOUT_NODE_TUNE_BENCH
        ++tune::meetingScans;tune::meetingScanMs+=millis()-listenedFrom;
#endif
    }
#endif
    activityCount=0;deviceCount=0;
    if(plan.bluetooth){}                                                 // Nothing was listening for Wi-Fi.
    else if(!listening || !c5::NodeScanListener::drain(holdRemoteId,ridOver))++ridIncomplete;
    else {                                                               // Quiet: the slice's tally and devices can be read.
        activityCount=c5::NodeScanListener::takeActivity(activity,nodelink::activityMost);
        c5::NodeScanListener::takeDevices([](const skateboard::core::HeardDevice& d){if(deviceCount<sizeof devices/sizeof devices[0])devices[deviceCount++]=d;},devicesOver);
    }
    const size_t carried=heldCount;
    {const uint32_t from=millis();report();visitMs+=millis()-from;++meetings;}
    update::step();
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
        Serial.printf("NODE,sweeps=%lu,held=%u,sent=%lu,handheld=%d,delivered=%lu,not_delivered=%lu,retries=%lu,assigns=%lu,over=%lu,details=%lu,activity=%lu,devices=%lu,devices_over=%lu,free=%u,up_ms=%lu,listen_ms=%lu,meeting_ms=%lu,channel_visits=%lu,meetings=%lu,meeting_scans=%lu\n",
                      static_cast<unsigned long>(sweep.completed),static_cast<unsigned>(carried),static_cast<unsigned long>(networksSent),haveHandheld,
                      static_cast<unsigned long>(delivered),static_cast<unsigned long>(notDelivered),static_cast<unsigned long>(retries),
                      static_cast<unsigned long>(assignsHeard),static_cast<unsigned long>(overHeld),static_cast<unsigned long>(detailsSent),static_cast<unsigned long>(activitySent),static_cast<unsigned long>(devicesSent),static_cast<unsigned long>(devicesOver),static_cast<unsigned>(ESP.getFreeHeap()),
                      static_cast<unsigned long>(millis()),static_cast<unsigned long>(listenMs),static_cast<unsigned long>(visitMs),static_cast<unsigned long>(channelVisits),static_cast<unsigned long>(meetings),static_cast<unsigned long>(meetingScans));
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
        Serial.printf("NODE_SCAN,channels_ok=%lu,channels_failed=%lu,ap_over=%lu,rid_seen=%lu,rid_over=%lu,rid_incomplete=%lu\n",
                      static_cast<unsigned long>(sweep.successfulChannels),static_cast<unsigned long>(sweep.failedChannels),static_cast<unsigned long>(truncatedAps),
                      static_cast<unsigned long>(ridSeen),static_cast<unsigned long>(ridOver),static_cast<unsigned long>(ridIncomplete));
    }
}
