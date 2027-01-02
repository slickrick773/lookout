#pragma once
// Platform, ESP32-C5 under the Arduino framework: Wi-Fi networks, and the
// devices and senders the scan's own records do not carry, handed to Core's
// trackers once per pass. There is one Wi-Fi radio, so there is one scan: the
// class is all static. It owns no pins and knows no board.
//
// A task of its own visits every channel of both bands in turn and takes each
// channel's records out as soon as it has them. Asked for all channels at once,
// the driver keeps every network it finds in internal memory until the pass
// ends, about 9 KB for ninety; a channel at a time it holds a handful. The scan
// is started through the driver and not through WiFi.scanNetworks(), which
// cannot say how long to stay on a channel where sending is not allowed: there
// even an active scan only listens, and left alone it stays 360 ms on each.
//
// With `listen`, management frames are also heard on whichever channel the scan
// is on (receive only):
//  - probe requests: devices asking for networks. A device with a maker's address is kept,
//    and one with a made-up address if it asks for a network by name. One with a made-up
//    address asking for any network says nothing about itself and is let go, and counted.
//  - drone Remote ID, in a beacon's vendor field (FA:0B:BC, type 0x0D) or a NAN action frame
//    for the Remote ID service. Constants as in the Open Drone ID reference code.
// The driver calls the listener for every management frame: it is short, allocates nothing,
// queues nothing and logs nothing. Each call passes through an admission gate (one
// compare-and-add in, one subtract out). At the end of a pass the scan task shuts the gate
// and waits, for a bounded time, until no call is inside before it reads what they wrote; if
// one is still inside when the wait runs out the gate is quarantined and that pass's
// listener results are not read at all.
//
// With `clients` as well, data frames are heard too, and only their headers read: which
// device is exchanging data with which network (core/client_link.h). There are many more
// data frames than management frames, so this costs the listener more calls.
//
// With `listen`, every frame the listener is called for is also counted against its channel,
// with how long the scan stayed there (core/channel_activity.h): a pass's report carries the
// tally. Staying on one channel, the time is all the time since the last pass.
//
// Active (`active`) means a probe request is sent on each channel where that is allowed;
// nothing is joined. Passive is receive only.
#include "callback_timing.h"
#include "wifi_scan_order.h"
#include "radio_turns.h"
#include "radio_guest.h"
#include "wifi_remote_id.h"
#include "skateboard/core/admission.h"
#include "skateboard/core/beacon_frame.h"
#include "skateboard/core/channel_activity.h"
#include "skateboard/core/client_link.h"
#include "skateboard/core/heard_devices.h"
#include "skateboard/core/network_evidence.h"
#include "skateboard/core/device_kinds.h"
#include "skateboard/core/table_tracker.h"
#include <Arduino.h>
#include <WiFi.h>
#include "wifi_ram.h"
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#ifndef SKATEBOARD_PLATFORM_WIFI_MOST
#define SKATEBOARD_PLATFORM_WIFI_MOST 128
#endif
#ifndef SKATEBOARD_PLATFORM_PROBERS_MOST
#define SKATEBOARD_PLATFORM_PROBERS_MOST 96
#endif
#ifndef SKATEBOARD_PLATFORM_BEACONS_MOST
#define SKATEBOARD_PLATFORM_BEACONS_MOST 384
#endif
#ifndef SKATEBOARD_PLATFORM_CLIENTS_MOST
#define SKATEBOARD_PLATFORM_CLIENTS_MOST 128
#endif
namespace skateboard::platform::esp32c5 {
struct WifiScanConfig {
    bool active=true;
    uint16_t channelMs=60;       // The longest stay on a channel where sending is allowed; the shortest is half.
    uint16_t listenMs=110;       // The stay on a channel that is only listened to, and on every channel when passive.
    bool listen=true;            // Hear management frames as well.
    uint8_t onlyChannel=0;       // Not zero: stay on this one channel and scan only it, about once a second. For a
                                 // board whose other channels are covered by radio nodes.
    bool earlyHigh=false;       // Publish direct watchlist alerts as each channel returns.
    bool clients=false;         // Hear data frames too, for which device is on which network. Needs `listen`.
    bool beacons=false;         // Networks from the beacons and probe responses heard, into the pass's list beside
                                // the scan's own (the same rows, rules and alerts). Needs `listen`.
};
// What one pass came to, handed over after its tables are published.
struct WifiPassReport {
    uint32_t fromOthers=0;       // Networks in this pass that another radio reported and this one did not hear.
    uint32_t pass=0,tookMs=0;
    int16_t found=0;             // Networks taken from the driver, or -1: no channel would scan.
    uint16_t kept=0,lowBand=0,highBand=0;
    uint32_t probeFrames=0,probersKept=0,drones=0,saidNothing=0,dronesOver=0;
    bool published=false,probersPublished=false;
    uint32_t devicesFromOthers=0;          // Clients and probes another radio reported that went into this pass.
    uint32_t dataFrames=0,clientsKept=0;   // Data frames that named a device and its network; such devices this pass.
    bool clientsPublished=false;
    core::PassCounts clients{};
    // Frames counted on each channel listened to this pass, lowest channel first. The rows are
    // the scan's own and good only until the after-pass call returns.
    const core::ChannelCount* activity=nullptr;size_t activityCount=0;
    // The listener's gate this pass: frames let in, frames turned away while it was shut, and
    // whether a call was still inside when the wait ran out (then nothing of the listener's
    // was read) or the gate was found empty again after such a pass.
    uint32_t framesAdmitted=0,framesTurnedAway=0;
    bool quarantined=false,recovered=false;
    core::PassCounts networks{},probers{};
    CallbackTiming listener{};
    uint32_t stackLeft=0;
    // Longer stays on channels 1, 6 and 11: the stay this pass used (0 for none) and the time
    // its calls there took.
    uint16_t hotDwellMs=0;uint32_t hotMs=0;
    // Turns (WifiScan::turns): how many parts the other channels were split into (1: none), which
    // part this pass took, and the calls it left for other passes.
    uint8_t parts=1,part=0;uint16_t skipped=0;
    // Beacons and probe responses the listener heard (WifiScanConfig::beacons): frames, the
    // networks among them, and of those, how many the pass's scan calls had not found.
    // `beaconNoRoom`: networks only a beacon told of that the pass's list had no room for.
    // `beaconProbes`: index slots looked at for the pass's frames (the search's cost; frames
    // plus a little when it works as meant).
    uint32_t beaconFrames=0;uint16_t beaconNetworks=0,beaconNew=0,beaconOver=0,beaconNoRoom=0;uint32_t beaconProbes=0;
};
class WifiScan {
public:
    // How many of each one pass can hold. A bench may shrink them to force the overflow paths.
    static constexpr uint16_t most=SKATEBOARD_PLATFORM_WIFI_MOST;                 // Networks kept from one pass.
    static constexpr size_t mostProbers=SKATEBOARD_PLATFORM_PROBERS_MOST,mostDrones=remoteid::Observations::capacity;
    static constexpr size_t mostClients=SKATEBOARD_PLATFORM_CLIENTS_MOST;
    static constexpr size_t mostBeacons=SKATEBOARD_PLATFORM_BEACONS_MOST;
    static constexpr size_t beaconSlots=[]{size_t n=1;while(n<2*mostBeacons)n*=2;return n;}();   // The index: a power of two, half empty or more.
    // The table for devices heard on a network, or null. Set it before begin(); it is filled
    // only when the configuration asks for `clients`.
    static void clients(core::ClientTracker* table) {state().clients=table;}
    // Called in the scan task before a pass is handed to the tracker, with the pass's sightings
    // and how many passes have finished: for a product's own test mode. May be null.
    using BeforePublish=void(*)(void* context,core::NetworkTracker::Sighting* heard,size_t kept,uint32_t passesDone);
    // Called in the scan task after each pass. May be null.
    using AfterPass=void(*)(void* context,const WifiPassReport& report);

    // Start the Wi-Fi driver as a station that joins nothing, make the buffers (in external
    // memory) and, if asked, start listening. `probers` may be null. False: no memory.
    static bool begin(core::NetworkTracker& networks,core::ProbeTracker* probers,const WifiScanConfig& config,
                      BeforePublish before=nullptr,AfterPass after=nullptr,void* context=nullptr) {
        State& s=state();
        s.networks=&networks;s.probers=probers;s.config=config;s.before=before;s.after=after;s.context=context;
        s.only.store(config.onlyChannel);
        s.want.store(2u|(config.active?1u:0u));s.took.store(0);
        WiFi.mode(WIFI_STA);WiFi.disconnect();
        wifiKeepInMemory();                    // A network joined later is not written to the flash (wifi_ram.h).
        s.heard=static_cast<core::NetworkTracker::Sighting*>(heap_caps_calloc(2*most,sizeof *s.heard,MALLOC_CAP_SPIRAM));
        s.records=static_cast<wifi_ap_record_t*>(heap_caps_malloc(most*sizeof(wifi_ap_record_t),MALLOC_CAP_SPIRAM));
        if(!s.heard || !s.records)return false;
        if(config.listen) {
            s.probes=static_cast<core::ProbeTracker::Sighting*>(heap_caps_calloc(mostProbers,sizeof *s.probes,MALLOC_CAP_SPIRAM));
            s.asked=static_cast<char(*)[13]>(heap_caps_calloc(mostProbers,sizeof *s.asked,MALLOC_CAP_SPIRAM));
            if(s.probes && s.asked) {
                s.others=static_cast<core::HeardDevice*>(heap_caps_calloc(mostFromOthers,sizeof *s.others,MALLOC_CAP_SPIRAM));
                s.activity=static_cast<core::ChannelCount*>(heap_caps_calloc(State::mostActivity,sizeof *s.activity,MALLOC_CAP_SPIRAM));
                if(void* room=s.activity?heap_caps_aligned_alloc(alignof(core::ChannelTally),sizeof(core::ChannelTally),MALLOC_CAP_SPIRAM):nullptr)s.tally=new(room) core::ChannelTally;
                if(config.beacons) {
                    // The listener's rows, and the pass's copies of their names: the listener goes on
                    // writing its own as soon as the gate opens, while the pass still reads them.
                    // All in external memory: about 30 KB at 384 rows, none of it internal.
                    auto* rows=static_cast<core::BeaconNetwork*>(heap_caps_calloc(mostBeacons,sizeof(core::BeaconNetwork),MALLOC_CAP_SPIRAM));
                    auto* index=static_cast<uint16_t*>(heap_caps_calloc(beaconSlots,sizeof(uint16_t),MALLOC_CAP_SPIRAM));
                    s.beaconNames=static_cast<char(*)[33]>(heap_caps_calloc(mostBeacons,sizeof *s.beaconNames,MALLOC_CAP_SPIRAM));
                    if(rows && index && s.beaconNames)s.beacons.attach(rows,mostBeacons,index,beaconSlots);
                }
                if(config.clients && s.clients) {
                    s.links=static_cast<core::ClientTracker::Sighting*>(heap_caps_calloc(mostClients,sizeof *s.links,MALLOC_CAP_SPIRAM));
                    s.linkNames=static_cast<char(*)[13]>(heap_caps_calloc(mostClients,sizeof *s.linkNames,MALLOC_CAP_SPIRAM));
                    if(!s.links || !s.linkNames)s.links=nullptr;
                }
                const wifi_promiscuous_filter_t only{s.links?WIFI_PROMIS_FILTER_MASK_MGMT|WIFI_PROMIS_FILTER_MASK_DATA:WIFI_PROMIS_FILTER_MASK_MGMT};
                esp_wifi_set_promiscuous_filter(&only);esp_wifi_set_promiscuous_rx_cb(heardFrame);
                if(esp_wifi_set_promiscuous(true)==ESP_OK)s.listenOn=s.gate.open();
            }
        }
        if(s.config.earlyHigh) {
            s.early=static_cast<core::NetworkTracker::EarlyResult*>(heap_caps_calloc(most,sizeof(*s.early),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
            if(!s.early)return false;
        }
        s.ready=true;
        return true;
    }
    // Start the scan task. About 2 KB of the stack has been seen in use.
    static bool start(uint32_t stackBytes=4096,UBaseType_t priority=2) {
        return state().ready && xTaskCreate(run,"wifiscan",stackBytes,nullptr,priority,nullptr)==pdPASS;
    }
    // Hold the scan between passes, or let it go on.
    static void pause(bool on) {state().paused.store(on,std::memory_order_release);}
    // What the chip calls a network's security and cipher, as Core's words for them: for anything
    // that reads this chip's scan records, a radio node as much as this scan.
    static uint8_t cipherOf(wifi_cipher_type_t cipher) {         // An index into core::ciphers; zero for one it has no word for.
        switch(cipher) {
        case WIFI_CIPHER_TYPE_NONE: return 1;
        case WIFI_CIPHER_TYPE_WEP40: case WIFI_CIPHER_TYPE_WEP104: return 2;
        case WIFI_CIPHER_TYPE_TKIP: return 3;
        case WIFI_CIPHER_TYPE_CCMP: return 4;
        case WIFI_CIPHER_TYPE_TKIP_CCMP: return 5;
        case WIFI_CIPHER_TYPE_GCMP: case WIFI_CIPHER_TYPE_GCMP256: return 6;
        default: return 0;
        }
    }
    static uint8_t securityOf(wifi_auth_mode_t mode) {           // An index into core::securities.
        switch(mode) {
            case WIFI_AUTH_OPEN: return 0;
            case WIFI_AUTH_WEP: return 4;
            case WIFI_AUTH_WPA_PSK: return 3;
            case WIFI_AUTH_WPA3_PSK: case WIFI_AUTH_WPA2_WPA3_PSK: case WIFI_AUTH_WPA3_ENT_192:
            case WIFI_AUTH_OWE: return 2;                        // OWE has no name of its own in the list; it is encrypted, so not OPEN.
            default: return 1;
        }
    }
    static bool listening() {return state().listenOn;}
    // Send probe requests on channels that allow it, or only listen. Read before every channel's scan
    // is started, so a change is in force within one channel's stay.
    //
    // Only a driver-accepted scan acknowledges the request number.
    // A paused or unavailable scanner is reported separately.
    static uint32_t active(bool on) {
        State& s=state();
        uint32_t was=s.want.load(std::memory_order_acquire),next;
        do next=(((was>>1)+1)<<1)|(on?1u:0u); while(!s.want.compare_exchange_weak(was,next,std::memory_order_acq_rel));
        return next>>1;
    }
    // Give this the number returned by active(). True once the driver has started a channel
    // with that request or a later one. Checking the mode alone would count an earlier pass
    // in the same mode, or a radio that had never started. A pause leaves the number alone.
    static bool takenUp(uint32_t number) {
        const State& s=state();
        return (s.took.load(std::memory_order_acquire)>>1)>=number;
    }
    static bool held() {return state().held.load();}
    static bool asksNow() {return state().took.load(std::memory_order_acquire)&1u;}
    // Stay on one channel (see WifiScanConfig::onlyChannel), or zero to sweep them all again.
    // Takes effect from the next pass.
    static void onlyChannel(uint8_t channel) {state().only=channel;}
    static uint8_t onlyChannel() {return state().only;}
    // Networks from somewhere else, to go into the pass as if this scan had heard them: what
    // radio nodes report. Called at the end of each pass, in the scan's task, with room for
    // `space` more; it fills that many or fewer and says how many. A name it points at must
    // stay as it is until it is called again.
    using More=size_t(*)(void* context,core::NetworkTracker::Sighting* room,size_t space);
    static void more(More source) {state().moreSource=source;state().prioritySource=nullptr;}
    // A buffered source may additionally return marked observations when full.
    // Ordinary reports beyond ordinaryRoom can wait in the source for a later pass.
    using PrioritySource=size_t(*)(void*,core::NetworkTracker::Sighting*,size_t space,size_t ordinaryRoom);
    static void moreWithPriority(PrioritySource source) {state().prioritySource=source;state().moreSource=nullptr;}
    // Devices another radio heard (a node's clients and probes), added to this pass's own
    // before the tables are published: the source writes up to `space` of them into `room` and
    // returns how many. One already heard here takes the other radio's word for its network or
    // the name it asked for; its signal stays this radio's own.
    // Every management and data frame the listener is handed, as the driver hands it, to the
    // product's own use (a capture file): called inside the listener's gate, on the driver's
    // task, so it must be as short as the listener itself. Null for none; set or clear at any time.
    using Tap=void(*)(const wifi_promiscuous_pkt_t* packet,wifi_promiscuous_pkt_type_t type);
    static void tap(Tap call) {state().tap.store(call,std::memory_order_release);}
    using MoreDevices=size_t(*)(void* context,core::HeardDevice* room,size_t space);
    static void moreDevices(MoreDevices source) {state().moreDevices=source;}
    static constexpr size_t mostFromOthers=64;
    static bool active() {return state().want.load(std::memory_order_acquire)&1u;}
    // How many passes ended with a listener call still inside its gate.
    static uint32_t quarantines() {return state().quarantines;}
    static uint32_t passes() {return state().passesDone;}
    // The stay on channels 1, 6 and 11 for the pass in hand, or 0 when they stay as long as any other.
    struct Pace {
        uint16_t stay=scanorder::hotDwellStart,most=scanorder::hotDwellMost;
        uint32_t budget=scanorder::passBudgetMs,generation=0;
        uint8_t parts=1;
        scanorder::Plan plan{};      // With `plan.on`, the plan says which channels a pass visits, not the turns.
    };
    static Pace pace() {
        State& s=state();
        portENTER_CRITICAL(&s.paceLock);
        const Pace copy=s.pace;
        portEXIT_CRITICAL(&s.paceLock);
        return copy;
    }
    static uint16_t hotDwellMs() {return pace().stay;}
    static uint16_t hotDwellMost() {return pace().most;}
    static uint32_t hotDwellBudget() {return pace().budget;}
    static uint8_t turns() {return pace().parts;}
    // Take the whole pace from the next pass, not the next channel. One pass needs one
    // budget and one set of turns. Its measured time must not change a newer setting.
    static void scanPace(uint16_t most,uint32_t budget,uint8_t parts) {
        State& s=state();
        if(most && most<scanorder::hotDwellLeast)most=scanorder::hotDwellLeast;
        portENTER_CRITICAL(&s.paceLock);
        s.pace.most=most;s.pace.budget=budget;
        s.pace.stay=!most?0:!budget?most:scanorder::startingDwell(most);
        s.pace.parts=parts>scanorder::mostParts?scanorder::mostParts:parts<1?1:parts;
        s.pace.plan.on=false;
        ++s.pace.generation;
        portEXIT_CRITICAL(&s.paceLock);
    }
    // The same, with a plan in place of the turns (wifi_scan_order.h): how often each channel is
    // visited. Taken from the next pass. scanPace or turns puts the turns back.
    static void scanPlan(const scanorder::Plan& plan,uint16_t most,uint32_t budget) {
        State& s=state();
        if(most && most<scanorder::hotDwellLeast)most=scanorder::hotDwellLeast;
        portENTER_CRITICAL(&s.paceLock);
        s.pace.most=most;s.pace.budget=budget;
        s.pace.stay=!most?0:!budget?most:scanorder::startingDwell(most);
        s.pace.parts=1;s.pace.plan=plan;s.pace.plan.on=true;
        ++s.pace.generation;
        portEXIT_CRITICAL(&s.paceLock);
    }
    // Stay longer on channels 1, 6 and 11. Both times are in milliseconds. A zero most
    // gives them the ordinary stay. A zero budget keeps the stay at most. Otherwise adjust
    // the stay after each pass to bring the whole pass close to the budget, up to that limit.
    static void hotDwell(uint16_t most,uint32_t budget) {scanPace(most,budget,turns());}
    // Shorten a pass by visiting 1, 6 and 11 every time and taking the other channels in
    // turns. Each gets a visit in parts passes. Zero or one visits every channel every pass.
    static void turns(uint8_t parts) {
        State& s=state();
        portENTER_CRITICAL(&s.paceLock);
        s.pace.parts=parts>scanorder::mostParts?scanorder::mostParts:parts<1?1:parts;
        s.pace.plan.on=false;
        ++s.pace.generation;
        portEXIT_CRITICAL(&s.paceLock);
    }

private:
    struct State {
        core::NetworkTracker* networks=nullptr;core::ProbeTracker* probers=nullptr;
        WifiScanConfig config{};BeforePublish before=nullptr;AfterPass after=nullptr;void* context=nullptr;
        // Whether the scan asks, set from another task, with the number of that telling above the lowest bit;
        // the same of the last scan the driver took; and whether the scan is held with nothing on the air.
        std::atomic<uint32_t> want{3},took{0};
        std::atomic<bool> held{true};
        core::NetworkTracker::Sighting* heard=nullptr;wifi_ap_record_t* records=nullptr;
        std::atomic<More> moreSource{nullptr};std::atomic<PrioritySource> prioritySource{nullptr};
        core::ProbeTracker::Sighting* probes=nullptr;char (*asked)[13]=nullptr;
        core::NetworkTracker::EarlyResult* early=nullptr;
        remoteid::Observations drones;
        volatile size_t probeCount=0;
        core::ClientTracker* clients=nullptr;
        core::ClientTracker::Sighting* links=nullptr;char (*linkNames)[13]=nullptr;   // `links` is null unless data frames are heard.
        volatile size_t linkCount=0;
        std::atomic<MoreDevices> moreDevices{nullptr};std::atomic<Tap> tap{nullptr};core::HeardDevice* others=nullptr;
        // In external memory, like the other lists: null if there was none to be had, and then nothing is tallied.
        core::ChannelTally* tally=nullptr;core::ChannelCount* activity=nullptr;uint32_t talliedAt=0,awayAt=0;
        // The channel being listened to for the tally, or 0. Between scans the radio sits on its
        // home channel; frames heard there are not counted, as no listening time is put to them.
        std::atomic<uint8_t> tallying{0};
        static constexpr size_t mostActivity=64;
        volatile uint32_t linkAsked=0,linkOver=0,dataFrames=0;
        core::BeaconIndex beacons;char (*beaconNames)[33]=nullptr;   // `beacons` is not ready unless asked for.
        volatile uint32_t beaconFrames=0;
        // For the pass's account: devices that asked for a place in the buffer, devices that found
        // none, drones likewise, and probe requests let go because they said nothing of their sender.
        volatile uint32_t probeAsked=0,probeOver=0,probeSaidNothing=0,probeFrames=0;
        core::Admission gate;                                    // Around the listener.
        bool listenOn=false;
        std::atomic<bool> paused{false};volatile bool ready=false;
        std::atomic<uint32_t> passesDone{0},quarantines{0};
        std::atomic<uint8_t> only{0};
        // Longer stays on busy channels: the stay now (0 for none), the most, and the pass budget.
        portMUX_TYPE paceLock=portMUX_INITIALIZER_UNLOCKED;
        Pace pace{};
        uint32_t turn=0;
        uint32_t turnEndedAt=0;                                  // With radio turns: when Wi-Fi last gave the radio back.
        CallbackClock clock;
    };
    static State& state() {static State s;return s;}
    static void heardFrame(void* buffer,wifi_promiscuous_pkt_type_t type) {
#ifdef SKATEBOARD_PLATFORM_CALLBACK_TIMING
        const int64_t began=esp_timer_get_time();
        frame(buffer,type);
        state().clock.add(static_cast<uint32_t>(esp_timer_get_time()-began));
#else
        frame(buffer,type);
#endif
    }
    static void frame(void* buffer,wifi_promiscuous_pkt_type_t type) {
        State& s=state();
        if(type!=WIFI_PKT_MGMT && type!=WIFI_PKT_DATA)return;
        if(RadioGuest::shared().inside()) {                      // The radio is a guest's for the moment: its frame, or nobody's.
            if(const RadioGuest::Hear hear=RadioGuest::shared().hearing())hear(buffer,static_cast<int>(type));
            return;
        }
#ifdef SKATEBOARD_PLATFORM_BENCH_NO_GATE
        // For a bench only: look at the gate without passing through it, as the plain flag this
        // replaced was looked at, to time the same code with and without the two atomic steps.
        if(s.gate.state()!=core::Admission::State::Open)return;
#else
        const core::Admission::Ticket inside(s.gate);
        if(!inside)return;
#endif
        const auto* packet=static_cast<const wifi_promiscuous_pkt_t*>(buffer);
        if(s.tally) {
            const uint8_t on=s.tallying.load(std::memory_order_relaxed);
            if(on && packet->rx_ctrl.channel==on)s.tally->heard(on,static_cast<int8_t>(packet->rx_ctrl.rssi));
        }
        if(const Tap call=s.tap.load(std::memory_order_acquire))call(packet,type);
        if(type==WIFI_PKT_DATA){if(s.links)dataFrame(s,packet);return;}
        const uint8_t* f=packet->payload;
        const size_t length=packet->rx_ctrl.sig_len;
        if(length<28+4)return;
        const size_t end=length-4;                               // The last four bytes are the frame's check.
        const uint8_t kind=f[0]&0xFC;const uint8_t* sender=f+10;
        const int8_t signal=static_cast<int8_t>(packet->rx_ctrl.rssi);
        if(kind==0x40) {                                         // A probe request: its fields start at 24.
            s.probeFrames=s.probeFrames+1;
            char name[13]="";
            for(size_t i=24;i+2<=end;) {
                const uint8_t tag=f[i],size=f[i+1];
                if(i+2+size>end)break;
                if(tag==0) {                                     // The network asked for; empty for any.
                    size_t n=0;for(;n<size && n<sizeof name-1;++n){const char c=static_cast<char>(f[i+2+n]);name[n]=c<32 || c>126?'_':c;}
                    name[n]=0;break;
                }
                i+=2+size;
            }
            core::nameProbe(f,end,name);
            const bool random=sender[0]&0x02;
            if(random && !name[0]){s.probeSaidNothing=s.probeSaidNothing+1;return;}
            const size_t count=s.probeCount;size_t at=0;
            while(at<count && memcmp(s.probes[at].address,sender,6))++at;
            if(at==count) {
                s.probeAsked=s.probeAsked+1;
                if(count>=mostProbers){s.probeOver=s.probeOver+1;return;}
                memcpy(s.probes[at].address,sender,6);s.asked[at][0]=0;s.probes[at].name=s.asked[at];
                s.probes[at].randomAddress=random;s.probes[at].company=core::noCompany;s.probes[at].service=0;s.probes[at].makerData=0xFFFF;
            }
            s.probes[at].signal=signal;
            if(name[0])memcpy(s.asked[at],name,sizeof name);
            if(at==count)s.probeCount=count+1;
        } else if(s.beacons.ready() && core::isBeacon(f,end)) {
            beaconFrame(s,f,end,packet->rx_ctrl.channel,signal);
            if(remoteid::heard(f,end))s.drones.add(sender,signal,packet->rx_ctrl.channel);
        } else if(remoteid::heard(f,end)) {
            s.drones.add(sender,signal,packet->rx_ctrl.channel);
        }
    }
    // A beacon or probe response: the network it describes, kept once a pass, its strongest
    // signal. Called from inside the listener's gate, on the driver's task: a parse of the frame's
    // fields and a look-up by address in an index (about one or two slots), nothing more.
    static void beaconFrame(State& s,const uint8_t* f,size_t end,uint8_t channel,int8_t signal) {
        core::BeaconNetwork heard;
        if(!core::beaconNetwork(f,end,channel,signal,heard))return;
        s.beaconFrames=s.beaconFrames+1;
        s.beacons.add(heard);
    }
    // A data frame: only who is on which network is taken from its header. Called from inside
    // the listener's gate.
    static void dataFrame(State& s,const wifi_promiscuous_pkt_t* packet) {
        core::ClientLink link;
        if(!core::clientLink(packet->payload,packet->rx_ctrl.sig_len,link))return;
        s.dataFrames=s.dataFrames+1;
        const size_t count=s.linkCount;size_t at=0;
        while(at<count && memcmp(s.links[at].address,link.station,6))++at;
        if(at==count) {
            s.linkAsked=s.linkAsked+1;
            if(count>=mostClients){s.linkOver=s.linkOver+1;return;}
            auto& one=s.links[at];
            memcpy(one.address,link.station,6);one.name=s.linkNames[at];one.randomAddress=link.station[0]&0x02;
            one.company=core::noCompany;one.service=0;one.makerData=0xFFFF;one.signal=-127;
        }
        core::clientNetworkName(s.linkNames[at],link.network);
        s.links[at].service=packet->rx_ctrl.channel;
        // The device's own signal when it sent the frame; the network's stands in until then.
        if(link.fromStation || s.links[at].signal==-127)s.links[at].signal=static_cast<int8_t>(packet->rx_ctrl.rssi);
        if(at==count)s.linkCount=count+1;
    }
    static void run(void*) {
        State& s=state();
        // Every channel the chip may have, one scan each; or, built with busy channels visited more
        // than once a pass (wifi_scan_order.h), those again among the others.
        constexpr const auto& order=scanorder::chosen;
        for(;;) {
            while(s.paused.load(std::memory_order_acquire)){s.held.store(true,std::memory_order_release);vTaskDelay(pdMS_TO_TICKS(100));}
            s.held.store(false,std::memory_order_release);
            wifi_scan_config_t config{};
            config.show_hidden=true;
            config.scan_time.active.min=s.config.channelMs/2;config.scan_time.active.max=s.config.channelMs;
            config.scan_time.passive=s.config.listenMs;
            WifiPassReport report{};
            const uint32_t began=millis();
            uint16_t total=0;unsigned scanned=0;uint32_t networksAsked=0,networksOver=0,hotMs=0;
            const uint8_t only=s.only.load();
            const Pace pass=pace();
            const bool planned=!only && pass.plan.on;
            // With a plan, the report's parts are the passes after which it comes round again.
            const uint8_t parts=only?1:planned?static_cast<uint8_t>(scanorder::planRound(pass.plan)>255?255:scanorder::planRound(pass.plan)):pass.parts;const uint32_t turn=scanorder::turnOf(s.turn,only!=0);
            report.parts=parts;report.part=static_cast<uint8_t>(turn%parts);
            for(size_t step=0;step<(only?scanorder::sweepCount:order.count);++step) {
                const uint8_t channel=only?scanorder::sweep[step]:order.channel[step];   // Staying on one channel: once a pass.
                if(only && channel!=only)continue;
                if(!(planned?scanorder::visitsInPlan(pass.plan,channel,turn):scanorder::visitsInTurn(channel,turn,parts))){++report.skipped;continue;}
                config.channel=channel;
                const uint16_t stay=pass.stay;
                const bool longer=stay && !only && scanorder::isHot(channel);
                // While a guest borrows the radio between scans, a long stay is taken in pieces with
                // room for a turn between them; each piece's finds are folded into the visit.
                const unsigned pieces=scanorder::stayPieces(longer?stay:0,longer && RadioGuest::shared().isOpen());
                {
                    // A busy channel: the longer stay. Any other: the ordinary one, as set above.
                    const uint16_t each=scanorder::pieceStay(stay,pieces);
                    const uint16_t active=longer?each:s.config.channelMs,passive=longer?each:s.config.listenMs;
                    config.scan_time.active.min=longer?active:active/2;config.scan_time.active.max=active;
                    config.scan_time.passive=passive;
                }
                for(unsigned piece=0;piece<pieces;++piece) {
                if constexpr(RadioTurns::on) {
                    // Bluetooth's turn since the last channel, then ask it to stop listening.
                    if(!only) {
                        while(millis()-s.turnEndedAt<RadioTurns::bleMs)vTaskDelay(1);
                        RadioTurns::shared().wifiBegin([]{vTaskDelay(1);});
                    }
                }
                RadioGuest::shared().scanBegin([]{vTaskDelay(1);});    // A guest on the radio finishes its turn first.
                const uint32_t listenedFrom=millis();
                s.tallying.store(channel,std::memory_order_relaxed);
                // Asked for at every start, not once a pass: told to listen only, the scan sends nothing more.
                const uint32_t told=s.want.load(std::memory_order_acquire);
                const bool asks=told&1u;
                config.scan_type=asks?WIFI_SCAN_TYPE_ACTIVE:WIFI_SCAN_TYPE_PASSIVE;
                const bool scannedOk=esp_wifi_scan_start(&config,true)==ESP_OK;
                // Said only of a scan the driver took, and only once it has: not of one it turned away.
                if(scannedOk)s.took.store(told,std::memory_order_release);
                RadioGuest::shared().scanEnd();
                if constexpr(RadioTurns::on) {
                    if(!only){RadioTurns::shared().wifiEnd();s.turnEndedAt=millis();}
                }
                if(!only)s.tallying.store(0,std::memory_order_relaxed);   // Staying on one channel, it is listened to throughout.
                if(!scannedOk)break;                                        // Not a channel here, or the radio was busy: the next one.
                if(!only && s.tally)s.tally->listened(channel,millis()-listenedFrom);
                if(longer){hotMs+=millis()-listenedFrom;report.hotDwellMs=stay;}
                if(!piece)++scanned;
                uint16_t found=0;esp_wifi_scan_get_ap_num(&found);         // What this channel found, before any is taken.
                uint16_t got=static_cast<uint16_t>(most-total);
                if(got && esp_wifi_scan_get_ap_records(&got,s.records+total)==ESP_OK) {
                    if(scanorder::revisits || piece) {
                        // A network an earlier visit this pass already took is not taken twice: its
                        // stronger signal is kept, the rest of this visit's records close up.
                        for(size_t i=total;i<total+got;++i) {
                            s.heard[i].name=reinterpret_cast<const char*>(s.records[i].ssid);
                            memcpy(s.heard[i].bssid,s.records[i].bssid,6);s.heard[i].signal=s.records[i].rssi;
                        }
                        const uint16_t fresh=static_cast<uint16_t>(scanorder::foldRepeats(s.heard,total,got,[&](size_t to,size_t from) {
                            s.records[to]=s.records[from];s.heard[to].name=reinterpret_cast<const char*>(s.records[to].ssid);
                        }));
                        const uint16_t repeats=static_cast<uint16_t>(got-fresh);found=static_cast<uint16_t>(found>repeats?found-repeats:0);
                        got=fresh;
                    }
                    for(size_t i=total;i<total+got;++i) {
                        const auto* record=&s.records[i];
                        auto& h=s.heard[i];
                        memcpy(h.bssid,record->bssid,6);h.name=reinterpret_cast<const char*>(record->ssid);
                        h.channel=record->primary;
                        h.widthMhz=record->bandwidth==WIFI_BW80?80:record->bandwidth>=WIFI_BW160?160:record->second==WIFI_SECOND_CHAN_NONE?20:40;
                        h.security=securityOf(record->authmode);h.signal=record->rssi;h.flags=static_cast<uint8_t>((record->wps?core::networkWps:0)|(record->ftm_responder?core::networkFtm:0));
                        // What the beacon says of itself, as the scan reports it.
                        h.cipher=cipherOf(record->pairwise_cipher);
                        h.modes=static_cast<uint8_t>((record->phy_11b?core::modeB:0)|(record->phy_11g?core::modeG:0)|(record->phy_11n?core::modeN:0)|
                                                     (record->phy_11a?core::modeA:0)|(record->phy_11ac?core::modeAc:0)|(record->phy_11ax?core::modeAx:0));
                        {const char a=record->country.cc[0],b=record->country.cc[1];const bool letters=a>='A' && a<='Z' && b>='A' && b<='Z';
                         h.country[0]=letters?a:0;h.country[1]=letters?b:0;}
                        if(s.early)s.early[i]=s.networks->publishDirectHigh(h,millis());
                    }
                    total=static_cast<uint16_t>(total+got);
                } else {got=0;esp_wifi_clear_ap_list();}
                networksAsked+=found;
                networksOver+=found>got?found-got:0;
                }
            }
            report.tookMs=millis()-began;
            report.hotMs=hotMs;
            if(pass.stay && pass.most) {
                const auto next=scanorder::nextHotDwell(pass.stay,report.tookMs,hotMs,pass.budget,scanorder::hotDwellLeast,pass.most);
                portENTER_CRITICAL(&s.paceLock);
                if(s.pace.generation==pass.generation)s.pace.stay=next;
                portEXIT_CRITICAL(&s.paceLock);
            }
            report.found=scanned?static_cast<int16_t>(total):-1;
            size_t kept=total;
            if(s.early)std::fill(s.early+total,s.early+most,core::NetworkTracker::EarlyResult{});
            core::PassCounts networkSource{},probeSource{},clientSource{};
            networkSource.heard=networksAsked;networkSource.kept=static_cast<uint32_t>(kept);networkSource.over=networksOver;
            // Keep a full staging pass beside the local rows: a node can supply
            // Remote ID for an already-full local table, including a matching AP.
            const auto prioritySource=s.prioritySource.load();
            const auto moreSource=s.moreSource.load();
            if(prioritySource || (moreSource && kept<most)) {
                auto* incoming=s.heard+most;
                const size_t room=most-kept;
                RadioGuest::shared().scanBegin([]{vTaskDelay(1);});    // The source may send the radio to another channel.
                const size_t extra=prioritySource?prioritySource(s.context,incoming,most,room):moreSource(s.context,incoming,room);
                RadioGuest::shared().scanEnd();
                for(size_t i=0;i<extra && i<most;++i) {
                    if(core::mergeReportedNetwork(s.heard,kept,most,incoming[i],networkSource))++report.fromOthers;
                }
            }
            auto forget=[&] {                                    // The listener's lists and counts start again.
                s.probeCount=0;s.drones.clear();s.probeFrames=0;
                s.probeAsked=0;s.probeOver=0;s.probeSaidNothing=0;
                s.linkCount=0;s.linkAsked=0;s.linkOver=0;s.dataFrames=0;
                s.beacons.clear();s.beaconFrames=0;
                if(s.tally)s.tally->take(s.activity,0);
                s.talliedAt=millis();s.awayAt=RadioGuest::shared().awayMs();
            };
            using Gate=core::Admission;
            if(s.listenOn && s.gate.state()==Gate::State::Quarantined) {
                // The last pass left a call inside. If it has gone, what it was writing is not to be
                // trusted: forget it and open again. If not, stay shut.
                if(s.gate.recover()) {
                    const auto counts=s.gate.take();report.framesTurnedAway=counts.turnedAway;
                    forget();s.gate.open();report.recovered=true;
                } else report.quarantined=true;
            } else if(s.listenOn && s.gate.drain(20,[]{vTaskDelay(1);})==Gate::Drained::Quiet) {
                // Shut and empty: nothing is writing the lists now.
                const auto counts=s.gate.take();
                report.framesAdmitted=counts.admitted;report.framesTurnedAway=counts.turnedAway;
                report.drones=static_cast<uint32_t>(s.drones.count);
                if(s.beacons.ready()) {
                    // Networks from beacons heard, as a scan call would have found them. One the
                    // scan (or a node) already has keeps that row; the rest join the pass while
                    // the pass's list has room.
                    report.beaconFrames=s.beaconFrames;report.beaconNetworks=static_cast<uint16_t>(s.beacons.count());
                    report.beaconOver=static_cast<uint16_t>(s.beacons.over());report.beaconProbes=s.beacons.probes();
                    const uint32_t overBefore=networkSource.over;
                    report.beaconNew=static_cast<uint16_t>(core::mergeBeacons(s.heard,kept,most,s.beacons.rows(),s.beacons.count(),s.beaconNames,networkSource));
                    report.beaconNoRoom=static_cast<uint16_t>(networkSource.over-overBefore);
                }
                for(size_t d=0;d<s.drones.count;++d) {             // A drone's beacon is usually among the networks already; mark it, or add it.
                    const auto& one=s.drones.rows[d];
                    const auto slot=core::networkSlot(s.heard,kept,most,one.address,true);
                    const size_t at=slot.index;
                    if(!slot.existing) {
                        ++networkSource.heard;
                        if(at==most){++networkSource.over;continue;}
                        if(slot.displaced)++networkSource.over;
                        else {++kept;++networkSource.kept;}
                        s.heard[at]={};memcpy(s.heard[at].bssid,one.address,6);s.heard[at].name="";
                        s.heard[at].channel=one.channel;s.heard[at].widthMhz=20;s.heard[at].signal=one.signal;
                    }
                    s.heard[at].flags|=core::networkRemoteId;
                }
                // What other radios heard, into the same two lists, while nothing else writes them.
                if(const auto source=s.moreDevices.load();source && s.others) {
                    const size_t extra=source(s.context,s.others,mostFromOthers);
                    for(size_t i=0;i<extra && i<mostFromOthers;++i) {
                        const core::HeardDevice& d=s.others[i];
                        if(d.probe) {
                            size_t count=s.probeCount,at=0;
                            while(at<count && memcmp(s.probes[at].address,d.address,6))++at;
                            if(at==count) {
                                s.probeAsked=s.probeAsked+1;
                                if(count>=mostProbers){s.probeOver=s.probeOver+1;continue;}
                                memcpy(s.probes[at].address,d.address,6);s.asked[at][0]=0;s.probes[at].name=s.asked[at];
                                s.probes[at].randomAddress=d.address[0]&0x02;s.probes[at].company=core::noCompany;s.probes[at].service=0;s.probes[at].makerData=0xFFFF;
                                s.probes[at].signal=d.signal;s.probeCount=count+1;
                            }
                            if(d.asked[0])memcpy(s.asked[at],d.asked,sizeof d.asked);
                            ++report.devicesFromOthers;
                        } else if(s.links) {
                            size_t count=s.linkCount,at=0;
                            while(at<count && memcmp(s.links[at].address,d.address,6))++at;
                            if(at==count) {
                                s.linkAsked=s.linkAsked+1;
                                if(count>=mostClients){s.linkOver=s.linkOver+1;continue;}
                                auto& one=s.links[at];
                                memcpy(one.address,d.address,6);one.name=s.linkNames[at];one.randomAddress=d.address[0]&0x02;
                                one.company=core::noCompany;one.makerData=0xFFFF;one.signal=d.signal;s.linkCount=count+1;
                            }
                            core::clientNetworkName(s.linkNames[at],d.network);s.links[at].service=d.channel;
                            ++report.devicesFromOthers;
                        }
                    }
                }
                report.probersKept=static_cast<uint32_t>(s.probeCount);report.probeFrames=s.probeFrames;
                probeSource.heard=s.probeAsked;probeSource.kept=static_cast<uint32_t>(s.probeCount);probeSource.over=s.probeOver;
                report.saidNothing=s.probeSaidNothing;report.dronesOver=s.drones.over;
                if(s.probers && s.probers->pass(s.probes,s.probeCount,millis(),&probeSource)){report.probersPublished=true;report.probers=s.probers->lastPass();}
                // Staying on one channel, the radio has been there since the last tally was taken.
                if(s.tally) {
                    if(only) {                                   // Less the time a guest had the radio.
                        const uint32_t since=millis()-s.talliedAt,away=RadioGuest::shared().awayMs()-s.awayAt;
                        s.tally->listened(only,since>away?since-away:0);
                    }
                    report.activityCount=s.tally->take(s.activity,State::mostActivity);report.activity=s.activity;
                }
                if(s.links) {
                    report.dataFrames=s.dataFrames;report.clientsKept=static_cast<uint32_t>(s.linkCount);
                    clientSource.heard=s.linkAsked;clientSource.kept=static_cast<uint32_t>(s.linkCount);clientSource.over=s.linkOver;
                    if(s.clients->pass(s.links,s.linkCount,millis(),&clientSource)){report.clientsPublished=true;report.clients=s.clients->lastPass();}
                }
                forget();
                s.gate.open();
            } else if(s.listenOn) {
                report.quarantined=true;s.quarantines=s.quarantines+1;   // Twenty ticks and a call is still inside: read nothing.
            }
            const auto bands=core::networkBandCounts(s.heard,kept);
            report.lowBand=bands.low;report.highBand=bands.high;
            if(s.before)s.before(s.context,s.heard,kept,s.passesDone);
            report.kept=static_cast<uint16_t>(kept);
            report.published=report.found>=0 && s.networks->finishPass(s.heard,kept,millis(),networkSource,s.early);
            if(report.published)report.networks=s.networks->lastPass();
            report.listener=s.clock.take();
            s.passesDone=s.passesDone+1;report.pass=s.passesDone;
            report.stackLeft=static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
            if(s.after)s.after(s.context,report);
            // Staying on one channel, a pass takes a tenth of a second: once a second is often enough,
            // and leaves the radio to Bluetooth and to whoever is sending to this channel.
            vTaskDelay(pdMS_TO_TICKS(report.found<0?1000:only?900:50));   // The scan would not start: wait, then try again.
        }
    }
};
}
