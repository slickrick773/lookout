// Lookout is free software under the GNU General Public License, version 3, with an additional permission
// under section 7 for Espressif's compiled libraries. The terms are in LICENSE and README.md.
#include "skateboard/core/storage_health.h"
// Lookout on the Waveshare ESP32-C5-Touch-LCD-3.5. This file wires the parts
// together: board, display, the pages, the scans and the match log. The kit,
// Core and the radio code are Skateboard's; input gating, frame scheduling and
// the first reveal live in skateboard::Runtime.
#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <TFT_eSPI.h>
// Named here so the build system links the framework's libraries: Skateboard's
// platform headers use them, and it does not look inside those for what to link.
#include <BLEDevice.h>
#include <WiFi.h>
#include <SD.h>
#include <ff.h>
#include <SPI.h>
// Arduino.h makes a macro of this one, and a helper of the same name kept in a variable is then passed by unsaid.
#undef word
#include "skateboard/runtime.h"
#include "skateboard/catalog.h"
#include "skateboard/theme_registry.h"
#include "skateboard/slick.h"
// Where the handheld's two large objects live. Either can be put in external
// memory (PSRAM) to leave internal memory for the radios; see docs/MEMORY.md.
#define LOOKOUT_LATE_OBJECTS (LOOKOUT_EXAMPLE_KIT && (LOOKOUT_STRIP_PSRAM || LOOKOUT_APP_PSRAM))
#include "air_alerts.h"
#include "ble_watchlist.h"
#include "name_watchlist.h"
#include "card_hidden.h"
#include "lookout_app.h"
#include "drone_relay.h"
#include "old_logs.h"
#include "find_beep.h"
#include "scan_pace_auto.h"
#include "graphics/tft_espi_display.h"
#include "skateboard/unchanged.h"
#include "boards/ws_c5_35.h"
#include "input/poll_tracker.h"

// The handheld nests applications three deep and a full keyboard is 41 touch
// targets, so a touch uses several kilobytes of stack. Measured on the board
// with the default 8 KB, 1.6 KB was left; give the loop task 16 KB.
#ifdef SET_LOOP_TASK_STACK_SIZE
SET_LOOP_TASK_STACK_SIZE(16*1024);   // 8.5 KB used while lists were browsed: not to be cut without a measure of every page.
#endif

static TFT_eSPI tft;
static skateboard::boards::WsC535 board;
static skateboard::graphics::TftEsPiDisplay display(tft);
static skateboard::UnchangedStrips unchanged(display);       // The run loop draws through this: a strip the panel shows already is not sent.
static skateboard::Input input;

// One example per build. `screen` is the example; `app` is what the run loop drives.
// Built in setup(), because external memory is not there yet when statics are constructed.
static lookout::LookoutApp* screenAt=nullptr;
static skateboard::Runtime* runtimeAt=nullptr;
static uint16_t* stripAt=nullptr;
constexpr const char* exampleLabel="Handheld";

// The page is drawn one strip at a time and each strip is sent to the panel.
// The whole page is painted once per strip, so a taller strip means fewer
// passes and a faster repaint, for 960 bytes of memory per row.
#ifndef LOOKOUT_DRAG_GAIN
#define LOOKOUT_DRAG_GAIN 250                 // Percent: the handheld's lists move two and a half times the finger's travel.
#endif
#ifndef LOOKOUT_STRIP_ROWS
#define LOOKOUT_STRIP_ROWS 8   // The board builds set 16 in platformio.ini: 32 left internal memory dipping to 8 KB.
#endif
// NETWORKS from the air. A task of its own visits every channel in turn, hands
// each pass to the tracker, and the tracker publishes the table the pages read.
// The scan is active: on each channel it sends a probe request and listens for
// the answers, as a phone looking for networks does, so the board transmits and
// can be seen doing it. It joins nothing. -DLOOKOUT_WIFI_SCAN_ACTIVE=0 makes
// it passive again: receive only. Prints one SCAN
// line per pass, counts only: no names or addresses go to the serial port.
#include "network_tracker.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
static lookout::NetworkTracker* trackerAt=nullptr;
// The product's watchlist: watchlist_data.h, generated from a vetted list of
// makers. No BLE entry ships: none could be checked against a registry. Each kind has one
// spare slot for LOOKOUT_WATCH_TEST, which after the third pass of each scan lists
// the strongest network's maker, and the maker number of the strongest BLE device that
// advertises one, as TEST, so the notice can be seen on a desk.
#include "watchlist_data.h"
// A thing on an alert entry that is heard again after this many minutes unheard alerts again:
// the second pass by the same car. 0 turns it off.
#ifndef LOOKOUT_ALERT_AGAIN_MINUTES
#define LOOKOUT_ALERT_AGAIN_MINUTES 2
#endif
static constexpr size_t watchShipped=sizeof lookout::watchdata::entries/sizeof lookout::watchdata::entries[0];
// The lists are read where they lie, in flash. Only the test mode has copies, with a spare entry in each for
// it to fill in: copies in every build took 7 KB of internal memory.
#ifdef LOOKOUT_WATCH_TEST
static lookout::recon::WatchEntry watchEntries[watchShipped+1];
#endif
// Hobby gear by the name it advertises when its owner has not renamed it. Not surveillance:
// worth knowing about, so it marks the row. A renamed one is not caught. The last slot is
// the test mode's.
//
// Location trackers, which matter only if one stays with you: each marks the row, and is an
// alert once it has been listed LOOKOUT_TRACKER_MINUTES and is still heard. The services
// are registered to Tile, Samsung and Apple with the Bluetooth SIG; that Samsung's is its tag
// and Apple's its tracker-alert service, and the Apple maker bytes (a Find My broadcast from
// a tag away from its owner), come from published research, not a registry. A tag near its
// owner is not matched, and the timer cannot tell staying with you from sitting next to you
// at home.
//
// Drones: the ASTM Remote ID service, registered as such. An alert at once. Only drones that
// broadcast it over ordinary Bluetooth are heard; long-range Bluetooth and Wi-Fi are not.
// The entries themselves are in src/ble_watchlist.h, where the desk tests can read them.
static constexpr size_t bleShipped=lookout::bleWatchShipped;
#ifdef LOOKOUT_WATCH_TEST
static lookout::recon::BleWatchEntry bleWatchEntries[bleShipped+1]={};     // One spare, for the bench's test entry.
#endif
// The names are in src/name_watchlist.h, with where each comes from.
#ifdef LOOKOUT_WATCH_TEST
static lookout::recon::Watchlist watchlist{watchEntries,watchShipped,bleWatchEntries,bleShipped,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
#else
static lookout::recon::Watchlist watchlist{lookout::watchdata::entries,watchShipped,lookout::bleWatchShippedEntries,bleShipped,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
#endif
static volatile uint32_t worstLoopUs=0;          // The UI loop's slowest pass since the last SCAN line.
#ifndef LOOKOUT_WIFI_SCAN_ACTIVE
#define LOOKOUT_WIFI_SCAN_ACTIVE 1
#endif
#ifndef LOOKOUT_WIFI_SCAN_CHANNEL_MS
// Passive: a little over one beacon interval. Active: answers to a probe come within a few
// tens of milliseconds, so the longest stay is shorter and the shortest is half of it.
#define LOOKOUT_WIFI_SCAN_CHANNEL_MS (LOOKOUT_WIFI_SCAN_ACTIVE?60:110)
#endif
#ifndef LOOKOUT_WIFI_SCAN_LISTEN_MS
#define LOOKOUT_WIFI_SCAN_LISTEN_MS 110       // On a channel that is only listened to: a little over one beacon interval.
#endif
// Networks from the beacons and probe responses the listener hears, into the same list as the
// scan's own (Skateboard's WifiScanConfig::beacons): the same rows, rules, alerts and record
// rows. On unless a build says otherwise. One SNIFF line a pass when on.
#ifndef LOOKOUT_SNIFF_BEACONS
#define LOOKOUT_SNIFF_BEACONS 1
#endif
// For a bench: a SCAN PLAN (wifi_dwell.h: 0 linger, 1 even, 2 balance, 3 custom as a new board has it) given to the scan whatever the setting says.
// -1, the default: the setting.
#ifndef LOOKOUT_WIFI_DWELL_FORCE
#define LOOKOUT_WIFI_DWELL_FORCE -1
#endif
// The scan itself, and the listener for probe requests and drone Remote ID, are platform
// code: platform/esp32-c5/wifi_scan.h. What is here is the product's side of it: its settings,
// its test mode, and what it prints.
#include "esp32-c5/wifi_scan.h"
#include "device_tracker.h"
namespace c5=skateboard::platform::esp32c5;
static lookout::ProbeTracker* probeTrackerAt=nullptr;
static skateboard::core::ClientTracker* clientTrackerAt=nullptr;   // Devices heard exchanging data with a network.
#include "channel_activity.h"
// How busy each channel is, from the nodes' Activity frames (the Wi-Fi task) and this board's
// own listener (the scan task), read by the screen. Short, so a critical section guards it.
namespace busy {
static lookout::ChannelActivity* at=nullptr;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static std::atomic<uint32_t> fromNodes{0},fromSelf{0};
static void begin() {
    if(void* room=heap_caps_aligned_alloc(alignof(lookout::ChannelActivity),sizeof(lookout::ChannelActivity),MALLOC_CAP_SPIRAM))at=new(room) lookout::ChannelActivity;
}
static void add(const skateboard::core::ChannelCount* counts,size_t count) {
    if(!at || !count)return;
    const uint32_t now=millis();
    portENTER_CRITICAL(&guard);
    for(size_t i=0;i<count;++i)at->add(counts[i],now);
    at->counted();
    portEXIT_CRITICAL(&guard);
}
static bool of(void*,uint8_t channel,uint16_t& framesPerSecond,int8_t& strongest) {
    if(!at)return false;
    portENTER_CRITICAL(&guard);const auto one=at->at(channel,millis());portEXIT_CRITICAL(&guard);
    framesPerSecond=one.framesPerSecond;strongest=one.strongest;
    return one.known;
}
// Clients and probes the nodes heard, waiting for the scan task to take them into its pass.
// One under an address replaces the one before it.
static constexpr size_t mostWaiting=96;
static skateboard::core::HeardDevice* waiting=nullptr;static size_t waitingCount=0;
static std::atomic<uint32_t> devicesIn{0},devicesNoRoom{0},devicesTaken{0};
static void device(const skateboard::core::HeardDevice& d) {
    if(!waiting)return;
    devicesIn.fetch_add(1,std::memory_order_relaxed);
    portENTER_CRITICAL(&guard);
    size_t i=0;
    while(i<waitingCount && !(waiting[i].probe==d.probe && !memcmp(waiting[i].address,d.address,6)))++i;
    if(i<mostWaiting){waiting[i]=d;if(i==waitingCount)++waitingCount;}
    portEXIT_CRITICAL(&guard);
    if(i==mostWaiting)devicesNoRoom.fetch_add(1,std::memory_order_relaxed);
}
static size_t takeDevices(void*,skateboard::core::HeardDevice* room,size_t space) {
    if(!waiting)return 0;
    portENTER_CRITICAL(&guard);
    const size_t n=waitingCount<space?waitingCount:space;
    memcpy(room,waiting,n*sizeof *room);
    if(n<waitingCount)memmove(waiting,waiting+n,(waitingCount-n)*sizeof *waiting);
    waitingCount-=n;
    portEXIT_CRITICAL(&guard);
    devicesTaken.fetch_add(static_cast<uint32_t>(n),std::memory_order_relaxed);
    return n;
}
static void beginDevices() {waiting=static_cast<skateboard::core::HeardDevice*>(heap_caps_calloc(mostWaiting,sizeof *waiting,MALLOC_CAP_SPIRAM));}
static unsigned known() {
    unsigned n=0;uint16_t rate;int8_t loud;
    for(unsigned c=1;c<=skateboard::core::ChannelTally::highest;++c)n+=of(nullptr,static_cast<uint8_t>(c),rate,loud);
    return n;
}
}
static void printTiming(const char* name,const c5::CallbackTiming& t) {
#ifdef SKATEBOARD_PLATFORM_CALLBACK_TIMING
    Serial.printf("CBTIME,%s,calls=%lu,total_us=%lu,avg_us_x100=%lu,worst_us=%lu,over_50us=%lu\n",name,static_cast<unsigned long>(t.calls),
                  static_cast<unsigned long>(t.totalUs),static_cast<unsigned long>(t.calls?(static_cast<uint64_t>(t.totalUs)*100)/t.calls:0),
                  static_cast<unsigned long>(t.worstUs),static_cast<unsigned long>(t.over50Us));
#else
    (void)name;(void)t;
#endif
}
#ifdef LOOKOUT_WATCH_TEST
#include "bench_watch.h"
#endif
#ifdef LOOKOUT_LOW_MARK_BENCH
#include "bench_low_mark.h"
#endif
#include "phone_network_feed.h"
#include "phone_device_feed.h"
#include "ride_capacity.h"
#include "external_memory.h"
#include "card_loss.h"
#include "saved_card.h"
#include "node_diagnostics.h"
#include "node_record.h"
#include "node_rotation.h"
#include "node_scan_plan.h"
#include "node_roles.h"
#include "classic_waiting.h"
#include "classic_seek.h"
#include "node_greeting.h"
#include "hand_over.h"
#include "position_say.h"
#include "board_standing.h"
#include "manager_drive.h"
#include "manager_near.h"
#include "node_channel_record.h"
#include "pcap_record.h"
#include "pcap_join.h"
#include "frame_ring.h"
// What the card answered to each block written (patch_sd_resend.py): accepted, rejected for its
// checksum, rejected as a write error, or anything else. Counts only.
#ifndef LOOKOUT_SD_RESEND
#define LOOKOUT_SD_RESEND_ON 1
#else
#define LOOKOUT_SD_RESEND_ON LOOKOUT_SD_RESEND
#endif
static std::atomic<uint32_t> sdAccepted{0},sdCrcRejected{0},sdWriteRejected{0},sdOtherResponse{0};
// Where a write the card library gave up on stopped (patch_sd_resend.py): 1 the card stayed
// busy before a block, 2 the count of blocks to come refused, 3 busy after the blocks, 4 the
// status afterwards not clean, 5 the stop refused, 6 the write command refused, 7 a block
// refused and not resumed.
static std::atomic<uint32_t> sdStep[8]{};
extern "C" void lookout_sd_write_step(int where) {if(where>0 && where<8)sdStep[where].fetch_add(1,std::memory_order_relaxed);}
// What the card said when asked its status after a run of blocks, when it was not clean: the
// command's own answer and the status, the last of each kind, and how many.
static std::atomic<uint32_t> sdStatusAsked{0},sdStatusUnclean{0},sdStatusLastSaid{0},sdStatusLastResp{0};
extern "C" void lookout_sd_status(char said,unsigned int resp) {
    sdStatusAsked.fetch_add(1,std::memory_order_relaxed);
    if(said || resp){sdStatusUnclean.fetch_add(1,std::memory_order_relaxed);sdStatusLastSaid.store(uint8_t(said));sdStatusLastResp.store(resp);}
}
extern "C" void lookout_sd_data_response(char response) {
    (response==0x05?sdAccepted:response==0x0B?sdCrcRejected:response==0x0D?sdWriteRejected:sdOtherResponse).fetch_add(1,std::memory_order_relaxed);
}
#include "client_record.h"
#include "coverage_record.h"
#include "recording_file.h"
#include "upload_plan.h"
#include "mount_backoff.h"
#include "card_question.h"
#include "flush_check.h"
#ifdef LOOKOUT_ALERT_TIMING_BENCH
#include "alert_timing_fixture.h"
#endif
#include "free_number.h"
#include "gpx_track.h"
#include "node_coverage_fallback.h"
#include <new>
namespace bridgefeed {
using Feed=lookout::PhoneNetworkFeed<lookout::phoneFeedCapacity>;
static Feed* feed=nullptr;
// The Bluetooth devices for the same phone. Without room for them the networks still go.
using DeviceFeed=lookout::PhoneDeviceFeed<lookout::phoneDeviceFeedCapacity>;
static DeviceFeed* devices=nullptr;
static SemaphoreHandle_t guard=nullptr;
static std::atomic<bool> connected{false};            // From the UI loop, which serves the link; read by the scan task.
static std::atomic<bool> classicAsked{false};         // The same way: the phone asked for Bluetooth Classic devices.
static std::atomic<bool> bluetoothAgain{false};       // The same way: each device goes to the phone again while it is heard.
static bool begin() {
    void* room=heap_caps_malloc(sizeof(Feed),MALLOC_CAP_SPIRAM);
    if(!room)return false;
    guard=xSemaphoreCreateMutex();
    if(!guard){heap_caps_free(room);return false;}
    feed=new(room) Feed;
    if(void* more=heap_caps_malloc(sizeof(DeviceFeed),MALLOC_CAP_SPIRAM))devices=new(more) DeviceFeed;
    return true;
}
static void capture(const lookout::NetworkTracker::Sighting* heard,size_t kept) {
    if(!feed)return;
    static constexpr const char* words[]={"OPEN","WPA2","WPA3","WPA","WEP"};
    xSemaphoreTake(guard,portMAX_DELAY);
    const uint32_t now=millis();
    feed->beginPass(now);
    for(size_t i=0;i<kept;++i) {
        Feed::Ap a{};
        memcpy(a.mac,heard[i].bssid,6);
        std::snprintf(a.ssid,sizeof a.ssid,"%s",heard[i].name?heard[i].name:"");
        a.rssi=heard[i].signal;a.channel=heard[i].channel;a.auth=words[heard[i].security%5];a.hidden=!a.ssid[0];a.at=now;
        feed->observe(a);
    }
    xSemaphoreGive(guard);
}
static void stats(unsigned& pending,unsigned long& overflow,unsigned long* stale=nullptr,unsigned long* given=nullptr,unsigned long* givenNew=nullptr,
                  unsigned long* overNew=nullptr,unsigned long* replaced=nullptr) {
    if(!feed)return;
    xSemaphoreTake(guard,portMAX_DELAY);
    pending=feed->pending();overflow=feed->overflow();if(stale)*stale=feed->stale();
    if(given)*given=feed->given();if(givenNew)*givenNew=feed->givenNew();
    if(overNew)*overNew=feed->overflowNew();if(replaced)*replaced=feed->replaced();
    xSemaphoreGive(guard);
}
// A phone connecting, new or again, has had nothing yet.
static void newPhone() {
    if(!feed)return;
    xSemaphoreTake(guard,portMAX_DELAY);feed->forgetSent();if(devices)devices->forgetSent();xSemaphoreGive(guard);
}
// What the Bluetooth pass heard, the handheld's own and the nodes', while a phone is connected.
static void captureDevices(const lookout::DeviceTracker::Sighting* heard,size_t kept) {
    if(!devices || !connected.load())return;
    xSemaphoreTake(guard,portMAX_DELAY);
    const uint32_t now=millis();
    devices->mode(bluetoothAgain.load(),now);           // In Bluetooth only, and to Biscuit, each device goes again every window, as from a WardriveESP board.
    for(size_t i=0;i<kept;++i) {
        // Heard without a strength (Bluetooth's 127): it waits for a pass that has one.
        if(!skateboard::core::bleSignalAvailable(heard[i].signal))continue;
        if(heard[i].classicOnly() && !classicAsked.load())continue;   // Only to an application that asked for Classic: another would take it for low energy.
        DeviceFeed::Bt b{};
        memcpy(b.mac,heard[i].address,6);
        std::snprintf(b.name,sizeof b.name,"%s",heard[i].name?heard[i].name:"");
        b.random=heard[i].randomAddress;b.rssi=heard[i].signal;b.at=now;b.connectable=heard[i].connectable;
        b.hasCompany=heard[i].company!=skateboard::core::noCompany;b.company=b.hasCompany?heard[i].company:0;
        b.classic=heard[i].classicOnly();if(heard[i].deviceClass!=skateboard::core::noDeviceClass)b.deviceClass=heard[i].deviceClass;
        devices->observe(b);
    }
    xSemaphoreGive(guard);
}
static void deviceStats(unsigned& pending,unsigned long& overflow,unsigned long& stale,unsigned long& given,unsigned long& connectable,unsigned long& longName,unsigned long* windows=nullptr) {
    if(!devices)return;
    xSemaphoreTake(guard,portMAX_DELAY);
    if(windows)*windows=devices->windows();
    pending=devices->pending();overflow=devices->overflow();stale=devices->stale();given=devices->given();connectable=devices->givenConnectable();longName=devices->givenLongName();
    xSemaphoreGive(guard);
}
static int deviceProvider(DeviceFeed::Bt& bt,uint32_t) {
    if(!devices)return 0;
    xSemaphoreTake(guard,portMAX_DELAY);
    const int result=devices->next(bt,millis());
    xSemaphoreGive(guard);
    return result;
}
static int provider(uint32_t& cursor,Feed::Ap& ap,uint32_t) {
    if(!feed)return -1;
    xSemaphoreTake(guard,portMAX_DELAY);
    const int result=feed->next(cursor,ap,millis());
    xSemaphoreGive(guard);
    return result;
}
}
// Defined with the card code further down: while a recording is on, a line for each thing heard.
namespace matchlog {
static void recordNetworks(const lookout::NetworkTracker::Sighting* heard,size_t kept);
static void recordDevices(const lookout::DeviceTracker::Sighting* heard,size_t kept);
}
#ifdef LOOKOUT_ALERT_TIMING_BENCH
// Which of the transmitter's networks the bench waits for: alert_timing_fixture.h.
static bool timingFixture(const uint8_t* address,const char* name) {return lookout::alerttiming::fixture(address,name);}
// Link wrappers exist only in the timing environment. Keep the timestamps on
// the scan task and emit one marker per boot, after the matching driver return.
extern "C" esp_err_t __real_esp_wifi_scan_start(const wifi_scan_config_t*,bool);
extern "C" esp_err_t __real_esp_wifi_scan_get_ap_records(uint16_t*,wifi_ap_record_t*);
static uint32_t timingVisitStarted;
extern "C" esp_err_t __wrap_esp_wifi_scan_start(const wifi_scan_config_t* cfg,bool block) {
    timingVisitStarted=millis();
    return __real_esp_wifi_scan_start(cfg,block);
}
extern "C" esp_err_t __wrap_esp_wifi_scan_get_ap_records(uint16_t* count,wifi_ap_record_t* records) {
    const auto result=__real_esp_wifi_scan_get_ap_records(count,records);
    const auto returnedAt=millis();
    static bool recorded=false;
    if(!recorded && result==ESP_OK && count && records) {
        for(unsigned i=0;i<*count;++i) {
            const auto& ap=records[i];
            if(!timingFixture(ap.bssid,reinterpret_cast<const char*>(ap.ssid)))continue;
            recorded=true;
            Serial.printf("LATENCY,visit_start_ms=%lu,driver_return_ms=%lu\n",
                          static_cast<unsigned long>(timingVisitStarted),static_cast<unsigned long>(returnedAt));
            break;
        }
    }
    return result;
}
#endif
// What the air itself shows (src/air_alerts.h): a Pwnagotchi, a flood of frames throwing clients off, an open
// twin. Fed by the listener's frames and each pass's networks; what it found joins the pass's Wi-Fi clients.
static lookout::airalert::Location airLocation();
static lookout::airalert::Findings airFound{airLocation};
static size_t takeDevicesAndAir(void* context,skateboard::core::HeardDevice* room,size_t space) {
    const size_t n=busy::takeDevices(context,room,space);
    static uint32_t told=0;
    const uint32_t now=airFound.pwnBeacons()+airFound.floods()+airFound.twinsSeen()+airFound.twinsHeld()+airFound.twinsDropped()+airFound.logDropped()+airFound.pwnHanded()+airFound.floodsHanded()+airFound.twinsPushedOut();
    if(now!=told){told=now;Serial.printf("AIR,pwnagotchi=%lu,floods=%lu,twins=%lu,twins_held=%lu,twins_dropped=%lu,thrown_off=%lu,floods_handed=%lu,pwn_handed=%lu,log_dropped=%lu,twins_pushed_out=%lu,twin_memory=%d\n",static_cast<unsigned long>(airFound.pwnBeacons()),
        static_cast<unsigned long>(airFound.floods()),static_cast<unsigned long>(airFound.twinsSeen()),static_cast<unsigned long>(airFound.twinsHeld()),static_cast<unsigned long>(airFound.twinsDropped()),static_cast<unsigned long>(airFound.thrownOff()),static_cast<unsigned long>(airFound.floodsHanded()),static_cast<unsigned long>(airFound.pwnHanded()),static_cast<unsigned long>(airFound.logDropped()),
        static_cast<unsigned long>(airFound.twinsPushedOut()),airFound.twinsWatched());}
    return n;
}
static void airNetworks(const lookout::NetworkTracker::Sighting* heard,size_t kept) {
    static constexpr size_t most=256;
    // In the board's large memory, taken once: the small memory has little to spare.
    static auto* nets=static_cast<lookout::airalert::Net*>(heap_caps_calloc(most,sizeof(lookout::airalert::Net),MALLOC_CAP_SPIRAM));
    static auto* signals=static_cast<int8_t*>(heap_caps_calloc(most,1,MALLOC_CAP_SPIRAM));
    static auto* channels=static_cast<uint8_t*>(heap_caps_calloc(most,1,MALLOC_CAP_SPIRAM));
    if(!nets || !signals || !channels)return;
    // The names of twins waiting for the card, in the large memory too. Given once, here, before the first twin can be found.
    static char* names=nullptr;
    if(!names && (names=static_cast<char*>(heap_caps_calloc(lookout::airalert::Findings::logCapacity,lookout::airalert::Findings::nameCap,MALLOC_CAP_SPIRAM))))airFound.logNames(names);
    // And the open networks an evil twin is found among: asked for once. Refused, no twin is told, and the line says so.
    static bool asked=false;
    if(!asked) {
        asked=true;
        if(auto* room=static_cast<lookout::airalert::TwinWatch::Room*>(heap_caps_calloc(1,sizeof(lookout::airalert::TwinWatch::Room),MALLOC_CAP_SPIRAM)))airFound.twinRoom(room);
        else Serial.println("AIR,twin_memory=0");
    }
    const size_t count=kept<most?kept:most;
    for(size_t i=0;i<count;++i){nets[i]={heard[i].name,heard[i].bssid,heard[i].security==0};signals[i]=heard[i].signal;channels[i]=heard[i].channel;}
    airFound.networks(nets,count,signals,channels,millis());
}
namespace lentrun {static bool say(const uint8_t* frame,size_t length,uint32_t holdMs);static void step();}   // Lent to a board that manages. See lent_run.h.
namespace nodes {static void handOver(const lookout::NetworkTracker::Sighting* heard,size_t kept);}
static void wifiBeforePublish(void*,lookout::NetworkTracker::Sighting* heard,size_t kept,uint32_t passes) {
    airNetworks(heard,kept);
    nodes::handOver(heard,kept);
#ifdef LOOKOUT_ALERT_TIMING_BENCH
    static bool returned=false;
    if(!returned)for(size_t i=0;i<kept;++i)if(timingFixture(heard[i].bssid,heard[i].name)) {
        returned=true;
        Serial.printf("LATENCY,scan_return_ms=%lu\n",static_cast<unsigned long>(millis()));
        break;
    }
#endif
    matchlog::recordNetworks(heard,kept);
    bridgefeed::capture(heard,kept);
    if(passes%5==1) {                // Every fifth pass: how many of the networks heard said each thing about themselves. Counts only.
        unsigned cipher=0,modes=0,ax=0,country=0,wps=0,wide=0,ftm=0;
        for(size_t i=0;i<kept;++i) {
            cipher+=heard[i].cipher!=0;modes+=heard[i].modes!=0;ax+=(heard[i].modes&lookout::recon::modeAx)!=0;country+=heard[i].country[0]!=0;
            wps+=(heard[i].flags&lookout::recon::networkWps)!=0;wide+=heard[i].widthMhz>=80;
            ftm+=(heard[i].flags&lookout::recon::networkFtm)!=0;
        }
        Serial.printf("FACTS,networks=%u,cipher=%u,modes=%u,ax=%u,country=%u,wps=%u,width_80_up=%u,ftm=%u\n",static_cast<unsigned>(kept),cipher,modes,ax,country,wps,wide,ftm);
    }
#ifdef LOOKOUT_WATCH_TEST
    watchtest::networks(heard,kept,passes);
#else
    (void)heard;(void)kept;(void)passes;
#endif
}
// Defined with the card code further down: one record in the journal for one pass.
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
namespace nodes {static void batteryBegin();}
#endif
namespace nodes {static size_t diagnostics(lookout::NodeDiagnostics* out,size_t room,const uint8_t* selected,lookout::NodeChannels& snapshot);}
static bool uploadOnly=false;   // Started only to send recordings: no scan, Bluetooth or node link. See upload_run.h.
static bool updateOnly=false;   // Started only to update the radio nodes: as above, and then the node link beside an access point. See node_update_run.h.
static bool boardOnly=false;    // Started only to look for a new image of this firmware, and take it: as uploadOnly, which it sets. See self_update_run.h.
namespace selfupdate {static bool takeBootFlag();static void leaving();static bool heard(const char* text,size_t length);}
static bool chargeOnly=false;   // Started only to charge: nothing of Lookout runs. See charge_mode.h.
namespace charge {static bool takeFlag();static bool begin();static void step();static void watchBoot();}
namespace spectrumlive {static void begin();static void step();static bool holdsBridge();}  // SPECTRUM, sweeping between the scans' turns. See spectrum_live.h.
namespace radarlive {static void begin();static void step();static void bleReport(const ble_gap_disc_desc& d);                    // RADAR: radar_run.h.
                     static void wifiFrame(const wifi_promiscuous_pkt_t* packet,wifi_promiscuous_pkt_type_t type);}
namespace uploads {static bool takeBootFlag();static void cardService();static void cardGone();static void cardWait();}   // Sending recordings: upload_run.h.
#ifdef LOOKOUT_CARD_CHECK
namespace cardcheck {static void service();}        // Bench only: card_check.h.
#endif
namespace uploadkeys {static void cardService();}   // SETTINGS > UPLOADS: upload_keys.h.
namespace nodeupdate {static bool takeBootFlag();}   // SETTINGS > NODE UPDATE: node_update_run.h.
namespace cardholds {static void cardService();}     // What the card holds, for ABOUT and NODE UPDATE: card_holds_run.h.
namespace ownwatch {static void begin(lookout::recon::Watchlist& to);static void cardService();}   // The holder's own watch names: own_watch_run.h.
namespace cardput {static void cardService();static void cardGone();}   // The card's small files through the cable: card_put_run.h.
// On how many earlier drives a thing was told: met_before_run.h.
namespace metbefore {static void begin();static void began();static void told(const uint8_t address[6],bool bluetooth);static void known(const char* started);
    static void at(double latitude,double longitude);static void ended();static bool owing();static void deleted(const char* path);static void cardService();static bool ask(const uint8_t address[6],bool bluetooth,lookout::met::Found& found);}
namespace maprun {static void cardService();static void letGo();static void toHeap();static void* forDrive(size_t bytes);static void driveDone(void* at);static void step();static void recorded(bool on);static void tracked(double north,double east,double metres);   // The map under DRIVE: map_run.h.
                  static void reported(bool recording,uint32_t elapsed);static void wrote(uint32_t us);}
#include "esp32-c5/node_radio.h"
#include "pairing_run.h"
// The owner's key (src/pairing.h): with one, nothing on the node link is said or taken unlocked. The loop's alone, but for heard().
namespace paired {
static void say(const char* line) {char out[lookout::pairing::answerRoom+2];const int n=snprintf(out,sizeof out,"\n%s\n",line);if(n>0)Serial.write(reinterpret_cast<const uint8_t*>(out),static_cast<size_t>(n));}
static lookout::pairing::Run<c5::NodeRadio> run(lookout::pairing::Kind::Handheld,say);
static bool heard(const char* text,size_t length) {return run.heard(text,length);}      // The card's task, which reads the cable.
static bool notPaired();                                 // Whether the screen says NOT PAIRED (paired_page_run.h).
static void begin();static void step();
}
namespace nodes {extern std::atomic<bool> on;static uint8_t count();static bool missing();static bool givenOver();static bool managerNear();static void acceptCurrent();static lookout::NodeScanState scanState();}
static std::atomic<bool> wifiPassFailed{false},blePassFailed{false};
// When the scans were started, and how long one may take to finish its first pass before it is called failed
// and no longer starting. A pass that comes later clears it again.
static uint32_t scansStartedAt=0;
static constexpr uint32_t scanStartTimeoutMs=60000;
// The scan task publishes both fields together; the display consumes this mailbox.
static portMUX_TYPE wifiPassGuard=portMUX_INITIALIZER_UNLOCKED;
static uint32_t wifiCompletedPass=0,wifiCompletedAt=0;
namespace matchlog {static void coveragePass(const c5::WifiPassReport& r);static void journalPass(const char* source,const skateboard::core::PassCounts& counts);static void clientRows(bool probes);static void recordAir();}
// SCAN PACE as last given to the scan (wifi_dwell.h); 255 until one is, when the scan runs as built.
static std::atomic<uint8_t> dwellApplied{255};
// The pace in force, for the DRIVE page: the setting, or DRIVING while a recorded drive is on the move (src/scan_pace_auto.h).
static std::atomic<uint8_t> paceInForce{255};static std::atomic<bool> paceAuto{false};
static const char* dwellWord() {
    const uint8_t applied=dwellApplied.load(std::memory_order_relaxed);
    return applied!=255?lookout::wifidwell::word(applied):c5::WifiScan::hotDwellMost()?"build":"normal";
}
static void wifiAfterPass(void*,const c5::WifiPassReport& r) {
    wifiPassFailed.store(!r.published || r.quarantined);
    portENTER_CRITICAL(&wifiPassGuard);
    wifiCompletedAt=millis();
    wifiCompletedPass=r.pass;
    portEXIT_CRITICAL(&wifiPassGuard);
    matchlog::coveragePass(r);
    if(r.activityCount){busy::add(r.activity,r.activityCount);busy::fromSelf.fetch_add(1,std::memory_order_relaxed);}
    if(r.pass%10==1)Serial.printf("ACTIVITY,from_nodes=%lu,from_self=%lu,channels_known=%u,node_devices_in=%lu,taken=%lu,no_room=%lu\n",static_cast<unsigned long>(busy::fromNodes.load()),
                                  static_cast<unsigned long>(busy::fromSelf.load()),busy::known(),static_cast<unsigned long>(busy::devicesIn.load()),
                                  static_cast<unsigned long>(busy::devicesTaken.load()),static_cast<unsigned long>(busy::devicesNoRoom.load()));
    if(r.probersPublished)matchlog::journalPass("probers",r.probers);
    if(r.clientsPublished)matchlog::journalPass("clients",r.clients);
    if(r.probersPublished)matchlog::clientRows(true);
    if(r.clientsPublished)matchlog::clientRows(false);
    if(r.clientsPublished) {
        const auto& c=r.clients;
        Serial.printf("RECON,clients,heard=%lu,kept=%lu,over=%lu,updated=%lu,added=%lu,refused=%lu,balanced=%d,link_frames=%lu,before_callback=unknown\n",
                      static_cast<unsigned long>(c.heard),static_cast<unsigned long>(c.kept),static_cast<unsigned long>(c.over),static_cast<unsigned long>(c.updated),
                      static_cast<unsigned long>(c.added),static_cast<unsigned long>(c.refused),c.balanced(),static_cast<unsigned long>(r.dataFrames));
    }
    if(r.published)matchlog::journalPass("networks",r.networks);
    if(r.probersPublished) {
        const auto& c=r.probers;
        Serial.printf("RECON,probers,heard=%lu,kept=%lu,over=%lu,updated=%lu,added=%lu,refused=%lu,balanced=%d,said_nothing=%lu,drones_over=%lu,before_callback=unknown\n",
                      static_cast<unsigned long>(c.heard),static_cast<unsigned long>(c.kept),static_cast<unsigned long>(c.over),static_cast<unsigned long>(c.updated),
                      static_cast<unsigned long>(c.added),static_cast<unsigned long>(c.refused),c.balanced(),static_cast<unsigned long>(r.saidNothing),static_cast<unsigned long>(r.dronesOver));
    }
    if(r.published) {
        const auto& c=r.networks;
        Serial.printf("RECON,networks,heard=%lu,kept=%lu,over=%lu,updated=%lu,added=%lu,refused=%lu,balanced=%d,before_scan=unknown\n",
                      static_cast<unsigned long>(c.heard),static_cast<unsigned long>(c.kept),static_cast<unsigned long>(c.over),static_cast<unsigned long>(c.updated),
                      static_cast<unsigned long>(c.added),static_cast<unsigned long>(c.refused),c.balanced());
    }
    // The listener's gate: every frame the driver handed over was let in or turned away. Any
    // pass, when something is off; otherwise one pass in ten.
    if(r.quarantined || r.recovered || r.framesTurnedAway || r.pass%10==1)
        Serial.printf("RECON,listener_gate,admitted=%lu,turned_away=%lu,quarantined=%d,recovered=%d,quarantines=%lu\n",static_cast<unsigned long>(r.framesAdmitted),
                      static_cast<unsigned long>(r.framesTurnedAway),r.quarantined,r.recovered,static_cast<unsigned long>(c5::WifiScan::quarantines()));
    printTiming("wifi_frames",r.listener);
    const uint32_t slow=worstLoopUs;worstLoopUs=0;
    size_t listed=0;if(const auto lease=trackerAt->store().acquire())listed=lease->count;
    Serial.printf("SCAN,pass=%lu,ms=%lu,result=%d,heard=%u,low_band=%u,high_band=%u,probe_frames=%lu,probers_kept=%lu,drones=%lu,probers_marked=%lu,"
                  "published=%d,listed=%u,found=%lu,replaced=%lu,lost=%lu,matched=%lu,alerted=%lu,"
                  "worst_loop_us=%lu,internal_free=%u,internal_low=%u,psram_free=%u,stack_left=%lu,link_frames=%lu,clients_kept=%lu\n",
                  static_cast<unsigned long>(r.pass),static_cast<unsigned long>(r.tookMs),r.found,static_cast<unsigned>(r.kept),static_cast<unsigned>(r.lowBand),static_cast<unsigned>(r.highBand),
                  static_cast<unsigned long>(r.probeFrames),static_cast<unsigned long>(r.probersKept),static_cast<unsigned long>(r.drones),
                  static_cast<unsigned long>(probeTrackerAt?probeTrackerAt->matched():0),r.published,
                  static_cast<unsigned>(listed),static_cast<unsigned long>(trackerAt->found()),static_cast<unsigned long>(trackerAt->replaced()),
                  static_cast<unsigned long>(trackerAt->dropped()),static_cast<unsigned long>(trackerAt->matched()),static_cast<unsigned long>(trackerAt->alerted()),static_cast<unsigned long>(slow),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),static_cast<unsigned long>(r.stackLeft),
                  static_cast<unsigned long>(r.dataFrames),static_cast<unsigned long>(r.clientsKept));
    // SCAN PACE as the scan has it: the setting, the stay on 1, 6 and 11 this pass (0 for the
    // ordinary one), the longest, the pass budget (0 for none) and those channels' calls' time.
    // With DRIVING, also the turns: parts, the part this pass took, and the calls left for others.
    Serial.printf("DWELL,pass=%lu,mode=%s,stay_ms=%u,most_ms=%u,budget_ms=%lu,busy_ms=%lu,pass_ms=%lu,parts=%u,part=%u,skipped=%u\n",static_cast<unsigned long>(r.pass),
                  dwellWord(),static_cast<unsigned>(r.hotDwellMs),
                  static_cast<unsigned>(c5::WifiScan::hotDwellMost()),static_cast<unsigned long>(c5::WifiScan::hotDwellBudget()),
                  static_cast<unsigned long>(r.hotMs),static_cast<unsigned long>(r.tookMs),static_cast<unsigned>(r.parts),static_cast<unsigned>(r.part),
                  static_cast<unsigned>(r.skipped));
#if LOOKOUT_SNIFF_BEACONS
    // Beacons and probe responses the listener heard this pass: frames, networks among them, of
    // those the ones the scan calls had not found (added to the list), networks the listener's
    // list had no room for, new ones the pass's list had no room for, and index slots looked at.
    Serial.printf("SNIFF,pass=%lu,beacons=%lu,networks=%u,new=%u,over=%u,no_room=%u,probes=%lu\n",static_cast<unsigned long>(r.pass),
                  static_cast<unsigned long>(r.beaconFrames),static_cast<unsigned>(r.beaconNetworks),static_cast<unsigned>(r.beaconNew),
                  static_cast<unsigned>(r.beaconOver),static_cast<unsigned>(r.beaconNoRoom),static_cast<unsigned long>(r.beaconProbes));
#endif
}
// Start the driver and the listener; the scan task itself is started separately, so a bench
// can time the screen first.
// PASSIVE SCAN from the first pass: the scans start during the splash, before loop() has run keep::radio(), so
// each is begun as the saved setting has it (the settings are loaded by then: keep::load() in setup()). Begun
// as built, a board set to listen asked for its first two seconds.
static lookout::LookoutApp& theScreen();
static bool asksAtStart(bool built) {return built && !theScreen().settings().listenOnly();}
static bool beginWifiScan() {
    c5::WifiScanConfig config;
    config.active=asksAtStart(LOOKOUT_WIFI_SCAN_ACTIVE);config.channelMs=LOOKOUT_WIFI_SCAN_CHANNEL_MS;config.listenMs=LOOKOUT_WIFI_SCAN_LISTEN_MS;
    config.earlyHigh=true;config.listen=true;config.beacons=LOOKOUT_SNIFF_BEACONS;
    // Data frames too, when there is a table for who is on which network.
    config.clients=clientTrackerAt!=nullptr;c5::WifiScan::clients(clientTrackerAt);
    const bool ok=c5::WifiScan::begin(*trackerAt,probeTrackerAt,config,wifiBeforePublish,wifiAfterPass);
    Serial.printf("SNIFF,start,listening=%d\n",c5::WifiScan::listening()?1:0);
#ifdef SKATEBOARD_PLATFORM_CALLBACK_TIMING
    const auto base=c5::callbackBaseline();
    Serial.printf("CBTIME,baseline,rounds=%d,two_clock_reads_ns=%ld,guard_enter_and_leave_ns=%ld\n",base.rounds,base.twoClockReadsNs,base.guardEnterAndLeaveNs);
#endif
    return ok;
}
// DEVICES from the air, on the same plan: a task of its own listens for BLE
// advertisements for a few seconds at a time, hands each pass to a tracker, and
// the pages read its table. The scan is active: it asks each advertiser for its
// scan response, which is where most names are, so the board transmits and can
// be seen doing it. It connects to nothing. -DLOOKOUT_BLE_SCAN_ACTIVE=0 makes
// it passive again: receive only, and few names. The library keeps no results; each is copied here as it comes.
// Prints one BLE line per pass, counts only.
#include "esp32-c5/ble_scan.h"
#include "esp32-c5/ble_bridge.h"
#ifdef LOOKOUT_PHONE_PACE_BENCH
// Bench only, never the product: made-up networks handed to the phone as fast as the bridge
// is told to send, to find the pace a phone still takes whole. Each run's networks carry the
// run's number in their address, so the phone's own log says how many of a run arrived.
// A line on the serial port starts a run: pace EVERY_MS AT_ONCE COUNT
namespace pacebench {
static uint32_t run=0,count=0,left=0,firstAt=0,lastAt=0,refusedAt=0,loops=0;
static bool told=true;
static int provider(uint32_t& cursor,bridgefeed::Feed::Ap& ap,uint32_t now) {
    if(!left)return -1;
    const uint32_t n=count-left;
    if(!n)firstAt=now;
    --left;++cursor;lastAt=now;
    ap=bridgefeed::Feed::Ap{};
    const uint8_t mac[6]={0x02,0xac,0xe0,uint8_t(run),uint8_t(n>>8),uint8_t(n)};
    memcpy(ap.mac,mac,6);
    std::snprintf(ap.ssid,sizeof ap.ssid,"pace-%02lu-%05lu",static_cast<unsigned long>(run),static_cast<unsigned long>(n));
    ap.rssi=-50;ap.channel=6;ap.auth="WPA2";ap.at=now;
    return 1;
}
static void step() {
    static char line[32];static size_t used=0;
    for(unsigned budget=0;budget<64 && Serial.available();++budget) {
        const int c=Serial.read();
        if(c=='\n') {
            unsigned every=0,atOnce=0;unsigned long want=0;
            if(used<sizeof line && (line[used]=0,std::sscanf(line,"pace %u %u %lu",&every,&atOnce,&want)==3) && want && want<=60000 && !left) {
                c5::BleBridge::pace(static_cast<uint16_t>(every),static_cast<uint8_t>(atOnce));
                ++run;count=left=want;firstAt=lastAt=0;loops=0;told=false;refusedAt=c5::BleBridge::stats().txRetries;
                Serial.printf("PACE,run=%lu,every_ms=%u,at_once=%u,count=%lu\n",static_cast<unsigned long>(run),every,atOnce,want);
            }
            used=0;
        } else if(c!='\r' && used<sizeof line) {
            if(c<' ' || c>'~')used=sizeof line;
            else line[used++]=char(c);
        }
    }
    if(told)return;
    ++loops;
    const auto link=c5::BleBridge::stats();
    if(left || link.queued)return;
    told=true;
    const uint32_t took=millis()-firstAt;
    Serial.printf("PACE,run=%lu,done=1,given=%lu,ms=%lu,per_s_x10=%lu,refused=%lu,loop_passes=%lu,connected=%d,streaming=%d,interval_x1_25ms=%u,mtu=%u\n",
                  static_cast<unsigned long>(run),static_cast<unsigned long>(count),static_cast<unsigned long>(took),
                  static_cast<unsigned long>(took?count*10000ull/took:0),static_cast<unsigned long>(link.txRetries-refusedAt),
                  static_cast<unsigned long>(loops),link.connected,link.streaming,link.interval,link.mtu);
}
}
#endif
#include "esp32-c5/chameleon_client.h"
static lookout::DeviceTracker* deviceTrackerAt=nullptr;
#ifndef LOOKOUT_BLE_SCAN_ACTIVE
#define LOOKOUT_BLE_SCAN_ACTIVE 1
#endif
// How much of each 160 ms the Bluetooth scan listens, in 0.625 ms: 256 is all of it. Measured
// at a desk beside the Wi-Fi sweep, all of it against half heard 178 advertisements a pass
// against 96, and the sweep then heard 47 networks a pass against 53.
#ifndef LOOKOUT_BLE_SCAN_WINDOW
#define LOOKOUT_BLE_SCAN_WINDOW 256
#endif
#ifndef LOOKOUT_BLE_SCAN_SECONDS
#define LOOKOUT_BLE_SCAN_SECONDS 3
#endif
// The scan is platform code: platform/esp32-c5/ble_scan.h. Here: settings, test mode, printing.
#ifdef LOOKOUT_FIXTURE_BLE_BENCH
#include "bench_fixture_ble.h"
static fixtureble::Run fixtureRun;
static unsigned fixtureHeard=0;
static void fixtureBoundary(const c5::BlePassReport& r) {
    auto print=[](const char* format,auto... args){Serial.printf(format,args...);};
    if(fixtureRun.active) {
        const unsigned faults=(r.quarantined?1u:0u)|(!r.published?2u:0u)|
                              ((r.over || r.reportsTurnedAway)?4u:0u);
        const auto table=deviceTrackerAt->store().acquire();
        fixtureRun.pass(r.pass,fixtureble::classify(r.quarantined?0:fixtureHeard,faults,
            r.published && !r.quarantined?table.operator->():nullptr,watchlist),print);
    }
    fixtureHeard=0;
    static char line[24];
    static size_t used=0;
    for(unsigned budget=0;budget<96 && Serial.available();++budget) {
        const int c=Serial.read();
        if(c=='\n') {
            if(used<sizeof line){line[used]=0;fixtureRun.command(line,r.pass,print);}
            used=0;
        } else if(c!='\r' && used<sizeof line) {
            if(c<' ' || c>'~')used=sizeof line;
            else line[used++]=char(c);
        }
    }
}
#endif
#ifdef LOOKOUT_BLE_HEAR_BENCH
#include "ble_hearing.h"
#ifndef LOOKOUT_BUILD
#define LOOKOUT_BUILD "DEV"
#endif
static lookout::BleHearing bleHearing;
#endif
// What radio nodes that listen for Bluetooth alone (src/node_roles.h) have heard since the last
// pass: put here by the node link in the Wi-Fi task, taken by the Bluetooth scan at the end of
// each of its passes, so it reaches the table, the list and the card as if this board had
// heard it. A device waiting twice keeps the stronger reading and all that is known of it.
namespace bluenode {
using Heard=skateboard::core::BleHeard;
constexpr size_t most=c5::BleScan::mostFromOthers;
static Heard* waiting=nullptr;static size_t count=0;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static std::atomic<uint32_t> in{0},repeats{0},noRoom{0},taken{0};
static void begin() {if(!waiting)waiting=static_cast<Heard*>(heap_caps_calloc(most,sizeof *waiting,MALLOC_CAP_SPIRAM));}
// Bluetooth Classic, which this board's own radio cannot hear, from a node that has it: the same way, into the same
// pass (src/classic_waiting.h). In external memory, made with the first of them.
using Classics=lookout::ClassicWaiting<c5::BleScan::mostClassic>;
static Classics* classics=nullptr;                                 // Made in the Wi-Fi task; under the guard.
static std::atomic<uint32_t> classicIn{0},classicNoRoom{0},classicTaken{0};
static void clear() {portENTER_CRITICAL(&guard);count=0;if(classics)classics->clear();portEXIT_CRITICAL(&guard);}
// In the Wi-Fi task.
static void takeClassic(const skateboard::core::ClassicHeard& d) {
    classicIn.fetch_add(1,std::memory_order_relaxed);
    if(!classics) {
        void* room=heap_caps_malloc(sizeof(Classics),MALLOC_CAP_SPIRAM);
        if(!room){classicNoRoom.fetch_add(1,std::memory_order_relaxed);return;}
        auto* made=new(room) Classics;
        portENTER_CRITICAL(&guard);classics=made;portEXIT_CRITICAL(&guard);
    }
    portENTER_CRITICAL(&guard);const bool full=classics->take(d)==Classics::Took::NoRoom;portEXIT_CRITICAL(&guard);
    if(full)classicNoRoom.fetch_add(1,std::memory_order_relaxed);
}
// In the Bluetooth scan's task, once a pass.
static size_t giveClassic(void*,skateboard::core::ClassicHeard* room,size_t space) {
    portENTER_CRITICAL(&guard);const size_t n=classics?classics->give(room,space):0;portEXIT_CRITICAL(&guard);
    classicTaken.fetch_add(n,std::memory_order_relaxed);
    return n;
}
// In the Wi-Fi task.
static void take(const Heard& d) {
    if(!waiting)return;
    in.fetch_add(1,std::memory_order_relaxed);
    bool repeat=false,full=false;
    portENTER_CRITICAL(&guard);
    size_t at=0;while(at<count && memcmp(waiting[at].address,d.address,6))++at;
    if(at<count) {
        repeat=true;waiting[at]=skateboard::core::bleJoined(d,waiting[at]);   // What either node knew of it.
    } else if(count<most)waiting[count++]=d;
    else full=true;
    portEXIT_CRITICAL(&guard);
    if(repeat)repeats.fetch_add(1,std::memory_order_relaxed);
    if(full)noRoom.fetch_add(1,std::memory_order_relaxed);
}
// In the Bluetooth scan's task, once a pass.
static size_t give(void*,Heard* room,size_t space) {
    if(!waiting)return 0;
    portENTER_CRITICAL(&guard);
    const size_t n=std::min(count,space);
    std::copy(waiting,waiting+n,room);
    std::copy(waiting+n,waiting+count,waiting);count-=n;
    portEXIT_CRITICAL(&guard);
    taken.fetch_add(n,std::memory_order_relaxed);
    return n;
}
}
namespace nodes {static void handDevices(const lookout::DeviceTracker::Sighting* heard,size_t kept);}
static void bleBeforePublish(void*,lookout::DeviceTracker::Sighting* heard,size_t kept,uint32_t passes) {
    nodes::handDevices(heard,kept);
#ifdef LOOKOUT_BLE_HEAR_BENCH
    bleHearing.startPass();
    for(size_t i=0;i<kept;++i)bleHearing.note(heard[i].address,heard[i].signal);
#endif
#ifdef LOOKOUT_FIXTURE_BLE_BENCH
    fixtureHeard=fixtureble::sightings(heard,kept);
#endif
    matchlog::recordDevices(heard,kept);
    bridgefeed::captureDevices(heard,kept);
#ifdef LOOKOUT_WATCH_TEST
    watchtest::ble(heard,kept,passes);
#else
    (void)heard;(void)kept;(void)passes;
#endif
}
#ifdef LOOKOUT_BLE_BENCH
#include "bench_ble.h"
#endif
static void bleAfterPass(void*,const c5::BlePassReport& r) {
#ifdef LOOKOUT_FIXTURE_BLE_BENCH
    fixtureBoundary(r);
#endif
    blePassFailed.store(!r.published || r.quarantined);
#ifdef LOOKOUT_BLE_BENCH
    blebench::after(r);
#endif
    if(r.published)matchlog::journalPass("ble",r.counts);
    if(r.published) {
        const auto& c=r.counts;
        if(!c.balanced() || c.dropped() || r.pass%10==1)             // Every tenth pass, and any pass with something to say.
            Serial.printf("RECON,ble,heard=%lu,kept=%lu,over=%lu,updated=%lu,added=%lu,refused=%lu,balanced=%d,before_callback=unknown\n",
                          static_cast<unsigned long>(c.heard),static_cast<unsigned long>(c.kept),static_cast<unsigned long>(c.over),static_cast<unsigned long>(c.updated),
                          static_cast<unsigned long>(c.added),static_cast<unsigned long>(c.refused),c.balanced());
    }
    if(r.quarantined || r.reportsTurnedAway || r.pass%10==1)
        Serial.printf("RECON,ble_gate,admitted=%lu,turned_away=%lu,quarantined=%d,quarantines=%lu\n",static_cast<unsigned long>(r.reportsAdmitted),
                      static_cast<unsigned long>(r.reportsTurnedAway),r.quarantined,static_cast<unsigned long>(c5::BleScan::quarantines()));
    if(r.quarantined)return;                                     // The pass was not used: there is nothing more to say about it.
#ifdef LOOKOUT_BLE_HEAR_BENCH
    {
        static char line[420];
        static bool wifiOn=true;
        bleHearing.line(line,sizeof line,"handheld",r.pass,r.kept,r.random,r.named,r.over,r.reportsAdmitted);
        Serial.printf("%s,published=%d,build=%s,internal_free=%u,wifi=%d\n",line,r.published,LOOKOUT_BUILD,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),wifiOn);
#ifdef LOOKOUT_BLE_HEAR_WIFI_OFF_AFTER
        // After so many passes Wi-Fi is stopped for the rest of this start, sweep, listener and
        // node link with it: what the board hears with its radio on Bluetooth alone.
        if(wifiOn && r.pass>=LOOKOUT_BLE_HEAR_WIFI_OFF_AFTER) {
            c5::WifiScan::pause(true);
            const esp_err_t stopped=esp_wifi_stop();
            wifiOn=false;
            Serial.printf("HEAR,wifi_stopped,result=%d\n",static_cast<int>(stopped));
        }
#endif
    }
#endif
    printTiming("ble_reports",r.reports);
    size_t listed=0;if(const auto lease=deviceTrackerAt->store().acquire())listed=lease->count;
    Serial.printf("BLE,pass=%lu,heard=%u,random=%u,named=%u,over=%lu,published=%d,listed=%u,found=%lu,replaced=%lu,lost=%lu,matched=%lu,alerted=%lu,warned=%lu,"
                  "internal_free=%u,internal_low=%u,stack_left=%lu,active=%d,all_reports=%d,interval=%u,window=%u,from_nodes=%u,with_nodes=%u\n",static_cast<unsigned long>(r.pass),static_cast<unsigned>(r.kept),static_cast<unsigned>(r.random),static_cast<unsigned>(r.named),
                  static_cast<unsigned long>(r.over),r.published,static_cast<unsigned>(listed),static_cast<unsigned long>(deviceTrackerAt->found()),
                  static_cast<unsigned long>(deviceTrackerAt->replaced()),static_cast<unsigned long>(deviceTrackerAt->dropped()),
                  static_cast<unsigned long>(deviceTrackerAt->matched()),static_cast<unsigned long>(deviceTrackerAt->alerted()),static_cast<unsigned long>(deviceTrackerAt->warned()),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                  static_cast<unsigned long>(r.stackLeft),r.active,r.everyReport,static_cast<unsigned>(r.interval),static_cast<unsigned>(r.window),
                  static_cast<unsigned>(r.fromOthers),static_cast<unsigned>(r.sharedWithOthers));
}
#ifndef LOOKOUT_PHONE_RESERVE_BYTES
#define LOOKOUT_PHONE_RESERVE_BYTES 1536
#endif
constexpr uint32_t phoneReserveBytes=LOOKOUT_PHONE_RESERVE_BYTES;   // Nought: the phone's lines never wait for memory.
static bool startBleScan() {
    c5::BleScanConfig config;
    config.active=asksAtStart(LOOKOUT_BLE_SCAN_ACTIVE);config.seconds=LOOKOUT_BLE_SCAN_SECONDS;config.window=LOOKOUT_BLE_SCAN_WINDOW;
    Serial.printf("BLE,start,active=%d,seconds=%d,tracker_bytes=%u,internal_free=%u\n",config.active,LOOKOUT_BLE_SCAN_SECONDS,static_cast<unsigned>(sizeof(lookout::DeviceTracker)),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    // The phone bridge shares the one Bluetooth host: its service is handed over before the host starts.
    if(bridgefeed::begin()) {
#ifdef LOOKOUT_PHONE_PACE_BENCH
        c5::BleBridge::configure("Lookout","Lookout_WS_C5_35",pacebench::provider);
#else
        c5::BleBridge::configure("Lookout","Lookout_WS_C5_35",bridgefeed::provider);
        // Bluetooth devices too, each once for a connection: a line in four while networks
        // are flowing, and any line they leave free.
        c5::BleBridge::bluetooth(bridgefeed::deviceProvider,4);
#endif
        // A network every 15 ms, two in a pass that comes late: about 65 a second where 50 ms
        // gave 19. Measured at the desk with one phone, 1,000 made-up networks a run: all
        // arrived at this pace, and what the host refused (13) was sent again.
        c5::BleBridge::pace(15,2);
        // The phone's lines leave the last of the radios' memory alone: a notification takes about
        // 340 bytes of it until the controller has sent it, and a refused Assign or a refused
        // advertisement is lost where a line to the phone only waits.
        c5::BleBridge::reserve(phoneReserveBytes);

    }
#ifdef LOOKOUT_BLE_HEAR_BENCH
    bleHearing.begin(static_cast<uint64_t*>(heap_caps_calloc(lookout::BleHearing::room,sizeof(uint64_t),MALLOC_CAP_SPIRAM)));
#endif
    c5::BleScan::observeReports([](const ble_gap_disc_desc& d){c5::ChameleonClient::observe(d);radarlive::bleReport(d);});
    c5::BleScan::beforeHost([]{c5::BleBridge::hostHook();c5::ChameleonClient::start();});
    c5::BleScan::begin(*deviceTrackerAt,config,bleBeforePublish,bleAfterPass);
    bluenode::begin();c5::BleScan::more(bluenode::give);c5::BleScan::moreClassic(bluenode::giveClassic);
    return c5::BleScan::start();
}
// Every watchlist match, written to the card as it is made: one line of text
// each, through the storage owner, so a card that pauses or refuses a write
// costs the scan nothing. Files are /skateboard_matches_NNN.csv, a new one each
// start and after each refusal; none is made until there is something to log.
// With no card the lines wait in the ring, then the oldest scans' are dropped.
#include "storage_owner.h"
#include "window_journal.h"
#include <esp_random.h>
#include <driver/temperature_sensor.h>
#include <SD.h>
#include <SPI.h>
#include <board/ws_c5_35/ws_c5_35_board.h>
#include <new>
// The GPS: the board's driver reads the module over the shared bus about twice a second and
// hands over its bytes; Skateboard's tracker reads them. The loop task feeds it; the scan
// tasks, which stamp what they log, read a copy. Nothing of where the board is goes to the
// serial port: the card gets it.
#include <board/ws_c5_35/ws_c5_35_gps.h>
#include <board/ws_c5_35/ws_c5_35_battery.h>
#include "skateboard/core/gps/position.h"
#include "board_clock.h"
#include "skateboard/core/wigle.h"
#include "skateboard/core/record_gate.h"
#include <atomic>
#include <Preferences.h>
#include <Wire.h>
#include <chip/esp32c5_i2c_bus.h>
#include <nvs.h>
#include "battery_charge_run.h"                             // The charging rate: told by the task that has the bus, below.
namespace place {
static skateboard::gps::PositionTracker tracker;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static skateboard::gps::Position shared;
static void sink(char c,uint32_t now) {tracker.push(c,now);}
// Counts how many lines and passes were given a position, which is all the serial port is told.
static std::atomic<uint32_t> stamped{0};
// The GPS shares its bus with the touch panel and holds it for a whole read, during which the
// panel's own reads are skipped; a touch that loses reads is cut short. So while the screen is
// being touched, and for a moment after, the GPS waits: the UI loop sets `quietUntil`. Its
// module keeps what it has.
static std::atomic<uint32_t> quietUntil{0};
// A read cycle moves about 540 bytes with short pauses between its steps, about 110 ms with a
// receiver attached. It runs in its own task so the UI loop does not wait for it: the loop
// reads the last position from `shared`. The tracker belongs to this task alone.
static TaskHandle_t taskHandle=nullptr;
// This task is the one that waits for the bus. The battery gauge, the backlight (its dimmer
// is on the bus) and the GPS all wait their turn for it, up to a tenth of a second each time
// behind a GPS read, and the backlight and the gauge give up if they do not get it: done from
// the UI loop, that was the loop waiting, and a backlight change lost. So the UI loop only
// says what it wants (`backlightWanted`) and reads what was last read; this task
// does the bus work between GPS reads. The touch panel stays with the UI loop: it never waits.
static std::atomic<int> backlightWanted{-1};
static std::atomic<uint32_t> batteryReads{0},backlightSets{0},longestReadMs{0},clockSets{0};
static void backlight(uint8_t level) {
    if(taskHandle)backlightWanted.store(level,std::memory_order_relaxed);
    else board.brightness(level);                    // Before the task, and if it could not start.
}
static void step();
static void task(void*) {for(;;){step();vTaskDelay(pdMS_TO_TICKS(20));}}
static void begin() {
    WsC5_35::Gps::begin();
    // It uses about 2.3 KB. In external memory, which the radios cannot use, so that the 4.6 KB are left to them.
    // For that nothing in step() may write the flash or read it by the flash calls (settings, the update slots):
    // while those run, external memory cannot be reached. It does bus work, sets the clock and prints.
    if(xTaskCreateWithCaps(task,"gps",4608,nullptr,1,&taskHandle,MALLOC_CAP_SPIRAM)!=pdPASS &&
       xTaskCreate(task,"gps",4608,nullptr,1,&taskHandle)!=pdPASS){taskHandle=nullptr;Serial.println("GPS,task=0");}
}
// The last position the GPS task published. Safe from any task.
static skateboard::gps::Position now() {
    portENTER_CRITICAL(&guard);const skateboard::gps::Position p=shared;portEXIT_CRITICAL(&guard);
    return p;
}
static void step() {
    const uint32_t now=millis();
    {   // The bus work the UI loop asked for, before the GPS takes the bus for a read.
        static int backlightSet=-1;static uint32_t batteryAt=0;
        const int wanted=backlightWanted.load(std::memory_order_relaxed);
        if(wanted>=0 && wanted!=backlightSet){board.brightness(static_cast<uint8_t>(wanted));backlightSet=wanted;backlightSets.fetch_add(1,std::memory_order_relaxed);}
        if(WsC5_35::Battery::present() && (!batteryAt || now-batteryAt>=5000)) {
            batteryAt=now?now:1;WsC5_35::Battery::refresh();batteryReads.fetch_add(1,std::memory_order_relaxed);
        }
        cellcharge::onBus(now);
    }
    const uint32_t cyclesBefore=WsC5_35::Gps::cycles();
    WsC5_35::Gps::tick(sink,now,quietUntil.load(std::memory_order_relaxed));
    if(WsC5_35::Gps::cycles()!=cyclesBefore) {       // How long that read held the bus, for the GPS line.
        const uint32_t held=millis()-now;
        if(held>longestReadMs.load(std::memory_order_relaxed))longestReadMs.store(held,std::memory_order_relaxed);
    }
    const skateboard::gps::Position p=tracker.now(now);
    // FAT takes its modification date from the wall clock, and a capture its frames' times.
    // Board timezone is UTC. Set whenever the two disagree, not once (src/board_clock.h says
    // why); looked at once for each second the GPS gives.
    static int lastSecond=-1;
    const int second=p.hour*3600+p.minute*60+p.second;
    if(p.fix && p.dated && second!=lastSecond){
        lastSecond=second;
        std::tm date{};date.tm_year=p.year-1900;date.tm_mon=p.month-1;date.tm_mday=p.day;
        date.tm_hour=p.hour;date.tm_min=p.minute;date.tm_sec=p.second;
        timeval utc{std::mktime(&date),0};
        if(utc.tv_sec>0 && lookout::board_clock::wantsSetting(time(nullptr),utc.tv_sec) && settimeofday(&utc,nullptr)==0)
            clockSets.fetch_add(1,std::memory_order_relaxed);
    }
    portENTER_CRITICAL(&guard);shared=p;portEXIT_CRITICAL(&guard);
    static uint32_t last=0;
    if(now-last>=60000 || !last) {
        last=now?now:1;
        Serial.printf("GPS,task_stack_left=%u,heard=%d,fix=%d,used=%u,in_view=%u,bytes=%lu,parsed=%lu,unread_kinds=%lu,malformed=%lu,with_position=%lu,cycles=%lu,bus_fails=%lu,longest_read_ms=%lu,battery_reads=%lu,backlight_sets=%lu,clock_sets=%lu,clock=%lld\n",
                      taskHandle?static_cast<unsigned>(uxTaskGetStackHighWaterMark(taskHandle)):0u,p.heard,p.fix,
                      p.satellites,p.inView,static_cast<unsigned long>(WsC5_35::Gps::bytesRead()),static_cast<unsigned long>(tracker.parsed()),
                      static_cast<unsigned long>(tracker.unsupported()),static_cast<unsigned long>(tracker.malformed()),static_cast<unsigned long>(tracker.fixes()),
                      static_cast<unsigned long>(WsC5_35::Gps::cycles()),static_cast<unsigned long>(WsC5_35::Gps::fails()),
                      static_cast<unsigned long>(longestReadMs.exchange(0,std::memory_order_relaxed)),static_cast<unsigned long>(batteryReads.load()),static_cast<unsigned long>(backlightSets.load()),static_cast<unsigned long>(clockSets.load()),static_cast<long long>(time(nullptr)));
    }
}
// A place and a time for a row of the wardriving file. False without a fix or without the date.
static bool stamp(skateboard::core::wigle::Stamp& out) {
    portENTER_CRITICAL(&guard);const skateboard::gps::Position p=shared;portEXIT_CRITICAL(&guard);
    if(!p.fix || !p.dated)return false;
    out.year=p.year;out.month=p.month;out.day=p.day;out.hour=p.hour;out.minute=p.minute;out.second=p.second;
    out.latitude=p.latitude;out.longitude=p.longitude;out.altitudeM=p.altitudeM;out.accuracyM=skateboard::core::wigle::accuracyFromHdop(p.hdop);
    stamped.fetch_add(1,std::memory_order_relaxed);
    return true;
}
// "lat,lon" to six places with a fix, or just the comma without one. For a line on the card.
static void columns(char* out,size_t room) {
    portENTER_CRITICAL(&guard);const skateboard::gps::Position p=shared;portEXIT_CRITICAL(&guard);
    if(p.fix){std::snprintf(out,room,"%.6f,%.6f",p.latitude,p.longitude);stamped.fetch_add(1,std::memory_order_relaxed);}else std::snprintf(out,room,",");
}
}
// An air episode captures the GPS task's last fix when it begins. The match-log writer may not run until
// another Wi-Fi pass, so reading a position there would put a moving board's earlier event in the wrong place.
static lookout::airalert::Location airLocation() {
    const auto p=place::now();
    if(!p.fix || !std::isfinite(p.latitude) || !std::isfinite(p.longitude) ||
       p.latitude < -90 || p.latitude > 90 || p.longitude < -180 || p.longitude > 180)return {};
    return {static_cast<int32_t>(std::lround(p.latitude*1000000.0)),static_cast<int32_t>(std::lround(p.longitude*1000000.0)),true};
}
namespace matchlog {
#ifndef LOOKOUT_CARD_HZ
#define LOOKOUT_CARD_HZ 16000000
#endif
constexpr char cardMount[]="/sd";
constexpr uint32_t cardHz=LOOKOUT_CARD_HZ;       // See docs/SHARED_BUS.md.
constexpr size_t ringBytes=64*1024;              // Room for a full pass of rows and more, while the card is busy.
constexpr int maxFiles=1000;
namespace folders=lookout::folders;
static std::atomic<uint32_t> recGeneration{0};
static bool ensureDir(const char* path) {
    auto result=f_mkdir(path);
    return result==FR_OK || result==FR_EXIST;
}
static bool logDir(unsigned slot,char* out,size_t size) {
    return folders::join(out,size,folders::logs,folders::logFolders[slot]) &&
           ensureDir(folders::home) && ensureDir(folders::logs) && ensureDir(out);
}
// The first number a log has free in its folder, from one pass over the folder's names
// (src/free_number.h says why). The card's task lets go between sixteens of names, for the UI
// loop, which waits for the same bus. -1: the folder could not be read, and the caller asks
// about each name as before. One line of counts for each file made says what it cost.
static int firstFreeNumber(const char* folder,const char* stem,const char* extension,int from,unsigned slot) {
    const uint32_t began=millis();
    FF_DIR dir{};
    if(f_opendir(&dir,folder)!=FR_OK)return -1;
    lookout::FreeNumbers<maxFiles> numbers(stem,extension);
    FILINFO info{};FRESULT result;
    while((result=f_readdir(&dir,&info))==FR_OK && info.fname[0]) {
        numbers.saw(info.fname);
        if(numbers.seen()%16==0)vTaskDelay(1);
    }
    const bool closed=f_closedir(&dir)==FR_OK;
    const int free=result==FR_OK && closed?numbers.first(from):-1;
    Serial.printf("OPEN,slot=%u,number=%d,names=%u,of_this_log=%u,took_ms=%lu\n",slot,free,numbers.seen(),numbers.taken(),
                  static_cast<unsigned long>(millis()-began));
    return free;
}
// Only the card task reserves folders. The two independent writers use the same reservation.
static int reserveDrive() {
    static int reserved=-1;
    static uint32_t generation=0;
    if(reserved>=0 && generation==recGeneration.load())return reserved;
    if(!ensureDir(folders::home) || !ensureDir(folders::drives))return -1;
    for(int n=reserved<0?0:reserved-folders::firstFolderId+1;n<maxFiles;++n){
        char path[64];FILINFO info{};
        folders::recordingPath(path,sizeof path,n,false);
        auto result=f_stat(path,&info);if(result==FR_OK)continue;if(result!=FR_NO_FILE)return -1;
        folders::recordingPath(path,sizeof path,n,true);
        result=f_stat(path,&info);if(result==FR_OK)continue;if(result!=FR_NO_FILE)return -1;
        folders::driveDir(path,sizeof path,n);
        result=f_mkdir(path);
        if(result==FR_EXIST)continue;
        if(result!=FR_OK)return -1;
        generation=recGeneration.load();reserved=n+folders::firstFolderId;return reserved;
    }
    return -1;
}
// The buffer of each file opened through the library (the match log, the journal, the capture).
// Above 4,096 bytes it is placed in external memory; at 512 it was internal, and two of them
// were the kilobyte whose lack had the radios refused memory.
#ifndef LOOKOUT_FILE_BUFFER_BYTES
#define LOOKOUT_FILE_BUFFER_BYTES 4608
#endif
constexpr size_t fileBufferBytes=LOOKOUT_FILE_BUFFER_BYTES;
constexpr uint8_t maxOpen=11;                    // Nine writers plus a directory and its current entry.
// One card for the match log, journal, recording, coverage counters and track. The mount
// belongs to all, so when one has to let the card go, the others' files are gone with it and are marked so.
static std::atomic<bool> cardMounted{false};
static std::atomic<uint32_t> cardGeneration{0};
static lookout::MountBackoff mountRetry;         // Shared by the writers: see src/mount_backoff.h.
static lookout::CardLoss cardLoss;               // The first failed write marks the card lost for every writer: see src/card_loss.h.
static skateboard::core::StorageHealth cardHealth;
// The short question of src/mount_backoff.h, asked at 400 kHz as src/card_question.h has it.
// Only asked while no card is mounted. Counted for the LOG and CARD lines: of those asked,
// how many nothing answered, and how many answered the reset and not the pattern.
static uint32_t shortAsked=0,shortSilent=0,shortHalf=0;
static bool cardAnswers() {
    struct Bus {
        void select(bool on){digitalWrite(WsC5_35::SD_CS,on?LOW:HIGH);}
        uint8_t transfer(uint8_t byte){return SPI.transfer(byte);}
        void pause(uint32_t ms){delay(ms);}
    } bus;
    pinMode(WsC5_35::SD_CS,OUTPUT);
    SPI.beginTransaction(SPISettings(400000,MSBFIRST,SPI_MODE0));
    const lookout::CardAnswer answer=lookout::CardQuestion::ask(bus);
    SPI.endTransaction();
    ++shortAsked;
    if(answer==lookout::CardAnswer::Silent)++shortSilent;
    if(answer==lookout::CardAnswer::ResetOnly)++shortHalf;
    return answer==lookout::CardAnswer::Talking;
}
namespace vendorLookup {static void cardGone();}
namespace drivefacts {static void cardGone();}
struct Sink : lookout::LogSink {
    const char* stem;const char* extension;const char* header;   // /<stem>_NNN.<extension>, and a first line or none.
    size_t headerBytes=0;                                         // Not nought: the header is that many bytes, not a line of text.
    unsigned healthSlot;File file;int number=-1;bool dead=true;uint32_t files=0;
    std::atomic<bool> started{false};      // Set in the card's task; the display reads it to say whether the card has been tried.
    static Sink* all[9];
    Sink(const char* s,const char* e,const char* h,int slot) : stem(s),extension(e),header(h),healthSlot(static_cast<unsigned>(slot)) {all[slot]=this;}
    static bool mount() {
        if(!cardMounted) {
            if(!mountRetry.due(millis()))return false;   // Another writer has just tried: the display and GPS get the bus meanwhile.
            if(mountRetry.askFirst() && !cardAnswers()){mountRetry.failed(millis());cardHealth.mountFailed();return false;}   // An empty slot: not worth the second a whole attempt holds the bus.
            if(!SD.begin(WsC5_35::SD_CS,SPI,cardHz,cardMount,maxOpen)){mountRetry.failed(millis());cardHealth.mountFailed();SD.end();return false;}   // Five writers plus a directory and its current entry.
            mountRetry.mounted();cardMounted=true;cardHealth.mounted();
        }
        return true;
    }
    bool open() {
        if(!mount())return false;
        char name[96],dir[64];
        if(!logDir(healthSlot,dir,sizeof dir))return false;
        int from=firstFreeNumber(dir,stem,extension,number+1,healthSlot);
        if(from<0)from=number+1;
        for(int n=from;n<maxFiles;++n) {
            std::snprintf(name,sizeof name,"%s/%s_%03d.%s",dir,stem,n,extension);
            if(SD.exists(name))continue;
#ifdef LOOKOUT_LOW_MARK_BENCH
            const uint32_t dmaBefore=lowdma::now();
#endif
            file=SD.open(name,FILE_WRITE);
            if(!file){cardHealth.failed(healthSlot);return false;}
            // The library gives every open file a 4 KB buffer in internal memory: this one
            // replaces it, in external memory. The owner already gathers what it writes into
            // chunks and syncs them, so what waits here waits no longer than the next sync.
            const bool bufferSet=file.setBufferSize(fileBufferBytes);
#ifdef LOOKOUT_LOW_MARK_BENCH
            lowdma::opened(healthSlot,static_cast<unsigned>(fileBufferBytes),bufferSet,dmaBefore);
#else
            (void)bufferSet;
#endif
            number=n;++files;
            if(header && (headerBytes?file.write(reinterpret_cast<const uint8_t*>(header),headerBytes)!=headerBytes:file.print(header)!=strlen(header))){cardHealth.failed(healthSlot);return false;}
            return true; // A reopened file alone does not prove a failed writer recovered.
        }
        cardHealth.failed(healthSlot);return false;
    }
    virtual void closeHandle(){if(file)file.close();}
    virtual bool protectsFile() const {return file && !dead;}
    virtual void cardLetGo(unsigned){}           // Before a shared unmount closes this writer's file; told which writer asked.
    // A writer found the card gone, or a write failed: give the mount up once, for all of them,
    // before any other sends the card a command. A write can fail with the card still there
    // (a short write with error 5), so the slot is then asked
    // the short question at once: a card that answers is mounted again straight away, by the
    // writer that called this from its restart; only a silent slot starts the spaced-out retries.
    static void settleLoss() {
        if(!cardLoss.lost())return;
        const uint32_t began=millis();bool answers=false;
        if(cardMounted){unmount(cardLoss.by());answers=cardAnswers();if(!answers)mountRetry.failed(millis());}
        Serial.printf("CARD,lost_by=%u,stage=%u,errno=%d,given_up_ms=%lu,still_there=%d\n",cardLoss.by(),cardLoss.stage(),cardLoss.error(),static_cast<unsigned long>(millis()-began),answers);
        cardLoss.givenUp();
    }
    static void unmount(unsigned by) {
        // Closing a file on a card that has gone takes a failed command or two, each holding the
        // bus the display shares. This task would take the bus back the moment it let it go, and
        // the UI loop, waiting for it, would not run until every file was closed. A tick's pause
        // after each lets the UI loop in between.
        for(Sink* each:all)if(each){each->cardLetGo(by);each->closeHandle();each->dead=true;vTaskDelay(pdMS_TO_TICKS(2));}
        ::uploads::cardGone();vendorLookup::cardGone();drivefacts::cardGone();::cardput::cardGone();
        SD.end();cardMounted=false;++cardGeneration;cardHealth.unmounted();
    }
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(cardLoss.lost())return false;                  // Another writer found the card gone: nothing is sent to it.
        if(!started){started=true;dead=!open();}          // The first line to log is what mounts the card and makes the file.
        if(dead)return false;
        if(!file){cardHealth.failed(healthSlot);return false;}
        errno=0;
        if(file.write(bytes,count)==count){cardHealth.recovered(healthSlot);return true;}
        // This writer goes through the card library's file, which says only that the write came up
        // short: recorded as that stage, with whatever error number the system left.
        cardHealth.failed(healthSlot);dead=true;cardLoss.failed(healthSlot,lookout::RecordingFault::ShortWrite,errno);return false;
    }
    // A flush the card did not take is a refusal like a short write: the owner keeps the bytes
    // and writes them again in the next file (src/flush_check.h). And once any writer has found
    // the card gone, nothing more is sent to it and nothing more is called safe.
    bool sync() override {
        if(cardLoss.lost() || dead)return false;
        if(!file){cardHealth.failed(healthSlot);return false;}
        if(lookout::flushReached(file))return true;
        const int why=errno;
        cardHealth.failed(healthSlot);dead=true;cardLoss.failed(healthSlot,lookout::RecordingFault::Sync,why);return false;
    }
    bool restart() override {
        settleLoss();
        if(file)file.close();
        if(open()){dead=false;return true;}
        unmount(healthSlot);return false;        // No card, or it will not mount: asked again in a second.
    }
};
Sink* Sink::all[9]{};
static Sink sink("skateboard_matches","csv","ms,radio,list,tier,address,name,channel_or_maker,dbm,lat,lon\n",0);
static lookout::StorageOwner* owner=nullptr;static SemaphoreHandle_t lock=nullptr;
static volatile uint32_t lines=0;
static std::atomic<uint32_t> matchSyncedThrough{0};
// The journal: one record per scan pass, in windows (src/window_journal.h), in a file of its
// own through an owner of its own. It carries counts only. Both scan tasks report passes, and
// the window's sequence and the ring each take one writer: they take turns.
#ifndef LOOKOUT_JOURNAL_WINDOW_MS
#define LOOKOUT_JOURNAL_WINDOW_MS 300000         // Five minutes; a bench shortens it to see windows close.
#endif
static Sink journalSink("lookout_journal","txt",nullptr,1);
static lookout::StorageOwner* coverageOwner=nullptr;
static lookout::StorageOwner* nodesOwner=nullptr;     // The per-node log: src/node_record.h.
static lookout::StorageOwner* clientsOwner=nullptr;   // Clients and probes: src/client_record.h.
static lookout::StorageOwner* channelsOwner=nullptr;  // What each node did on each channel: src/node_channel_record.h.
static lookout::ClientMarks* clientMarks=nullptr;static lookout::ClientMarks* probeMarks=nullptr;
static volatile uint32_t clientLines=0,probeLines=0;
static lookout::StorageOwner* journalOwner=nullptr;static SemaphoreHandle_t journalLock=nullptr;
static bool journalAppend(void*,const char* text,std::size_t length) {return journalOwner->append(text,length);}
static lookout::WindowJournal* journal=nullptr;
static void journalPass(const char* source,const skateboard::core::PassCounts& counts) {
    if(!journal)return;
    xSemaphoreTake(journalLock,portMAX_DELAY);
    journal->pass(source,counts,millis());
    xSemaphoreGive(journalLock);
}
// The recording is a wardriving file: while REC is on, a row for every network and Bluetooth
// device each pass hears, in the WigleWifi-1.6 layout, in a file of its own for each recording,
// closed when it stops. A row needs a place and a time, so a pass heard with no fix, or before
// the receiver has given the date, writes nothing and is counted.
static char recHeader[skateboard::core::wigle::headerRoom];
struct RecoverableCsvSink final : Sink {
    lookout::RecordingFile output;
    char path[112]{};
    std::atomic<int> closedNumber{-1};
    std::atomic<uint32_t> closedCard{0},closedBytes{0};
    std::atomic<bool> faulted{false},synced{false};
    uint32_t syncedCard=0;
    RecoverableCsvSink(const char* stem,const char* header,int slot,const char* extension="csv") : Sink(stem,extension,header,slot) {}
    bool protectsFile() const override {return path[0]!=0;}
    void closeHandle() override {output.close();}
    void finishFile() {
        closedBytes=path[0]?static_cast<uint32_t>(output.syncedBytes()):0;
        closeHandle();closedNumber=path[0]?number:-1;closedCard=syncedCard;path[0]=0;
        started=false;dead=true;interrupted=false;faulted=false;synced=false;
    }
    // What first went wrong each time this writer is interrupted, and when: numbers only, for
    // the coverage file. Later failed retries of the same interruption do not replace it.
    struct FaultNote {lookout::RecordingFault fault;uint32_t atMs=0;};
    void (*onNewFile)(const RecoverableCsvSink&)=nullptr;   // Told once, in the card task, when a new numbered file is made.
    FaultNote noted;bool interrupted=false;portMUX_TYPE faultGuard=portMUX_INITIALIZER_UNLOCKED;
    void note(const lookout::RecordingFault& fault) {
        faulted=true;
        if(interrupted)return;
        interrupted=true;
        portENTER_CRITICAL(&faultGuard);noted={fault,millis()};portEXIT_CRITICAL(&faultGuard);
    }
    FaultNote firstFault() {portENTER_CRITICAL(&faultGuard);const FaultNote copy=noted;portEXIT_CRITICAL(&faultGuard);return copy;}
    // Another writer gave up the card: this one's file goes with it. The error field says which writer asked.
    // When that writer had found the card gone, the offset field holds what it met (CardLoss::cause).
    void cardLetGo(unsigned by) override {if(!dead)note({lookout::RecordingFault::SharedUnmount,static_cast<int>(by),cardLoss.lost()?cardLoss.cause():0});}
    bool restart() override {
        settleLoss();
        started=true;dead=true;
        if(!mount()){note({lookout::RecordingFault::Mount,0,0});return false;}
        if(path[0]) {
            if(!output.resume(path)){note(output.fault());cardHealth.failed(healthSlot);return false;}
        } else {
            const bool drive=healthSlot==2 || healthSlot==4;
            char dir[64]{};
            const int first=drive?reserveDrive():number+1;
            if(first<0 || (!drive && !logDir(healthSlot,dir,sizeof dir))){
                note({lookout::RecordingFault::Mount,0,0});cardHealth.failed(healthSlot);return false;
            }
            int from=first;
            if(!drive)if(const int free=firstFreeNumber(dir,stem,extension,first,healthSlot);free>=0)from=free;
            for(int n=from;n<(drive?first+1:maxFiles);++n){
                char candidate[sizeof path];
                if(drive){char relative[64];folders::recordingPath(relative,sizeof relative,n,healthSlot==4);std::snprintf(candidate,sizeof candidate,"/sd%s",relative);}
                else std::snprintf(candidate,sizeof candidate,"/sd%s/%s_%03d.%s",dir,stem,n,extension);
                if(output.create(candidate)){std::strcpy(path,candidate);number=n;++files;break;}
                if(errno!=EEXIST)break;
            }
            if(!path[0]){note(output.fault());cardHealth.failed(healthSlot);return false;}
            if(onNewFile)onNewFile(*this);
        }
        if(output.needsHeader() && (!output.write(reinterpret_cast<const uint8_t*>(header),strlen(header)) || !output.sync())){
            note(output.fault());cardHealth.failed(healthSlot);return false;
        }
        dead=false;
        return true;
    }
    bool write(const uint8_t* bytes,size_t count) override {
        if(cardLoss.lost())return false;
        if(!started && !restart())return false;
        if(!dead && output.write(bytes,count))return true;
        if(!dead){note(output.fault());cardLoss.failed(healthSlot,output.fault().stage,output.fault().error);}
        dead=true;cardHealth.failed(healthSlot);return false;
    }
    bool sync() override {
        if(cardLoss.lost())return false;
        if(!dead && output.sync()) {
            interrupted=false;faulted=false;syncedCard=cardGeneration.load();synced=true;
            cardHealth.recovered(healthSlot);return true;
        }
        if(!dead){note(output.fault());cardLoss.failed(healthSlot,output.fault().stage,output.fault().error);}
        dead=true;cardHealth.failed(healthSlot);return false;
    }
};
static RecoverableCsvSink recSink("lookout_wardrive",recHeader,2);
static RecoverableCsvSink coverageSink("lookout_coverage",lookout::CoverageRecord::header,3);
static RecoverableCsvSink nodesSink("lookout_nodes",lookout::NodeRecord::header,5);
static RecoverableCsvSink clientsSink("lookout_clients",lookout::ClientRecord::header,6);
static RecoverableCsvSink channelsSink("lookout_channels",lookout::NodeChannels::header,7);
// A capture of raw frames for Wireshark (src/pcap_record.h), started and stopped on the CAPTURE
// page: every management and data frame this board's listener is handed, on whichever channel
// it is on, each cut at 256 bytes. A file a capture; local to the card, never uploaded.
namespace capture {
static uint8_t fileHeader[lookout::pcap::fileHeaderBytes];
static Sink sink("lookout_capture","pcap",reinterpret_cast<const char*>(fileHeader),8);
// Between the owner and the file: a file begun after the card was lost starts on a whole frame
// (src/pcap_join.h). In external memory; it keeps the start of a frame twice over.
static lookout::pcap::JoinedSink* joined=nullptr;
static lookout::StorageOwner* owner=nullptr;
static lookout::FrameRing* ring=nullptr;
static std::atomic<bool> on{false},wanted{false},closing{false};
static std::atomic<uint32_t> frames{0},lost{0},bytes{0};static std::atomic<uint8_t> channel{0};
static volatile int64_t beganUs=0;static volatile uint32_t beganMs=0,stoppedSeconds=0;static std::atomic<int> file{-1};
static std::atomic<int64_t> offsetUs{0};static std::atomic<uint32_t> ours{0};static uint8_t own[6]{};static bool dated=false;
static uint32_t stampedSets=0;static std::atomic<uint32_t> clockReads{0};
// The 1970 time is taken from the board's clock, which the GPS sets; until then, the time since the start.
// The count of settings is read first: a setting that lands in between is seen at the next service.
static void stampFrom(int64_t timerUs) {
    stampedSets=place::clockSets.load(std::memory_order_relaxed);clockReads.fetch_add(1,std::memory_order_relaxed);
    timeval now{};gettimeofday(&now,nullptr);
    const int64_t wall=int64_t(now.tv_sec)*1000000+now.tv_usec;
    offsetUs.store(lookout::pcap::timeOffset(wall,timerUs,beganUs));dated=wall>=lookout::pcap::datedAfterUs;
}
// From the listener, on the radio driver's task: whole records into the ring, or counted as lost.
static void tap(const wifi_promiscuous_pkt_t* packet,wifi_promiscuous_pkt_type_t) {
    if(!on.load(std::memory_order_relaxed) || !ring)return;
    const size_t length=packet->rx_ctrl.sig_len,need=lookout::pcap::recordBytes(length);
    if(lookout::pcap::ourLink(packet->payload,length,own)){ours.fetch_add(1,std::memory_order_relaxed);return;}
    uint8_t* at=ring->reserve(need);
    if(!at){lost.fetch_add(1,std::memory_order_relaxed);return;}
    const uint8_t ch=static_cast<uint8_t>(packet->rx_ctrl.channel);
    lookout::pcap::record(at,need,static_cast<uint64_t>(esp_timer_get_time()+offsetUs.load(std::memory_order_relaxed)),packet->payload,length,ch,static_cast<int8_t>(packet->rx_ctrl.rssi));
    ring->commit(need);
    frames.fetch_add(1,std::memory_order_relaxed);channel.store(ch,std::memory_order_relaxed);
}
static void turn(void*,bool start) {wanted.store(start);}
static lookout::ReconApp::CaptureStatus status(void*) {
    lookout::ReconApp::CaptureStatus c;
    c.running=on.load();c.frames=frames.load();c.lost=lost.load();c.bytes=bytes.load();c.channel=channel.load();c.file=file.load();c.card=cardMounted;
    c.seconds=c.running?(millis()-beganMs)/1000:stoppedSeconds;
    return c;
}
// In the card task: start and stop as asked, and move what the listener gathered to the card.
static void service() {
    if(!owner || !ring)return;
    if(wanted.load() && !on.load() && !closing.load() && cardMounted) {
        ring->clear();frames=0;lost=0;bytes=0;channel=0;ours=0;clockReads=0;
        if(joined)joined->clear();
        esp_wifi_get_mac(WIFI_IF_STA,own);
        beganUs=esp_timer_get_time();beganMs=millis();stampFrom(beganUs);
        on.store(true);Serial.println("CAPTURE,started=1");
    }
    if(!wanted.load() && on.load()){on.store(false);closing.store(true);stoppedSeconds=(millis()-beganMs)/1000;}
    // The GPS set the clock after the start, or set it again: real time from here on.
    if(on.load() && lookout::pcap::wantsStamp(dated,place::clockSets.load(std::memory_order_relaxed),stampedSets))stampFrom(esp_timer_get_time());
    for(int pieces=0;pieces<64;++pieces) {                        // At most 256 KB a service: the screen shares the bus.
        size_t ready=0;const uint8_t* at=ring->peek(ready);
        if(!at || !ready)break;
        const size_t piece=ready<4096?ready:4096;
        if(!owner->append(at,piece))break;                       // The card's queue is full: the rest waits in the ring.
        ring->release(piece);bytes.fetch_add(static_cast<uint32_t>(piece),std::memory_order_relaxed);
        if(sink.number>=0)file.store(sink.number);
    }
    owner->service(millis());
    if(closing.load() && !ring->used()) {
        static uint32_t lastTry=0;
        if(millis()-lastTry>=500) {
            lastTry=millis();
            if(owner->finish(lastTry)){sink.closeHandle();sink.started=false;sink.dead=true;closing.store(false);
                Serial.printf("CAPTURE,stopped=1,frames=%lu,lost=%lu,node_link_left_out=%lu,bytes=%lu,file=%d,files_joined=%lu\n",static_cast<unsigned long>(frames.load()),static_cast<unsigned long>(lost.load()),static_cast<unsigned long>(ours.load()),
                              static_cast<unsigned long>(bytes.load()),file.load(),static_cast<unsigned long>(joined?joined->joins():0));}
        }
    }
    static uint32_t told=0;
    if(on.load() && millis()-told>=30000){told=millis();                                      // Counts only.
        Serial.printf("CAPTURE,frames=%lu,lost=%lu,node_link_left_out=%lu,bytes=%lu,ring_used=%u,owner_dropped=%lu,errors=%lu,clock_reads=%lu\n",static_cast<unsigned long>(frames.load()),static_cast<unsigned long>(lost.load()),static_cast<unsigned long>(ours.load()),
                      static_cast<unsigned long>(bytes.load()),static_cast<unsigned>(ring->used()),static_cast<unsigned long>(owner->droppedRecords()),static_cast<unsigned long>(owner->errors()),static_cast<unsigned long>(clockReads.load()));}
}
}
// FIND on Wi-Fi: every frame the handheld's own radio hears from the one address being found,
// with its signal, handed from the radio's task to the UI loop through a small ring. The radio
// sits on the target's channel while FIND is open (see the nodes' channel choice).
namespace finder {
struct Heard {int8_t dbm;uint32_t at;bool steady;};       // `steady`: a beacon or an answer to a probe, sent at one strength.
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static Heard ring[64];static uint32_t head=0,tail=0,dropped=0,frames=0;
static uint8_t target[6]{};static std::atomic<bool> on{false};      // Looked at in the radio's task before the guard is taken.
static std::atomic<uint8_t> channel{0};
static void tap(const wifi_promiscuous_pkt_t* packet,wifi_promiscuous_pkt_type_t type) {
    if(!on || (type!=WIFI_PKT_MGMT && type!=WIFI_PKT_DATA) || packet->rx_ctrl.sig_len<24)return;
    const uint8_t* sender=packet->payload+10;            // Address 2: who sent it.
    portENTER_CRITICAL(&guard);
    if(on && !std::memcmp(sender,target,6)) {
        if(head-tail<64){ring[head%64]={static_cast<int8_t>(packet->rx_ctrl.rssi),millis(),type==WIFI_PKT_MGMT && (packet->payload[0]==0x80 || packet->payload[0]==0x50)};++head;++frames;}
        else ++dropped;
    }
    portEXIT_CRITICAL(&guard);
}
static void follow(const uint8_t address[6],uint8_t onChannel) {
    portENTER_CRITICAL(&guard);
    if(!on || std::memcmp(target,address,6)){std::memcpy(target,address,6);head=tail=0;}
    on=true;
    portEXIT_CRITICAL(&guard);
    channel.store(onChannel);
}
static bool stop() {
    portENTER_CRITICAL(&guard);const bool was=on;on=false;portEXIT_CRITICAL(&guard);
    channel.store(0);return was;
}
template<class Use> static void take(Use use) {
    for(;;) {
        Heard h{};bool got=false;
        portENTER_CRITICAL(&guard);
        if(tail!=head){h=ring[tail%64];++tail;got=true;}
        portEXIT_CRITICAL(&guard);
        if(!got)return;
        use(h);
    }
}
}
// Every frame the listener hears, to whatever wants it: the capture file and FIND.
static void everyFrame(const wifi_promiscuous_pkt_t* packet,wifi_promiscuous_pkt_type_t type) {
#ifdef LOOKOUT_LOW_MARK_BENCH
    lowmark::listenerFrame();
#endif
    matchlog::capture::tap(packet,type);finder::tap(packet,type);::radarlive::wifiFrame(packet,type);
    if(type==WIFI_PKT_MGMT && packet->rx_ctrl.sig_len>=28)
        airFound.frame(packet->payload,packet->rx_ctrl.sig_len-4u,static_cast<int8_t>(packet->rx_ctrl.rssi),static_cast<uint8_t>(packet->rx_ctrl.channel),millis());
}
static lookout::StorageOwner* recOwner=nullptr;static SemaphoreHandle_t recLock=nullptr;
static std::atomic<bool> recording{false},recClosing{false};
static std::atomic<uint32_t> recWifiRows{0},recBleRows{0},recClassicRows{0},recNoFix{0};   // recClassicRows: of recBleRows, the Bluetooth Classic ones.
static uint32_t recSame=0,recBegan=0,recEnded=0,recDroppedBefore=0,trackDroppedBefore=0;
static uint32_t recordedRows() {return recWifiRows.load()+recBleRows.load();}
// What the drive came to, for the small file it leaves beside its other two (src/drive_summary.h):
// the different networks and devices that got a row, used under recLock, and the addresses told
// as an alert or a warning, used under `lock`. In external memory, made at the first recording
// and kept. Without the memory there is no such file, and FILES reads the drive through instead.
static lookout::drives::Distinct* recThings=nullptr;static lookout::drives::Distinct* recTold=nullptr;
static uint32_t recNetworks=0,recDevices=0,recErrorsBefore=0,recRestartsBefore=0,recAirDroppedBefore=0;
static char recStarted[17]="";
static lookout::drives::Distinct* distinctSet(size_t slots) {
    static_assert(alignof(lookout::drives::Distinct)<=8 && sizeof(lookout::drives::Distinct)%alignof(uint32_t)==0);
    auto* at=static_cast<uint8_t*>(heap_caps_malloc(sizeof(lookout::drives::Distinct)+slots*sizeof(uint32_t),MALLOC_CAP_SPIRAM));   // One block: one free gives back both.
    return at?new(at) lookout::drives::Distinct(reinterpret_cast<uint32_t*>(at+sizeof(lookout::drives::Distinct)),slots):nullptr;
}
// The route of each recording, as a GPX track in a file of its own beside the wardriving file
// (src/gpx_track.h). The UI loop is its one producer: it starts, feeds and closes the track.
static RecoverableCsvSink trackSink("lookout_track",lookout::gpx::header,4,"gpx");
static lookout::StorageOwner* trackOwner=nullptr;
// A track that power loss cut short has no closing line. When a new track file is made, the
// one numbered before it is given its closing line if it lacks one (lookout::gpx::closeCut).
// The serial line carries the result as a number: docs/JOURNAL.md lists them.
static void trackCloseEarlier(const RecoverableCsvSink& made) {
    const int n=made.number-folders::firstFolderId;
    if(n<1)return;
    const uint32_t began=millis();
    unsigned looked=0;lookout::gpx::Cut last=lookout::gpx::Cut::Absent;
    // Back from the one before this, until a whole one: every track a power loss cut gets its ending. The first
    // recording after a start, and the one after a close the card refused, look at the last 32 whatever they find.
    static lookout::gpx::EarlierWalk memory;
    const bool thorough=memory.thorough;
    const unsigned closed=lookout::gpx::closeEarlier(static_cast<unsigned>(n),12,32,memory,[&](unsigned back) {
        char relative[64],earlier[72];
        folders::recordingPath(relative,sizeof relative,made.number-static_cast<int>(back),true);
        if(!SD.exists(relative))folders::recordingPath(relative,sizeof relative,n-static_cast<int>(back),true);
        std::snprintf(earlier,sizeof earlier,"/sd%s",relative);
        ++looked;
        const auto found=lookout::gpx::closeCut(earlier);
        if(back==1)last=found;
        return found;
    });
    Serial.printf("TRACK,earlier_file=%u,looked=%u,closed=%u,all=%d,owed=%d,took_ms=%lu\n",static_cast<unsigned>(last),looked,closed,thorough,memory.thorough,static_cast<unsigned long>(millis()-began));
}
static std::atomic<bool> trackClosing{false},trackFooterPending{false};
static lookout::gpx::Gate trackGate;static uint32_t trackPoints=0;
static double trackMetres=0,trackLat=0,trackLon=0;
static void trackStep(const skateboard::gps::Position& p) {
    if(!recording || !trackOwner || !p.fix || !p.dated || !trackGate.worth(p.latitude,p.longitude,millis()))return;
    ::metbefore::at(p.latitude,p.longitude);                   // Whether or not the card takes the point.
    const lookout::gpx::Point point{p.latitude,p.longitude,p.altitudeM,p.year,p.month,p.day,p.hour,p.minute,p.second,p.satellites,p.hdop};
    char text[176];
    const auto length=lookout::gpx::format(text,sizeof text,point);
    if(length && trackOwner->append(text,length)) {
        const double step=trackPoints?lookout::gpx::Gate::metresApart(trackLat,trackLon,p.latitude,p.longitude):0;
        trackMetres+=step;::maprun::tracked(p.latitude,p.longitude,step);
        trackLat=p.latitude;trackLon=p.longitude;++trackPoints;
    }
}
// A thing gets a row the first time it is heard, and again only after the board has moved
// twenty metres or it is heard six stronger: not a row every pass. One table for networks and
// Bluetooth devices, in external memory, started afresh with each recording. Used under recLock.
// The table's size is in src/ride_capacity.h; if that much memory is not to be had, half, and half again.
static skateboard::core::RecordGate* gate=nullptr;static size_t gateSlots=0;
static void gateBegin() {
    if(gate)return;
    using Entry=skateboard::core::RecordGate::Entry;
    Entry* room=nullptr;
    for(gateSlots=lookout::recordGateSlots;gateSlots>=1024 && !room;gateSlots=room?gateSlots:gateSlots/2)
        room=static_cast<Entry*>(heap_caps_malloc(gateSlots*sizeof(Entry),MALLOC_CAP_SPIRAM));
    if(!room)gateSlots=0;
    static skateboard::core::RecordGate one(room,gateSlots);        // No memory: every sighting is worth a row, as before.
    gate=&one;
}
// Bench only (the lookout_card_bench builds): every sighting written this many times over,
// whatever the row rule says, and a recording that starts by itself, to load the card writer
// at a desk. Zero in the product.
#ifndef LOOKOUT_BENCH_CARD_LOAD
#define LOOKOUT_BENCH_CARD_LOAD 0
#endif
static bool worthARow(const uint8_t address[6],int8_t signal,const skateboard::core::wigle::Stamp& at) {
    if(LOOKOUT_BENCH_CARD_LOAD)return true;
    if(gate && !gate->worth(address,signal,at.latitude,at.longitude)){recSame=recSame+1;return false;}
    return true;
}
static void recordNetworks(const lookout::NetworkTracker::Sighting* heard,size_t kept) {
    const uint32_t generation=recGeneration.load();
    if(!recording || !recOwner)return;
    skateboard::core::wigle::Stamp at;
    if(!place::stamp(at)){recNoFix.fetch_add(static_cast<uint32_t>(kept),std::memory_order_relaxed);return;}
    xSemaphoreTake(recLock,portMAX_DELAY);
    if(!recording || generation!=recGeneration){xSemaphoreGive(recLock);return;}
    uint32_t accepted=0;
    for(size_t i=0;recording && i<kept;++i) {
        if(!worthARow(heard[i].bssid,heard[i].signal,at))continue;
        char auth[40],text[192];
        skateboard::core::wigle::authMode(auth,sizeof auth,lookout::recon::securities[heard[i].security%lookout::recon::securities.size()],
                                          lookout::recon::ciphers[heard[i].cipher%lookout::recon::ciphers.size()]);
        const int length=skateboard::core::wigle::wifiRow(text,sizeof text,heard[i].bssid,heard[i].name,auth,heard[i].channel,heard[i].signal,at);
        if(length && recOwner->append(text,static_cast<size_t>(length))){++accepted;if(recThings && recThings->add(heard[i].bssid,false))++recNetworks;}
        for(int extra=1;length && extra<LOOKOUT_BENCH_CARD_LOAD;++extra)if(recOwner->append(text,static_cast<size_t>(length)))++accepted;
    }
    recWifiRows.fetch_add(accepted,std::memory_order_relaxed);
    xSemaphoreGive(recLock);
}
static void recordDevices(const lookout::DeviceTracker::Sighting* heard,size_t kept) {
    const uint32_t generation=recGeneration.load();
    if(!recording || !recOwner)return;
    skateboard::core::wigle::Stamp at;
    if(!place::stamp(at)){recNoFix.fetch_add(static_cast<uint32_t>(kept),std::memory_order_relaxed);return;}
    xSemaphoreTake(recLock,portMAX_DELAY);
    if(!recording || generation!=recGeneration){xSemaphoreGive(recLock);return;}
    uint32_t accepted=0;
    for(size_t i=0;recording && i<kept;++i) {
        const bool classic=heard[i].classicOnly();
        if(classic && !skateboard::core::bleSignalAvailable(heard[i].signal))continue;   // It answered without a strength: a later answer may have one.
        if(!worthARow(heard[i].address,heard[i].signal,at))continue;
        char text[192];
        const int length=classic?skateboard::core::wigle::classicRow(text,sizeof text,heard[i].address,heard[i].name,heard[i].signal,at,heard[i].deviceClass):
                                 skateboard::core::wigle::bleRow(text,sizeof text,heard[i].address,heard[i].name,heard[i].signal,at,heard[i].company);
        if(length && recOwner->append(text,static_cast<size_t>(length))){++accepted;if(classic)recClassicRows.fetch_add(1,std::memory_order_relaxed);if(recThings && recThings->add(heard[i].address,true))++recDevices;}
    }
    recBleRows.fetch_add(accepted,std::memory_order_relaxed);
    xSemaphoreGive(recLock);
}
static void setRecording(bool on) {
    if(on==recording || !recOwner)return;
    if(on && ::uploadOnly)return;                          // Started only to send: nothing is recorded.
    const uint32_t beganUs=micros();
    if(on) {
        if(recClosing || trackClosing || ::metbefore::owing())return; // The UI request is polled again after the previous files drain.
        gateBegin();
        if(!recThings)recThings=distinctSet(lookout::drives::Distinct::slots);
        xSemaphoreTake(lock,portMAX_DELAY);
        if(!recTold)recTold=distinctSet(1024);
        if(recTold)recTold->clear();
        ::metbefore::began();
        xSemaphoreGive(lock);
        recStarted[0]=0;
        recErrorsBefore=recOwner->errors()+(trackOwner?trackOwner->errors():0);
        recRestartsBefore=recOwner->restarts()+(trackOwner?trackOwner->restarts():0);
        recAirDroppedBefore=airFound.logDropped();
        xSemaphoreTake(recLock,portMAX_DELAY);
        if(recThings)recThings->clear();
        recNetworks=recDevices=0;
        gate->clear();recWifiRows=0;recBleRows=0;recClassicRows=0;recNoFix=0;recSame=0;++recGeneration;
        recSink.closedNumber=-1;trackSink.closedNumber=-1;
        trackGate.clear();trackPoints=0;trackMetres=0;
        recDroppedBefore=recOwner->droppedRecords();
        trackDroppedBefore=trackOwner?trackOwner->droppedRecords():0;
        recBegan=millis();recording=true;
        xSemaphoreGive(recLock);
        ::maprun::recorded(true);
    }
    else {
        ::metbefore::ended();
        xSemaphoreTake(recLock,portMAX_DELAY);
        recording=false;recEnded=millis();recClosing=true;
        xSemaphoreGive(recLock);
        ::maprun::recorded(false);
        // A track with no point never made a file, so it gets no closing line either.
        if(trackOwner) {
            trackFooterPending=trackPoints!=0;
            trackClosing=true;
            Serial.printf("TRACK,points=%lu,files=%lu,written=%lu,dropped=%lu,errors=%lu\n",static_cast<unsigned long>(trackPoints),static_cast<unsigned long>(trackSink.files),
                          static_cast<unsigned long>(trackOwner->writtenBytes()),static_cast<unsigned long>(trackOwner->droppedRecords()),static_cast<unsigned long>(trackOwner->errors()));
        }
    }
    Serial.printf("REC,same_place_not_repeated=%lu,gate_asked=%lu,gate_passed=%lu,gate_replaced=%lu,gate_slots=%lu\n",
                  static_cast<unsigned long>(on?0:recSame),static_cast<unsigned long>(!on && gate?gate->asked():0),
                  static_cast<unsigned long>(!on && gate?gate->passed():0),static_cast<unsigned long>(!on && gate?gate->replaced():0),static_cast<unsigned long>(gateSlots));
    Serial.printf("REC,switch_us=%lu\n",static_cast<unsigned long>(micros()-beganUs));
    Serial.printf("REC,on=%d,rows=%lu,not_written_no_fix=%lu,files=%lu,written=%lu,dropped=%lu,errors=%lu,places_stamped=%lu\n",on,static_cast<unsigned long>(recordedRows()),
                  static_cast<unsigned long>(recNoFix.load()),static_cast<unsigned long>(recSink.files),static_cast<unsigned long>(recOwner->writtenBytes()),
                  static_cast<unsigned long>(recOwner->droppedRecords()),static_cast<unsigned long>(recOwner->errors()),static_cast<unsigned long>(place::stamped.load()));
}
namespace drivefacts {static void leave(int number,uint32_t card,const lookout::drives::Summary& summary);}
static uint32_t savedDriveBytes=0;
static lookout::SavedCard savedDrive;                      // Which card it is on, and whether that one is back.
static int savedDriveCsv=-1;
static bool poi(unsigned long number,unsigned networks,unsigned devices,uint32_t& through);
static bool driveUploadAvailable() {
    return savedDriveCsv>=0 && savedDriveBytes && cardMounted && savedDrive.on(cardGeneration.load());
}
// From the card's task: once for a card put in, whether it holds the finished drive. Not while one is recorded.
static void savedDriveLook() {
    if(!cardMounted || recording.load() || recClosing.load())return;
    int64_t length=lookout::SavedCard::notThere;
    if(savedDrive.look(cardGeneration.load(),millis(),[&](int id) {
        char path[64];FILINFO info{};
        folders::recordingPath(path,sizeof path,id,false);
        const auto result=f_stat(path,&info);
        return length=result==FR_OK?static_cast<int64_t>(info.fsize):result==FR_NO_FILE || result==FR_NO_PATH?lookout::SavedCard::notThere:lookout::SavedCard::notKnown;
    }))Serial.printf("DRIVE,saved_looked_for=1,length=%lld,there=%d\n",static_cast<long long>(length),savedDrive.on(cardGeneration.load()));
}
static void driveStep(lookout::LookoutApp& screen,bool canPaint) {
    using Report=lookout::DriveReport;
    static bool started=false,markQueued=false;
    static auto markResult=lookout::DriveApp::Mark::None;
    static uint32_t sampled=0,marked=0,markThrough=0;
    if(::uploadOnly)return;
    const bool bench=LOOKOUT_BENCH_CARD_LOAD && place::now().fix && millis()>30000;
    const bool before=recording;
    setRecording(screen.recording() || bench);
    recordAir();                    // One reader in this loop; drain before a finished drive's alert count is saved.
    const uint32_t now=millis();
    if(screen.poiMarks()!=marked) {
        marked=screen.poiMarks();
        markQueued=poi(marked,static_cast<unsigned>(screen.recon().networkTotal()),
                        static_cast<unsigned>(screen.recon().deviceTotal()),markThrough);
        if(!markQueued)markResult=lookout::DriveApp::Mark::Failed;
    }
    if(markQueued && static_cast<int32_t>(matchSyncedThrough.load()-markThrough)>=0) {
        markQueued=false;
        markResult=lookout::DriveApp::Mark::Logged;
    }
    const bool active=recording;
    started=started || active;
    const bool closing=recClosing || trackClosing;
    const bool completed=!active && !closing && (started || screen.drive().waitingForFinish());
    if(!canPaint)return;
    if(markResult!=lookout::DriveApp::Mark::None) {
        screen.markResult(markResult);markResult=lookout::DriveApp::Mark::None;
    }
    if(sampled && now-sampled<250 && active==before && !completed)return;
    sampled=now;

    const auto position=place::now();
    Report report;
    report.fixed=position.fix;report.dated=position.fix && position.dated;
    report.card=cardMounted?1:screen.powerNow().card==0 || recSink.faulted || trackSink.faulted?0:-1;
    const auto bridge=c5::BleBridge::stats();
    report.bridge=!bridge.enabled?0:bridge.streaming?3:bridge.connected?2:1;
    report.pace=paceInForce.load(std::memory_order_relaxed);report.paceAuto=paceAuto.load(std::memory_order_relaxed);
    if(active && !recStarted[0] && report.dated)
        std::snprintf(recStarted,sizeof recStarted,"%04u-%02u-%02u %02u:%02u",unsigned(position.year)%10000,unsigned(position.month)%100,unsigned(position.day)%100,unsigned(position.hour)%100,unsigned(position.minute)%100);
    if(active)::metbefore::known(recStarted);
    if(started) {
        report.elapsed=((active?now:recEnded)-recBegan)/1000;
        report.metres=static_cast<uint32_t>(trackMetres);
        report.wifiRows=recWifiRows;report.bleRows=recBleRows;
        report.dropped=recOwner->droppedRecords()-recDroppedBefore;
        report.trackDropped=trackOwner?trackOwner->droppedRecords()-trackDroppedBefore:0;
    }
    if(completed) {
        if(started){report.csv=recSink.closedNumber;report.track=trackSink.closedNumber;}
        report.stage=report.csv<0 && report.track<0?Report::Empty:
                     report.csv<0 || report.track<0 || report.dropped || report.trackDropped?Report::Partial:Report::Saved;
        savedDriveCsv=report.csv;savedDriveBytes=report.csv>=0?recSink.closedBytes.load():0;
        savedDrive.closed(savedDriveCsv,savedDriveBytes,recSink.closedCard.load());
        if(const int id=std::max(report.csv,report.track);started && id>=folders::firstFolderId && recThings && recTold) {
            lookout::drives::Summary sum;
            std::memcpy(sum.started,recStarted,sizeof sum.started);
            sum.seconds=report.elapsed;sum.metres=report.metres;
            sum.networks=recNetworks;sum.devices=recDevices;
            sum.atLeast=recThings->full() || airFound.logDropped()!=recAirDroppedBefore;
            sum.alerts=static_cast<uint32_t>(recTold->count());
            sum.cardErrors=recOwner->errors()+(trackOwner?trackOwner->errors():0)-recErrorsBefore;
            sum.cardRestarts=recOwner->restarts()+(trackOwner?trackOwner->restarts():0)-recRestartsBefore;
            sum.rowsLost=report.dropped+report.trackDropped;
            drivefacts::leave(id-folders::firstFolderId,report.csv>=0?recSink.closedCard.load():trackSink.closedCard.load(),sum);
        }
        started=false;
    } else if(closing)report.stage=Report::Finishing;
    else if(!recOwner || (!active && screen.recording()))report.stage=Report::Unavailable;
    else if(!active)report.stage=Report::Ready;
    else if(recSink.faulted || trackSink.faulted)report.stage=Report::Recovering;
    else if(!report.fixed)report.stage=Report::WaitFix;
    else if(!report.dated)report.stage=Report::WaitDate;
    else if(report.card==0)report.stage=Report::WaitCard;
    else report.stage=recSink.synced?Report::Writing:Report::Collecting;
    report.uploadable=driveUploadAvailable();
    ::maprun::reported(active,report.elapsed);               // First, so that one drawing has both.
    screen.driveReport(report);
}
// Bench only: every ten seconds, how the recording's writer is keeping up. Counts only.
static void benchReport() {
    static uint32_t told=0;
    if(!recOwner || millis()-told<10000)return;
    told=millis();
    Serial.printf("CARDBENCH,load=%d,on=%d,rows=%lu,written=%lu,dropped=%lu,errors=%lu,ring_high=%lu\n",LOOKOUT_BENCH_CARD_LOAD,recording.load(),
                  static_cast<unsigned long>(recordedRows()),static_cast<unsigned long>(recOwner->writtenBytes()),static_cast<unsigned long>(recOwner->droppedRecords()),
                  static_cast<unsigned long>(recOwner->errors()),static_cast<unsigned long>(recOwner->highWater()));
}
// The two scan tasks both log, and the ring takes one writer: they take turns.
static void line(const char* radio,uint16_t which,bool alert,const uint8_t* a,const char* name,const char* detail,int dbm) {
    if(!owner)return;
    char clean[13];size_t n=0;
    for(;name[n] && n<sizeof clean-1;++n){const char c=name[n];clean[n]=c<32 || c>126 || c==',' || c=='"'?'_':c;}
    clean[n]=0;
    char text[144],where[28];place::columns(where,sizeof where);
    const int length=std::snprintf(text,sizeof text,"%lu,%s,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,%s,%s,%d,%s\n",static_cast<unsigned long>(millis()),radio,
                                   watchlist.label(which),!alert?"CORROBORATE":watchlist.tier(which)==lookout::recon::watchWarn?"WARN":"ALERT",
                                   a[0],a[1],a[2],a[3],a[4],a[5],clean,detail,dbm,where);
    if(length<=0 || length>=static_cast<int>(sizeof text))return;
    xSemaphoreTake(lock,portMAX_DELAY);
    if(owner->append(text,static_cast<size_t>(length)))lines=lines+1;
    if(alert && recording && recTold)recTold->add(a,radio[0]=='B');
    if(alert && recording && !lookout::met::leftOut(watchlist.label(which)))::metbefore::told(a,radio[0]=='B');
    xSemaphoreGive(lock);
}
// What a manager told and this board then told its holder (src/told_alerts.h): a line of the same file, its
// radio column saying the hearing was the manager's. The place is this board's own as the line is made, which
// is within the loop's turn of the frame's arrival: the manager says no place. Counted for the drive as this
// board's own are, whether or not the card takes the line.
static void toldLine(const skateboard::core::nodelink::Alert& alert,uint32_t toldMs,const char* label) {
    if(!owner)return;
    char text[208],where[28];place::columns(where,sizeof where);
    const std::size_t length=lookout::told::matchRow(text,sizeof text,toldMs,alert,label,where);
    if(!length)return;
    xSemaphoreTake(lock,portMAX_DELAY);
    if(recording && recTold)recTold->add(alert.address,alert.radio==skateboard::core::nodelink::AlertBluetooth);
    if(recording && !lookout::met::leftOut(label))::metbefore::told(alert.address,alert.radio==skateboard::core::nodelink::AlertBluetooth);
    if(owner->append(text,length))lines=lines+1;
    xSemaphoreGive(lock);
}
// The air events go to the same match-log CSV as the table matches, through the same card writer, but carry
// their own level and word (src/air_alerts.h): no watch-list index, since they are not on any list. The
// pending episode log is drained by the UI loop: each episode is written once, from the instant it began, so
// one that expired before this ran is still recorded; a failed append stays queued for a later loop.
// This is the log's one reader, before a finished drive's summary is saved.
static void recordAir() {
    if(!owner)return;
    airFound.drainLog([&](const lookout::airalert::Findings::Event& e)->bool{
        char text[208];const std::size_t length=lookout::airalert::matchRow(text,sizeof text,e);      // Room for a twin's name, whole and quoted.
        if(!length)return true;                             // Unformattable: drop it rather than wedge the log.
        xSemaphoreTake(lock,portMAX_DELAY);
        // The drive count describes alerts heard, including one whose card append is refused. A retry sees
        // the same address, and Distinct keeps it to one for this drive.
        if(recTold && lookout::airalert::duringDrive(e.heardAtMs,recBegan,recEnded,recording))recTold->add(e.address,lookout::airalert::byClassic(e.key));
        if(!lookout::met::leftOut(e.label) && lookout::airalert::duringDrive(e.heardAtMs,recBegan,recEnded,recording))::metbefore::told(e.address,lookout::airalert::byClassic(e.key));
        const bool ok=owner->append(text,length);
        if(ok)lines=lines+1;
        xSemaphoreGive(lock);
        return ok;                                          // On failure keep the episode for the next loop.
    });
}
#ifdef LOOKOUT_ALERT_TIMING_BENCH
static std::atomic<uint32_t> timingKey{0};
#ifdef LOOKOUT_FLEET_SCORE_BENCH
static std::atomic<uint32_t> receivedOrdinals{0};
static bool scoreFixture(const uint8_t address[6], const char* name) {
    const uint8_t prefix[]={2,0,0,0x41,0};
    return !std::memcmp(address,prefix,sizeof prefix) && address[5]<20 &&
           !std::strncmp(name,"Pineapple_X",11);
}
#endif
static void timingMatch(const lookout::recon::NetworkRow& row,uint16_t which) {
#ifdef LOOKOUT_FLEET_SCORE_BENCH
    if(!row.hit || !scoreFixture(row.bssid,row.name) || watchlist.tier(which)!=lookout::recon::watchAlert)return;
    Serial.printf("FLEET,matched=%u\n",unsigned(row.bssid[5]));
    if(timingKey.load())return;
#else
    if(timingKey.load() || !row.hit || watchlist.tier(which)!=lookout::recon::watchAlert ||
       std::strcmp(watchlist.label(which),lookout::alerttiming::label) || !timingFixture(row.bssid,row.name))return;
#endif
    const auto at=millis();
    timingKey.store(row.id);
    Serial.printf("LATENCY,match_ms=%lu\n",static_cast<unsigned long>(at));
}
#endif
static void network(void*,const lookout::recon::NetworkRow& r,uint16_t which) {
#ifdef LOOKOUT_ALERT_TIMING_BENCH
    timingMatch(r,which);
#endif
    char detail[8];std::snprintf(detail,sizeof detail,"%u",r.channel);
    line("WIFI",which,r.hit!=0,r.bssid,r.name,detail,r.signal);
}
[[maybe_unused]] static void prober(void*,const lookout::recon::DeviceRow& r,uint16_t which) {
    line("WIFI CLIENT",which,r.hit!=0,r.address,r.name,"",r.signal);         // The name is the network it asked for, or the address of the one it is joined to.
}
[[maybe_unused]] static void device(void*,const lookout::recon::DeviceRow& r,uint16_t which) {
    char detail[8]="";if(r.company!=lookout::recon::noCompany)std::snprintf(detail,sizeof detail,"0x%04X",r.company);
    line(lookout::DeviceKind::classicOnly(r)?"BT CLASSIC":"BLE",which,r.hit!=0,r.address,r.name,detail,r.signal);
}
// A point of interest goes to the match log. Report the queue position to the UI for acknowledgement after sync.
static bool poi(unsigned long number,unsigned networks,unsigned devices,uint32_t& through) {
    bool accepted=false;
    if(owner) {
        char text[96],where[28];place::columns(where,sizeof where);
        const int length=std::snprintf(text,sizeof text,"%lu,POI,MARK,POI,,%lu,W%u B%u,,%s\n",static_cast<unsigned long>(millis()),number,networks,devices,where);
        xSemaphoreTake(lock,portMAX_DELAY);
        if(length>0 && static_cast<size_t>(length)<sizeof text && owner->append(text,static_cast<size_t>(length))) {
            lines=lines+1;through=owner->appendedBytes();accepted=true;
        }
        xSemaphoreGive(lock);
    }
    Serial.printf("POI,number=%lu,networks=%u,devices=%u,card=%d,places_stamped=%lu\n",number,networks,devices,cardMounted.load(),static_cast<unsigned long>(place::stamped.load()));
    return accepted;
}
// Single-slot mailboxes: navigation may replace an outstanding detail request.
namespace vendorLookup {
static QueueHandle_t requests=nullptr,results=nullptr;
// The makers' file is held whole in external memory, so a name is found without the card. A
// lookup on the card took about 300 ms with the file opened anew each time, and the display,
// which shares the card's bus, waited that long. The file is read in
// small pieces once the card is mounted, a pause between them for the UI loop, and read again
// after the card has been out. Until it is held, and if it cannot be, a name is looked up on
// the card as before. Only the card's task touches any of this.
// The memory stays when the card goes, and also with a card whose file is missing or cannot be read: the heap would not give
// the same again from the hole it leaves. All else is reckoned to fit beside it (src/external_memory.h).
static uint8_t* held=nullptr;static bool ready=false;      // Ready: all of the file of the card that is in is there. Until then no name is taken from it.
static uint32_t room=0,heldBytes=0,loadedBytes=0,loadAt=0,loadBegan=0,loadCard=UINT32_MAX;static uint8_t loadTries=0;
static File loading;
static constexpr uint32_t pieceBytes=8192,pieceEveryMs=20,tryEveryMs=10000,leaveFree=lookout::memory::makersLeave;static constexpr uint8_t mostTries=3;
static void cardGone() {if(loading)loading.close();}       // Before the card is let go: no file of ours is left open on it.
static void again() {ready=false;heldBytes=loadedBytes=0;loadTries=0;loadAt=0;}      // The file is another one now.
static bool roomFor(uint32_t size) {
    if(size<=room)return true;
    if(held)heap_caps_free(held);                          // Before the asking, or there would have to be room for both.
    held=nullptr;room=0;
    ::maprun::toHeap();
    if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<size+leaveFree || !(held=static_cast<uint8_t*>(heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT))))return false;
    room=size;return true;
}
static void failed(uint32_t bytes) {
    if(loading)loading.close();
    heldBytes=loadedBytes=0;
    Serial.printf("VENDORS,held=0,bytes=%lu,try=%u\n",static_cast<unsigned long>(bytes),static_cast<unsigned>(loadTries));
}
static void hold() {
    if(!cardMounted)return;                                // What is held stays while the card is out.
    const uint32_t card=cardGeneration.load();
    if(card!=loadCard){loadCard=card;if(loading)loading.close();again();}   // The card has been out: its file may have changed.
    if(ready || (!loading && loadTries>=mostTries))return;
    const uint32_t now=millis();
    if(!loading) {
        if(loadAt && now-loadAt<tryEveryMs)return;
        loadAt=now|1;++loadTries;
        loading=SD.open("/vendors.bin",FILE_READ);
        // Open for the half minute after a start, when internal memory is at its least: its buffer goes outside too.
        if(loading)loading.setBufferSize(fileBufferBytes);
        const uint32_t size=loading?static_cast<uint32_t>(loading.size()):0;
        if(size<8 || !roomFor(size)){failed(size);return;}
        heldBytes=size;loadedBytes=0;loadBegan=now;
        return;
    }
    if(now-loadAt<pieceEveryMs)return;
    loadAt=now|1;
    const uint32_t want=std::min(pieceBytes,heldBytes-loadedBytes);
    if(loading.read(held+loadedBytes,want)!=want){failed(loadedBytes);return;}
    loadedBytes+=want;
    if(loadedBytes<heldBytes)return;
    loading.close();ready=true;loadTries=0;
    Serial.printf("VENDORS,held=1,bytes=%lu,took_ms=%lu,psram_free=%u\n",static_cast<unsigned long>(heldBytes),static_cast<unsigned long>(millis()-loadBegan),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
static void service() {
    hold();
    uint64_t key;
    if(!requests || !results || !xQueueReceive(requests,&key,0))return;
    lookout::vendor::Result result{};result.key=key;
#ifdef LOOKOUT_LOW_MARK_BENCH
    struct Timed {uint32_t began=millis();const lookout::vendor::Result& r;~Timed(){lowmark::lookup(millis()-began,r.name[0]!=0);}} timed{millis(),result};
#endif
    if(ready) {
        result=lookout::vendor::lookup(key,heldBytes,[&](uint32_t offset,void* out,size_t length) {
            if(offset>heldBytes || length>heldBytes-offset)return false;
            std::memcpy(out,held+offset,length);return true;
        });
        xQueueOverwrite(results,&result);
        return;
    }
    if(!cardMounted && SD.begin(WsC5_35::SD_CS,SPI,cardHz,cardMount,maxOpen)) {
        mountRetry.mounted();cardMounted=true;cardHealth.mounted();
    }
    if(cardMounted) {
        File file=SD.open("/vendors.bin",FILE_READ);
        if(file)file.setBufferSize(fileBufferBytes);
        if(file)result=lookout::vendor::lookup(key,file.size(),[&](uint32_t offset,void* out,size_t length) {
            return file.seek(offset) && file.read(static_cast<uint8_t*>(out),length)==length;
        });
    }
    xQueueOverwrite(results,&result);
}
static void poll(lookout::LookoutApp& screen) {
    if(!requests || !results)return;
    static uint64_t lastKey=0;
    static int lastCard=-1;
    const auto key=screen.vendorKey();
    const int card=screen.powerNow().card;
    if(key && (key!=lastKey || card!=lastCard)) {
        lookout::vendor::Result empty{};empty.key=key;
        screen.vendorResult(empty);
        xQueueOverwrite(requests,&key);
    }
    lastKey=key;lastCard=card;
    lookout::vendor::Result result;
    if(xQueueReceive(results,&result,0) && result.key==key)screen.vendorResult(result);
}
}
// FILES: the card's top folder, read and changed here in the card's own task, at the page's
// asking. The newest sixteen matching entries go to the page with their total count and size; a
// file one of the three logs has open is marked so, and is not deleted.
namespace cardlist {
static std::atomic<uint32_t> wanted{0},done{0};          // A list is wanted when these differ.
static lookout::FilesApp::Listing requestedListing{};
static char remove[112];static std::atomic<bool> removeWanted{false},removed{false};
static std::atomic<bool> purgeWanted{false},purgeDone{false};static std::atomic<uint32_t> purgedCount{0};
static lookout::FilesApp::Entry entries[lookout::FilesApp::most];
static size_t count=0,total=0;static uint32_t totalKilobytes=0;static bool card=false,readError=false;
static SemaphoreHandle_t guard=nullptr;
static bool openNow(const char* name) {
    for(Sink* each:Sink::all)if(each && each->protectsFile()){
        char path[112];
        if(each->healthSlot==2 || each->healthSlot==4)folders::recordingPath(path,sizeof path,each->number,each->healthSlot==4);
        else std::snprintf(path,sizeof path,"%s/%s/%s_%03d.%s",folders::logs,folders::logFolders[each->healthSlot],each->stem,each->number,each->extension);
        if(!strcasecmp(path,name))return true;
    }
    return false;
}
// The SD card is the handheld's only FatFs volume. Read the directory records
// in order: each record already contains the name, size and modification time.
template<class Visit> static bool visitFiles(Visit visit,const char* folder="/",bool directories=false) {
    FF_DIR dir{};
    if(f_opendir(&dir,folder)!=FR_OK)return false;
    FILINFO info{};
    FRESULT result;
    while((result=f_readdir(&dir,&info))==FR_OK && info.fname[0]) {
        if((directories || !(info.fattrib&AM_DIR)) && info.fname[0]!='.')visit(info);
    }
    const auto closed=f_closedir(&dir);
    return result==FR_OK && closed==FR_OK;
}
static std::time_t modifiedTime(const FILINFO& info) {
    if(!info.fdate)return 0;
    std::tm t{};
    t.tm_year=80+(info.fdate>>9);t.tm_mon=((info.fdate>>5)&15)-1;t.tm_mday=info.fdate&31;
    t.tm_hour=info.ftime>>11;t.tm_min=(info.ftime>>5)&63;t.tm_sec=2*(info.ftime&31);
    return lookout::FilesApp::cardTime(std::mktime(&t));
}
static void service() {
    if(removeWanted.load()) {
        char path[116];std::snprintf(path,sizeof path,"%s%s",remove[0]=='/'?"":"/",remove);
        const bool ok=cardMounted && !openNow(path) && SD.remove(path);
        if(ok)::metbefore::deleted(path);
        if(ok && lookout::cardfiles::marksOf(path))SD.remove(path);
        Serial.printf("FILES,deleted=%d\n",ok);
        removeWanted.store(false);removed.store(true);
    }
    if(purgeWanted.load()) {
        // Every log of src/old_logs.h that no writer has open. Names first, then the deleting: a
        // folder is not changed while it is being walked. The wardriving files, tracks and captures are left.
        unsigned gone=0;const uint32_t began=millis();
        if(cardMounted) {
            for(const char* dir:lookout::oldlogs::folders)for(;;){      // The 4.3" board's too: src/old_logs.h.
                char batch[16][32];size_t held=0;
                visitFiles([&](const FILINFO& entry){
                    const char* name=entry.fname;
                    if(held==16 || strlen(name)>=sizeof batch[0])return;
                    char path[112];
                    if(lookout::oldlogs::named(name) && folders::join(path,sizeof path,dir,name) && !openNow(path))std::strcpy(batch[held++],name);
                },dir);
                unsigned removedNow=0;
                for(size_t i=0;i<held;++i){
                    char path[112];
                    if(folders::join(path,sizeof path,dir,batch[i]) && SD.remove(path))++removedNow;
                }
                gone+=removedNow;
                if(!removedNow || held<16)break;
            }
        }
        Serial.printf("FILES,old_logs_deleted=%u,took_ms=%lu,stack_left=%u\n",gone,static_cast<unsigned long>(millis()-began),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        purgedCount.store(gone);purgeWanted.store(false);purgeDone.store(true);
    }
    if(wanted.load()==done.load())return;
    xSemaphoreTake(guard,portMAX_DELAY);
    const uint32_t ask=wanted.load();
    const auto query=requestedListing;
    xSemaphoreGive(guard);
    lookout::FilesApp::Entry found[lookout::FilesApp::most];size_t kept=0,all=0;uint64_t bytes=0;
    const uint32_t began=millis();
    if(!cardMounted) {
        if(SD.begin(WsC5_35::SD_CS,SPI,cardHz,cardMount,maxOpen)){mountRetry.mounted();cardMounted=true;cardHealth.mounted();}
        else cardHealth.mountFailed();
    }
    const bool mounted=cardMounted;
    bool readable=mounted;
    if(readable) {
        const auto collect=[&](const FILINFO& info) {
            const char* name=info.fname;
            if(strlen(name)>=sizeof(lookout::FilesApp::Entry::name) || lookout::cardfiles::hidden(name))return;
            lookout::FilesApp::Entry e{};
            std::snprintf(e.name,sizeof e.name,"%s",name);
            e.directory=info.fattrib&AM_DIR;e.bytes=e.directory?0:info.fsize;e.modified=modifiedTime(info);
            char path[112];if(!folders::join(path,sizeof path,query.folder,name))return;
            e.open=!e.directory && openNow(path);
            if(!query.accepts(e))return;
            ++all;bytes+=e.bytes;
            lookout::FilesApp::keepNewest(found,kept,e);
        };
        if(query.focused()) {
            for(const char* name:{query.csv,query.track}) {
                if(!name[0])continue;
                char path[40];std::snprintf(path,sizeof path,"0:/%s",name);
                FILINFO info{};
                const auto result=f_stat(path,&info);
                if(result==FR_NO_FILE)continue;
                if(result!=FR_OK){readable=false;break;}
                if(!(info.fattrib&AM_DIR))collect(info);
            }
        } else {
            const bool home=!strcmp(query.folder,folders::home),drives=!strcmp(query.folder,folders::drives);
            if(home || drives){
                readable=ensureDir(folders::home) && ensureDir(folders::drives) && ensureDir(folders::logs);
                FILINFO shortcut{};shortcut.fattrib=AM_DIR;
                std::strcpy(shortcut.fname,home?"SD root":"Earlier drives");collect(shortcut);
            }
            if(readable)readable=visitFiles(collect,query.folder[0]?query.folder:"/",bool(query.folder[0]) || !query.drives);
        }
        if(readable)cardHealth.recovered(4);
        else {cardHealth.failed(4);kept=all=bytes=0;}
    }
    xSemaphoreTake(guard,portMAX_DELAY);
    std::copy(found,found+kept,entries);count=kept;total=all;totalKilobytes=static_cast<uint32_t>(bytes/1000);card=readable;readError=mounted && !readable;
    done.store(ask);
    xSemaphoreGive(guard);
    Serial.printf("FILES,listed=%u,of=%u,kilobytes=%lu,card=%d,took_ms=%lu,stack_left=%u,recording=%d,internal_free=%u,internal_low=%u,folder_drive=%d\n",static_cast<unsigned>(kept),static_cast<unsigned>(all),static_cast<unsigned long>(bytes/1000),readable,
                  static_cast<unsigned long>(millis()-began),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),int(recording.load()),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),folders::folderId(query.folder)>=0);
}
}
// What a saved drive came to (src/drive_summary.h). Here, in the card's task: the small file a
// finished recording leaves beside its other two, and, for the page that asks, that file read
// back or, when there is none, the drive's two files read through a piece at a time.
//
// The files are opened through FatFs itself, as the listing above reads its folders: the card
// library allows only so many open files, and the writers have them.
namespace drivefacts {
using Facts=lookout::FilesApp::DriveFacts;
static constexpr uint32_t pieceBytes=16384;
static SemaphoreHandle_t guard=nullptr;
// Under the guard: the drive the page asks about and which asking it is, what is known of it and
// for which asking, and a summary waiting to be written with the card it belongs on.
static int wanted=-1;static uint32_t asked=0;static bool trackAsked=false;   // With the asking: read the files for the way driven, whatever the small file knows.
static Facts facts{};static uint32_t factsFor=0,factsMoved=0;
// The way driven and the marks on it, three times in external memory: the card task's own while it
// reads, the one it hands over under the guard, and the loop's, which the page draws from.
static lookout::drives::Route* handed=nullptr;static lookout::drives::Route* drawn=nullptr;static bool handedAny=false;
static std::atomic<bool> waiting{false};static int leaveNumber=-1;static uint32_t leaveCard=0;static lookout::drives::Summary leaving{};
// The card task's own.
static FIL* file=nullptr;static bool fileOpen=false;
static lookout::drives::Distinct* things=nullptr;static lookout::drives::Reader* reader=nullptr;static char* piece=nullptr;static lookout::drives::Route* route=nullptr;
// All that one is read with, in one block: the map's room, lent, or as much of its own (maprun::forDrive).
struct Pieces {
    alignas(lookout::drives::Distinct) uint8_t things[sizeof(lookout::drives::Distinct)+lookout::drives::Distinct::slots*sizeof(uint32_t)];
    alignas(lookout::drives::Reader) uint8_t reader[sizeof(lookout::drives::Reader)];
    alignas(lookout::drives::Route) uint8_t route[sizeof(lookout::drives::Route)];
    char piece[pieceBytes];
};
static Pieces* pieces=nullptr;
static lookout::drives::Summary own{};          // What the drive's own file says, while its others are read for the way.
static int reading=-1,part=0;static uint32_t readingFor=0,began=0,piecesRead=0,longest=0;static uint64_t total=0,done=0;static uint8_t found=0;
static void closeFile() {if(fileOpen){f_close(file);fileOpen=false;}}
static void drop() {
    closeFile();
    things=nullptr;reader=nullptr;piece=nullptr;route=nullptr;reading=-1;own={};
    ::maprun::driveDone(pieces);pieces=nullptr;                // Last: from here on it may be the map's again.
}
static void tell(uint32_t to,Facts::State state,uint8_t percent=0,const lookout::drives::Summary* summary=nullptr,bool whole=false) {
    xSemaphoreTake(guard,portMAX_DELAY);
    facts.state=state;facts.percent=percent;facts.summary=summary?*summary:lookout::drives::Summary{};facts.whole=whole;
    handedAny=handed && route && (state==Facts::Reading || state==Facts::Ready);
    if(handedAny)*handed=*route;
    factsFor=to;++factsMoved;
    xSemaphoreGive(guard);
}
// Before the card is let go: no file of ours is left open on it. A read under way is over.
static void cardGone() {if(reading>=0){const uint32_t to=readingFor;drop();tell(to,Facts::NoCard);}closeFile();}
static bool begin() {
    guard=xSemaphoreCreateMutex();
    file=static_cast<FIL*>(heap_caps_calloc(1,sizeof(FIL),MALLOC_CAP_SPIRAM));
    handed=static_cast<lookout::drives::Route*>(heap_caps_calloc(1,sizeof(lookout::drives::Route),MALLOC_CAP_SPIRAM));
    drawn=static_cast<lookout::drives::Route*>(heap_caps_calloc(1,sizeof(lookout::drives::Route),MALLOC_CAP_SPIRAM));
    return guard && file && handed && drawn;
}
// From the loop, once both of a drive's files are closed.
static void leave(int number,uint32_t card,const lookout::drives::Summary& summary) {
    if(!guard || !file)return;
    xSemaphoreTake(guard,portMAX_DELAY);
    waiting=true;leaveNumber=number;leaveCard=card;leaving=summary;
    xSemaphoreGive(guard);
}
static void path(char* out,size_t room,int number,const char* leaf) {std::snprintf(out,room,"%s/Drive %03d/%s",folders::drives,number,leaf);}
static bool open(int number,const char* leaf,uint8_t mode) {
    char name[64];path(name,sizeof name,number,leaf);
    closeFile();
    fileOpen=f_open(file,name,mode)==FR_OK;
    return fileOpen;
}
// The finished drive's own file. One try, on the card its files were closed on: if that card has
// been out since, nothing is written, and the drive can still be read through.
static void write() {
    if(!waiting || reading>=0)return;
    xSemaphoreTake(guard,portMAX_DELAY);
    const int number=leaveNumber;const uint32_t card=leaveCard;const auto summary=leaving;waiting=false;
    xSemaphoreGive(guard);
    char text[lookout::drives::Summary::formatRoom];
    const size_t length=summary.format(text,sizeof text);
    bool written=false;UINT put=0;
    if(length && cardMounted && card==cardGeneration.load() && open(number,"Summary.csv",FA_WRITE|FA_CREATE_NEW)) {
        written=f_write(file,text,length,&put)==FR_OK && put==length;
        fileOpen=false;
        written=f_close(file)==FR_OK && written;
        if(!written){char name[64];path(name,sizeof name,number,"Summary.csv");f_unlink(name);}
    }
    Serial.printf("DRIVE,summary_written=%d,networks=%lu,devices=%lu,alerts=%lu\n",written,static_cast<unsigned long>(summary.networks),static_cast<unsigned long>(summary.devices),static_cast<unsigned long>(summary.alerts));
}
static void start(int number,uint32_t to,bool track) {
    drop();
    if(!cardMounted){tell(to,Facts::NoCard);return;}
    char name[64];
    for(const char* leaf:{"Sightings.csv","Track.gpx"}){path(name,sizeof name,number,leaf);if(cardlist::openNow(name)){tell(to,Facts::BeingRecorded);return;}}
    if(open(number,"Summary.csv",FA_READ)) {
        char text[lookout::drives::Summary::formatRoom+64];UINT got=0;
        const bool good=f_read(file,text,sizeof text,&got)==FR_OK && own.parse(text,got);
        closeFile();
        if(good && !track){tell(to,Facts::Ready,100,&own);return;}
    }
    total=done=0;found=0;
    for(int i=0;i<2;++i) {
        path(name,sizeof name,number,i?"Sightings.csv":"Track.gpx");
        FILINFO info{};const auto result=f_stat(name,&info);
        if(result==FR_OK){found|=1<<i;total+=info.fsize;}
        else if(result!=FR_NO_FILE && result!=FR_NO_PATH){tell(to,Facts::Failed);return;}
    }
    if(!found){tell(to,Facts::NoFiles);return;}
    pieces=static_cast<Pieces*>(::maprun::forDrive(sizeof(Pieces)));
    if(!pieces) {                                              // Not the card's fault, and the drive's own figures stay on the page.
        const auto known=own;drop();
        tell(to,Facts::NoMemory,0,&known);return;
    }
    using lookout::drives::Distinct;
    things=new(pieces->things) Distinct(reinterpret_cast<uint32_t*>(pieces->things+sizeof(Distinct)),Distinct::slots);
    route=reinterpret_cast<lookout::drives::Route*>(pieces->route);piece=pieces->piece;
    reader=new(pieces->reader) lookout::drives::Reader(*things);reader->route(route,&watchlist);reader->clear();
    reading=number;readingFor=to;part=0;piecesRead=longest=0;began=millis();
    tell(to,Facts::Reading,0,&own);
}
// The figures to show: the drive's own when it left some, or else what has been counted so far.
static lookout::drives::Summary figures() {return own.recorded?own:reader->summary();}
// One piece a pass of the card's task, so the writers and the display have the bus between them.
// The track first: it is small, and the time and the distance are then on the page at once.
static void step() {
    if(!fileOpen) {
        while(part<2 && !(found&(1<<part)))++part;
        if(part==2) {
            const auto sum=reader->summary();const uint32_t to=readingFor;
            Serial.printf("DRIVE,read_bytes=%llu,took_ms=%lu,pieces=%lu,longest_ms=%lu,rows=%lu,points=%lu,passed_over=%lu,networks=%lu,devices=%lu,way_points=%u,marks=%u,psram_free=%u\n",static_cast<unsigned long long>(done),
                          static_cast<unsigned long>(millis()-began),static_cast<unsigned long>(piecesRead),static_cast<unsigned long>(longest),static_cast<unsigned long>(reader->rows()),static_cast<unsigned long>(reader->points()),
                          static_cast<unsigned long>(reader->strange()),static_cast<unsigned long>(sum.networks),static_cast<unsigned long>(sum.devices),static_cast<unsigned>(route->pointCount),static_cast<unsigned>(route->markCount),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
            const auto known=figures();tell(to,Facts::Ready,100,&known,true);drop();return;
        }
        if(!open(reading,part?"Sightings.csv":"Track.gpx",FA_READ)){const uint32_t to=readingFor;drop();tell(to,Facts::Failed);return;}
        return;
    }
    const uint32_t at=millis();UINT got=0;
    if(f_read(file,piece,pieceBytes,&got)!=FR_OK){const uint32_t to=readingFor;drop();tell(to,Facts::Failed);return;}
    longest=std::max(longest,static_cast<uint32_t>(millis()-at));++piecesRead;done+=got;
    if(part)reader->sightings(piece,got);else reader->track(piece,got);
    if(got<pieceBytes){closeFile();reader->fileDone();++part;}
    static uint32_t toldAt=0;
    if(millis()-toldAt>=1000){toldAt=millis();const auto sum=figures();tell(readingFor,Facts::Reading,total?static_cast<uint8_t>(std::min<uint64_t>(99,done*100/total)):0,&sum);}
}
static void service() {
    if(!guard || !file)return;
    write();
    xSemaphoreTake(guard,portMAX_DELAY);
    const int number=wanted;const uint32_t to=asked;const bool track=trackAsked;
    xSemaphoreGive(guard);
    static uint32_t answered=0;
    if(number<0){if(reading>=0)drop();return;}                 // The page has been left.
    // The loop has handed the map's room over before it asked: the drive is read in it.
    if(to!=answered){answered=to;start(number,to,track);return;}
    if(reading>=0)step();
}
// From the loop: what the page asks, and what is known so far for that asking.
static void poll(lookout::LookoutApp& screen,bool busy) {
    if(!guard || !file || !drawn)return;
    static uint32_t shown=0,asking=0,lastAsk=0;static bool open=false;
    const int number=screen.driveWanted();
    const uint32_t ask=screen.files().driveAsked();
    if(number<0)open=false;
    else if((!open || ask!=lastAsk) && !busy){open=true;lastAsk=ask;++asking;}   // The current frame first: the screen and the card share one bus.
    Facts now;bool moved=false;
    xSemaphoreTake(guard,portMAX_DELAY);
    wanted=open?number:-1;asked=asking;trackAsked=screen.files().wantsTrack();
    // Not while a frame is being drawn: the page draws from the loop's copy of the way.
    if(open && !busy && factsFor==asking && factsMoved!=shown){
        shown=factsMoved;now=facts;moved=true;
        if(handedAny){*drawn=*handed;now.route=drawn;}
    }
    xSemaphoreGive(guard);
    if(moved)screen.filesDrive(now);
}
}
static void task(void*) {
    uint32_t told=0,toldWritten=0,toldClosed=0,toldRefused=0;
    for(;;) {
        Sink::settleLoss();
        cardlist::service();
        ::maprun::letGo();
        savedDriveLook();
        drivefacts::service();
        ::uploads::cardService();
        ::uploadkeys::cardService();
        ::cardholds::cardService();
        ::cardput::cardService();
#ifdef LOOKOUT_CARD_CHECK
        ::cardcheck::service();
#endif
        ::ownwatch::cardService();
        vendorLookup::service();
        if(owner->service(millis()).did==lookout::StorageOwner::Did::Synced) {
            // Only the producer lock is needed here. The sync has already returned.
            xSemaphoreTake(lock,portMAX_DELAY);
            matchSyncedThrough=owner->appendedBytes()-static_cast<uint32_t>(owner->waiting()+owner->unsynced());
            xSemaphoreGive(lock);
        }
        if(recOwner) {
            recOwner->service(millis());
            // A recording that has stopped: once its last line is on the card the file is closed,
            // which gives back the memory an open file holds. The next recording gets a new file.
            static uint32_t lastCloseTry=0;
            if(recClosing && millis()-lastCloseTry>=1000){
                lastCloseTry=millis();
                if(recOwner->finish(lastCloseTry)){recSink.finishFile();recClosing=false;}
            }
        }
        if(trackOwner) {
            trackOwner->service(millis());
            constexpr size_t footerBytes=sizeof lookout::gpx::footer-1;
            if(trackClosing && trackFooterPending &&
               trackOwner->waiting()+trackOwner->unsynced()+footerBytes<=trackOwner->capacity()) {
                if(trackOwner->append(lookout::gpx::footer,footerBytes))trackFooterPending=false;
            }
            static uint32_t lastTrackClose=0;
            if(trackClosing && !trackFooterPending && millis()-lastTrackClose>=1000){
                lastTrackClose=millis();
                if(trackOwner->finish(lastTrackClose)){trackSink.finishFile();trackClosing=false;}
            }
        }
        if(journalOwner)journalOwner->service(millis());
        if(nodesOwner) {
            nodesOwner->service(millis());
            static uint32_t toldNodeLog=0;static uint32_t toldBytes=0;
            if(nodesOwner->writtenBytes()!=toldBytes && millis()-toldNodeLog>=60000) {    // Counts only.
                toldNodeLog=millis();toldBytes=nodesOwner->writtenBytes();
                Serial.printf("NODELOG,written=%lu,dropped=%lu,errors=%lu,restarts=%lu,files=%lu\n",static_cast<unsigned long>(toldBytes),static_cast<unsigned long>(nodesOwner->droppedRecords()),
                              static_cast<unsigned long>(nodesOwner->errors()),static_cast<unsigned long>(nodesOwner->restarts()),static_cast<unsigned long>(nodesSink.files));
            }
        }
        {
            static uint32_t toldSd=0,toldBlocks=0;
            const uint32_t blocks=sdAccepted.load()+sdCrcRejected.load()+sdWriteRejected.load()+sdOtherResponse.load();
            if(blocks!=toldBlocks && millis()-toldSd>=30000) {                            // Counts only.
                toldSd=millis();toldBlocks=blocks;
                Serial.printf("SDRESP,resend=%d,accepted=%lu,crc_rejected=%lu,write_rejected=%lu,other=%lu\n",LOOKOUT_SD_RESEND_ON,
                              static_cast<unsigned long>(sdAccepted.load()),static_cast<unsigned long>(sdCrcRejected.load()),
                              static_cast<unsigned long>(sdWriteRejected.load()),static_cast<unsigned long>(sdOtherResponse.load()));
                Serial.printf("SDSTEP,busy_before=%lu,count_refused=%lu,busy_after=%lu,status_bad=%lu,stop_refused=%lu,command_refused=%lu,block_refused=%lu\n",
                              static_cast<unsigned long>(sdStep[1].load()),static_cast<unsigned long>(sdStep[2].load()),static_cast<unsigned long>(sdStep[3].load()),
                              static_cast<unsigned long>(sdStep[4].load()),static_cast<unsigned long>(sdStep[5].load()),static_cast<unsigned long>(sdStep[6].load()),
                              static_cast<unsigned long>(sdStep[7].load()));
                Serial.printf("SDSTATUS,asked=%lu,unclean=%lu,last_said=0x%02lX,last_status=0x%08lX\n",static_cast<unsigned long>(sdStatusAsked.load()),
                              static_cast<unsigned long>(sdStatusUnclean.load()),static_cast<unsigned long>(sdStatusLastSaid.load()),static_cast<unsigned long>(sdStatusLastResp.load()));
            }
        }
        capture::service();
        if(channelsOwner) {
            channelsOwner->service(millis());
            static uint32_t toldChannelLog=0;static uint32_t toldChannelBytes=0;
            if(channelsOwner->writtenBytes()!=toldChannelBytes && millis()-toldChannelLog>=60000) {    // Counts only.
                toldChannelLog=millis();toldChannelBytes=channelsOwner->writtenBytes();
                Serial.printf("CHANLOG,written=%lu,dropped=%lu,errors=%lu,restarts=%lu,files=%lu\n",static_cast<unsigned long>(toldChannelBytes),
                              static_cast<unsigned long>(channelsOwner->droppedRecords()),static_cast<unsigned long>(channelsOwner->errors()),
                              static_cast<unsigned long>(channelsOwner->restarts()),static_cast<unsigned long>(channelsSink.files));
            }
        }
        if(clientsOwner) {
            clientsOwner->service(millis());
            static uint32_t toldClientLog=0;static uint32_t toldClientBytes=0;
            if(clientsOwner->writtenBytes()!=toldClientBytes && millis()-toldClientLog>=60000) {    // Counts only.
                toldClientLog=millis();toldClientBytes=clientsOwner->writtenBytes();
                Serial.printf("CLIENTLOG,client_lines=%lu,probe_lines=%lu,written=%lu,dropped=%lu,errors=%lu,restarts=%lu,files=%lu\n",
                              static_cast<unsigned long>(clientLines),static_cast<unsigned long>(probeLines),static_cast<unsigned long>(toldClientBytes),
                              static_cast<unsigned long>(clientsOwner->droppedRecords()),static_cast<unsigned long>(clientsOwner->errors()),
                              static_cast<unsigned long>(clientsOwner->restarts()),static_cast<unsigned long>(clientsSink.files));
            }
        }
        if(coverageOwner) {
            coverageOwner->service(millis());
            static uint32_t toldAt=0;
            if(millis()-toldAt>=30000) {
                toldAt=millis();
                const auto own=coverageSink.firstFault(),rec=recSink.firstFault();
                Serial.printf("COVERAGE,written=%lu,dropped=%lu,errors=%lu,restarts=%lu,synced_file_bytes=%llu,fault_stage=%u,fault_errno=%d,rec_fault_stage=%u,rec_fault_errno=%d\n",
                    static_cast<unsigned long>(coverageOwner->writtenBytes()),
                    static_cast<unsigned long>(coverageOwner->droppedRecords()),
                    static_cast<unsigned long>(coverageOwner->errors()),
                    static_cast<unsigned long>(coverageOwner->restarts()),
                    static_cast<unsigned long long>(coverageSink.output.syncedBytes()),
                    own.fault.stage,own.fault.error,rec.fault.stage,rec.fault.error);
            }
        }
        if(journal && (journal->closed()!=toldClosed || journal->refused()!=toldRefused)) {
            toldClosed=journal->closed();toldRefused=journal->refused();
            Serial.printf("JRNL,windows_opened=%lu,windows_closed=%lu,passes=%lu,no_room=%lu,files=%lu,written=%lu,dropped=%lu,errors=%lu,card=%d\n",
                          static_cast<unsigned long>(journal->opened()),static_cast<unsigned long>(toldClosed),static_cast<unsigned long>(journal->passesWritten()),
                          static_cast<unsigned long>(toldRefused),static_cast<unsigned long>(journalSink.files),static_cast<unsigned long>(journalOwner->writtenBytes()),
                          static_cast<unsigned long>(journalOwner->droppedRecords()),static_cast<unsigned long>(journalOwner->errors()),cardMounted.load());
        }
        // Counts only, when a line was taken or reached the card: nothing of what was matched goes to the serial port.
        if(lines!=told || owner->writtenBytes()!=toldWritten) {
            told=lines;toldWritten=owner->writtenBytes();
            Serial.printf("LOG,lines=%lu,files=%lu,written=%lu,dropped=%lu,errors=%lu,card=%d,short_asked=%lu,short_silent=%lu,stack_left=%u\n",static_cast<unsigned long>(told),static_cast<unsigned long>(sink.files),
                          static_cast<unsigned long>(toldWritten),static_cast<unsigned long>(owner->droppedRecords()),static_cast<unsigned long>(owner->errors()),cardMounted.load(),static_cast<unsigned long>(shortAsked),static_cast<unsigned long>(shortSilent),
                          static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        }
        // Each short question asked of the slot while no card is mounted, and each time the
        // card is mounted or let go, so that a mount no question led to is on the line too: counts only.
        {
            static uint32_t toldAsked=0;static bool toldMounted=false;const bool mountedNow=cardMounted.load();
            if(shortAsked!=toldAsked || mountedNow!=toldMounted) {
                toldAsked=shortAsked;toldMounted=mountedNow;
                Serial.printf("CARD,short_asked=%lu,short_silent=%lu,short_half=%lu,mounted=%d\n",static_cast<unsigned long>(shortAsked),static_cast<unsigned long>(shortSilent),static_cast<unsigned long>(shortHalf),mountedNow);
            }
        }
        ::metbefore::cardService();
        ::maprun::cardService();                             // Last: the writers have had their turn.
        ::uploads::cardWait();                               // 50 ms, or sooner when an upload run asks for the card.
    }
}
#if defined(LOOKOUT_DEVICE_LOG_DUMP) || defined(LOOKOUT_DEVICE_WARDRIVE_CHECK)
#include "bench_dump.h"
#endif
static bool begin() {
    uint8_t* const ring=static_cast<uint8_t*>(heap_caps_malloc(ringBytes,MALLOC_CAP_SPIRAM));
    lock=xSemaphoreCreateMutex();cardlist::guard=xSemaphoreCreateMutex();
    vendorLookup::requests=xQueueCreate(1,sizeof(uint64_t));
    vendorLookup::results=xQueueCreate(1,sizeof(lookout::vendor::Result));
    if(!ring || !lock || !cardlist::guard)return false;
    if(!drivefacts::begin())Serial.println("DRIVE,ready=0");
    ::metbefore::begin();
    SPI.begin(WsC5_35::LCD_SCLK,WsC5_35::LCD_MISO,WsC5_35::LCD_MOSI);
    // Each owner carries an 8 KB working buffer. In external memory, which this chip's card
    // driver can write from directly: three of them in internal memory was 25 KB.
    auto make=[](uint8_t* room,Sink& to,size_t bytes=ringBytes) -> lookout::StorageOwner* {
#ifdef LOOKOUT_BENCH_OWNER_INTERNAL
        // Bench only: the owner, and with it the 8 KB block each write is sent from, in internal
        // memory, to see what the card's write errors owe to that block living in external memory.
        void* at=heap_caps_aligned_alloc(alignof(lookout::StorageOwner),sizeof(lookout::StorageOwner),&to==static_cast<Sink*>(&recSink)?MALLOC_CAP_INTERNAL:MALLOC_CAP_SPIRAM);
#else
        void* at=heap_caps_aligned_alloc(alignof(lookout::StorageOwner),sizeof(lookout::StorageOwner),MALLOC_CAP_SPIRAM);
#endif
        return at?new(at) lookout::StorageOwner(room,bytes,to):nullptr;
    };
    owner=make(ring,sink);
    if(!owner)return false;
    // No header, no recording: a file without its two opening lines is not a wardriving file.
    const bool headed=skateboard::core::wigle::header(recHeader,sizeof recHeader,"lookout","ws-c5-35","LOOKOUT")>0;
    uint8_t* const recRing=static_cast<uint8_t*>(heap_caps_malloc(lookout::recordingQueueBytes,MALLOC_CAP_SPIRAM));   // See src/ride_capacity.h.
    recLock=xSemaphoreCreateMutex();
    if(headed && recRing && recLock)recOwner=make(recRing,recSink,lookout::recordingQueueBytes);
    Serial.printf("REC,ready=%d,header_bytes=%u\n",recOwner!=nullptr,static_cast<unsigned>(strlen(recHeader)));
    uint8_t* const journalRing=static_cast<uint8_t*>(heap_caps_malloc(ringBytes,MALLOC_CAP_SPIRAM));
    journalLock=xSemaphoreCreateMutex();
    if(journalRing && journalLock && (journalOwner=make(journalRing,journalSink))) {
        lookout::WindowJournal::Settings settings;settings.windowMs=LOOKOUT_JOURNAL_WINDOW_MS;
        static lookout::WindowJournal windows(journalAppend,nullptr,settings);
        // Window numbers must differ from one start to the next, and there is no clock or counter
        // that survives a restart: a number drawn at start stands in. Two starts can draw the same.
        windows.base(esp_random()%60000u+1);
        journal=&windows;
    }
    auto* coverageRing=static_cast<uint8_t*>(heap_caps_malloc(ringBytes,MALLOC_CAP_SPIRAM));
    if(coverageRing)coverageOwner=make(coverageRing,coverageSink);
    // A line a node every ten seconds: 32 nodes are under 4 KB a time.
    constexpr size_t nodesRingBytes=16*1024;
    if(auto* nodesRing=static_cast<uint8_t*>(heap_caps_malloc(nodesRingBytes,MALLOC_CAP_SPIRAM)))nodesOwner=make(nodesRing,nodesSink,nodesRingBytes);
    // A line of about ninety bytes when a device is first heard or changes: a busy street is a few a second.
    constexpr size_t clientsRingBytes=32*1024;
    // A line for each channel of each node every ten seconds: 32 nodes are under 4 KB a time.
    if(auto* channelsRing=static_cast<uint8_t*>(heap_caps_malloc(clientsRingBytes,MALLOC_CAP_SPIRAM)))channelsOwner=make(channelsRing,channelsSink,clientsRingBytes);
    {   // The capture: 256 KB between the listener and this task, 128 KB queued for the card.
        constexpr size_t frameRingBytes=256*1024,captureQueueBytes=128*1024;
        lookout::pcap::fileHeader(capture::fileHeader);capture::sink.headerBytes=sizeof capture::fileHeader;
        auto* frameRoom=static_cast<uint8_t*>(heap_caps_malloc(frameRingBytes,MALLOC_CAP_SPIRAM));
        auto* queueRoom=static_cast<uint8_t*>(heap_caps_malloc(captureQueueBytes,MALLOC_CAP_SPIRAM));
        void* ringRoom=heap_caps_aligned_alloc(alignof(lookout::FrameRing),sizeof(lookout::FrameRing),MALLOC_CAP_SPIRAM);
        void* joinRoom=heap_caps_aligned_alloc(alignof(lookout::pcap::JoinedSink),sizeof(lookout::pcap::JoinedSink),MALLOC_CAP_SPIRAM);
        void* ownerRoom=heap_caps_aligned_alloc(alignof(lookout::StorageOwner),sizeof(lookout::StorageOwner),MALLOC_CAP_SPIRAM);
        if(frameRoom && queueRoom && ringRoom && joinRoom && ownerRoom) {
            capture::ring=new(ringRoom) lookout::FrameRing(frameRoom,frameRingBytes);
            capture::joined=new(joinRoom) lookout::pcap::JoinedSink(capture::sink);
            capture::owner=new(ownerRoom) lookout::StorageOwner(queueRoom,captureQueueBytes,*capture::joined);
        }
    }
    {
        void* a=heap_caps_aligned_alloc(alignof(lookout::ClientMarks),sizeof(lookout::ClientMarks),MALLOC_CAP_SPIRAM);
        void* b=heap_caps_aligned_alloc(alignof(lookout::ClientMarks),sizeof(lookout::ClientMarks),MALLOC_CAP_SPIRAM);
        auto* clientsRing=static_cast<uint8_t*>(heap_caps_malloc(clientsRingBytes,MALLOC_CAP_SPIRAM));
        if(a && b && clientsRing){clientMarks=new(a) lookout::ClientMarks;probeMarks=new(b) lookout::ClientMarks;clientsOwner=make(clientsRing,clientsSink,clientsRingBytes);}
    }
    // A point is about a hundred bytes and comes at most once a second: minutes of room while the card is away.
    constexpr size_t trackRingBytes=16*1024;
    auto* trackRing=static_cast<uint8_t*>(heap_caps_malloc(trackRingBytes,MALLOC_CAP_SPIRAM));
    trackSink.onNewFile=trackCloseEarlier;
    if(trackRing)trackOwner=make(trackRing,trackSink,trackRingBytes);
    return xTaskCreate(task,"matchlog",8192,nullptr,2,nullptr)==pdPASS;   // About 2.5 KB used with the card writing; listing the folder for FILES wants more.
}
}
#include <esp_heap_caps.h>
#include <new>
[[maybe_unused]] static lookout::LookoutApp& theScreen() {return *screenAt;}
[[maybe_unused]] static skateboard::Application& theApp() {return *screenAt;}
[[maybe_unused]] static skateboard::Runtime& theRuntime() {return *runtimeAt;}
// What is learnt beside the tables, for an alert's page: what drones say of themselves, and whether a tag comes along.
namespace seen {
static lookout::DroneFacts* drones=nullptr;static lookout::TagPlaces* places=nullptr;
static std::atomic<lookout::DroneRelay*> up{nullptr};
static void begin() {
    if(void* room=heap_caps_aligned_alloc(8,sizeof(lookout::DroneFacts),MALLOC_CAP_SPIRAM))drones=new(room) lookout::DroneFacts;
    if(void* room=heap_caps_aligned_alloc(8,sizeof(lookout::TagPlaces),MALLOC_CAP_SPIRAM))places=new(room) lookout::TagPlaces;
    if(drones)skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,size_t size){
        const uint32_t now=millis();
        drones->heard(address,messages,size,now);
        if(auto* relay=up.load(std::memory_order_acquire))relay->heard(address,messages,size,now);
    };
}
// In the loop, as this board becomes a node of one that manages and as it stops: what its own radios hear a drone say is kept for that
// board too (nodes::handDrones), about a kilobyte, made the first time and only if the memory is there. What that board says is not kept.
static void handUp(bool on) {
    static lookout::DroneRelay* made=nullptr;
    if(on && !made)if(void* room=heap_caps_malloc(sizeof(lookout::DroneRelay),MALLOC_CAP_SPIRAM))made=new(room) lookout::DroneRelay(lookout::DroneRelay::handOldMs);
    if(!on && made)made->clear();
    up.store(on?made:nullptr,std::memory_order_release);
}
// On the Bluetooth scan's task, for each tag on the list that a pass hears; and in the loop, for one on the holder's own list, which the table no longer asks of.
static bool cameAlong(void*,const lookout::recon::DeviceRow& r) {
    if(!places)return false;
    const skateboard::gps::Position p=place::now();
    return places->heard(r.address,millis(),p.fix,p.latitude,p.longitude);
}
}
// Allocate the strip and the handheld where the build asks, then build the run loop over them.
static bool createLateObjects() {
    const size_t pixels=480*LOOKOUT_STRIP_ROWS;
    stripAt=static_cast<uint16_t*>(heap_caps_malloc(pixels*sizeof(uint16_t),MALLOC_CAP_INTERNAL));
    void* room=heap_caps_aligned_alloc(8,sizeof(lookout::LookoutApp),MALLOC_CAP_SPIRAM);
    if(!stripAt || !room)return false;
    void* trackerRoom=heap_caps_aligned_alloc(8,sizeof(lookout::NetworkTracker),MALLOC_CAP_SPIRAM);
    if(!trackerRoom)return false;
#ifdef LOOKOUT_WATCH_TEST
    memcpy(watchEntries,lookout::watchdata::entries,sizeof lookout::watchdata::entries);
    watchtest::begin();
#endif
    ::ownwatch::begin(watchlist);
    trackerAt=new(trackerRoom) lookout::NetworkTracker;trackerAt->watch(&watchlist);trackerAt->alertAgainAfter(LOOKOUT_ALERT_AGAIN_MINUTES);
    lookout::LookoutFeeds feeds{&trackerAt->store(),&trackerAt->pins(),nullptr,nullptr,&watchlist};
    // The family of every entry, in the watchlist's own order: the vetted makers (from the
    // generated list), then the Bluetooth entries and the names (by their labels). The two
    // spare slots of the test mode are in none.
    {
        static uint8_t families[watchShipped+1+bleShipped+1+lookout::nameWatchShipped];
        size_t at=0;
        for(size_t i=0;i<watchShipped;++i)families[at++]=lookout::watchdata::families[i];
        for(size_t i=watchShipped;i<watchlist.count;++i)families[at++]=lookout::family::Other;
        for(size_t i=0;i<watchlist.bleCount;++i)families[at++]=i<bleShipped?lookout::family::ofLabel(watchlist.ble[i].label):lookout::family::Other;
        for(size_t i=0;i<lookout::nameWatchShipped;++i)families[at++]=lookout::family::ofLabel(lookout::nameWatchShippedEntries[i].label);
        feeds.families=families;feeds.familyCount=at;
        // What each vetted maker makes; the Bluetooth and name entries say it in their labels.
        static uint8_t kinds[sizeof families]={};
        for(size_t i=0;i<watchShipped;++i)kinds[i]=lookout::watchdata::kinds[i];
        feeds.kinds=kinds;
    }
    if(void* probeRoom=heap_caps_aligned_alloc(8,sizeof(lookout::ProbeTracker),MALLOC_CAP_SPIRAM)) {
        probeTrackerAt=new(probeRoom) lookout::ProbeTracker;probeTrackerAt->watch(&watchlist);probeTrackerAt->alertAgainAfter(LOOKOUT_ALERT_AGAIN_MINUTES);
        feeds.probes=&probeTrackerAt->store();
    }
    // Tried against no list as it is made: the pages try the holder's own on it, once a table (src/told_things.h).
    if(void* clientRoom=heap_caps_aligned_alloc(8,sizeof(skateboard::core::ClientTracker),MALLOC_CAP_SPIRAM)) {
        clientTrackerAt=new(clientRoom) skateboard::core::ClientTracker;
        feeds.clients=&clientTrackerAt->store();
    }
    void* deviceRoom=heap_caps_aligned_alloc(8,sizeof(lookout::DeviceTracker),MALLOC_CAP_SPIRAM);
    if(!deviceRoom)return false;
    deviceTrackerAt=new(deviceRoom) lookout::DeviceTracker;deviceTrackerAt->watch(&watchlist);deviceTrackerAt->alertAgainAfter(LOOKOUT_ALERT_AGAIN_MINUTES);
    feeds.devices=&deviceTrackerAt->store();feeds.devicePins=&deviceTrackerAt->pins();
    seen::begin();feeds.drones=seen::drones;feeds.tagPlaces=seen::places;feeds.cameAlong=seen::cameAlong;feeds.metBefore=metbefore::ask;
    feeds.air=&airFound;
    deviceTrackerAt->onStaying(seen::cameAlong,nullptr);
    skateboard::core::probeKnown()=lookout::flockProbe;              // Both before any radio starts.
    screenAt=new(room) lookout::LookoutApp(input,board.initialScreen,feeds);
    busy::begin();busy::beginDevices();
    if(busy::at)screenAt->channelSource(busy::of,nullptr);
    c5::WifiScan::moreDevices(takeDevicesAndAir);
    alignas(skateboard::Runtime) static uint8_t runtimeRoom[sizeof(skateboard::Runtime)];
    runtimeAt=new(runtimeRoom) skateboard::Runtime(*screenAt,board.initialScreen,stripAt,pixels,LOOKOUT_STRIP_ROWS);
    return true;
}
static skateboard::ScreenCatalog<> catalog;
static skateboard::ThemeRegistry<> themes;





#ifdef LOOKOUT_DEVICE_SCAN_BENCH
#include "bench_scan.h"
#endif


// The battery, from the board's power chip, every ten seconds: for the header's symbol and
// the low-battery notice, and one PWR line a minute on the serial port.
#include <board/ws_c5_35/ws_c5_35_battery.h>
static void reportPower() {
    static uint32_t last=0,lines=0;
    const uint32_t now=millis();
    static uint32_t accepted=0;
    const uint32_t requested=theScreen().acceptNodesRequests();
    if(last && now-last<10000 && requested==accepted)return;
    if(requested!=accepted){nodes::acceptCurrent();accepted=requested;}
    last=now;
    lookout::LookoutApp::Power power{};
    if(WsC5_35::Battery::present()) {                         // Also one that first answered some time after the start.
        if(!place::taskHandle)WsC5_35::Battery::refresh();    // Otherwise the bus task reads the gauge; these are its last readings.
        const bool cell=WsC5_35::Battery::batteryConnected();
        const int percent=WsC5_35::Battery::percent();
        power.battery=static_cast<int8_t>(cell && percent>=0?percent:-1);
        power.charging=WsC5_35::Battery::charging();power.external=WsC5_35::Battery::vbusPresent();
        if(lines++%6==0)Serial.printf("PWR,cell=%d,percent=%d,battery_mv=%u,charging=%d,usb=%d,usb_mv=%u,loop_stack_left=%u,internal_free=%u,internal_largest=%u,internal_low=%u\n",cell,percent,
                                      static_cast<unsigned>(WsC5_35::Battery::voltageMv()),power.charging,power.external,static_cast<unsigned>(WsC5_35::Battery::vbusMv()),
                                      static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                                      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    }
    {const auto b=c5::BleBridge::stats();power.bridge=static_cast<uint8_t>(!b.enabled?0:b.streaming?3:b.connected?2:1);}
    {
        const skateboard::gps::Position p=place::now();
        power.gps=p.heard;power.fix=p.fix?1:0;power.satellites=p.satellites;power.inView=p.inView;
        power.gpsDated=p.dated;power.latitude=p.latitude;power.longitude=p.longitude;
    }
    power.card=static_cast<int8_t>(matchlog::cardMounted?1:!matchlog::sink.started && !matchlog::journalSink.started && !matchlog::recSink.started && !matchlog::coverageSink.started && !matchlog::trackSink.started?-1:0);   // Unknown until mount is attempted; FILES can mount before any writer starts.
    power.cardError=matchlog::cardHealth.state()==skateboard::core::StorageHealth::State::Error;
    power.memoryFreeKb=static_cast<uint16_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)/1024);
    power.nodesOn=theScreen().settings().nodes();power.nodes=nodes::on?nodes::count():0;
    power.nodesMissing=nodes::on && nodes::missing();
    power.managerNear=nodes::on && nodes::managerNear();
    power.nodeScan=nodes::on?nodes::scanState():lookout::NodeScanState::Unknown;
    if(scansStartedAt && millis()-scansStartedAt>scanStartTimeoutMs) {
        if(!c5::WifiScan::passes() && !wifiPassFailed.exchange(true))Serial.println("SCAN,start=timed_out");
        if(!c5::BleScan::passes() && !blePassFailed.exchange(true))Serial.printf("BLE,start=timed_out,health=%d\n",static_cast<int>(c5::BleScan::health()));
    }
    // Retry a refused scan task as well as a failed host or allocation. A start
    // dedicated to uploads has no scanner to restart.
    if(const auto health=c5::BleScan::health();scansStartedAt &&
       (health==c5::BleScan::Health::NotStarted || health==c5::BleScan::Health::NoMemory || health==c5::BleScan::Health::NoHost)) {
        static uint8_t restarts=0;static uint32_t triedAt=0;
        if(!blePassFailed.exchange(true))Serial.println(health==c5::BleScan::Health::NotStarted?"BLE,start=refused":health==c5::BleScan::Health::NoMemory?"BLE,start=no_memory":"BLE,start=no_host");
        if(restarts<3 && millis()-triedAt>=30000) {
            triedAt=millis();++restarts;
            const bool again=c5::BleScan::start();
            Serial.printf("BLE,restart=%u,started=%d,internal_free=%u\n",restarts,again,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
        }
    }
    power.wifiFailed=wifiPassFailed.load();power.bleFailed=blePassFailed.load();
    power.wifiPasses=c5::WifiScan::passes();
    // Saved and dropped since start, from every source, and which source has dropped most.
    {
        struct {const char* name;uint32_t saved,dropped,unbalanced;} from[4]={
            {"NETWORKS",trackerAt->saved(),trackerAt->lostToRoom(),trackerAt->unbalanced()},
            {"PROBES",probeTrackerAt?probeTrackerAt->saved():0,probeTrackerAt?probeTrackerAt->lostToRoom():0,probeTrackerAt?probeTrackerAt->unbalanced():0},
            {"BLE",deviceTrackerAt->saved(),deviceTrackerAt->lostToRoom(),deviceTrackerAt->unbalanced()},
            {"CARD LOG",matchlog::lines,(matchlog::owner?matchlog::owner->droppedRecords():0)+airFound.logDropped(),0},
        };
        power.worstSource="";uint32_t worst=0;
        for(const auto& f:from){power.saved+=f.saved;power.dropped+=f.dropped;power.unbalanced+=f.unbalanced;if(f.dropped>worst){worst=f.dropped;power.worstSource=f.name;}}
    }
    power.blePasses=c5::BleScan::passes();
    theScreen().power(power,now);
    {   // Fleet's node figures, once a second.
        static uint32_t toldNodes=0;
        if(now-toldNodes>=1000) {
            toldNodes=now;
            // Which go and come, in external memory. Off, or a node itself with its nodes gone to the board that manages: nobody's comings.
            static lookout::NodeComings* comings=nullptr;static bool asked=false;static uint32_t taken=0;
            if(!asked) {
                asked=true;taken=theScreen().acceptNodesRequests();
                if(void* room=heap_caps_calloc(1,sizeof(lookout::NodeComings),MALLOC_CAP_SPIRAM))theScreen().followNodes(comings=new(room) lookout::NodeComings,true);
            }
            const uint32_t accepts=theScreen().acceptNodesRequests();
            if(comings && (accepts!=taken || !nodes::on || nodes::givenOver()))comings->clear();
            taken=accepts;
            auto* list=theScreen().fleetRosterBuffer();
            const size_t listed=nodes::on?nodes::diagnostics(list,lookout::mostNodes,theScreen().connections().selectedNode(),theScreen().fleetChannelSnapshot()):0;
            paired::run.mark(list,listed);
            theScreen().nodeDiagnostics(list,listed);
        }
    }
}

extern "C" const uint16_t boot_art_landscape[],boot_art_portrait[];

static void showBootArt() {
    const auto size=board.screen();
    const auto* pixels=size.width>size.height?boot_art_landscape:boot_art_portrait;
    for(int y=0;y<size.height;y+=LOOKOUT_STRIP_ROWS) {
        const int rows=std::min(LOOKOUT_STRIP_ROWS,size.height-y);
        std::copy_n(pixels+y*size.width,rows*size.width,stripAt);
        display.write({0,y,size.width,rows},stripAt);
    }
    place::backlight(theScreen().brightness());
}

static void startSound();
namespace keep {static void load();}
namespace nodes {static void makeKnown();}
// What each part of the start takes, from the free memory before and after it, and every
// minute how much is left and each task's unused stack. Counts only.
namespace memory {
static size_t internalBefore=0,psramBefore=0;
static void step(const char* part) {
    const size_t i=heap_caps_get_free_size(MALLOC_CAP_INTERNAL),p=heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    if(internalBefore || psramBefore)
        Serial.printf("MEMSTEP,part=%s,internal_taken=%ld,psram_taken=%ld,internal_free=%u,psram_free=%u\n",part,
                      static_cast<long>(internalBefore)-static_cast<long>(i),static_cast<long>(psramBefore)-static_cast<long>(p),unsigned(i),unsigned(p));
    else Serial.printf("MEMSTEP,part=%s,internal_total=%u,psram_total=%u,internal_free=%u,psram_free=%u\n",part,
                       unsigned(heap_caps_get_total_size(MALLOC_CAP_INTERNAL)),unsigned(heap_caps_get_total_size(MALLOC_CAP_SPIRAM)),unsigned(i),unsigned(p));
    internalBefore=i;psramBefore=p;
}
// The framework's own low mark for external memory is nought whatever happens: this memory joins
// the heap after the start, and the framework leaves such memory out of the sum on purpose
// (esp_heap_caps.h, heap_caps_get_minimum_free_size). So the least seen is kept here, looked at
// once a second and at each Wi-Fi pass; a dip shorter than that can be missed.
static std::atomic<uint32_t> psramLow{UINT32_MAX};
// Of internal memory only what the radios can use, which leaves out the 16 KB of the low-power part: MEM's
// `internal_free` has both, and stood at 11 KB with 1 left here. Its least is since the last MEM line.
static constexpr uint32_t radioCaps=MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA;
static std::atomic<uint32_t> radioLow{UINT32_MAX};
static uint32_t look() {
    const uint32_t radio=heap_caps_get_free_size(radioCaps);
    uint32_t least=radioLow.load();
    while(radio<least && !radioLow.compare_exchange_weak(least,radio)){}
    const uint32_t free=heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    uint32_t low=psramLow.load();
    while(free<low && !psramLow.compare_exchange_weak(low,free)){}
    return free;
}
static void report() {
    look();
    Serial.printf("MEM,internal_free=%u,internal_low=%u,internal_largest=%u,psram_free=%u,psram_low=%u,psram_largest=%u,radio_free=%u,radio_least=%u,radio_largest=%u\n",
                  unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
                  unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                  unsigned(psramLow.load()),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
                  unsigned(heap_caps_get_free_size(radioCaps)),unsigned(radioLow.exchange(UINT32_MAX)),unsigned(heap_caps_get_largest_free_block(radioCaps)));
    static auto* tasks=static_cast<TaskStatus_t*>(heap_caps_malloc(32*sizeof(TaskStatus_t),MALLOC_CAP_SPIRAM));   // Not in internal memory.
    if(!tasks)return;
    const UBaseType_t n=uxTaskGetSystemState(tasks,32,nullptr);
    Serial.print("TASKS");
    for(UBaseType_t k=0;k<n;++k)Serial.printf(",%s=%u",tasks[k].pcTaskName,unsigned(tasks[k].usStackHighWaterMark));
    Serial.println();
}
}
#include "turn_run.h"
void setup() {
    Serial.begin(115200);
    // Console output must never wait for a USB reader. A full queue may drop
    // diagnostics; touch, scans and detection must keep running unattended.
    Serial.setTxTimeoutMs(0);
    memory::step("start");
    nodes::makeKnown();
    uploadOnly=uploads::takeBootFlag();                        // Cleared as it is read: whatever happens next, the following start is Lookout's.
    updateOnly=nodeupdate::takeBootFlag();                     // The same for updating the nodes: everything upload-only leaves off is off here too.
    if(updateOnly)uploadOnly=true;
    boardOnly=selfupdate::takeBootFlag();                      // And for BOARD UPDATE.
    if(boardOnly)uploadOnly=true;
    chargeOnly=charge::takeFlag();                             // The same for CHARGE MODE.
    if(chargeOnly)uploadOnly=updateOnly=boardOnly=false;
    if(!chargeOnly && (!uploadOnly || updateOnly))paired::run.start();      // Before the node link: a handheld with a key says nothing without it.
    if(updateOnly)paired::run.takeOpen(!paired::run.board().pairedOnly());  // Nothing else says so in this start: a node with no key is updated too, as it must be to be given one.
    pinMode(WsC5_35::BOOT_BUTTON,INPUT_PULLUP);
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
    nodes::batteryBegin();
#endif
    // The board's own check of its parts can fail once after a reset (seen once, with a GPS on the
    // same bus). Sitting dark for ever is the worst answer: wait a moment and start again, up to
    // five times, counted in memory that a restart keeps. After that it stays as it is and says so
    // on the serial port, since with the expander missing the screen cannot be lit to say it.
    {
        static RTC_NOINIT_ATTR uint32_t failedStarts;static RTC_NOINIT_ATTR uint32_t failedStartsCheck;
        if(failedStartsCheck!=~failedStarts){failedStarts=0;failedStartsCheck=~failedStarts;}      // First power-up: the memory holds nothing yet.
        if (!board.begin()) {
            Serial.printf("board init failed,try=%lu\n",static_cast<unsigned long>(failedStarts+1));
            if(failedStarts<5){++failedStarts;failedStartsCheck=~failedStarts;delay(500);ESP.restart();}
            cellcharge::begin();                               // It charges all the same: not at what an older version left in the chip. loop() tries again.
            Serial.println("board init failed five times: staying here");
            return;
        }
        if(failedStarts)Serial.printf("board init passed after %lu failed starts\n",static_cast<unsigned long>(failedStarts));
        failedStarts=0;failedStartsCheck=~failedStarts;
    }
    cellcharge::begin();                                       // The power chip, and the rate it charges at, before anything else is started.
    // CHARGE MODE: the charge page alone, and none of what follows.
    if(chargeOnly){if(!charge::begin()){delay(300);ESP.restart();}return;}
    // The codec is set up over the bus the GPS shares, so before the GPS task starts reading it:
    // started the other way round, the codec failed to start on eight of ten starts with a
    // receiver attached, and the board was silent.
    startSound();
    place::begin();
    skateboard::setDragGainPercent(LOOKOUT_DRAG_GAIN);         // A frame takes a tenth of a second; long lists want fewer strokes.
    display.begin(board.rotation(),board.inverted);
    memory::step("board and display");
#ifdef LOOKOUT_WATCH_TEST
    std::copy(lookout::bleWatchShippedEntries,lookout::bleWatchShippedEntries+bleShipped,bleWatchEntries);
#endif
    if(!createLateObjects()){Serial.println("no memory for the handheld");return;}
    theScreen().files().enableFolders();
    memory::step("screen, tables and feeds");
    if(!theScreen().valid())return;
    if(!uploadOnly)turning::begin();
    keep::load();
    if(!uploadOnly)paired::begin();
    const int bootRotation=theScreen().portrait()?0:1;
    const bool rotated=bootRotation!=board.rotation();
    if(rotated){board.rotate(bootRotation);display.rotate(bootRotation);}
    showBootArt();
    const uint32_t artAt=millis();
    if(!catalog.add({1,exampleLabel,&theApp()}) || !themes.add({"slick","Slick",&skateboard::slick}))return;
#ifdef LOOKOUT_DEVICE_LOG_DUMP
    matchlog::dump();
#endif
#ifdef LOOKOUT_DEVICE_WARDRIVE_CHECK
    matchlog::checkWardrive();
#endif
    c5::WifiScan::tap(matchlog::everyFrame);                     // Capture and FIND share the listener's frames.
    if(matchlog::begin()) {
        // The capture's memory is made with the card writers: only then can the page offer it.
        if(matchlog::capture::ring)theScreen().captureSource(matchlog::capture::status,matchlog::capture::turn,nullptr);
        trackerAt->onMarked(matchlog::network,nullptr);
        if(probeTrackerAt)probeTrackerAt->onMarked(matchlog::prober,nullptr);
        theScreen().onOwnClient(matchlog::prober,nullptr);           // In the loop, for one of the holder's in CLIENTS: the line takes its turn as any other.
        deviceTrackerAt->onMarked(matchlog::device,nullptr);
    } else {
        // Nothing would carry a recording to the card: the drive is not offered.
        Serial.println("LOG,not_started");
        theScreen().disableDrive(false);
    }
#ifdef LOOKOUT_ALERT_TIMING_BENCH
    if(!matchlog::owner)trackerAt->onMarked([](void*,const lookout::recon::NetworkRow& row,uint16_t which) {
        matchlog::timingMatch(row,which);
    },nullptr);
#endif
    if(uploadOnly) {
        // Only the radio's driver, for joining a network: nothing listens and nothing scans.
        theScreen().disableDrive(true);
        WiFi.mode(WIFI_STA);
        c5::wifiKeepInMemory();                // Before any network is joined: its password is not written to the flash.
        Serial.printf("UPLOAD,only_mode=1,internal_free=%u,internal_largest=%u\n",static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
    } else {
    memory::step("card writers and capture");
    if(!beginWifiScan())wifiPassFailed.store(true);
    memory::step("wifi driver");
    spectrumlive::begin();radarlive::begin();
    Serial.printf("SCAN,start,active=%d,channel_ms=%d,tracker_bytes=%u,internal_free=%u\n",c5::WifiScan::active(),LOOKOUT_WIFI_SCAN_CHANNEL_MS,static_cast<unsigned>(sizeof(lookout::NetworkTracker)),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    if(!startBleScan()){blePassFailed.store(true);Serial.println("BLE,start=refused");}
    memory::step("bluetooth");
#ifdef LOOKOUT_DEVICE_SCAN_BENCH
    scanbench::run();                                            // Starts the scan task itself, part way through.
#else
#ifdef LOOKOUT_BENCH_WIFI_TX_QDBM
    // Bench only: the Wi-Fi transmitter turned down (quarter-dBm steps), to see what the card's
    // write errors owe to this board's own transmissions.
    Serial.printf("BENCH,wifi_tx_qdbm=%d,set=%d\n",LOOKOUT_BENCH_WIFI_TX_QDBM,esp_wifi_set_max_tx_power(LOOKOUT_BENCH_WIFI_TX_QDBM)==ESP_OK);
#endif
    if(!c5::WifiScan::start(5120))wifiPassFailed.store(true);      // It uses about 3 KB: 4 KB left 956 bytes at its lowest.
    scansStartedAt=millis()|1;
    memory::step("scan tasks");
#endif
    }
    // Radio tasks are running while the splash finishes its minimum display time.
    const uint32_t elapsed=millis()-artAt;
    if(elapsed<2000)delay(2000-elapsed);
    place::backlight(0);
    if(rotated)theRuntime().resize(board.screen());
    else theRuntime().start();
    memory::step("screen runtime");
}

#include "backlight_policy.h"
static lookout::BacklightPolicy backlight;

// Settings kept across a restart, in the chip's own small store. Written two seconds after the
// last change, so stepping a value up and up is one write. A layout number comes first: a
// build that keeps different settings starts from its defaults and does not misread these.
#include <Preferences.h>
#include <nvs.h>
#include "settings_storage.h"
#ifndef LOOKOUT_BUILD
#define LOOKOUT_BUILD "DEV"
#endif
// What the installer reads out of a built image before it is written: whose program this is, for which board,
// from which commit. A page that is told "handheld" and handed anything else can then tell (web/flasher).
extern const char imageMark[];
const char imageMark[]="LOOKOUT-IMAGE kind=handheld build=" LOOKOUT_BUILD;
namespace keep {
using namespace lookout::settings_storage;
static uint32_t savedRevision=0,seenRevision=0,changedAt=0;
constexpr uint32_t retryMs=10000;                    // Between tries of a save the flash refused.
// A read failure leaves the saved bytes unknown. A record of the wrong size or layout
// is replaceable on the next edit, just like an empty store. Neither triggers a write at boot.
enum class Record {Nothing,Unreadable,Damaged,Loaded};
template<class T> static Record record(const char* name,T& value,size_t& size) {
    size=0;nvs_handle_t handle;
    auto status=nvs_open("lookout",NVS_READONLY,&handle);
    if(status==ESP_OK){
        size=sizeof value;status=nvs_get_blob(handle,name,&value,&size);nvs_close(handle);
    }
    if(status==ESP_ERR_NVS_NOT_FOUND){size=0;return Record::Nothing;}
    if(status==ESP_ERR_NVS_INVALID_LENGTH)return Record::Damaged;
    if(status!=ESP_OK)return Record::Unreadable;
    return size?Record::Loaded:Record::Damaged;
}
static Record settingsState=Record::Unreadable,mineState=Record::Unreadable;
static Values previous{},kept{};
static size_t got=0;
static Record recoverSettings() {
    Saved saved{};
    const auto state=record("settings",saved,got);
    if(state!=Record::Loaded)return state;
    return decode(&saved,got,kept)?Record::Loaded:Record::Damaged;
}
// Keep late reads off the live controls. In particular a retry must never start a radio.
// Each setting occupies one byte. What is saved is what was kept, with every setting the owner has
// touched since the last save as the screen shows it now. Touched, not "different from the start":
// PASSIVE SCAN switched off and back on is a choice made, and a kept "off" must not come back over it
// at the next power-on (comparing with the start lost exactly that).
static uint8_t touched[sizeof(Values)]{};
// RESTORE DEFAULTS is a choice about every setting it puts back, also those that already showed the
// default because the kept record could not be read: "NODES + PHONE GO OFF" must hold at the next
// power-on (they came back). The four it leaves alone stay as they were.
static void noteTouched(const Values& shown,bool restored) {
    if(restored) {
        static constexpr size_t left[]={offsetof(Values,portrait),offsetof(Values,crew),offsetof(Values,crewMore),offsetof(Values,zone)};
        uint8_t was[sizeof left/sizeof left[0]];
        for(size_t i=0;i<sizeof was;++i)was[i]=touched[left[i]];
        memset(touched,1,sizeof touched);
        for(size_t i=0;i<sizeof was;++i)touched[left[i]]=was[i];
    }
    const auto* was=reinterpret_cast<const uint8_t*>(&previous);
    const auto* now=reinterpret_cast<const uint8_t*>(&shown);
    for(size_t i=0;i<sizeof shown;++i)if(now[i]!=was[i])touched[i]=1;
    previous=shown;
}
static Values merged(const Values& shown) {
    Values out=kept;
    const auto* now=reinterpret_cast<const uint8_t*>(&shown);
    auto* dst=reinterpret_cast<uint8_t*>(&out);
    for(size_t i=0;i<sizeof out;++i)if(touched[i])dst[i]=now[i];
    return out;
}
// What the owner took off the list while the kept list could not be read. One of these may be in the kept
// list, unseen: it is taken out of that too when it reads, or NOT MINE would be undone behind the owner's
// back and the device would go quiet again.
static uint8_t takenOff[lookout::MineList::most][6];static size_t takenOffCount=0;
static void noteMine(const lookout::MineList& list) {
    static lookout::MineList last;static uint32_t seen=0;
    if(list.revision()==seen)return;
    seen=list.revision();
    if(mineState==Record::Unreadable) {
        const auto& was=last.saved();
        for(size_t i=0;i<was.count;++i) {
            if(list.has(was.address[i]))continue;
            size_t at=0;while(at<takenOffCount && memcmp(takenOff[at],was.address[i],6))++at;
            if(at==takenOffCount && takenOffCount<lookout::MineList::most)memcpy(takenOff[takenOffCount++],was.address[i],6);
        }
        // Put back on since: no longer taken off.
        for(size_t at=0;at<takenOffCount;)if(list.has(takenOff[at]))memcpy(takenOff[at],takenOff[--takenOffCount],6);else ++at;
    }
    last=list;
}
static Record recoverMine() {
    lookout::MineList::Saved data;size_t size;
    const auto state=record("mine",data,size);
    if(state!=Record::Loaded)return state;
    lookout::MineList all;
    if(!all.load(&data,size))return Record::Damaged;
    for(size_t i=0;i<takenOffCount;++i)all.remove(takenOff[i]);
    auto& list=theScreen().alerts().mine();
    // What was kept comes first and stays whole. What was added on the screen while it could not be read
    // goes after it, as far as there is room; the rest is dropped, and said. The screen then holds the
    // kept list, so the owner sees it is full (LIST FULL on the detail page) and can take one off. Before,
    // a kept list with no room left was tried again for ever with nothing said.
    unsigned dropped=0;
    for(size_t i=0;i<list.count();++i)if(!all.add(list.saved().address[i]))++dropped;
    if(!list.load(&all.saved(),sizeof data))return Record::Unreadable;
    takenOffCount=0;
    if(dropped)Serial.printf("MINE,kept_full=1,dropped=%u\n",dropped);
    return Record::Loaded;
}
static void load() {
    settingsState=recoverSettings();
    const bool good=settingsState==Record::Loaded;
    if(good)theScreen().loadSettings(kept);
    previous=theScreen().settings().values();
    kept=previous;
    theScreen().version(LOOKOUT_BUILD);
    {uint8_t wifi[6]{},ble[6]{};if(esp_read_mac(wifi,ESP_MAC_WIFI_STA)==ESP_OK && esp_read_mac(ble,ESP_MAC_BT)==ESP_OK)theScreen().deviceAddress(wifi,ble);}
    savedRevision=seenRevision=theScreen().settings().revision();
    mineState=recoverMine();
    Serial.printf("MINE,loaded=%d,count=%u\n",mineState==Record::Loaded,static_cast<unsigned>(theScreen().alerts().mine().count()));
    Serial.printf("SETTINGS,loaded=%d,bytes=%u,build=%s\n",good,static_cast<unsigned>(got),LOOKOUT_BUILD);
    Serial.println(imageMark);
}
// The holder's own devices: saved when one is added or taken off, which is seldom.
static void mine() {
    // Saved only when the write is known to have been taken: a write refused is tried again ten seconds on,
  // and the list is not called saved meanwhile (it was, whatever the write said).
    static uint32_t saved=0,triedAt=0;static bool failed=false;
    const auto& list=theScreen().alerts().mine();
    noteMine(list);
    if(list.revision()==saved || (failed && millis()-triedAt<retryMs))return;
    const uint32_t revision=list.revision();
    Preferences store;
    if(mineState==Record::Unreadable)mineState=recoverMine();
    const bool ok=mineState!=Record::Unreadable && store.begin("lookout",false) && store.putBytes("mine",&list.saved(),sizeof list.saved())==sizeof list.saved();
    store.end();
    failed=!ok;triedAt=millis();if(ok)saved=revision;
    Serial.printf("MINE,saved=%d,count=%u\n",ok,static_cast<unsigned>(list.count()));
}
static void step() {
    mine();
    const uint32_t revision=theScreen().settings().revision();
    if(revision!=seenRevision) {
        static uint32_t seenRestores=0;
        const uint32_t restores=theScreen().settings().restores();
        seenRevision=revision;changedAt=millis();noteTouched(theScreen().settings().values(),restores!=seenRestores);seenRestores=restores;
    }
    static uint32_t triedAt=0;static bool failed=false;
    if(revision==savedRevision || millis()-changedAt<2000 || (failed && millis()-triedAt<retryMs))return;
    if(settingsState==Record::Unreadable)settingsState=recoverSettings();
    const auto shown=theScreen().settings().values();
    Saved saved{layout,merged(shown)};
    Preferences store;
    const bool ok=settingsState!=Record::Unreadable && store.begin("lookout",false) && store.putBytes("settings",&saved,sizeof saved)==sizeof saved;
    store.end();
    failed=!ok;triedAt=millis();
    if(ok){savedRevision=revision;kept=saved.values;previous=shown;memset(touched,0,sizeof touched);}                       // Not saved is not called saved: tried again ten seconds on.
    Serial.printf("SETTINGS,saved=%d,revision=%lu\n",ok,static_cast<unsigned long>(revision));
}
// PASSIVE SCAN: neither scan asks anything of what it hears (no probe requests, no scan
// requests), so fewer names are learnt. It is about the scans only. Applied when it changes,
// and once at the start.
static void radio() {
    static int applied=-1;static bool waiting=false;static int last=-1;static uint32_t askedAt=0,wifiTold=0,bleTold=0;
    const bool quiet=theScreen().settings().listenOnly();
    const bool wifiAsks=!quiet && LOOKOUT_WIFI_SCAN_ACTIVE,bleAsks=!quiet && LOOKOUT_BLE_SCAN_ACTIVE;
    if(applied!=(quiet?1:0)) {
        applied=quiet?1:0;
        // Each scan reads this before it next starts listening: the Wi-Fi scan before each channel, and the
        // Bluetooth scan ends the pass it is in to take it (the kit's wifi_scan.h and ble_scan.h).
        wifiTold=c5::WifiScan::active(wifiAsks);
        c5::BleScanConfig config;
        config.active=bleAsks;config.seconds=LOOKOUT_BLE_SCAN_SECONDS;config.window=LOOKOUT_BLE_SCAN_WINDOW;
        bleTold=c5::BleScan::configure(config);
        waiting=true;last=-1;askedAt=millis();
        Serial.printf("RADIO,passive_scan=%d,wifi_active=%d,ble_active=%d\n",quiet,wifiAsks,bleAsks);
    }
    // This reports the handheld only. Each request has a number because an earlier pass
    // may have used the same setting. Wait for both drivers to accept a start at least
    // that recent. After three seconds say which scan is waiting, paused or failed and
    // report changes until both have started. A pause alone proves nothing about the next scan.
    if(waiting) {
        const bool wifi=c5::WifiScan::takenUp(wifiTold),ble=c5::BleScan::takenUp(bleTold);
        const auto health=c5::BleScan::health();
        const bool down=health==c5::BleScan::Health::NoHost || health==c5::BleScan::Health::NoMemory;
        const int w=wifiPassFailed.load()?3:c5::WifiScan::held()?2:wifi?1:0;
        const int b=down || blePassFailed.load()?3:c5::BleScan::held()?2:ble?1:0;
        const uint32_t waited=millis()-askedAt;
        if(w==1 && b==1){waiting=false;Serial.printf("RADIO,taken_up=1,passive_scan=%d,ms=%lu,scope=handheld\n",quiet,static_cast<unsigned long>(waited));}
        else if(waited>=3000 && last!=4*w+b){
            last=4*w+b;
            constexpr const char* state[]={"waiting","applied","paused","failed"};
            Serial.printf("RADIO,taken_up=0,passive_scan=%d,wifi=%d,ble=%d,ms=%lu,wifi_state=%s,ble_state=%s,scope=handheld\n",
                          quiet,w==1,b==1,static_cast<unsigned long>(waited),state[w],state[b]);
        }
    }
}
// SCAN PLAN: how the scan shares its time between the channels. Given to the scan when it
// changes, CUSTOM's own figures with it. At the start EVEN is not given, so a build's own flags stand until
// it is changed.
static void dwell() {
    static int applied=-1,appliedOwn=-1;
#if LOOKOUT_WIFI_DWELL_FORCE>=0
    const uint8_t choice=static_cast<uint8_t>(LOOKOUT_WIFI_DWELL_FORCE%lookout::wifidwell::Count);
    const uint8_t custom=lookout::wifidwell::customDefault;const bool longStay=false;
#else
    const uint8_t custom=theScreen().settings().scanCustom();const bool longStay=theScreen().settings().scanLongStay();
    // The setting, unless a drive is being recorded at a car's speed: then BALANCE (src/scan_pace_auto.h).
    static lookout::wifidwell::OnTheMove move;static uint32_t looked=0;
    const uint32_t now=millis();
    if(now-looked>=1000){looked=now;const auto p=place::now();if(p.fix && p.ageMs<3000)move.at(p.latitude,p.longitude,now);}
    const uint8_t chosen=theScreen().settings().wifiDwell();
    const uint8_t choice=move.pace(chosen,matchlog::recording.load(std::memory_order_relaxed),now);
    paceInForce.store(choice,std::memory_order_relaxed);paceAuto.store(choice!=chosen,std::memory_order_relaxed);
#endif
    const int own=choice==lookout::wifidwell::Custom?custom|longStay<<8:0;
    if(applied==choice && appliedOwn==own)return;
    const bool first=applied<0;
    applied=choice;appliedOwn=own;
    if(first && choice==lookout::wifidwell::Even)return;
    const auto scan=lookout::wifidwell::scanFor(choice,custom,longStay);
    if(scan.planned)c5::WifiScan::scanPlan(lookout::wifidwell::plan(scan),scan.mostMs,scan.budgetMs);
    else c5::WifiScan::scanPace(scan.mostMs,scan.budgetMs,scan.parts);
    dwellApplied.store(choice,std::memory_order_relaxed);
    Serial.printf("RADIO,wifi_dwell=%s,most_ms=%u,budget_ms=%lu,parts=%u,planned=%d,every=%u/%u/%u/%u,on_the_move=%d\n",lookout::wifidwell::word(choice),static_cast<unsigned>(scan.mostMs),
                  static_cast<unsigned long>(scan.budgetMs),static_cast<unsigned>(scan.parts),scan.planned,static_cast<unsigned>(scan.every[0]),static_cast<unsigned>(scan.every[1]),
                  static_cast<unsigned>(scan.every[2]),static_cast<unsigned>(scan.every[3]),paceAuto.load(std::memory_order_relaxed));
}
}

// NODES: radio nodes sweep the Wi-Fi channels, and this board stays on the meeting channel to
// hear them, with its own radio left mostly to Bluetooth. What a node reports is held here
// until the next Wi-Fi pass and goes into that pass, once, as if this board had heard it then:
// once, so that a recording places it where the board was when it was reported and not along
// the road afterwards.
//
// A node says how it is (Hello) each time it comes to report; every Hello is answered with
// the channels that node should cover, so the channels are split afresh whenever a node
// comes or goes, and a node that restarts is put right at once.
#include "node_health.h"
#include "skateboard/core/node_link.h"
#include "esp32-c5/node_radio.h"
#ifdef LOOKOUT_DELIVERY_BENCH
#include "bench_delivery.h"
#endif
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
#include "battery_delivery.h"
#endif
#if defined(LOOKOUT_STAGGER_BENCH) || defined(LOOKOUT_AUTO_STAGGER_BENCH)
#include "fleet_stagger_bench.h"
#endif
namespace nodes {
namespace link=skateboard::core::nodelink;
constexpr size_t most=512,mostNodes=lookout::mostNodes;   // Networks held between passes; nodes taken at a time.
static_assert(mostNodes<=sizeof(uint8_t[37]),"a node needs a channel of the 37 to itself");
constexpr uint32_t keepMs=10000,goneMs=15000;      // How long a report may wait for a pass; how long a silent node counts.
constexpr uint8_t network=0;                       // Open: any Lookout node.
static constexpr auto& swept=lookout::NodeRotation::plain;   // Every channel a node may be asked for; how often each is in node_rotation.h.
struct Held {link::Network network;uint32_t at;bool used;};
struct Node {uint8_t id[3];uint32_t at;bool used;link::Status status;int8_t signal;uint16_t restarts;lookout::NodeScanProgress progress;   // restarts: seen by this handheld since the node joined.
             bool detailed;link::Diagnostics detail;                           // What its last Detail said, if its firmware sends one.
             uint8_t askedChannels;uint16_t askedDwellMs,askedSum;bool askedActive;     // The plan last sent to it.
             bool bluetooth,askedBluetooth,askedClassic;                       // It is to listen for Bluetooth and not Wi-Fi (node_roles.h); and has been told so, and to inquire for Classic devices too.
             uint32_t apartMs;                                                 // How far apart its last two visits were (src/drone_age.h); the most there is with only one.
             uint8_t radio,board;                                              // What its radio has and which board it is, by its Radio frame; until it sends one, what every node had and no board.
             bool chipSaid;int8_t chipCelsius;                                 // How warm it says its chip is, by its Chip frame (node build 21 on); until it sends one, not said.
             uint32_t frames,rows,rowsNew,rowsRepeat,rowsNoRoom;
             lookout::NodeChannels channels;};   // What it did on each channel since the last line of the channel log. Under the guard.                    // Counted here since it joined, for the per-node log.
static std::atomic<uint32_t> restartsSeen{0};
static Held* held=nullptr;                         // Written only in the Wi-Fi task.
static link::Network* frozen=nullptr;              // What the last pass was given: its names must stay put.
// The nodes' table lives in external memory (it is 3.8 KB, and internal memory is what the
// radio's own sends need): made by makeKnown() at the very start, before anything can ask.
static Node* known=nullptr;
struct Every {Node* begin() const {return known;} Node* end() const {return known+mostNodes;}};
static void makeKnown() {
    void* room=heap_caps_calloc(1,sizeof(Node[mostNodes]),MALLOC_CAP_SPIRAM);
    if(!room)room=heap_caps_calloc(1,sizeof(Node[mostNodes]),MALLOC_CAP_INTERNAL);   // No external memory: the board is in trouble anyway.
    known=new(room) Node[mostNodes]{};
}
static lookout::NodeHealth health;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
std::atomic<bool> on{false};static std::atomic<bool> active{false};   // Whether the nodes ask: no, until the setting has been read. Set by the display's task, read in the radio's.
static std::atomic<uint32_t> hellos{0},reports{0},taken{0},refusedFrames{0},noRoom{0},assigns{0},details{0},tooMany{0},bluetoothFrames{0},classicFrames{0},radios{0},chips{0},droneFrames{0},droneFramesDown{0};
// This board's standing among boards that manage (NODES: ON or TAKE ALL), and which nodes have been told it
// (src/board_standing.h). Held under `guard`: set by the loop, asked by the Wi-Fi task at each Hello.
static lookout::standing::Says says;static std::atomic<uint32_t> standingsSaid{0},lookingHeard{0};
// Another board's Assigns where the nodes meet (src/manager_near.h). Counted
// in the Wi-Fi task; the loop makes of the count whether a board is managing nodes near this one.
static std::atomic<uint32_t> boardFrames{0};static std::atomic<bool> boardNear{false};
static std::atomic<bool> asNode{false};                  // This board is a node of one that manages (src/hand_over.h).
static bool givenOver() {return asNode.load(std::memory_order_relaxed);}
static bool managerNear() {return boardNear.load(std::memory_order_relaxed);}
// A manager's asking for a drive, from the Wi-Fi task to the loop: a mark, what it wants, and its number.
static std::atomic<uint32_t> driveAsk{0};
static uint8_t ownEnd[3];static std::atomic<bool> ownKnown{false};      // The end of this board's address, as its frames name it.
// A manager's alerts (src/told_alerts.h, the node link's Alerts frame): taken in the Wi-Fi task, each once, and
// handed to the pages by the loop. In external memory, made by the loop; under the guard.
static std::atomic<lookout::told::Heard*> toldHeard{nullptr};
// The live nodes as the NODES page shows them (src/node_diagnostics.h): diagnostics(), below. Any task.
static uint8_t self[3];
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
#include "battery_delivery_io.h"
#endif
#ifdef LOOKOUT_DELIVERY_BENCH
static BenchDelivery delivery;
static void pollDelivery() {
    static char line[8];
    static unsigned used=0;
    for(unsigned budget=0;budget<32 && Serial.available();++budget) {
        const int ch=Serial.read();
        if(ch=='\r')continue;
        if(ch!='\n') {
            if(used<sizeof line)line[used++]=static_cast<char>(ch);
            continue;
        }
        portENTER_CRITICAL(&guard);
        bool ok=false;
        if(used<sizeof line) {
            line[used]=0;
            ok=!std::strcmp(line,"AUTO")?delivery.armSole(millis(),goneMs):delivery.command(line);
        }
        const auto snapshot=delivery;
        portEXIT_CRITICAL(&guard);
        used=0;
        Serial.printf("DELIVERY,ok=%u,armed=%u,ch6=%lu,ch9=%lu\n",unsigned(ok),unsigned(snapshot.armed),
                      static_cast<unsigned long>(snapshot.masks[0]),static_cast<unsigned long>(snapshot.masks[1]));
    }
}
#endif


static bool live(const Node& n,uint32_t now) {return n.used && now-n.at<goneMs;}
static uint8_t count() {
    const uint32_t now=millis();uint8_t n=0;
    for(const Node& one:Every{})if(live(one,now))++n;
    return n;
}
static bool missing() {
    const uint32_t now=millis();uint32_t liveIds[mostNodes];size_t count=0;
    portENTER_CRITICAL(&guard);
    for(const Node& node:Every{})if(live(node,now))liveIds[count++]=lookout::NodeHealth::identity(node.id);
    const bool result=health.missing(liveIds,count);
    portEXIT_CRITICAL(&guard);
    return result;
}
static lookout::NodeScanState scanState() {
    const uint32_t now=millis();bool any=false;auto result=lookout::NodeScanState::Healthy;
    portENTER_CRITICAL(&guard);
    for(const Node& node:Every{})if(live(node,now)) {
        any=true;result=lookout::NodeScanProgress::combine(result,node.progress.state(now));
    }
    portEXIT_CRITICAL(&guard);
    return any?result:lookout::NodeScanState::Unknown;
}
static void acceptCurrent() {
    const uint32_t now=millis();uint32_t liveIds[mostNodes];size_t count=0;
    portENTER_CRITICAL(&guard);
    for(const Node& node:Every{})if(live(node,now))liveIds[count++]=lookout::NodeHealth::identity(node.id);
    // If the last node vanished between the tap and this read, retain the warning.
    if(on && count)health.accept(liveIds,count);
    portEXIT_CRITICAL(&guard);
}
// The channels for one node: every nth of the list, starting at its place among the live ones.
#ifdef LOOKOUT_STAGGER_BENCH
static bool staggerTargets=false; // Accessed only by the node receive callback.
#elif defined(LOOKOUT_AUTO_STAGGER_BENCH)
static lookout::fleetbench::RecentHighs recentHighs;
#endif
// Which nodes listen for Bluetooth (src/node_roles.h). In the Wi-Fi task, at each Hello.
#ifndef LOOKOUT_BLUETOOTH_NODES
#define LOOKOUT_BLUETOOTH_NODES 1            // 0: every node sweeps Wi-Fi (a bench's comparison).
#endif
static std::atomic<uint8_t> bluetoothNodes{0};
// SCAN PLAN as the nodes are dealt it (src/node_scan_plan.h): the plan in force for this board's own scan. Set
// by the display's task, read in the radio's.
static std::atomic<uint16_t> dealtPlan{lookout::nodeplan::packed({})};
// SKIMMER SEARCH: whether a node on Bluetooth that has Classic is asked to inquire for it. Set by the display's task.
static std::atomic<bool> inquires{false};
// Whether a node is inquiring for Bluetooth Classic now: one was asked to at its last Hello, half a minute ago at most.
static std::atomic<uint32_t> classicAskedAt{0};
static bool classicNow(uint32_t now) {const uint32_t at=classicAskedAt.load(std::memory_order_relaxed);return at && static_cast<int32_t>(now-at)<30000;}
// The Classic device FIND shows: said to a node that inquires, before its Assign (src/classic_seek.h). Set by the display's task; under `guard`.
static uint8_t sought[6];static bool seeking=false;static std::atomic<uint32_t> seeksSaid{0},greeted{0};   // greeted: Hellos that may have been old ones, answered and given no place.
static void seek(bool on,const uint8_t target[6]) {portENTER_CRITICAL(&guard);seeking=on;if(on)memcpy(sought,target,6);portEXIT_CRITICAL(&guard);}
static void dealRoles(uint32_t now) {
    lookout::NodeRoles::One each[mostNodes];
    for(size_t i=0;i<mostNodes;++i)
        each[i]={live(known[i],now),LOOKOUT_BLUETOOTH_NODES && known[i].status.build>=lookout::NodeRoles::firstBuild && (known[i].radio&link::BluetoothLe),
                 known[i].bluetooth,!(known[i].radio&link::Wifi5Ghz),
                 !(known[i].radio&(link::Wifi24Ghz|link::Wifi5Ghz|link::Wifi6Ghz))};
#ifdef LOOKOUT_BENCH_BLUETOOTH_NODE_ALONE
    // Bench only: the first node that knows the role is given it however few there are, so one
    // handheld and one node show the whole path.
    size_t have=0;
    for(auto& one:each){one.bluetooth=one.live && one.able && !have;have+=one.bluetooth;}
#else
    const size_t have=lookout::NodeRoles::deal(each,mostNodes);
#endif
    portENTER_CRITICAL(&guard);
    for(size_t i=0;i<mostNodes;++i)known[i].bluetooth=each[i].bluetooth;
    portEXIT_CRITICAL(&guard);
    bluetoothNodes.store(static_cast<uint8_t>(have),std::memory_order_relaxed);
}
// The Wi-Fi channels are shared among the nodes that sweep Wi-Fi; one that listens for
// Bluetooth is told so and given none. A node with no 5 GHz shares the 2.4 GHz visits with
// the others like it, and the rest share the round without it. The round, and the stay, are
// SCAN PLAN's (node_scan_plan.h); BALANCE's is the round of node_rotation.h.
static void planFor(size_t slot,uint32_t now,link::Plan& plan) {
    size_t place=0,total=0;
    const bool wide=known[slot].radio&link::Wifi5Ghz;
    for(size_t i=0;i<mostNodes;++i)if(live(known[i],now) && !known[i].bluetooth && bool(known[i].radio&link::Wifi5Ghz)==wide){if(i<slot)++place;++total;}
#ifndef LOOKOUT_NODE_DWELL_MS
#define LOOKOUT_NODE_DWELL_MS 110            // How long a node is asked to stay on each channel.
#endif
    plan=link::Plan{};plan.active=active;plan.dwellMs=LOOKOUT_NODE_DWELL_MS;
    if(known[slot].bluetooth) {
        plan.bluetooth=true;
        plan.inquire=inquires.load(std::memory_order_relaxed) && (known[slot].radio&link::BluetoothClassic) && known[slot].status.build>=lookout::NodeRoles::firstClassic;
        return;
    }
    lookout::nodeplan::deal(lookout::nodeplan::unpacked(dealtPlan.load(std::memory_order_relaxed)),wide,place,total,LOOKOUT_NODE_DWELL_MS,plan);
#ifdef LOOKOUT_STAGGER_BENCH
    if(total==3 && staggerTargets)lookout::fleetbench::stagger(plan,place,{6,9});
#elif defined(LOOKOUT_AUTO_STAGGER_BENCH)
    const auto targets=recentHighs.select(now);
    if(total==3) {
#ifdef LOOKOUT_CAMP_BENCH
        lookout::fleetbench::camp(plan,place,targets[0],swept);
#else
        lookout::fleetbench::stagger(plan,place,targets);
#endif
    }
#endif
}
static size_t diagnostics(lookout::NodeDiagnostics* out,size_t room,const uint8_t* selected,lookout::NodeChannels& snapshot) {
    const uint32_t now=millis();size_t n=0;
    portENTER_CRITICAL(&guard);
    for(const Node& node:Every{}) {
        if(!live(node,now) || n>=room)continue;
        lookout::NodeDiagnostics& d=out[n++];d={};
        memcpy(d.id,node.id,3);d.ageMs=now-node.at;d.build=node.status.build;d.uptimeSeconds=node.status.upSeconds;
        d.sweeps=node.status.sweeps;d.restarts=node.restarts;d.signal=node.signal;
        if(selected && !memcmp(selected,node.id,3))snapshot=node.channels;
        d.askedChannels=node.askedChannels;d.askedDwellMs=node.askedDwellMs;d.askedSum=node.askedSum;d.askedActive=node.askedActive;
        d.askedBluetooth=node.askedBluetooth;d.askedClassic=node.askedClassic;d.appliedBluetooth=node.status.build>=lookout::NodeRoles::firstBuild && !node.status.channels;
        d.appliedChannels=node.status.channels;d.notDelivered=node.status.refused;d.detailed=node.detailed;
        d.chipSaid=node.chipSaid;d.chipCelsius=node.chipCelsius;
        if(node.detailed) {
            d.appliedDwellMs=node.detail.dwellMs;d.appliedSum=node.detail.planSum;d.appliedActive=node.detail.active;
            d.held=node.detail.held;d.heldMost=node.detail.heldMost;d.dropped=node.detail.dropped;d.delivered=node.detail.delivered;d.retries=node.detail.retries;
        }
    }
    portEXIT_CRITICAL(&guard);
    return n;
}
// In the Wi-Fi task: quick, and nothing that waits.
static void sayStanding(const uint8_t node[3],uint8_t standing) {
    uint8_t out[link::standingSize];link::StandingNow now;now.standing=standing;
    if(link::writeStanding(out,sizeof out,network,node,now) && c5::NodeRadio::send(out,sizeof out))standingsSaid.fetch_add(1,std::memory_order_relaxed);
}
// This board as the node of a board that manages (src/hand_over.h). `handing`: it may be one, by its own switches.
// `asNode`: it is one now. `lentHere`: it is lent, so its scan keeps to the meeting channel. The rest under `guard`.
static std::atomic<bool> handing{false},lentHere{false};
static lookout::handover::Role role;static uint8_t manager[6]{};static std::atomic<uint32_t> managerSaid{0};   // How many words of its standing have come from one.
static link::LendAsk lendAsked;static bool lendNew=false;
static void onFrame(const uint8_t* frame,size_t length,int8_t signal,const uint8_t* from) {
#ifdef LOOKOUT_LOW_MARK_BENCH
    lowmark::nodeFrame();
#endif
    if(!on || !held)return;
    link::Header header;
    if(!link::read(frame,length,network,header)){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
    // A board never hears its own frames: an Assign here is another board dealing a node. Drive and Alerts
    // frames are not counted: the 4.3" board sends those with its NODES off too.
    if(header.kind==link::Assign)boardFrames.fetch_add(1,std::memory_order_relaxed);
    if(header.kind==link::Assign || header.kind==link::Update){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
    if(header.kind==link::Updated)return;          // What came of a node's update: for the handheld that is updating (node_update_run.h), not for this.
    if(header.kind==link::Standing && ownKnown.load(std::memory_order_acquire) && !memcmp(header.node,ownEnd,3))managerSaid.fetch_add(1,std::memory_order_relaxed);
    if(header.kind==link::Standing && handing.load(std::memory_order_relaxed) && ownKnown.load(std::memory_order_acquire) && !memcmp(header.node,ownEnd,3)) {
        link::StandingNow said;                     // A board that manages has this one as its node (src/hand_over.h).
        if(!link::readStanding(frame,length,said) || !from)return;
        portENTER_CRITICAL(&guard);role.told(said.standing,millis());memcpy(manager,from,6);portEXIT_CRITICAL(&guard);
        boardFrames.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==link::Standing || header.kind==link::Claim)return;   // Another board's word to a node: not for this one.
    if(header.kind==link::Lend) {                   // That board borrows this one: the loop takes it up (lent_run.h).
        link::LendAsk ask;
        if(asNode.load(std::memory_order_relaxed) && from && !memcmp(header.node,ownEnd,3) && link::readLend(frame,length,ask)) {
            portENTER_CRITICAL(&guard);if(!memcmp(from,manager,6)){lendAsked=ask;lendNew=true;}portEXIT_CRITICAL(&guard);
        }
        return;
    }
    if(header.kind==link::Drive) {                 // A manager asks a handheld to record or to stop. If it is this one, the loop acts on it.
        link::DriveAsk ask;
        if(ownKnown.load(std::memory_order_acquire) && !memcmp(header.node,ownEnd,3) && link::readDrive(frame,length,ask))
            driveAsk.store(0x80000000u|static_cast<uint32_t>(ask.want)<<16|ask.asking,std::memory_order_release);
        return;
    }
    if(header.kind==link::Alerts && !asNode.load(std::memory_order_relaxed)) {   // One of its own nodes, of a run of deauth frames or a Pwnagotchi it heard on its round: this board's own alert.
        const uint32_t at=millis();size_t slot=0;while(slot<mostNodes && !(known[slot].used && !memcmp(known[slot].id,header.node,3)))++slot;
        if(slot<mostNodes && live(known[slot],at)) {
            if(!lookout::told::nodeRunsTo(airFound,frame,length,at))refusedFrames.fetch_add(1,std::memory_order_relaxed);
            return;
        }
    }
    if(header.kind==link::Alerts) {                // What a manager has told its holder: taken here once each, shown by the loop.
        if(lookout::told::Heard* heard=toldHeard.load(std::memory_order_acquire)) {
            portENTER_CRITICAL(&guard);const bool whole=heard->take(frame,length,header.node,millis());portEXIT_CRITICAL(&guard);
            if(!whole)refusedFrames.fetch_add(1,std::memory_order_relaxed);
        }
        return;
    }
    if(header.kind==link::Drone && asNode.load(std::memory_order_relaxed)) {   // What a drone that board told its holder of has said: for its page here. No other board's.
        portENTER_CRITICAL(&guard);const bool its=from && !memcmp(from,manager,6);portEXIT_CRITICAL(&guard);
        if(its && seen::drones)(lookout::takeDrone(*seen::drones,frame,length,millis(),lookout::DroneFrom::Board)?droneFramesDown:refusedFrames).fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(asNode.load(std::memory_order_relaxed)) {    // A node itself: it holds none, and one that takes it for its board is let go, to go to the board that manages.
        if(header.kind==link::Hello)sayStanding(header.node,link::StandingOff);
        return;
    }
    if(header.kind==link::Looking){link::LookingNow asks;if(link::readLooking(frame,length,asks) && lookout::handover::handheldAsks(asks))return;}   // Another handheld, asking the board that manages.
    const uint32_t now=millis();
    size_t slot=0;while(slot<mostNodes && !(known[slot].used && !memcmp(known[slot].id,header.node,3)))++slot;
    if(header.kind==link::Looking) {               // A node asking whether a board stands higher than its own: answered only by one that does.
        link::LookingNow looking;
        if(!link::readLooking(frame,length,looking)){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        lookingHeard.fetch_add(1,std::memory_order_relaxed);
        // Its own node is answered if it has the standing wrong. Another board's only if there is a place for it
        // here: a node taken and then dealt nothing would go back and be taken again.
        const bool own=slot<mostNodes && live(known[slot],now);
        size_t place=0;while(!own && place<mostNodes && live(known[place],now))++place;
        if(!own && place==mostNodes){tooMany.fetch_add(1,std::memory_order_relaxed);return;}
        portENTER_CRITICAL(&guard);
        const bool answer=says.looking(header.node,looking.standing,own);const uint8_t mine=says.now();
        portEXIT_CRITICAL(&guard);
        if(answer)sayStanding(header.node,mine);
        return;
    }
    if(header.kind==link::Hello) {
        link::Status status;
        if(!link::readHello(frame,length,status)){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        if(slot==mostNodes){slot=0;while(slot<mostNodes && live(known[slot],now))++slot;}   // A new one takes a free place, or a silent one's.
        if(slot==mostNodes){tooMany.fetch_add(1,std::memory_order_relaxed);return;}         // The table is full of live nodes: nothing is said to one it cannot deal.
        {   // Its standing first, to a node that does not have it: a board that takes all says so once to each.
            portENTER_CRITICAL(&guard);const bool tell=says.hello(header.node,status.upSeconds);const uint8_t mine=says.now();portEXIT_CRITICAL(&guard);
            if(tell)sayStanding(header.node,mine);
        }
        if(c5::NodeRadio::door().heldUnproven(header.node)) {          // It may be a recording: answered, and given no place until it has this board's call (src/node_greeting.h).
            uint8_t out[link::maxFrame];
            if(const size_t size=link::writeAssign(out,sizeof out,network,header.node,lookout::greeting::plan(status)))if(c5::NodeRadio::send(out,size))greeted.fetch_add(1,std::memory_order_relaxed);
            return;
        }
        // The same node with a shorter time up, or one more start to its name, has restarted. One
        // that restarts inside the time a silent node is still counted live shows nowhere else.
        const bool same=known[slot].used && !memcmp(known[slot].id,header.node,3);
        const bool again=same && (status.starts!=known[slot].status.starts || status.upSeconds+5<known[slot].status.upSeconds);
        if(again)restartsSeen.fetch_add(1,std::memory_order_relaxed);
        portENTER_CRITICAL(&guard);
        health.seen(lookout::NodeHealth::identity(header.node));
        if(!same || again){known[slot].progress.reset();known[slot].detailed=false;known[slot].chipSaid=false;known[slot].askedChannels=0;known[slot].askedBluetooth=false;known[slot].askedClassic=false;}
        if(!same){known[slot].bluetooth=false;known[slot].radio=link::radioBefore;known[slot].board=0;}   // Another node in this place: taken for one from before until it says.
        if(again)known[slot].channels.restarted();
        if(!same){known[slot].frames=known[slot].rows=known[slot].rowsNew=known[slot].rowsRepeat=known[slot].rowsNoRoom=0;known[slot].channels.reset();}   // Another node in this place: its own counts. // Never publish a new/restarted node with its old progress or details.
        known[slot].restarts=static_cast<uint16_t>(same?known[slot].restarts+(again?1:0):0);
        known[slot].apartMs=same?lookout::DroneAge::apart(known[slot].apartMs,now-known[slot].at):UINT32_MAX;
        memcpy(known[slot].id,header.node,3);known[slot].at=now;known[slot].used=true;known[slot].status=status;known[slot].signal=signal;
        portEXIT_CRITICAL(&guard);
        hellos.fetch_add(1,std::memory_order_relaxed);
        dealRoles(now);
        link::Plan plan;planFor(slot,now,plan);
        portENTER_CRITICAL(&guard);
        // The Hello reports the plan just scanned; charge the larger of that
        // and its new assignment until the next Hello confirms the change.
        uint32_t assignment=2166136261u;
        for(unsigned i=0;i<plan.count;++i)assignment=(assignment^plan.channels[i])*16777619u;
        assignment=(assignment^uint32_t(plan.active))*16777619u;
        if(plan.bluetooth)assignment=(assignment^2u)*16777619u;
        // A node that listens for Bluetooth reports no channels; its sweeps are its scan's passes.
        if(plan.bluetooth)known[slot].progress.observe(status.build,status.sweeps,lookout::NodeRoles::healthChannels,lookout::NodeRoles::healthDwellMs,now,again,assignment);
        else if(!status.channels)known[slot].progress.reset();
        else known[slot].progress.observe(status.build,status.sweeps,std::max<unsigned>(status.channels,plan.count),plan.dwellMs,now,again,assignment);
        portEXIT_CRITICAL(&guard);
        uint8_t out[link::maxFrame];
        if(plan.inquire) {
            uint8_t whom[6];portENTER_CRITICAL(&guard);const bool wanted=seeking;memcpy(whom,sought,6);portEXIT_CRITICAL(&guard);
            if(const size_t size=lookout::classicseek::word(out,sizeof out,network,header.node,plan,wanted,whom,c5::NodeRadio::door().hasKey() && !c5::NodeRadio::door().knowsNode(header.node)))if(c5::NodeRadio::send(out,size))seeksSaid.fetch_add(1,std::memory_order_relaxed);
        }
        if(const size_t size=link::writeAssign(out,sizeof out,network,header.node,plan))
            if(c5::NodeRadio::send(out,size)) {
                assigns.fetch_add(1,std::memory_order_relaxed);
                portENTER_CRITICAL(&guard);
                // A node of build 8 on also scans the meeting channel at each visit: keep its line in the channels file.
                uint8_t covered[link::Plan::most+1];memcpy(covered,plan.channels,plan.count);
                const bool meeting=status.build>=8 && !plan.bluetooth;
                if(meeting)covered[plan.count]=link::reportChannel;
                known[slot].channels.asked(covered,plan.count+(meeting?1:0));
                if(plan.inquire)classicAskedAt.store(now|1,std::memory_order_relaxed);
                known[slot].askedBluetooth=plan.bluetooth;known[slot].askedClassic=plan.inquire;
                known[slot].askedChannels=plan.count;known[slot].askedDwellMs=plan.dwellMs;known[slot].askedActive=plan.active;known[slot].askedSum=link::planSum(plan);
                portEXIT_CRITICAL(&guard);
            }
        return;
    }
    if(header.kind==link::Detail) {
        link::Diagnostics detail;
        if(slot==mostNodes || !link::readDetail(frame,length,detail)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        portENTER_CRITICAL(&guard);known[slot].detail=detail;known[slot].detailed=true;portEXIT_CRITICAL(&guard);
        details.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==link::Radio) {                 // Acted on at the next Hello from any node, when the roles and the channels are dealt.
        link::RadioHas has;
        if(slot==mostNodes || !link::readRadio(frame,length,has)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        portENTER_CRITICAL(&guard);known[slot].radio=has.marks;known[slot].board=has.board;portEXIT_CRITICAL(&guard);
        radios.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==link::Chip) {                  // How warm its chip is, for the NODES page: kept until it says again or starts again.
        link::ChipNow chip;
        if(slot==mostNodes || !link::readChip(frame,length,chip)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        if(chip.marks&link::HasTemperature){portENTER_CRITICAL(&guard);known[slot].chipSaid=true;known[slot].chipCelsius=chip.celsius;portEXIT_CRITICAL(&guard);}
        chips.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==link::Drone) {                 // What a drone said, as one of its nodes heard it: for that drone's page, and it raises no alert.
        if(slot==mostNodes)return;
        if(seen::drones && !lookout::takeDrone(*seen::drones,frame,length,millis(),lookout::DroneAge::fromNode(known[slot].radio,known[slot].apartMs))){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        droneFrames.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==link::Activity) {
        skateboard::core::ChannelCount counts[link::activityMost];size_t count=0;
        if(slot==mostNodes || !link::readActivity(frame,length,counts,link::activityMost,count)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        busy::add(counts,count);busy::fromNodes.fetch_add(1,std::memory_order_relaxed);
        portENTER_CRITICAL(&guard);for(size_t i=0;i<count;++i)known[slot].channels.activity(counts[i]);portEXIT_CRITICAL(&guard);
        return;
    }
    if(header.kind==link::ScanTotals) {
        link::ScanTotalsReader reader;
        if(slot==mostNodes)return;
        if(!reader.begin(frame,length)){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        uint8_t channel;link::ScanCounts counts;
        portENTER_CRITICAL(&guard);
        while(reader.next(channel,counts))known[slot].channels.scanTotals(channel,counts);
        portEXIT_CRITICAL(&guard);
        return;
    }
    if(header.kind==link::Devices) {
        link::DevicesReader reader;
        if(slot==mostNodes || !reader.begin(frame,length)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        skateboard::core::HeardDevice one;
        while(reader.next(one))busy::device(one);
        if(reader.bad())refusedFrames.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    if(header.kind==link::Bluetooth) {
        link::BluetoothReader reader;
        if(slot==mostNodes || !reader.begin(frame,length)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        skateboard::core::BleHeard one;uint32_t rows=0;
        while(reader.next(one)){bluenode::take(one);++rows;}
        if(reader.bad())refusedFrames.fetch_add(1,std::memory_order_relaxed);
        bluetoothFrames.fetch_add(1,std::memory_order_relaxed);
        known[slot].frames=known[slot].frames+1;known[slot].rows=known[slot].rows+rows;   // Written only here, in the Wi-Fi task.
        return;
    }
    if(header.kind==link::Classic) {               // What answered its inquiry: weighed here as it comes (air_alerts.h), and into the next Bluetooth pass.
        link::ClassicReader reader;
        if(slot==mostNodes || !reader.begin(frame,length)){if(slot!=mostNodes)refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
        skateboard::core::ClassicHeard one;uint32_t rows=0;
        while(reader.next(one)){airFound.classic(one,now);bluenode::takeClassic(one);++rows;}
        if(reader.bad())refusedFrames.fetch_add(1,std::memory_order_relaxed);
        classicFrames.fetch_add(1,std::memory_order_relaxed);
        known[slot].frames=known[slot].frames+1;known[slot].rows=known[slot].rows+rows;
        return;
    }
    if(slot==mostNodes)return;                     // A report from a node that has not said hello: wait for it.
    link::ReportReader reader;
    if(!reader.begin(frame,length)){refusedFrames.fetch_add(1,std::memory_order_relaxed);return;}
    reports.fetch_add(1,std::memory_order_relaxed);
    known[slot].frames=known[slot].frames+1;         // Written only here, in the Wi-Fi task; read for the per-node log.
    link::Network one;
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
    bool firstDecoded=true;
#endif
    while(reader.next(one)) {
#ifdef LOOKOUT_FLEET_SCORE_BENCH
        if(one.channel==6 && matchlog::scoreFixture(one.bssid,one.name))
            matchlog::receivedOrdinals.fetch_or(1u<<one.bssid[5],std::memory_order_relaxed);
#endif
#ifdef LOOKOUT_STAGGER_BENCH
        const uint8_t prefix[]={2,0,0,0x50,0};
        if(!memcmp(one.bssid,prefix,sizeof prefix)) {
            if(one.channel==6 && one.bssid[5]=='6' && !strcmp(one.name,"BENCH EARLY"))staggerTargets=false;
            if(one.channel==165 && one.bssid[5]=='t' && !strcmp(one.name,"BENCH LATE"))staggerTargets=true;
        }
#elif defined(LOOKOUT_AUTO_STAGGER_BENCH)
        if(std::find(std::begin(swept),std::end(swept),one.channel)!=std::end(swept)) {
            lookout::recon::NetworkRow row{};
            memcpy(row.bssid,one.bssid,sizeof row.bssid);
            std::snprintf(row.name,sizeof row.name,"%.*s",int(sizeof row.name-1),one.name);
            row.flags=one.flags;
            const auto rule=lookout::NetworkKind::match(watchlist,row);
            if(rule && watchlist.tier(rule)==lookout::recon::watchAlert && !watchlist.alertAfterMinutes(rule))
                recentHighs.observe(one.channel,now);
        }
#endif
        const bool remoteId=one.flags & skateboard::core::networkRemoteId;
        size_t at=0,spare=most,ordinary=most;
        portENTER_CRITICAL(&guard);
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
        batteryCapture.observe(header.node,one.channel,one.bssid,firstDecoded,now);
        firstDecoded=false;
#endif
#ifdef LOOKOUT_DELIVERY_BENCH
        delivery.reported(slot,header.node,now);
        delivery.observe(header.node,one.channel,one.bssid);
#endif
        for(;at<most;++at) {
            if(held[at].used && !memcmp(held[at].network.bssid,one.bssid,6))break;
            if(spare==most && (!held[at].used || now-held[at].at>=keepMs))spare=at;
            if(remoteId && !(held[at].network.flags & skateboard::core::networkRemoteId))ordinary=at;
        }
        const bool waiting=at!=most;                 // One was already waiting under this address: a repeat.
        known[slot].rows=known[slot].rows+1;known[slot].channels.network(one.channel);
        if(waiting)known[slot].rowsRepeat=known[slot].rowsRepeat+1;
        if(at==most)at=spare;
        if(at==most && ordinary!=most){at=ordinary;noRoom.fetch_add(1,std::memory_order_relaxed);known[slot].rowsNoRoom=known[slot].rowsNoRoom+1;}
        if(at==most){portEXIT_CRITICAL(&guard);noRoom.fetch_add(1,std::memory_order_relaxed);known[slot].rowsNoRoom=known[slot].rowsNoRoom+1;continue;}
        if(!waiting)known[slot].rowsNew=known[slot].rowsNew+1;
        if(held[at].used && now-held[at].at<keepMs && !memcmp(held[at].network.bssid,one.bssid,6))
            skateboard::core::mergePendingNodeEvidence(one,held[at].network);
        held[at].network=one;held[at].at=now;held[at].used=true;
        portEXIT_CRITICAL(&guard);
        taken.fetch_add(1,std::memory_order_relaxed);
    }
}
// In the scan's task, at the end of each pass: what nodes have reported since the last one.
static lookout::NodeCoverageFallback coverage;
static std::atomic<uint32_t> fallbackRequests{0};
static size_t more(void*,skateboard::core::NetworkTracker::Sighting* room,size_t space,size_t ordinaryRoom) {
    if(!on || !held)return 0;
    const uint32_t now=millis();
    size_t n=0;bool offChannel=false;
    for(size_t i=0;i<most && n<space;++i) {
        portENTER_CRITICAL(&guard);
        const bool remoteId=held[i].network.flags & skateboard::core::networkRemoteId;
        const bool take=held[i].used && now-held[i].at<keepMs && (remoteId || ordinaryRoom);
        if(take){frozen[n]=held[i].network;if(ordinaryRoom)--ordinaryRoom;}
        if(take)held[i].used=false;                // Handed over: its place is free.
        portEXIT_CRITICAL(&guard);
        if(!take)continue;
        const link::Network& f=frozen[n];
        if(f.channel && f.channel!=link::reportChannel)offChannel=true;
        auto& s=room[n++];
        memcpy(s.bssid,f.bssid,6);s.name=f.name;s.channel=f.channel;s.widthMhz=f.widthMhz;s.security=f.security;s.signal=f.signal;
        s.flags=f.flags;s.cipher=f.cipher;s.modes=f.modes;s.country[0]=f.country[0];s.country[1]=f.country[1];
    }
    portENTER_CRITICAL(&guard);
    const bool lent=lentHere.load(std::memory_order_relaxed);if(lent)coverage.start(now);
    const bool meet=on && (lent || !coverage.afterPass(now,offChannel));
    const uint8_t finding=matchlog::finder::channel.load();     // FIND keeps the radio on its target's channel.
    if(on && !finding){
        if(!meet)++fallbackRequests;
        c5::WifiScan::onlyChannel(meet?link::reportChannel:0);
    }
    portEXIT_CRITICAL(&guard);
    // A channel change requested at startup can race the first hardware scan.
    // Re-establish the meeting channel here, after the driver has returned.
    if(meet && !finding)c5::NodeRadio::channel(link::reportChannel);
    return n;
}
static std::atomic<uint32_t> handedSweeps{0},handedNetworks{0},handedFrames{0},handedRefused{0},handedDevices{0},handedClients{0},handedAgain{0};
// How this board itself is, for the NODES page of a board that shows it (the link's Handheld frame). The chip's own
// sensor, set up at the first asking; one that will not say leaves the temperature unsaid. The display's task.
static link::HandheldNow itself() {
    static temperature_sensor_handle_t sensor=nullptr;static bool tried=false;
    if(!tried) {
        tried=true;
        temperature_sensor_config_t config{};config.range_min=-10;config.range_max=80;config.clk_src=TEMPERATURE_SENSOR_CLK_SRC_DEFAULT;
        if(temperature_sensor_install(&config,&sensor)!=ESP_OK)sensor=nullptr;
        else if(temperature_sensor_enable(sensor)!=ESP_OK){temperature_sensor_uninstall(sensor);sensor=nullptr;}
    }
    link::HandheldNow now;
    unsigned v[3]{};if(std::sscanf(LOOKOUT_BUILD,"%u.%u.%u",&v[0],&v[1],&v[2])==3)for(int i=0;i<3;++i)now.version[i]=static_cast<uint8_t>(v[i]);
    float celsius=0;
    if(sensor && temperature_sensor_get_celsius(sensor,&celsius)==ESP_OK && celsius>-100 && celsius<120){now.chip.marks=link::HasTemperature;now.chip.celsius=link::wholeCelsius(celsius);}
    now.upSeconds=static_cast<uint32_t>(esp_timer_get_time()/1000000);now.sweeps=c5::WifiScan::passes();now.retries=handedAgain.load(std::memory_order_relaxed);
    return now;
}
// What this board's own radio told from the air, said to the board it is a node of and no other (told::handedOn). It is
// told in the loop and said in the scan's task, with the radio where that board hears. In external memory, under `guard`.
static lookout::told::Teller* handingAlerts=nullptr;static std::atomic<uint32_t> alertsHanded{0},alertFramesLost{0};
static void handAlertsBegin() {
    static bool tried=false;
    if(tried)return;
    tried=true;
    if(void* room=heap_caps_calloc(1,sizeof(lookout::told::Teller),MALLOC_CAP_SPIRAM))handingAlerts=new(room) lookout::told::Teller(static_cast<uint16_t>(esp_random()));
    if(handingAlerts)theScreen().onTold([](void*,const link::Alert& alert) {
        if(!asNode.load(std::memory_order_relaxed) || !lookout::told::handedOn(alert))return;
        portENTER_CRITICAL(&guard);handingAlerts->tell(alert,millis());portEXIT_CRITICAL(&guard);
        alertsHanded.fetch_add(1,std::memory_order_relaxed);
    },nullptr);
}
static bool alertsWaiting() {
    if(!handingAlerts)return false;
    portENTER_CRITICAL(&guard);const bool any=handingAlerts->unfinished()!=0;portEXIT_CRITICAL(&guard);
    return any;
}
// One frame of them, for a caller that has the radio at home: not in the loop, since it waits for the acknowledgement.
static void handAlerts(uint8_t* frame) {
    if(!handingAlerts)return;
    static uint8_t to[6]{};uint8_t board[6];
    portENTER_CRITICAL(&guard);memcpy(board,manager,6);const size_t length=handingAlerts->step(frame,link::maxFrame,network,ownEnd,0,millis());portEXIT_CRITICAL(&guard);
    if(!length)return;
    if(memcmp(board,to,6)){c5::NodeRadio::forget(to);memcpy(to,board,6);}
    bool arrived=false;
    if(c5::NodeRadio::peer(to))for(int i=0;i<3 && !arrived;++i)arrived=c5::NodeRadio::deliver(to,frame,length,25);
    portENTER_CRITICAL(&guard);if(arrived)handingAlerts->arrived();else handingAlerts->notSent();portEXIT_CRITICAL(&guard);
    if(!arrived)alertFramesLost.fetch_add(1,std::memory_order_relaxed);
}
// What this board's own radios heard drones say, likewise to that board alone, which acknowledges (src/drone_relay.h).
static bool dronesWaiting() {auto* relay=seen::up.load(std::memory_order_acquire);return relay && relay->waiting(millis());}
static void handDrones(uint8_t* frame) {
    auto* relay=seen::up.load(std::memory_order_acquire);
    if(!relay)return;
    static uint8_t to[6]{};uint8_t board[6];
    portENTER_CRITICAL(&guard);memcpy(board,manager,6);portEXIT_CRITICAL(&guard);
    if(memcmp(board,to,6)){c5::NodeRadio::forget(to);memcpy(to,board,6);}
    if(c5::NodeRadio::peer(to))relay->visit(frame,link::maxFrame,network,ownEnd,millis(),[](const uint8_t* out,size_t length) {
        for(int i=0;i<3;++i)if(c5::NodeRadio::deliver(to,out,length,25))return true;
        return false;
    });
}
// What this board's own sweep heard, handed to the board it is a node of (src/hand_over.h). In the scan's task, with the driver back from the pass and no guest let at the radio meanwhile.
static lookout::handover::Waiting* devicesWaiting=nullptr;     // In external memory, under `guard`.
// One frame of them now, with the radio at home, for a caller that has it there.
static void handOne(uint8_t* frame) {
    uint8_t devices=0;
    if(!devicesWaiting)return;
    portENTER_CRITICAL(&guard);const size_t length=devicesWaiting->write(frame,link::maxFrame,network,ownEnd,devices);portEXIT_CRITICAL(&guard);
    if(!length)return;
    if(c5::NodeRadio::send(frame,length)){++handedFrames;handedDevices+=devices;}else ++handedRefused;
    vTaskDelay(pdMS_TO_TICKS(6));
}
// One Bluetooth pass's devices, in that scan's task: they wait for the radio to be on the meeting channel.
static void handDevices(const lookout::DeviceTracker::Sighting* heard,size_t kept) {
    if(!asNode.load(std::memory_order_relaxed)) {
        if(devicesWaiting){portENTER_CRITICAL(&guard);devicesWaiting->clear();portEXIT_CRITICAL(&guard);}
        return;
    }
    if(!devicesWaiting) {
        void* room=heap_caps_malloc(sizeof(lookout::handover::Waiting),MALLOC_CAP_SPIRAM);
        if(!room)return;
        auto* made=new(room) lookout::handover::Waiting;
        portENTER_CRITICAL(&guard);devicesWaiting=made;portEXIT_CRITICAL(&guard);
    }
    for(size_t i=0;i<kept;++i) {
        // Which service its data was for is not kept past the pass; with no maker number and two bytes of data, it is the entry's own.
        const auto& h=heard[i];const auto d=skateboard::core::BleHeard::from(h,h.company==skateboard::core::noCompany && h.makerData!=0xFFFF);
        portENTER_CRITICAL(&guard);devicesWaiting->put(d);portEXIT_CRITICAL(&guard);
    }
}
static void handOver(const lookout::NetworkTracker::Sighting* heard,size_t kept) {
    if(!asNode.load(std::memory_order_relaxed) || !ownKnown.load(std::memory_order_acquire) || matchlog::finder::channel.load() || count())return;
    const bool sweep=lookout::handover::swept(heard,kept);
    if(!sweep) {                                               // A pass on the meeting channel: only for what is waiting.
        portENTER_CRITICAL(&guard);const bool any=devicesWaiting && devicesWaiting->count();portEXIT_CRITICAL(&guard);
        if(!any && !alertsWaiting() && !dronesWaiting())return;
    }
    static uint8_t* frame=static_cast<uint8_t*>(heap_caps_malloc(link::maxFrame,MALLOC_CAP_SPIRAM));static uint16_t sequence=0;
    if(!frame)return;
    c5::RadioGuest::shared().scanBegin([]{vTaskDelay(1);});
    if(c5::NodeRadio::channel(link::reportChannel)) {
        const auto send=[](const uint8_t* out,size_t length) {
            const bool ok=c5::NodeRadio::send(out,length) || (handedAgain.fetch_add(1,std::memory_order_relaxed),vTaskDelay(pdMS_TO_TICKS(20)),c5::NodeRadio::send(out,length));
            vTaskDelay(pdMS_TO_TICKS(8));                          // Time for it to go, and for the other board to take it.
            return ok;
        };
        handAlerts(frame);                                     // First: an alert is worth more than a network.
        handDrones(frame);
        if(sweep) {
            const auto sent=lookout::handover::give(heard,kept,network,ownEnd,sequence,frame,send);
            ++handedSweeps;handedNetworks+=sent.networks;handedFrames+=sent.frames;handedRefused+=sent.refused;
            const auto clients=[&](auto* tracker,bool probes) {        // Published by this same task, a moment ago.
                if(!tracker)return;
                if(const auto lease=tracker->store().acquire()) {
                    const auto given=lookout::handover::giveClients(lease->rows.data(),lease->count,probes,network,ownEnd,frame,send);
                    handedClients+=given.networks;handedFrames+=given.frames;handedRefused+=given.refused;
                }
            };
            clients(clientTrackerAt,false);clients(probeTrackerAt,true);
        }
        for(int i=0;devicesWaiting && i<32;++i) {                  // A device missed is heard again in the next pass, three seconds on.
            uint8_t devices=0;
            portENTER_CRITICAL(&guard);const size_t length=devicesWaiting->write(frame,link::maxFrame,network,ownEnd,devices);portEXIT_CRITICAL(&guard);
            if(!length)break;
            if(send(frame,length)){++handedFrames;handedDevices+=devices;}else ++handedRefused;
        }
    }
    c5::RadioGuest::shared().scanEnd();
}
// The NODES switch, applied when it changes; and the count for the home page.
static void step() {
    static int applied=-1;
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
    const bool want=true;
#else
    const bool want=theScreen().settings().nodes();
#endif
    active=!theScreen().settings().listenOnly();
    {   // NODES and TAKE ALL are this board's standing, taken up through the switch's own rule (src/board_standing.h):
        // to on at once, to take all only once the switch has rested three seconds, so that a slip takes nobody's
        // nodes. With NODES off no frame of a node's is taken at all (onFrame), and a handheld never says off: its
        // standing rests at on meanwhile, so that TAKE ALL set together with NODES still waits its three seconds
        // and no Hello in that time is answered with off.
        static lookout::standing::Switch taken;
        const uint8_t set=want?theScreen().settings().standing():uint8_t(link::StandingOn);
        portENTER_CRITICAL(&guard);
        const bool change=taken.step(set,millis(),says);
        portEXIT_CRITICAL(&guard);
        if(change)Serial.printf("NODES,standing=%u\n",set);
    }
    {   // The plan in force (BALANCE on a recorded drive at speed, src/scan_pace_auto.h), or the setting until one is.
        const auto& set=theScreen().settings();const uint8_t inForce=paceInForce.load(std::memory_order_relaxed);
        inquires.store(set.values().skimmers,std::memory_order_relaxed);
        dealtPlan.store(lookout::nodeplan::packed({inForce!=255?inForce:set.wifiDwell(),set.scanCustom(),set.scanLongStay()}),std::memory_order_relaxed);
    }
    if(applied!=(want?1:0)) {
        applied=want?1:0;
        bool up=false;
        if(want) {
            if(!held)held=static_cast<Held*>(heap_caps_calloc(most,sizeof *held,MALLOC_CAP_SPIRAM));
            if(!frozen)frozen=static_cast<link::Network*>(heap_caps_calloc(most,sizeof *frozen,MALLOC_CAP_SPIRAM));
            up=held && frozen && c5::NodeRadio::begin(onFrame);
        }
#ifdef LOOKOUT_BENCH_NO_NODES
        on=false;                                    // Bench only: the handheld takes no part in the node link.
#else
        on=want && up;
#endif
        if(!on){portENTER_CRITICAL(&guard);for(Node& n:Every{}){n.used=false;n.bluetooth=false;}health.reset();portEXIT_CRITICAL(&guard);bluetoothNodes.store(0);bluenode::clear();}
        c5::WifiScan::moreWithPriority(on?more:nullptr);
        portENTER_CRITICAL(&guard);
        coverage.start(millis());
        if(!matchlog::finder::channel.load())c5::WifiScan::onlyChannel(on?link::reportChannel:0);
        portEXIT_CRITICAL(&guard);
        if(on)c5::NodeRadio::channel(link::reportChannel);
        Serial.printf("NODES,switch=%d,link=%d,internal_free=%u\n",want,up,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    }
    // Whether another board is managing nodes near this one, for the header's nodes symbol. Nothing is heard
    // with the switch off, and nothing is then said of it.
    static lookout::managernear::Heard boardHeard;
    boardNear.store(boardHeard.step(boardFrames.load(std::memory_order_relaxed),millis()) && on,std::memory_order_relaxed);
    // A manager's START or STOP (the node link's Drive frame): as REC and STOP here, each asking once. Only
    // while the NODES switch is on, as every frame of the link is. Counts only on the cable.
    if(on) {
        if(!ownKnown.load(std::memory_order_acquire)) {
            uint8_t mac[6];
            if(esp_read_mac(mac,ESP_MAC_WIFI_STA)==ESP_OK){memcpy(ownEnd,mac+3,3);ownKnown.store(true,std::memory_order_release);}
        }
        static lookout::manager::DriveHeard driveHeard;static uint32_t driveAskings=0,driveDone=0;
        if(const uint32_t packed=driveAsk.exchange(0,std::memory_order_acq_rel)) {
            link::DriveAsk ask;ask.want=static_cast<uint8_t>(packed>>16);ask.asking=static_cast<uint16_t>(packed);
            bool record=false;
            if(driveHeard.take(ask,record)) {
                const bool done=theScreen().driveAsked(record);
                ++driveAskings;driveDone+=done;
                Serial.printf("NODES,drive_asked,record=%d,done=%d,askings=%lu,done_total=%lu\n",record,done,static_cast<unsigned long>(driveAskings),static_cast<unsigned long>(driveDone));
            }
        }
    }
    // A manager's alerts (the node link's Alerts frame): each is told here as this board's own would be, with a
    // line on the card, unless this board alerts on that address already. Only while the NODES switch is on.
    // Counts only on the cable.
    static uint32_t toldShown=0,toldOwn=0;
    if(on) {
        handAlertsBegin();
        lookout::told::Heard* heard=toldHeard.load(std::memory_order_acquire);
        if(!heard)if(void* room=heap_caps_calloc(1,sizeof(lookout::told::Heard),MALLOC_CAP_SPIRAM))toldHeard.store(heard=new(room) lookout::told::Heard(),std::memory_order_release);
        lookout::told::Heard::One one;
        for(int i=0;heard && i<4;++i) {
            portENTER_CRITICAL(&guard);const bool any=heard->next(one);portEXIT_CRITICAL(&guard);
            if(!any)break;
            if(theScreen().managerTold(one.alert,one.list,one.toldMs)){++toldShown;matchlog::toldLine(one.alert,one.toldMs,theScreen().toldLabel(one.alert,one.list));}
            else ++toldOwn;
        }
    }
    // SHARE POSITION: where this board is and what it has, once a second, to whoever listens where the
    // nodes meet. Only while the switch is on and the node link is up: the frame is not encrypted. It is
    // sent on whatever channel the radio is on, so one sent away from the meeting channel is missed, and
    // the number in each lets a listener count those.
    static uint32_t saidAt=0,positionsSaid=0,positionsRefused=0;static uint16_t sequence=0;
    const bool sharing=on && theScreen().settings().sharePosition();
    handing.store(sharing && theScreen().settings().standing()!=link::StandingTakeAll,std::memory_order_relaxed);
    {
        portENTER_CRITICAL(&guard);
        const bool is=role.on(millis()) && handing.load(std::memory_order_relaxed),was=asNode.exchange(is);
        if(is && !was){for(Node& n:Every{}){n.used=false;n.bluetooth=false;}health.reset();}      // Its nodes are the other board's now.
        portEXIT_CRITICAL(&guard);
        if(is && !was){bluetoothNodes.store(0);bluenode::clear();}
        if(is!=was)seen::handUp(is);
        if(is!=was)Serial.printf("NODES,as_node=%d\n",is);
        // With the link locked: whom this one works for, whose nodes it takes, and the asking that lets the two hear each other (src/hand_over.h).
        static uint8_t worksFor[6]{};static bool works=false;static lookout::handover::Ask ask;static uint32_t saidSeen=0;
        uint8_t board[6];portENTER_CRITICAL(&guard);memcpy(board,manager,6);portEXIT_CRITICAL(&guard);
        if(is!=works || (is && memcmp(board,worksFor,6))){works=is;memcpy(worksFor,board,6);paired::run.worksFor(is?worksFor:nullptr);}
        paired::run.takeOpen(on && !is && !paired::run.board().pairedOnly());
        if(const uint32_t said=managerSaid.load(std::memory_order_relaxed);said!=saidSeen){saidSeen=said;ask.answered(millis());}
        if(on && paired::run.board().locked() && !lentHere.load(std::memory_order_relaxed) && ownKnown.load(std::memory_order_acquire) && ask.due(millis())) {
            uint8_t out[link::lookingSize];link::LookingNow looking;looking.standing=link::StandingOff;
            if(link::writeLooking(out,sizeof out,network,ownEnd,looking))c5::NodeRadio::send(out,sizeof out);
        }
    }
    if(sharing && millis()-saidAt>=1000) {
        saidAt=millis();
        lookout::positionsay::Counts counts;
        // The numbers Home shows, so a listener's page and this board's agree.
        counts.networks=theScreen().wifiNow();counts.bluetooth=theScreen().bluetoothNow();counts.alerts=theScreen().alertsNow();counts.nodes=count();counts.recording=theScreen().recording();
        static uint8_t own[6];static bool ownRead=false;
        if(!ownRead)ownRead=esp_read_mac(own,ESP_MAC_WIFI_STA)==ESP_OK;
        uint8_t out[link::positionSize];
        const size_t size=link::writePosition(out,sizeof out,network,own+3,lookout::positionsay::make(place::now(),counts,sequence++));
        if(size && (lentHere.load(std::memory_order_relaxed)?lentrun::say(out,size,12):c5::NodeRadio::send(out,size)))++positionsSaid;
        else {++positionsRefused;if(lentHere.load(std::memory_order_relaxed))saidAt-=950;}   // The radio was at the sweep: again in a moment.
        static uint32_t selfAt=0;
        if(size && (!selfAt || millis()-selfAt>=5000)) {      // Beside it, now and then: how this board itself is, for that board's NODES page.
            uint8_t self[link::handheldSize];
            if(link::writeHandheld(self,sizeof self,network,own+3,itself()) &&
               (lentHere.load(std::memory_order_relaxed)?lentrun::say(self,sizeof self,12):c5::NodeRadio::send(self,sizeof self)))selfAt=millis()|1u;
        }
    }
    static uint32_t told=0;
    if(on && millis()-told>=10000) {
        told=millis();
        // Counts only: nothing of the place itself goes to the cable.
        if(sharing)Serial.printf("NODES,handed,as_node=%d,sweeps=%lu,networks=%lu,frames=%lu,refused=%lu,devices=%lu,clients=%lu\n",asNode.load(),static_cast<unsigned long>(handedSweeps.load()),static_cast<unsigned long>(handedNetworks.load()),
                                 static_cast<unsigned long>(handedFrames.load()),static_cast<unsigned long>(handedRefused.load()),static_cast<unsigned long>(handedDevices.load()),static_cast<unsigned long>(handedClients.load()));
        if(sharing)Serial.printf("NODES,alerts_handed=%lu,alert_frames_lost=%lu\n",static_cast<unsigned long>(alertsHanded.load()),static_cast<unsigned long>(alertFramesLost.load()));
        if(sharing)Serial.printf("NODES,position,said=%lu,refused=%lu,fix=%d\n",static_cast<unsigned long>(positionsSaid),static_cast<unsigned long>(positionsRefused),place::now().fix);
        if(lookout::told::Heard* heard=toldHeard.load(std::memory_order_acquire)) {   // A manager's alerts: frames, alerts taken once each, sayings let go, and what became of them.
            portENTER_CRITICAL(&guard);
            const unsigned long frames=heard->frames(),taken=heard->taken(),repeats=heard->repeats(),missed=heard->missed(),noRoom=heard->noRoom(),bad=heard->bad();
            portEXIT_CRITICAL(&guard);
            Serial.printf("NODES,told,frames=%lu,taken=%lu,repeats=%lu,frames_missed=%lu,no_room=%lu,bad=%lu,shown=%lu,own=%lu\n",frames,taken,repeats,missed,noRoom,bad,
                          static_cast<unsigned long>(toldShown),static_cast<unsigned long>(toldOwn));
        }
        if(seen::drones)Serial.printf("NODES,drones,frames=%lu,read=%lu,missed=%lu,from_board=%lu\n",static_cast<unsigned long>(droneFrames.load()),static_cast<unsigned long>(seen::drones->count()),static_cast<unsigned long>(seen::drones->missed()),static_cast<unsigned long>(droneFramesDown.load()));
        if(auto* relay=seen::up.load(std::memory_order_acquire))Serial.printf("NODES,drones_up,messages=%lu,handed=%lu,lost=%lu,old=%lu\n",static_cast<unsigned long>(relay->messages()),static_cast<unsigned long>(relay->handed()),static_cast<unsigned long>(relay->lost()),static_cast<unsigned long>(relay->old()));
        // Each node's own word on itself, by place and never by address: why it last started
        // (the chip's number for the cause), how often since power came on, and how long ago.
        for(size_t i=0;i<mostNodes;++i) {
            portENTER_CRITICAL(&guard);
            const Node node=known[i];
            const uint32_t now=millis();
            portEXIT_CRITICAL(&guard);
            if(!node.used)continue;
            Serial.printf("NODES,node,place=%u,live=%d,age_ms=%lu,signal=%d,reset=%u,starts=%u,up_s=%lu,restarts_seen=%u,sweeps=%lu,sent=%lu,gave_up=%lu,channels=%u,build=%u,scan_state=%u,bluetooth=%d,radio=%u,board=%u\n",
                          static_cast<unsigned>(i),live(node,now),static_cast<unsigned long>(now-node.at),node.signal,
                          node.status.reset,node.status.starts,static_cast<unsigned long>(node.status.upSeconds),node.restarts,
                          static_cast<unsigned long>(node.status.sweeps),static_cast<unsigned long>(node.status.sent),
                          static_cast<unsigned long>(node.status.refused),node.status.channels,node.status.build,static_cast<unsigned>(node.progress.state(now)),node.bluetooth,node.radio,node.board);
        }
        char planWord[lookout::nodeplan::wordRoom];lookout::nodeplan::word(planWord,sizeof planWord,lookout::nodeplan::unpacked(dealtPlan.load(std::memory_order_relaxed)));
        Serial.printf("NODES,live=%u,restarts=%lu,hellos=%lu,reports=%lu,networks=%lu,assigns=%lu,details=%lu,refused=%lu,no_room=%lu,frames_in=%lu,send_failed=%lu,most=%u,turned_away=%lu,send_refused=%lu,send_not_sent=%lu,last_refusal=%d,radios=%lu,chips=%lu,plan=%s,asking=%d\n",count(),static_cast<unsigned long>(restartsSeen.load()),
                      static_cast<unsigned long>(hellos.load()),static_cast<unsigned long>(reports.load()),static_cast<unsigned long>(taken.load()),
                      static_cast<unsigned long>(assigns.load()),static_cast<unsigned long>(details.load()),static_cast<unsigned long>(refusedFrames.load()),static_cast<unsigned long>(noRoom.load()),
                      static_cast<unsigned long>(c5::NodeRadio::framesReceived()),static_cast<unsigned long>(c5::NodeRadio::framesRefused()+c5::NodeRadio::framesNotDelivered()),
                      static_cast<unsigned>(mostNodes),static_cast<unsigned long>(tooMany.load()),
                      static_cast<unsigned long>(c5::NodeRadio::framesRefused()),static_cast<unsigned long>(c5::NodeRadio::framesNotDelivered()),c5::NodeRadio::lastRefusal(),static_cast<unsigned long>(radios.load()),static_cast<unsigned long>(chips.load()),planWord,active.load());
        {char pair[decltype(paired::run)::lineRoom];paired::run.line(pair,sizeof pair);Serial.printf("PAIRED,%s,not_paired=%d\n",pair,paired::notPaired());}
        Serial.printf("NODES,manager,near=%d,frames=%lu,times=%lu\n",boardNear.load(),static_cast<unsigned long>(boardFrames.load()),static_cast<unsigned long>(boardHeard.times()));
        {portENTER_CRITICAL(&guard);const uint8_t mine=says.now();const unsigned told=static_cast<unsigned>(says.told());portEXIT_CRITICAL(&guard);
         Serial.printf("NODES,standing,now=%u,said=%lu,looking=%lu,told=%u\n",mine,static_cast<unsigned long>(standingsSaid.load()),static_cast<unsigned long>(lookingHeard.load()),told);}
        Serial.printf("NODES,classic,frames=%lu,devices_in=%lu,no_room=%lu,taken=%lu,suspect=%lu,told=%lu,modules_told=%lu,told_no_room=%lu,rows=%lu\n",static_cast<unsigned long>(classicFrames.load()),
                      static_cast<unsigned long>(bluenode::classicIn.load()),static_cast<unsigned long>(bluenode::classicNoRoom.load()),static_cast<unsigned long>(bluenode::classicTaken.load()),
                      static_cast<unsigned long>(airFound.skimmersSeen()),static_cast<unsigned long>(airFound.skimmersTold()),static_cast<unsigned long>(airFound.modulesTold()),
                      static_cast<unsigned long>(airFound.skimmersNoRoom()+airFound.modulesNoRoom()),static_cast<unsigned long>(matchlog::recClassicRows.load()));
        Serial.printf("NODES,bluetooth,nodes=%u,frames=%lu,devices_in=%lu,repeats=%lu,no_room=%lu,taken=%lu\n",static_cast<unsigned>(bluetoothNodes.load()),
                      static_cast<unsigned long>(bluetoothFrames.load()),static_cast<unsigned long>(bluenode::in.load()),static_cast<unsigned long>(bluenode::repeats.load()),
                      static_cast<unsigned long>(bluenode::noRoom.load()),static_cast<unsigned long>(bluenode::taken.load()));
    }
}
}

// Single producer on the scan task. The card task owns all filesystem I/O.
#include "upload_run.h"
#ifdef LOOKOUT_CARD_CHECK
#include "card_check.h"
#endif
#include "upload_keys.h"
#include "node_update_run.h"
#include "card_holds_run.h"
#include "own_watch_run.h"
#include "self_update_run.h"
#include "card_put_run.h"
#include "map_run.h"
#include "met_before_run.h"
#include "paired_page_run.h"
static void matchlog::coveragePass(const c5::WifiPassReport& r) {
    if(!coverageOwner)return;
    unsigned pending=0;unsigned long over=0,stale=0,given=0,givenNew=0,overNew=0,replaced=0;
    bridgefeed::stats(pending,over,&stale,&given,&givenNew,&overNew,&replaced);
    portENTER_CRITICAL(&nodes::guard);
    const bool enabled=nodes::on;
    const unsigned live=enabled?nodes::count():0;
    portEXIT_CRITICAL(&nodes::guard);
    const auto first=recSink.firstFault();
    lookout::CoverageRecord record{millis(),r.pass,r.published,enabled,live,r.found,
        r.lowBand,r.highBand,nodes::reports.load(),nodes::taken.load(),nodes::noRoom.load(),
        nodes::fallbackRequests.load(),static_cast<uint32_t>(over),recording,recOwner?recOwner->errors():0,
        recOwner?recOwner->restarts():0,recOwner?recOwner->droppedRecords():0,
        first.fault.stage,static_cast<unsigned>(first.fault.error),first.fault.offset,first.atMs,
        bridgefeed::connected.load(),static_cast<uint32_t>(given),static_cast<uint32_t>(givenNew),static_cast<uint32_t>(stale)};
    const skateboard::gps::Position gps=place::now();
    record.gpsHeard=gps.heard;record.gpsFix=gps.fix;record.gpsDated=gps.dated;record.gpsUsed=gps.satellites;record.gpsInView=gps.inView;
    {unsigned waiting=0;unsigned long btOver=0,btStale=0,btGiven=0,btConn=0,btLong=0;bridgefeed::deviceStats(waiting,btOver,btStale,btGiven,btConn,btLong);
     record.btFeedGiven=static_cast<uint32_t>(btGiven);record.btFeedOver=static_cast<uint32_t>(btOver);record.btFeedStale=static_cast<uint32_t>(btStale);
     record.btFeedConnectable=static_cast<uint32_t>(btConn);record.btFeedLongName=static_cast<uint32_t>(btLong);record.btFeedWaiting=waiting;}
    record.feedOverNew=static_cast<uint32_t>(overNew);record.feedReplaced=static_cast<uint32_t>(replaced);
    record.internalFree=heap_caps_get_free_size(MALLOC_CAP_INTERNAL);record.internalLow=heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    record.psramFree=memory::look();record.psramLow=memory::psramLow.load();
    {const auto link=c5::BleBridge::stats();record.phoneDbm=link.signal;record.phoneInterval=link.connected?link.interval:0;record.phoneHeld=link.txHeld;record.phoneRetries=link.txRetries;}
    record.spectrumOpen=theScreen().spectrumOpen();record.radarOpen=theScreen().radarOpen();
    char line[lookout::CoverageRecord::lineRoom];
    const auto n=record.format(line,sizeof line);
    if(n)coverageOwner->append(line,n);
    // The channel log: for each live node, a line for each channel of its plan every ten seconds.
    static uint32_t channelsAt=0;
    if(channelsOwner && enabled && (!channelsAt || millis()-channelsAt>=10000)) {
        channelsAt=millis()|1;
        static lookout::NodeChannels taken;                      // Not on this task's small stack.
        for(size_t i=0;i<nodes::mostNodes;++i) {
            uint8_t id[3];bool use=false;const uint32_t now=millis();
            portENTER_CRITICAL(&nodes::guard);
            nodes::Node& k=nodes::known[i];
            if(nodes::live(k,now)){use=true;memcpy(id,k.id,3);taken=k.channels;k.channels.written();}
            portEXIT_CRITICAL(&nodes::guard);
            if(!use)continue;
            // For serial, counts only: channels asked for; those not listened on at all; those
            // listened on with no frame counted; and networks handed over from each band.
            unsigned notListened=0,silent=0,silentHigh=0;unsigned long low=0,high=0;
            for(size_t c=0;c<taken.count();++c) {
                const auto& one=taken.at(c);
                char text[128];
                if(const auto size=lookout::NodeChannels::format(text,sizeof text,now,id,live,one))channelsOwner->append(text,size);
                if(!one.listenedMs)++notListened;else if(!one.frames){++silent;silentHigh+=one.channel>14;}
                (one.channel>14?high:low)+=one.networks;
            }
            Serial.printf("CHAN,node=%02X%02X%02X,asked=%u,not_listened=%u,no_frames=%u,no_frames_5g=%u,networks_2g=%lu,networks_5g=%lu\n",id[0],id[1],id[2],
                          static_cast<unsigned>(taken.count()),notListened,silent,silentHigh,low,high);
        }
    }
    // The per-node log: a line for each live node every ten seconds, from this task alone.
    static uint32_t nodesAt=0;
    if(nodesOwner && enabled && (!nodesAt || millis()-nodesAt>=10000)) {
        nodesAt=millis()|1;
        for(size_t i=0;i<nodes::mostNodes;++i) {
            lookout::NodeRecord node;bool use=false;
            portENTER_CRITICAL(&nodes::guard);
            const nodes::Node& k=nodes::known[i];const uint32_t now=millis();
            if(nodes::live(k,now)) {
                use=true;
                node.atMs=now;node.pass=r.pass;memcpy(node.id,k.id,3);node.liveNodes=live;node.ageMs=now-k.at;node.signal=k.signal;node.build=k.status.build;
                node.askedChannels=k.askedChannels;node.appliedChannels=k.status.channels;node.upSeconds=k.status.upSeconds;node.sweeps=k.status.sweeps;
                node.sent=k.status.sent;node.gaveUp=k.status.refused;node.detailed=k.detailed;node.restartsSeen=k.restarts;node.reset=k.status.reset;node.starts=k.status.starts;
                if(k.detailed) {
                    node.dwellMs=k.detail.dwellMs;node.active=k.detail.active;node.queue=k.detail.held;node.queueMost=k.detail.heldMost;
                    node.dropped=k.detail.dropped;node.delivered=k.detail.delivered;node.retries=k.detail.retries;
                    node.scanCounted=k.detail.scanCounted;node.scanOver=k.detail.scanOver;
                    node.asAsked=k.askedBluetooth?!k.status.channels && k.askedActive==k.detail.active:
                                 k.askedChannels && k.askedChannels==k.status.channels && k.askedDwellMs==k.detail.dwellMs && k.askedActive==k.detail.active && k.askedSum==k.detail.planSum;
                }
                node.frames=k.frames;node.rows=k.rows;node.rowsNew=k.rowsNew;node.rowsRepeat=k.rowsRepeat;node.rowsNoRoom=k.rowsNoRoom;
            }
            portEXIT_CRITICAL(&nodes::guard);
            char text[256];
            if(use)if(const auto size=node.format(text,sizeof text))nodesOwner->append(text,size);
        }
    }
}
// The clients and probes file: a line for each row of the table just published that has not
// been written under its device and name. From the Wi-Fi scan task alone. A line the queue
// has no room for is not marked, so it is tried again at the next pass.
static void matchlog::clientRows(bool probes) {
    lookout::ClientMarks* marks=probes?probeMarks:clientMarks;
    if(!clientsOwner || !marks)return;
    const auto lease=probes?(probeTrackerAt?probeTrackerAt->store().acquire():decltype(probeTrackerAt->store().acquire()){}):
                            (clientTrackerAt?clientTrackerAt->store().acquire():decltype(clientTrackerAt->store().acquire()){});
    if(!lease)return;
    char where[32];place::columns(where,sizeof where);
    const uint32_t now=millis();
    for(size_t i=0;i<lease->count;++i) {
        const auto& row=lease->rows[i];
        if(row.lastSeconds || !marks->due(i,row))continue;       // Only what this pass heard.
        char line[160];
        const auto size=lookout::ClientRecord::format(line,sizeof line,now,probes,row,where);
        if(size && clientsOwner->append(line,size)){marks->wrote(i,row);if(probes)probeLines=probeLines+1;else clientLines=clientLines+1;}
    }
}


// Sound: a beep when a tracker raises an alert, a shorter one for any other notice and when
// VOLUME is changed (so the new level is heard), and a tick on a tap that did something.
// SOUND, VOLUME and KEY CLICK on the settings pages decide which of these are heard.
#include <ESP_I2S.h>   // Named here so the build finds the framework library the platform header uses.
#include "esp32-c5/tone_out.h"
#include <board/ws_c5_35/ws_c5_35_audio.h>
#ifndef LOOKOUT_TONE_PEAK
#define LOOKOUT_TONE_PEAK 8000   // With the codec at 0xE0. The board's notes: 4500 was clean, 12000 clipped.
#endif
static bool soundThere=false;
static void startSound() {
    c5::ToneOutConfig config;
    config.bclk=WsC5_35::Audio::BCLK;config.lrck=WsC5_35::Audio::LRCK;config.dout=WsC5_35::Audio::DOUT;config.mclk=WsC5_35::Audio::MCLK;
    config.sampleRate=WsC5_35::Audio::SAMPLE_RATE;config.peak=LOOKOUT_TONE_PEAK;
    // The port first: the codec takes its clock from the bit clock.
    const bool port=c5::ToneOut::begin(config);
    const bool codec=port && WsC5_35::Audio::begin(0xE0);
    soundThere=port && codec;
    Serial.printf("SOUND,port=%d,codec=%d\n",port,codec);
}
static void soundStep(bool tapped) {
    if(!soundThere)return;
    static uint32_t alertsHeard=0,warnsHeard=0,noticesHeard=0,lines=0,lastLine=0;static uint8_t volumeHeard=0xFF;
    const auto& s=theScreen().settings();
    const uint8_t volume=s.volume();
    // What the screen has told: TELL ME, on the settings pages, has already decided what counts.
    const uint32_t alerts=theScreen().alertsTold(),warns=theScreen().warnsTold(),notices=theScreen().noticesTold();   // A notice arriving, not one leaving.
    if(volumeHeard==0xFF)volumeHeard=volume;
    if(alerts!=alertsHeard) {                            // An alert wins over anything else this turn.
        if(s.sound())c5::ToneOut::play(skateboard::core::alertTone,volume);
    } else if(warns!=warnsHeard) {                       // Two notes for a warn, three for an alert.
        if(s.sound())c5::ToneOut::play(skateboard::core::warnTone,volume);
    } else if(volume!=volumeHeard)c5::ToneOut::play(skateboard::core::noticeTone,volume);
    else if(notices!=noticesHeard){if(s.sound())c5::ToneOut::play(skateboard::core::noticeTone,volume);}
    else if(tapped && s.keyClick() && !c5::ToneOut::playing())c5::ToneOut::play(skateboard::core::clickTone,volume);
    // A mapped plate reader just ahead: two notes falling, unlike anything heard; a police or city camera: one short low note. A reader's
    // go before that one, an alert's own before both, and what is playing is let end.
    {
        static uint32_t tonesHeard=0,cityHeard=0,owedAt=0;static skateboard::core::TonePattern owed{};
        static constexpr skateboard::core::ToneStep falling[]={{1175,120},{0,60},{880,180}},low[]={{880,120}};
        const uint32_t tones=theScreen().mappedTones(),city=theScreen().mappedCityTones();
        if(tones!=tonesHeard || city!=cityHeard) {
            const bool reader=tones!=tonesHeard;tonesHeard=tones;cityHeard=city;owedAt=millis();
            owed=!s.sound() || !volume?skateboard::core::TonePattern{}:reader?skateboard::core::TonePattern{falling,3}:skateboard::core::TonePattern{low,1};
        }
        if(owed.count && millis()-owedAt>=3000)owed={};         // Late, it would be of one already passed.
        if(owed.count && alerts==alertsHeard && warns==warnsHeard && !c5::ToneOut::playing()){c5::ToneOut::play(owed,volume);owed={};}
    }
    // HUNT: a beep after a beep, closer together and higher as the hunted thing's level rises.
    // The level is as fresh as the last scan pass, a few seconds for Bluetooth and longer for
    // Wi-Fi, so it follows a walk and not a wave of the hand. SOUND off silences it.
    {
        static skateboard::core::ToneStep beep[1];static lookout::FindBeep find;   // The decision is src/find_beep.h's, shared with the board that has no scan of its own.
        lookout::FindBeep::Now f;
        f.level=theScreen().huntLevel();f.volume=volume;f.sound=s.sound();f.louder=alerts!=alertsHeard || warns!=warnsHeard;
        f.nowMs=millis();f.playing=c5::ToneOut::playing();
        if(find.due(f)) {
            beep[0]={lookout::FindBeep::hz(f.level),lookout::FindBeep::lengthMs};
            c5::ToneOut::play({beep,1},volume);
        }
    }
    alertsHeard=alerts;warnsHeard=warns;noticesHeard=notices;volumeHeard=volume;
    if(millis()-lastLine>=60000 || !lines){lastLine=millis();++lines;
        Serial.printf("SOUND,played=%lu,short_writes=%lu,stack_left=%lu,volume=%u,alerts=%lu,warns=%lu\n",static_cast<unsigned long>(c5::ToneOut::played()),
                      static_cast<unsigned long>(c5::ToneOut::shortWrites()),static_cast<unsigned long>(c5::ToneOut::stackLeft()),volume,static_cast<unsigned long>(alerts),static_cast<unsigned long>(warns));}
}
// Read the touch panel once and report it as a pointer event, if there is one.
static bool readPointer(skateboard::PointerEvent& event) {
    return board.touchEvent(millis(),input.generation(),event);
}

#ifdef LOOKOUT_ALERT_TIMING_BENCH
// Observe complete full-screen writes; partial repaints cannot establish this endpoint.
class TimingDisplay final : public skateboard::Display {
    int nextY=0;
    uint32_t frameKey=0;
    bool reported=false;
public:
    bool write(skateboard::Rect rect,const uint16_t* pixels) override {
        if(!display.write(rect,pixels))return false;
        if(reported)return true;
        const auto size=board.screen();
        if(rect.y==0) {
            const auto key=matchlog::timingKey.load();
            frameKey=theScreen().timingTargetShown(key)?key:0;
            nextY=0;
        }
        if(rect.x!=0 || rect.w!=size.width || rect.y!=nextY)frameKey=0;
        nextY=rect.y+rect.h;
        if(frameKey && nextY==size.height && theScreen().timingTargetShown(frameKey)) {
            const auto at=millis();
            reported=true;
            Serial.printf("LATENCY,display_ms=%lu,actions=%u\n",static_cast<unsigned long>(at),theRuntime().appliedCount());
        }
        return true;
    }
};
static TimingDisplay timingDisplay;
#endif
static uint32_t touchedAt=0;
// Where the loop's time goes: the slowest single visit to each of its parts since the last LOOP
// line, in microseconds. A pass of seconds shows on the board as a page that stands still; this
// says which part stood. Counts only.
namespace looptime {
enum : uint8_t {Pointer,Tick,Paint,Write,Track,Keep,Radio,Nodes,Bridge,Vendor,Uploads,NodeUpdate,Keys,Files,Find,Capture,Drive,Parts};
static constexpr const char* names[Parts]={"pointer","tick","paint","write","track","keep","radio","nodes","bridge","vendor","uploads",
                                           "node_update","keys","files","find","capture","drive"};
static uint32_t worst[Parts]={},last=0,writing=0;
static inline void took(uint8_t part,uint32_t us){if(us>worst[part])worst[part]=us;}
static inline void done(uint8_t part){const uint32_t now=micros();took(part,now-last);last=now;}
struct Timed final : skateboard::Display {
    skateboard::Display& to;
    explicit Timed(skateboard::Display& d):to(d){}
    bool write(skateboard::Rect where,const uint16_t* pixels) override {const uint32_t began=micros();const bool ok=to.write(where,pixels);const uint32_t us=micros()-began;writing+=us;maprun::wrote(us);return ok;}
};
static void report() {
    char line[320];int at=std::snprintf(line,sizeof line,"LOOP");
    for(uint8_t i=0;i<Parts && at<int(sizeof line);++i)at+=std::snprintf(line+at,sizeof line-at,",%s_us=%lu",names[i],static_cast<unsigned long>(worst[i]));
    Serial.println(line);
    for(uint32_t& each:worst)each=0;
}
}
void loop() {
    if(chargeOnly){charge::step();return;}
    {static uint32_t lookAt=0;if(millis()-lookAt>=1000){lookAt=millis();memory::look();}}
    {static uint32_t memAt=0;if(!memAt || millis()-memAt>=60000){memAt=millis()|1;memory::report();}}
#ifdef LOOKOUT_LOW_MARK_BENCH
    {static bool begun=false;if(!begun){begun=true;lowmark::begin();}lowmark::step(c5::BleBridge::enabled() && c5::BleBridge::stats().connected,static_cast<uint32_t>(c5::ToneOut::played()));}
#endif
#ifdef LOOKOUT_FLEET_SCORE_BENCH
    static uint32_t reportedMask=0;
    const auto received=matchlog::receivedOrdinals.load(std::memory_order_relaxed);
    if(received!=reportedMask) {
        reportedMask=received;
        Serial.printf("FLEET,received=%lu\n",static_cast<unsigned long>(received));
    }
#endif
#ifdef LOOKOUT_BATTERY_DELIVERY_BENCH
    nodes::pollBattery();
#endif
#ifdef LOOKOUT_DELIVERY_BENCH
    nodes::pollDelivery();
#endif
    if(!runtimeAt || !theRuntime().running()) {
        if(!place::taskHandle)cellcharge::onBus(millis());     // A board that stays dark charges all the same, with no GPS task to tell the chip again.
        delay(10);return;
    }
    const uint32_t loopBegan=micros();
    reportPower();
    looptime::last=micros();
    // Each Wi-Fi pass as it ends, for STATUS: when, and whether the scan sweeps or stays on one channel.
    {
        static uint32_t told=0;
        portENTER_CRITICAL(&wifiPassGuard);
        const uint32_t pass=wifiCompletedPass,at=wifiCompletedAt;
        portEXIT_CRITICAL(&wifiPassGuard);
        if(pass!=told){told=pass;theScreen().wifiPass(at,c5::WifiScan::onlyChannel());}
    }
    skateboard::PointerEvent event{};
    const unsigned appliedBefore=theRuntime().appliedCount();
    // A touch on a dimmed screen only wakes it.
    const bool touching=readPointer(event);
    if(touching){touchedAt=millis()|1;place::quietUntil.store(touchedAt+400,std::memory_order_relaxed);}   // The GPS keeps off the shared bus while the screen is in use.
    if(touching && !backlight.pointer(event.phase,millis())) {
#ifdef LOOKOUT_TOUCH_DEBUG
        Serial.printf("TOUCH phase=%d x=%d y=%d gen=%lu ready=%d\n",(int)event.phase,event.point.x,event.point.y,
                      (unsigned long)event.generation,theRuntime().inputReady());
#endif
        theRuntime().pointer(event);
        if(theRuntime().appliedCount()!=appliedBefore) {
            if(theRuntime().lastApplied()==lookout::LookoutApp::DismissNodeJoins)Serial.println("UI,node_join_dismissed=1");
#ifdef LOOKOUT_TOUCH_DEBUG
            Serial.printf("  ACTION %lu\n",(unsigned long)theRuntime().lastApplied());
#endif
        }
    }
    // The application chooses the orientation; the board and display follow.
    const int wanted=theScreen().portrait()?0:1;
    if(wanted!=board.rotation()) {
        board.rotate(wanted);display.rotate(wanted);unchanged.forget();theRuntime().resize(board.screen());
    }
    // The backlight stays off until the first frame is on the glass.
    // These examples own the backlight level: apply it at the reveal and whenever it changes.
    // DIM AFTER turns it down when nobody has touched the screen; a touch or a new notice
    // brings it back.
    static uint8_t shown=0;
#ifdef LOOKOUT_ALERT_TIMING_BENCH
    auto& output=timingDisplay;
#elif defined(LOOKOUT_BENCH_NO_DISPLAY)
    // Bench only: after half a minute nothing more is sent to the screen, to see what the card's
    // write errors owe to the display sharing its bus.
    struct Quiet final : skateboard::Display {bool write(skateboard::Rect,const uint16_t*) override {return true;}};
    static Quiet quiet;
    skateboard::Display& output=millis()>30000?static_cast<skateboard::Display&>(quiet):static_cast<skateboard::Display&>(display);
#elif defined(LOOKOUT_LOW_MARK_BENCH)
    // Bench only: how long the display's own writes take, apart from the rest of a step.
    struct TimedDisplay final : skateboard::Display {
        bool write(skateboard::Rect where,const uint16_t* pixels) override {
            const uint32_t began=micros();const bool ok=display.write(where,pixels);lowmark::wrote(micros()-began);return ok;
        }
    };
    static TimedDisplay timedDisplay;
    auto& output=timedDisplay;
#else
    static looptime::Timed timedOutput{unchanged};
    unchanged.now(millis());
    auto& output=timedOutput;
#endif
    // DRAW: how long a whole new screen takes to reach the glass, strip by strip, and how long one
    // strip's step takes. Every ten seconds while anything was drawn. Counts only.
    static uint32_t drawFrames=0,drawSumMs=0,drawWorstMs=0,drawSteps=0,drawStepSumUs=0,drawStepWorstUs=0,drawAt=0,frameBegan=0;
    static bool drawing=false;
    const bool busyBefore=theRuntime().busy();
    const uint32_t stepBegan=micros();
    looptime::done(looptime::Pointer);looptime::writing=0;
    if(theRuntime().step(millis(),output).reveal){shown=0;backlight.wake(millis());}
    {   // A step that began with a frame under way drew a strip of it; any other asked the pages what is new.
        const uint32_t now=micros(),all=now-looptime::last;looptime::last=now;
        if(busyBefore){looptime::took(looptime::Write,looptime::writing);looptime::took(looptime::Paint,all-std::min(all,looptime::writing));}
        else looptime::took(looptime::Tick,all);
    }
    if(busyBefore || theRuntime().busy()) {
        const uint32_t took=micros()-stepBegan;++drawSteps;drawStepSumUs+=took;if(took>drawStepWorstUs)drawStepWorstUs=took;
        if(!drawing){drawing=true;frameBegan=millis();}
    }
    if(drawing && !theRuntime().busy()) {
        drawing=false;const uint32_t ms=millis()-frameBegan;++drawFrames;drawSumMs+=ms;if(ms>drawWorstMs)drawWorstMs=ms;
    }
    if(millis()-drawAt>=10000) {
        drawAt=millis();
        if(drawFrames)Serial.printf("DRAW,rows=%d,frames=%lu,mean_ms=%lu,worst_ms=%lu,steps=%lu,step_mean_us=%lu,step_worst_us=%lu,strips_sent=%lu,strips_same=%lu\n",LOOKOUT_STRIP_ROWS,
            static_cast<unsigned long>(drawFrames),static_cast<unsigned long>(drawSumMs/drawFrames),static_cast<unsigned long>(drawWorstMs),
            static_cast<unsigned long>(drawSteps),static_cast<unsigned long>(drawSteps?drawStepSumUs/drawSteps:0),static_cast<unsigned long>(drawStepWorstUs),
            static_cast<unsigned long>(unchanged.sent()),static_cast<unsigned long>(unchanged.skipped()));
        drawFrames=drawSumMs=drawWorstMs=drawSteps=drawStepSumUs=drawStepWorstUs=0;
        looptime::report();
    }
    backlight.after(theScreen().dimAfterMs());
    static uint32_t noticesSeen=0,mappedSeen=0;
    if(theScreen().noticesTold()!=noticesSeen){noticesSeen=theScreen().noticesTold();backlight.wake(millis());}
    if(const uint32_t mapped=theScreen().mappedTones()+theScreen().mappedCityTones();mapped!=mappedSeen){mappedSeen=mapped;backlight.wake(millis());}   // A mapped camera just ahead: as often as one may sound, whether or not it does.
    if(!place::taskHandle)place::step();                   // Only if the GPS task could not start.
    looptime::last=micros();
    matchlog::trackStep(place::now());looptime::done(looptime::Track);
    keep::step();cellcharge::step();looptime::done(looptime::Keep);
    if(!uploadOnly){paired::step();keep::radio();keep::dwell();looptime::done(looptime::Radio);nodes::step();charge::watchBoot();spectrumlive::step();lentrun::step();looptime::done(looptime::Nodes);}
    // BRIDGE: advertise to a phone or not, as the settings page says, and keep the link served.
    if(!uploadOnly) {
        const auto& settings=theScreen().settings();
        c5::BleBridge::setApp(settings.bridgeApp()==lookout::SettingsApp::BridgeApp::Biscuit?
            c5::BleBridge::App::Biscuit:c5::BleBridge::App::WarDriveGo);
        c5::BleBridge::enable(settings.bridge() && !spectrumlive::holdsBridge());   // SPECTRUM keeps the advertising off while it is open.
        {static uint32_t connectsSeen=0,runsSeen=0;const auto link=c5::BleBridge::stats();bridgefeed::connected.store(link.connected);bridgefeed::bluetoothAgain.store(link.connected && link.bluetoothAgain);
         bridgefeed::classicAsked.store(link.connected && link.classicAsked);c5::BleBridge::classic(nodes::classicNow(millis()));
         {static char last[sizeof link.command]{};static uint32_t runs=0;
          if(strcmp(last,link.command) || runs!=link.runs){memcpy(last,link.command,sizeof last);runs=link.runs;Serial.printf("BISCUIT,asked=%s,refused=%d,scans=%lu\n",link.command,link.refused,static_cast<unsigned long>(link.runs));}}
         if(link.connections!=connectsSeen || link.runs!=runsSeen){connectsSeen=link.connections;runsSeen=link.runs;bridgefeed::newPhone();}}
        c5::BleBridge::tick(millis());
#ifdef LOOKOUT_PHONE_PACE_BENCH
        pacebench::step();
#endif
        c5::ChameleonClient::want(theScreen().wantsUltra() && !c5::BleBridge::stats().connected);
        const auto ultra=c5::ChameleonClient::status();
        theScreen().ultraStatus(ultra);
        static lookout::ConnectionsApp::UltraStatus lastUltra;
        if(lastUltra.state!=ultra.state || lastUltra.info.firmware!=ultra.info.firmware ||
           lastUltra.info.battery!=ultra.info.battery || lastUltra.info.mode!=ultra.info.mode ||
           lastUltra.info.slot!=ultra.info.slot) {
            lastUltra=ultra;
            const unsigned fields=(ultra.info.firmware!=0xffff)+(ultra.info.battery>=0)+
                                  (ultra.info.mode>=0)+(ultra.info.slot>=0);
            Serial.printf("ULTRA,state=%u,fields=%u\n",unsigned(ultra.state),fields);
        }
        static uint32_t told=0;
        if(c5::BleBridge::enabled() && millis()-told>=10000) {
            told=millis();
            const auto b=c5::BleBridge::stats();
            unsigned pending=0;unsigned long overflow=0,stale=0,given=0,givenNew=0,overNew=0,replaced=0;bridgefeed::stats(pending,overflow,&stale,&given,&givenNew,&overNew,&replaced);
            unsigned btHeld=0;unsigned long btOver=0,btStale=0,btGiven=0,btConn=0,btLong=0,btWindows=0;bridgefeed::deviceStats(btHeld,btOver,btStale,btGiven,btConn,btLong,&btWindows);
            Serial.printf("BRIDGE,available=%d,connected=%d,streaming=%d,sent=%lu,queued=%u,rx_drops=%lu,tx_retries=%lu,tx_held=%lu,connects=%lu,disconnects=%lu,last_reason=%ld,networks_held=%u,feed_over=%lu,feed_over_new=%lu,feed_replaced=%lu,feed_stale=%lu,feed_given=%lu,feed_new=%lu,feed_room=%u,bt_sent=%lu,bt_held=%u,bt_over=%lu,bt_stale=%lu,bt_given=%lu,bt_conn=%lu,bt_long=%lu,bt_only=%d,bt_windows=%lu,phone_dbm=%d,interval=%u\n",
                          c5::BleBridge::available(),b.connected,b.streaming,static_cast<unsigned long>(b.sent),b.queued,static_cast<unsigned long>(b.rxDrops),
                          static_cast<unsigned long>(b.txRetries),static_cast<unsigned long>(b.txHeld),static_cast<unsigned long>(b.connections),static_cast<unsigned long>(b.disconnects),
                          static_cast<long>(b.lastDisconnectReason),pending,overflow,overNew,replaced,stale,given,givenNew,static_cast<unsigned>(lookout::phoneFeedCapacity),
                          static_cast<unsigned long>(b.sentBt),btHeld,btOver,btStale,btGiven,btConn,btLong,b.bluetoothOnly,btWindows,b.signal,b.connected?b.interval:0u);
            Serial.printf("BRIDGECLASSIC,radio=%d,asked=%d,sent=%lu\n",nodes::classicNow(millis()),b.classicAsked,static_cast<unsigned long>(b.sentClassic));
        }
    }
#ifdef LOOKOUT_LOW_MARK_BENCH
    {const uint32_t began=micros();matchlog::vendorLookup::poll(theScreen());lowmark::polled(micros()-began);}
#else
    looptime::done(looptime::Bridge);
    matchlog::vendorLookup::poll(theScreen());looptime::done(looptime::Vendor);
#endif
    if(!updateOnly && !boardOnly)uploads::step();
    looptime::done(looptime::Uploads);
    if(!boardOnly)nodeupdate::step();
    selfupdate::step();cardholds::step();ownwatch::step();looptime::done(looptime::NodeUpdate);
    if(!uploadOnly)uploadkeys::step();
    looptime::done(looptime::Keys);
    // FILES: pass on what the page asks for, and hand it the list when the card's task has it.
    {
        namespace c=matchlog::cardlist;
        static uint32_t asked=0,shown=0;
        auto& files=theScreen().files();
        if(const char* name=files.wantsDelete()) {
            if(!c::removeWanted.load() && !c::removed.load()){std::snprintf(c::remove,sizeof c::remove,"%s",name);c::removeWanted.store(true);}
            if(c::removed.load()){c::removed.store(false);files.deleted();}
        }
        // The screen and card share one bus. Finish the current frame before the card read.
        static bool waiting=false;
        if(files.wantsPurge() && !c::purgeWanted.load() && !c::purgeDone.load())c::purgeWanted.store(true);
        if(c::purgeDone.load()){c::purgeDone.store(false);files.purged(c::purgedCount.load());}
        if(files.wantsList()!=asked){asked=files.wantsList();waiting=true;}
        if(waiting && c::guard && !theRuntime().busy()) {
            waiting=false;
            xSemaphoreTake(c::guard,portMAX_DELAY);
            c::requestedListing=files.listing();c::wanted.store(asked);
            xSemaphoreGive(c::guard);
        }
        if(c::guard && c::done.load()!=shown) {
            xSemaphoreTake(c::guard,portMAX_DELAY);
            shown=c::done.load();
            if(shown==files.wantsList())theScreen().filesList(c::entries,c::count,c::total,c::totalKilobytes,c::card,c::readError);
            xSemaphoreGive(c::guard);
        }
    }
    maprun::step();
    matchlog::drivefacts::poll(theScreen(),theRuntime().busy());
    looptime::done(looptime::Files);
    // HUNT on a Bluetooth device: the scan follows it, and the meter and the beep get its signal
    // at every advertisement it sends, not once a pass. Leaving the page lets it go.
    {
        theScreen().huntClock(millis());
        turning::step();radarlive::step();
        uint8_t target[6];static uint32_t told=0;
        if(theScreen().huntTarget(target)) {
            c5::BleScan::follow(target);
            int8_t dbm=0;uint32_t heard=0,ago=0;
            const bool available=c5::BleScan::followed(dbm,heard,ago);
            const bool accepted=available && ago<3000;
            if(accepted)theScreen().huntSignal(dbm,millis()-ago,true,c5::BleScan::followedLast());   // The meter gets the smoothed figure, the direction the reading itself.
            if(millis()-told>=5000){told=millis();Serial.printf("HUNT,following=1,samples=%lu,available=%d,age_ms=%lu,accepted=%d,table_age_ms=%lu\n",
                static_cast<unsigned long>(heard),available,static_cast<unsigned long>(ago),accepted,
                static_cast<unsigned long>(theScreen().huntTableAgeMs()));}
        } else c5::BleScan::unfollow();
        {   // A Bluetooth Classic one: no radio here hears it, and a node that inquires is told which (src/classic_seek.h).
            uint8_t whom[6]{};static bool was=false;static uint32_t seekTold=0;
            const bool seeks=theScreen().seeksClassic(whom);
            if(seeks || was)nodes::seek(seeks,whom);
            was=seeks;
            if(seeks && millis()-seekTold>=5000){seekTold=millis();Serial.printf("FIND,classic=1,asked=%lu,answers_in=%lu\n",static_cast<unsigned long>(nodes::seeksSaid.load()),static_cast<unsigned long>(bluenode::classicIn.load()));}
        }
        // FIND on Wi-Fi: the radio sits on the target's channel and every frame from it is a reading.
        uint8_t channel=0;static uint32_t wifiTold=0;
        if(theScreen().findWifiTarget(target,channel)) {
            matchlog::finder::follow(target,channel);
            if(channel && c5::WifiScan::onlyChannel()!=channel)c5::WifiScan::onlyChannel(channel);
            matchlog::finder::take([](const matchlog::finder::Heard& h){theScreen().huntSignal(h.dbm,h.at,h.steady);});
            if(millis()-wifiTold>=5000){wifiTold=millis();Serial.printf("FIND,wifi=1,channel=%u,frames=%lu,dropped=%lu\n",channel,
                static_cast<unsigned long>(matchlog::finder::frames),static_cast<unsigned long>(matchlog::finder::dropped));}
        } else if(matchlog::finder::stop()) {
            bool nodesOn=false;portENTER_CRITICAL(&nodes::guard);nodesOn=nodes::on;portEXIT_CRITICAL(&nodes::guard);
            c5::WifiScan::onlyChannel(nodesOn?skateboard::core::nodelink::reportChannel:0);    // Back to what the nodes want.
        }
    }
    looptime::done(looptime::Find);
    // REC CAPTURE: a capture file starts with each recording and stops with it. One started by hand
    // is left alone, and so is one already running when a recording starts.
    {
        static bool recWas=false,byRec=false;
        const bool rec=matchlog::recording.load();
        if(matchlog::capture::ring) {
            if(rec && !recWas && theScreen().settings().captureWithRec() && !matchlog::capture::wanted.load())
                {matchlog::capture::turn(nullptr,true);byRec=true;Serial.println("CAPTURE,with_recording=1");}
            if(!rec && recWas && byRec){matchlog::capture::turn(nullptr,false);byRec=false;}
        }
        recWas=rec;
    }
    looptime::done(looptime::Capture);
    theScreen().huntClock(millis());
    soundStep(theRuntime().appliedCount()!=appliedBefore);
    matchlog::driveStep(theScreen(),!theRuntime().busy());
    if(LOOKOUT_BENCH_CARD_LOAD)matchlog::benchReport();
    const uint8_t lamp=backlight.level(millis(),theScreen().brightness());
    if(theRuntime().revealed() && shown!=lamp){shown=lamp;place::backlight(shown);}
    looptime::done(looptime::Drive);
    if(const uint32_t took=micros()-loopBegan;took>worstLoopUs)worstLoopUs=took;
    delay(1);
}

#include "charge_mode.h"
#include "spectrum_live.h"
#include "lent_run.h"
#include "radar_run.h"
static_assert(sizeof(matchlog::drivefacts::Pieces)<=sizeof(maprun::Room) && alignof(matchlog::drivefacts::Pieces)<=alignof(maprun::Room));   // A saved drive is read in the map's room.
// The sizes tests/external_memory_test.cpp adds up, held to what is built: one that no longer fits its figure is put right in
// src/external_memory.h, and that test then says whether there is still room for it.
#if !defined(LOOKOUT_MAP_DRIVE_BENCH)
namespace memorycheck {
namespace m=lookout::memory;
static_assert(sizeof(maprun::Room)<=m::mapRoom && sizeof(maprun::Kept)<=m::mapKept && sizeof(maprun::AheadRoom)<=m::readersAhead && sizeof(maprun::Reading)<=m::mapReading && sizeof(FIL)<=m::fatFile);
static_assert(sizeof(metbefore::Held)<=m::earlierHeld && metbefore::Memory::most*sizeof(lookout::met::Record)<=m::earlierTable);
static_assert(sizeof(nodes::Node[nodes::mostNodes])<=m::nodeTable && nodes::most*sizeof(nodes::Held)<=m::nodesHeld && nodes::most*sizeof(skateboard::core::nodelink::Network)<=m::nodesFrozen);
static_assert(bluenode::most*sizeof(bluenode::Heard)<=m::bluetoothFromNodes && sizeof(bluenode::Classics)<=m::classicsFromNodes);
static_assert(sizeof(spectrumlive::Work)<=m::spectrumWork && radarlive::ringSize*sizeof(radarlive::Heard)<=m::radarRing);
static_assert(uploads::mostFound*sizeof(uploads::Found)<=m::uploadFound && uploads::ioBytes+uploads::answerBytes+uploads::bodyBytes+sizeof(uploads::up::Cuts)<=m::uploadIo && sizeof(uploads::Secrets)<=m::uploadSecrets);
static_assert(sizeof(cardput::Work)<=m::cardPut && sizeof(selfupdate::Page)<=m::updatePage && 32*sizeof(TaskStatus_t)<=m::taskList);
static_assert(matchlog::fileBufferBytes<=m::fileBuffer && std::size(matchlog::Sink::all)<=m::openFiles);
static_assert(c5::WifiScan::most<=m::networksAPass && sizeof(wifi_ap_record_t)<=m::driverRecord && c5::WifiScan::mostProbers<=m::probersAPass && c5::WifiScan::mostBeacons<=m::beaconsAPass &&
              c5::WifiScan::mostClients<=m::clientsAPass && c5::WifiScan::mostFromOthers<=m::devicesFromNodes && c5::BleScan::most<=m::bluetoothAPass && busy::mostWaiting<=m::busyWaiting);
}
#endif
