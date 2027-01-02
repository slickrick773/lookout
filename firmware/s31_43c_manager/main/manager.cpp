// Lookout on the Waveshare ESP32-S31-Touch-LCD-4.3C, built with ESP-IDF: a board that manages radio nodes with
// Lookout's own pages on it. What is in a build, and the bench's parts that are in none a person is given, are in
// main/CMakeLists.txt and bench/bench.cmake. What a handheld says of itself (SHARE POSITION) is shown by
// src/manager_page.h: counts, and the way driven on a plain page. Under it, a tile for each node, from
// the Hello the node sends its handheld at every visit: those are not sent to this board, so the radio
// also overhears the channel and keeps the link's Hellos out of what goes by. Everything else that goes
// by is dropped where it is seen. With S31_MANAGE the nodes' Hellos are answered from here, and what they hear is this board's.
//
// A map under the way driven, if the card has one: squares of plain RGB565 under /card/maps (see
// src/manager_map.h), read whole into PSRAM, with whose map it is from maps/credit.txt. A card may hold
// map packs instead, or as well: a folder each inside maps with a pack.txt that says its name, bounds, zooms
// and credit (src/manager_packs.h), read once for each mount of a card; a square is then asked only of the packs that hold
// it, and the pages say what the card holds and when no pack holds the place. A list of plate readers as mapped
// (maps/cameras.cam, src/manager_cameras.h) is marked over it, and one just ahead is told with a bar and no
// sound (manager_ahead_run.h): mapped, never heard. The card is only ever read. Bench builds: -DS31_MADE_UP_MAP=1 draws made-up squares wherever the handheld is, with no card,
// to see the drawing and its cost; -DS31_CARD_BENCH=1 times the card at start: nine of the squares it holds
// opened and read, a square's worth of sectors read under the file system, how those squares lie on the
// card, and nine made-up squares written, read back and removed; -DS31_FOLLOW=1 starts in the following
// view, which is otherwise a tap on FOLLOW; -DS31_PLACE_BENCH=1 times the page's layout and painting at start
// over a made-up way of 64 to 512 points.
//
// The place is held in memory for the drawing only. Nothing is written to flash or a card, and the cable
// carries counts: never a place, a name or an address.
#include "ff.h"
#include "manager_page.h"
#include "manager_packs.h"
#include <algorithm>
#include <miniz.h>
#include <new>
#ifdef S31_WATCH
#include "manager_watch.h"
#include <freertos/semphr.h>
#endif
#ifdef S31_MANAGE
#include "manager_deal.h"
#include "classic_seek.h"
#include "node_greeting.h"
#include "board_standing.h"
#endif
#ifdef S31_PAGES
#include "ble_watchlist.h"
#include "lookout_app.h"
#include "manager_drive.h"
#include "manager_drive_report.h"
#include "manager_figures.h"
#include "manager_pace.h"
#include "manager_keep.h"
#include "manager_names.h"
#include "manager_matches.h"
#include "manager_roster.h"
#include "settings_storage.h"
#include <nvs.h>
#include <nvs_flash.h>
#include "skateboard/backlight_policy.h"
#include "hand_over.h"
#include "manager_feed.h"
#include <esp_random.h>
#include "manager_way.h"
#include "way_heading.h"
#include "manager_cameras.h"
#include "name_watchlist.h"
#include "../../ws_c5_35/src/watchlist_data.h"
#include <new>
#endif
#ifdef S31_RECORD
#include "manager_clients.h"
#include "manager_record.h"
#include "manager_card.h"
#include "manager_drive_files.h"
#include "saved_card.h"
#include "manager_drive_read.h"
#include "manager_poi.h"
#endif
#include "skateboard/runtime.h"
#include "graphics/esp_lcd_frame_display.h"
#include "boards/ws_s31_43c.h"
#include "manager_restart.h"
#include "esp32-s31/node_radio.h"
#include <driver/gpio.h>
#include <driver/sdmmc_host.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <dirent.h>
#include <strings.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <esp_wifi.h>
#include <esp_mac.h>
#include <sys/time.h>
#include "board_clock.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include "manager_memsteps_run.h"                       // Bench only, -DS31_MEMSTEPS=1: memory after each step of the start.

namespace nodelink=skateboard::core::nodelink;
// The burst's quarter is had by putting the three largest fixed things in external memory (sdkconfig.burst).
#ifdef S31_BURST
#include "esp_heap_caps.h"
#include <new>
static void* room(size_t bytes) {void* at=heap_caps_calloc(1,bytes,MALLOC_CAP_SPIRAM);return at?at:calloc(1,bytes);}
// For Bluetooth and the sound beside the bursts: a queue whole, or a task's stack, had from external
// memory, and from internal memory as before when it cannot be. Only for a queue no interrupt sends to and a
// task that is never ended, never sleeps the chip and maps no flash: a write to flash leaves the cache running
// in this build (manager_burst_run.h), and a stack in external memory would not bear one that stopped it.
// A task's own record stays in internal memory (ESP-IDF's xTaskCreatePinnedToCoreWithCaps).
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/queue.h>
#include <freertos/task.h>
namespace roomy {
static unsigned queues=0,queuesExternal=0,stacks=0,stacksExternal=0;
static QueueHandle_t queue(UBaseType_t most,UBaseType_t each) {
    ++queues;
    if(QueueHandle_t made=xQueueCreateWithCaps(most,each,MALLOC_CAP_SPIRAM)){++queuesExternal;return made;}
    return xQueueCreate(most,each);
}
[[maybe_unused]] static BaseType_t task(TaskFunction_t code,const char* name,uint32_t stack,void* with,UBaseType_t priority,TaskHandle_t* made) {
    ++stacks;
    if(xTaskCreateWithCaps(code,name,stack,with,priority,made,MALLOC_CAP_SPIRAM)==pdPASS) {
        ++stacksExternal;
        S31_MEMSTEP_TASK(name,stack);                      // Asked for by name: the count's wrap does not see it.
        return pdPASS;
    }
    return xTaskCreate(code,name,stack,with,priority,made);   // As before, and said by the wrap.
}
// Counts only: how many were asked of external memory, and how many were had from it.
[[maybe_unused]] static void line() {std::printf("S31MEMMOVED,queues=%u,queues_external=%u,stacks=%u,stacks_external=%u\n",queues,queuesExternal,stacks,stacksExternal);}
}
#endif
static constexpr int stripRows=32;                     // Fifteen strips a page, 51 KB of internal memory.
static constexpr uint8_t network=0;                    // Open: what any Lookout handheld says on.
using Board=skateboard::boards::WsS3143c;
static Board board;
// The fuel gauge by the battery connector (Skateboard's backends/power/bq27220.h), read every five seconds
// in the loop, where the touch chip on the same bus is read. What it says goes to the header's battery.
// It forgets the cell's size when its power goes and takes 3,000 mAh for it, which makes 31 percent
// of a full cell, so the size is looked at with every reading and set when it is wrong: at once
// with next to nothing flowing, when the gauge judges the cell best, and after a minute whatever flows.
namespace gauge {
using Chip=skateboard::power::Bq27220;using Size=skateboard::power::Bq27220Size;
static constexpr uint16_t cellMah=1000;                 // The cell the board is sold with.
static bool found=false,cell=false;static Chip::Reading now;static uint32_t reads=0,failed=0;
static Size size;static uint16_t design=0;static uint32_t sets=0,setsFailed=0;
static uint16_t volts[3]{};                             // The last three, so that one sagging moment is not gone by.
static void step(uint32_t ms) {
    static uint32_t at=0,wrongAt=0,triedAt=0;static bool first=true,wrong=false;static unsigned tries=0;
    if(size.busy()) {
        board.gaugeSet(size,ms);
        if(size.busy())return;
        ++(size.ended()==Size::Ended::Set?sets:setsFailed);
        std::printf("S31GAUGE,size_set=%d,mah=%u,tries=%u,ma=%d\n",size.ended()==Size::Ended::Set,cellMah,tries,now.milliamps);
        at=ms;return;
    }
    if(!first && ms-at<5000)return;
    first=false;at=ms;found=board.gauged();
    if(!found)return;
    Chip::Reading r;
    if(!board.gaugeRead(r)){++failed;return;}
    volts[reads++%3]=r.millivolts;now=r;cell=Chip::plausible(r);
    if(!cell || !board.gaugeDesign(design))return;
    if(!Size::wrong(cellMah,design,r.fullMah)){wrong=false;tries=0;return;}
    if(!wrong){wrong=true;wrongAt=ms;}
    if(tries && ms-triedAt<(tries<3?30000u:600000u))return;
    if(!Size::quiet(cellMah,r.milliamps) && ms-wrongAt<60000)return;
    ++tries;triedAt=ms;size.begin(cellMah);
}
static bool setting() {return size.busy();}
static int8_t percent() {
    if(!found || !cell || !reads)return -1;
    const uint8_t most=Chip::mostPercent(std::max({volts[0],volts[1],volts[2]}));
    return static_cast<int8_t>(now.percent<most?now.percent:most);
}
static bool charging() {return found && cell && Chip::charging(now);}
static void line() {
    std::printf("S31GAUGE,found=%d,cell=%d,percent=%u,shown=%d,mv=%u,ma=%d,temp_tenths_c=%d,remaining_mah=%u,full_mah=%u,design_mah=%u,status=0x%04x,charging=%d,reads=%lu,failed=%lu,sets=%lu,sets_failed=%lu\n",found,cell,now.percent,percent(),now.millivolts,
                now.milliamps,now.tenthsCelsius,now.remainingMah,now.fullMah,design,now.status,charging(),(unsigned long)reads,(unsigned long)failed,(unsigned long)sets,(unsigned long)setsFailed);
}
}
static skateboard::graphics::EspLcdFrameDisplay display;
static skateboard::Input input;
#ifdef S31_BURST
static lookout::manager::Page& page=*new(room(sizeof(lookout::manager::Page))) lookout::manager::Page(input,Board::initialScreen);
#else
static lookout::manager::Page page(input,Board::initialScreen);
#endif
#ifdef S31_BURST
static uint16_t* const strip=static_cast<uint16_t*>(room(sizeof(uint16_t)*800*stripRows));
#else
static uint16_t strip[800*stripRows];
#endif
#ifdef S31_PAGES
static skateboard::Runtime* hosted=nullptr;            // Lookout's own app, made at start in external memory (pages, below).
static skateboard::Runtime& runtime() {return *hosted;}
#else
static skateboard::Runtime own(page,Board::initialScreen,strip,800*stripRows,stripRows);
static skateboard::Runtime& runtime() {return own;}
#endif

static uint32_t millis() {return static_cast<uint32_t>(esp_timer_get_time()/1000);}

// The board's clock, for the dates of the card's files. At a start it is taken from the clock chip, which
// keeps time through a power cut only with a cell in its holder. A handheld's Position frame carries its
// receiver's time: whenever that and the board disagree (src/board_clock.h, the handheld's own rule) the
// board is set, and the chip with it.
namespace boardclock {
static std::atomic<uint64_t> said{0};                  // The time a handheld said, and when it was heard: seconds, then milliseconds.
static bool chip=false,fromChip=false;static uint32_t sets=0,chipWrites=0,chipWritesFailed=0;
static void start() {
    chip=board.clocked();
    skateboard::clock::Pcf85063::Time t;
    if(!board.clockRead(t))return;
    const timeval now{static_cast<time_t>(skateboard::clock::Pcf85063::seconds(t)),0};
    fromChip=settimeofday(&now,nullptr)==0;
}
static void heard(uint32_t utc) {said.store(static_cast<uint64_t>(utc)<<32 | millis(),std::memory_order_relaxed);}   // In the radio's task.
static void step() {
    static uint64_t seen=0;
    const uint64_t now=said.load(std::memory_order_relaxed);
    if(now==seen)return;
    seen=now;
    const int64_t theirs=static_cast<int64_t>(now>>32)+(millis()-static_cast<uint32_t>(now))/1000;
    if(!lookout::board_clock::wantsSetting(static_cast<int64_t>(time(nullptr)),theirs))return;
    const timeval to{static_cast<time_t>(theirs),0};
    if(settimeofday(&to,nullptr)!=0)return;
    ++sets;
    skateboard::clock::Pcf85063::Time t;
    if(chip && skateboard::clock::Pcf85063::fromSeconds(static_cast<uint32_t>(theirs),t))++(board.clockWrite(t)?chipWrites:chipWritesFailed);
}
static void line() {
    skateboard::clock::Pcf85063::Time t;const bool kept=board.clockRead(t);
    const int64_t apart=kept?static_cast<int64_t>(skateboard::clock::Pcf85063::seconds(t))-static_cast<int64_t>(time(nullptr)):0;
    std::printf("S31CLOCK,chip=%d,from_chip_at_start=%d,chip_has_time=%d,chip_apart_s=%lld,sets=%lu,chip_writes=%lu,chip_writes_failed=%lu,dated=%d\n",chip,fromChip,kept,
                static_cast<long long>(apart),(unsigned long)sets,(unsigned long)chipWrites,(unsigned long)chipWritesFailed,time(nullptr)>1766000000);
}
}

// From the radio's task to the loop: one frame's sender, whom it was for, and what it said.
struct Said {
    bool hello;uint8_t from[3],to[3];bool toAll;int8_t signal;
    nodelink::PositionNow now;nodelink::Status status;uint32_t at;   // When the radio heard it.
    bool about;nodelink::HandheldNow self;                             // How a handheld itself is, and neither of the others.
};
static QueueHandle_t said;
static std::atomic<uint32_t> framesIn{0},positions{0},bad{0},dropped{0},overheardIn{0},hellos{0};
// What a handheld that is this board's node told from the air on another channel (told::handedOn): taken here once
// each, shown by the loop. Null until the pages have the room for it.
static std::atomic<lookout::told::Heard*> handsTold{nullptr};static portMUX_TYPE handsGuard=portMUX_INITIALIZER_UNLOCKED;
// One of the link's frames, however it came: a handheld's Position or a node's Hello is passed on, the rest left.
static void taken(const uint8_t* frame,size_t length,const uint8_t* to,int8_t signal) {
    nodelink::Header header;
    if(!nodelink::read(frame,length,network,header))return;
    if(header.kind==nodelink::Alerts) {
        if(lookout::told::Heard* heard=handsTold.load(std::memory_order_acquire)) {
            portENTER_CRITICAL(&handsGuard);const bool whole=heard->take(frame,length,header.node,millis());portEXIT_CRITICAL(&handsGuard);
            if(!whole)bad.fetch_add(1,std::memory_order_relaxed);
        }
        return;
    }
    if((header.kind!=nodelink::Position && header.kind!=nodelink::Hello && header.kind!=nodelink::Handheld))return;
    Said s{};
    if(header.kind==nodelink::Handheld) {
        s.about=true;std::memcpy(s.from,header.node,3);
        if(!nodelink::readHandheld(frame,length,s.self))bad.fetch_add(1,std::memory_order_relaxed);
        else if(xQueueSend(said,&s,0)!=pdTRUE)dropped.fetch_add(1,std::memory_order_relaxed);
        return;
    }
    s.hello=header.kind==nodelink::Hello;
    if(s.hello?!nodelink::readHello(frame,length,s.status):!nodelink::readPosition(frame,length,s.now)){bad.fetch_add(1,std::memory_order_relaxed);return;}
    std::memcpy(s.from,header.node,3);std::memcpy(s.to,to+3,3);s.signal=signal;s.at=millis();
    if(!s.hello && (s.now.marks&nodelink::HasTime))boardclock::heard(s.now.utc);
    s.toAll=to[0]==0xFF && to[1]==0xFF && to[2]==0xFF && to[3]==0xFF && to[4]==0xFF && to[5]==0xFF;
    (s.hello?hellos:positions).fetch_add(1,std::memory_order_relaxed);
    if(xQueueSend(said,&s,0)!=pdTRUE)dropped.fetch_add(1,std::memory_order_relaxed);
}
#ifdef S31_WATCH
// Bench only: every node's frames counted as they are overheard, in the radio's task and past the queue, for a
// trial of how much a board that is nobody's handheld misses. Counts only.
static lookout::manager::Watch watch,watchNow;static SemaphoreHandle_t watchLock=nullptr;
static void watched(const uint8_t* frame,size_t length) {
    if(!watchLock)return;
    xSemaphoreTake(watchLock,portMAX_DELAY);watch.take(frame,length,network);xSemaphoreGive(watchLock);
}
static void watchLines(bool each) {
    xSemaphoreTake(watchLock,portMAX_DELAY);watchNow=watch;xSemaphoreGive(watchLock);
    const auto t=watchNow.totals();
    std::printf("S31WATCH,nodes=%lu,hellos=%lu,reports=%lu,report_repeats=%lu,reports_missed=%lu,networks=%lu,acknowledged=%lu,overheard=%lu,bluetooth=%lu,bluetooth_repeats=%lu,"
                "devices=%lu,others=%lu,bad=%lu,restarts=%lu,no_room=%lu\n",(unsigned long)t.nodes,(unsigned long)t.hellos,(unsigned long)t.reports,(unsigned long)t.reportRepeats,
                (unsigned long)t.reportsMissed,(unsigned long)t.networks,(unsigned long)t.acknowledged,(unsigned long)t.overheard,(unsigned long)t.bluetooth,(unsigned long)t.bluetoothRepeats,
                (unsigned long)t.devices,(unsigned long)t.others,(unsigned long)t.bad,(unsigned long)t.restarts,(unsigned long)watchNow.noRoom());
    for(size_t i=0;each && i<watchNow.count();++i) {
        const auto& n=watchNow.node(i);
        std::printf("S31WATCH,node,place=%u,hellos=%lu,reports=%lu,report_repeats=%lu,reports_missed=%lu,networks=%lu,acknowledged=%lu,overheard=%lu,bluetooth=%lu,bluetooth_repeats=%lu,"
                    "devices=%lu,others=%lu,bad=%lu,restarts=%lu\n",(unsigned)i,(unsigned long)n.hellos,(unsigned long)n.reports,(unsigned long)n.reportRepeats,(unsigned long)n.reportsMissed,
                    (unsigned long)n.networks,(unsigned long)n.acknowledged(),(unsigned long)n.overheard(),(unsigned long)n.bluetooth,(unsigned long)n.bluetoothRepeats,(unsigned long)n.devices,
                    (unsigned long)n.others,(unsigned long)n.bad,(unsigned long)n.restarts);
    }
}
#endif
#ifdef S31_WATCH_AIR
// Bench only, with S31_WATCH: every sending of a frame between two boards, and every acknowledgement on the
// channel, to count how often a frame is on the air before it is answered. Needs a kit that gives them.
static lookout::manager::AirWatch air,airNow;static std::atomic<uint32_t> answersSeen{0};static bool airUp=false;
static void onAir(const skateboard::platform::esp32s31::NowOverheard& f,int8_t) {
    if(!watchLock)return;
    xSemaphoreTake(watchLock,portMAX_DELAY);air.sending(f.from,f.to,f.body,f.length,f.again,millis());xSemaphoreGive(watchLock);
}
static void answered(const uint8_t to[6],int8_t) {
    answersSeen.fetch_add(1,std::memory_order_relaxed);
    if(!watchLock)return;
    xSemaphoreTake(watchLock,portMAX_DELAY);air.answer(to,millis());xSemaphoreGive(watchLock);
}
static void airLines() {
    xSemaphoreTake(watchLock,portMAX_DELAY);airNow=air;xSemaphoreGive(watchLock);
    std::printf("S31AIR,up=%d,pairs=%u,answers_on_channel=%lu,no_room=%lu\n",airUp,(unsigned)airNow.count(),(unsigned long)answersSeen.load(),(unsigned long)airNow.noRoom());
    const auto& q=airNow.quiet();
    std::printf("S31AIR,quiet,stretches=%lu,sendings=%lu,total_ms=%lu,longest_ms=%lu,under_10=%lu,under_30=%lu,under_100=%lu,under_300=%lu,under_1000=%lu,over=%lu,up_ms=%lu\n",
                (unsigned long)q.stretches,(unsigned long)q.sendings,(unsigned long)q.totalMs,(unsigned long)q.longestMs,(unsigned long)q.by[0],(unsigned long)q.by[1],(unsigned long)q.by[2],
                (unsigned long)q.by[3],(unsigned long)q.by[4],(unsigned long)q.by[5],(unsigned long)millis());
    for(size_t i=0;i<airNow.count();++i) {
        const auto p=airNow.pair(i);
        std::printf("S31AIR,pair,place=%u,from_handheld=%d,frames=%lu,sendings=%lu,radio_again=%lu,code_again=%lu,again_answered=%lu,again_unanswered=%lu,answers=%lu,"
                    "once=%lu,twice=%lu,three=%lu,four=%lu,five_or_more=%lu\n",(unsigned)i,p.assigns>0,(unsigned long)p.frames,(unsigned long)p.sendings,(unsigned long)p.radioAgain,
                    (unsigned long)p.codeAgain,(unsigned long)p.againAnswered,(unsigned long)p.againUnanswered,(unsigned long)p.answers,(unsigned long)p.times[0],(unsigned long)p.times[1],
                    (unsigned long)p.times[2],(unsigned long)p.times[3],(unsigned long)p.times[4]);
    }
}
#endif
// The card's slot, mounted and let go as cards come and go, and how any task but the card's own uses the card.
#include "manager_mount_run.h"
#ifdef S31_RECORD
// What nodes hand this board, kept on its card as the handheld's own rows (src/manager_record.h),
// in a folder for each drive laid out as the handheld's (src/manager_card.h): Sightings.csv, a new drive each
// time a handheld says it has begun recording, and beside it the track of the places that handheld said and
// what the drive came to (src/manager_drive_files.h). The radio's task only copies a frame into a queue; a
// task of its own writes. Counts only on the cable.
#include "manager_cardput_run.h"
#include "manager_met_run.h"                          // Which things were told on earlier drives, for an alert's DETAILS.
#if defined(S31_LOGS) && defined(S31_PAGES) && defined(S31_MANAGE)
#include "manager_logs_card_run.h"                     // The scan journal, coverage, nodes and channels files: the card task's half.
#else
#undef S31_LOGS                                        // Asked for by -DS31_LOGS=1, and of no use without the pages and the managing.
#endif
// What the card holds that no flasher wrote, for ABOUT and NODE UPDATE: the handheld's small reads, in this task.
#include "manager_holds_run.h"
#ifdef S31_PAGES
#include "manager_capture_run.h"                       // CAPTURE: a pcap file of what this board's own radio hears.
#define S31_CAPTURE 1
#endif
namespace rec {
namespace cf=lookout::manager::cardfiles;
static constexpr const char* cardRoot="/card";
struct Item {uint32_t at;uint16_t length;uint8_t frame[nodelink::maxFrame];};
static QueueHandle_t queue=nullptr;static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static lookout::manager::Record::Counts shown;
static std::atomic<uint32_t> queueDropped{0},files{0},bytes{0},writeFailed{0},longestMs{0};static std::atomic<int> number{-1};static std::atomic<bool> isOpen{false};
// The drive's track and what it came to, for the cable and for DRIVE's distance.
static lookout::manager::Track::Counts trackShown;static lookout::manager::DriveFiles::Counts driveShown;static std::atomic<uint32_t> metres{0};
// What DRIVE's page is told of this board's own drive files (src/manager_drive_report.h): whole, under the guard.
static lookout::manager::DriveCard driveNow;
// A POI (src/manager_poi.h): the page's task asks, this namespace's task writes the row and answers.
static QueueHandle_t poiQueue=nullptr,poiAnswers=nullptr;
static void poiStart() {poiQueue=xQueueCreate(4,sizeof(lookout::manager::poi::Ask));poiAnswers=xQueueCreate(4,sizeof(uint8_t));}
[[maybe_unused]] static bool offerPoi(const lookout::manager::poi::Ask& ask) {return poiQueue && poiAnswers && xQueueSend(poiQueue,&ask,0)==pdTRUE;}
// The match log: every row the list marks or raises, on the card whether or not anything is recording, in the
// handheld's columns (src/manager_matches.h). A new file at the first match after a start. Written by this
// namespace's one task, so the loop that draws never waits for the card.
struct Match {uint32_t ms;const char* radio;const char* label;bool alert,warn;uint8_t address[6];char name[13];char detail[8];int8_t dbm;};
static QueueHandle_t matchQueue=nullptr;
static std::atomic<uint32_t> matchLines{0},matchFailed{0},matchDropped{0},matchNoCard{0};static std::atomic<int> matchNumber{-1};   // matchNoCard: told with no card in.
static void offerMatch(const Match& m) {
    if(!matchQueue || xQueueSend(matchQueue,&m,0)!=pdTRUE)matchDropped.fetch_add(1,std::memory_order_relaxed);
}
// A row already written out, for what is told from the air (src/air_alerts.h, matchRow): into the same file.
// False when there was no room for it just now, so that its teller keeps it for another try.
struct AirLine {char text[208];};
static QueueHandle_t airQueue=nullptr;
static bool offerAir(const char* text) {
    if(!airQueue){matchDropped.fetch_add(1,std::memory_order_relaxed);return true;}   // No room was to be had for the queue: nothing to keep it for.
    if(!cardmount::in())return false;                          // No card: its teller keeps it for one.
    AirLine a{};std::snprintf(a.text,sizeof a.text,"%s",text);
    return xQueueSend(airQueue,&a,0)==pdTRUE;
}
// The clients and probes file (src/manager_clients.h): the Wi-Fi devices nodes hand over, in the handheld's own
// columns, as Lookout/Logs/Clients/lookout_clients_NNN.csv, where the handheld keeps its own. As the handheld's: a row when a device is first heard on a
// network or asking for one and another when that changes, whether or not anything is recording, a new file
// at the first row after a start, the place a handheld last said when there is one. The loop that makes the
// passes hands each row to a queue whose room is in external memory; this namespace's task writes.
static QueueHandle_t clientQueue=nullptr;static std::atomic<uint32_t> clientDropped{0};static std::atomic<int> clientNumber{-1};
static lookout::manager::ClientFile::Counts clientShown;
static void clientStart() {
    static constexpr size_t most=512;static StaticQueue_t fixed;             // A whole pass of both lists.
    if(auto* store=static_cast<uint8_t*>(heap_caps_malloc(most*sizeof(lookout::manager::ClientLine),MALLOC_CAP_SPIRAM)))
        clientQueue=xQueueCreateStatic(most,sizeof(lookout::manager::ClientLine),store,&fixed);
}
// In the loop's task. False when there was no room: the row is then offered again at the next pass that hears it.
[[maybe_unused]] static bool offerClient(const lookout::manager::ClientLine& l) {
    if(!cardmount::in())return false;                          // No card: no file to have had the row, so it is offered again.
    if(clientQueue && xQueueSend(clientQueue,&l,0)==pdTRUE)return true;
    clientDropped.fetch_add(1,std::memory_order_relaxed);
    return false;
}
// A Bluetooth device this board's own radio heard, for a row beside the nodes'. Only while a file is open;
// the queue's room is in external memory.
struct Own {uint32_t at;uint8_t address[6];int8_t signal;uint16_t company;char name[skateboard::core::bleNameMost+1];};
static QueueHandle_t ownQueue=nullptr;static std::atomic<uint32_t> ownDropped{0};
static void ownStart() {
    static constexpr size_t most=256;static StaticQueue_t fixed;
    if(auto* store=static_cast<uint8_t*>(heap_caps_malloc(most*sizeof(Own),MALLOC_CAP_SPIRAM)))ownQueue=xQueueCreateStatic(most,sizeof(Own),store,&fixed);
}
[[maybe_unused]] static void offerOwn(const skateboard::core::BleHeard& d) {
    if(!ownQueue || !isOpen.load(std::memory_order_relaxed))return;
    Own o{};o.at=millis();std::memcpy(o.address,d.address,6);o.signal=d.signal;o.company=d.company;std::snprintf(o.name,sizeof o.name,"%s",d.name);
    if(xQueueSend(ownQueue,&o,0)!=pdTRUE)ownDropped.fetch_add(1,std::memory_order_relaxed);
}
static void offer(const uint8_t* frame,size_t length) {
    if(!queue || length<4 || length>nodelink::maxFrame || (frame[3]!=nodelink::Report && frame[3]!=nodelink::Bluetooth && frame[3]!=nodelink::Classic && frame[3]!=nodelink::Position))return;
    Item item;item.at=millis();item.length=static_cast<uint16_t>(length);std::memcpy(item.frame,frame,length);
    if(xQueueSend(queue,&item,0)!=pdTRUE)queueDropped.fetch_add(1,std::memory_order_relaxed);
}
#ifdef S31_PAGES
// FILES: this board's card as the handheld's own pages show a handheld's (src/manager_card.h): the Lookout
// folder and what is in it, a folder for each drive, one file deleted when the page asks and its DELETE is
// confirmed, and the logs not open now deleted by DELETE OLD LOGS (src/old_logs.h). The page asks and the loop passes it
// on (pages::filesStep); this namespace's task does the card's part, and the guard is held only to hand over.
// A file being written is never deleted.
static lookout::FilesApp::Entry listed[lookout::FilesApp::most];
static size_t listCount=0,listTotal=0;static uint32_t listKilobytes=0;static bool listRead=false,listCard=false;   // listCard: a card was in when the list was made.
static std::atomic<uint32_t> listMoved{0};static std::atomic<bool> listAgain{false};   // Each list handed over; the same list wanted anew, a card having come or gone.
static lookout::FilesApp::Listing listAsked{};
static std::atomic<uint32_t> listWanted{0},listDone{0},purged{0},filesRemoved{0},filesRefused{0};
static char removeName[112];static std::atomic<bool> removeWanted{false},removeDone{false},purgeWanted{false},purgeDone{false};
static SemaphoreHandle_t listGuard=nullptr;
// By the page's path, as the page names its files.
static bool openNow(const char* page) {
    char mine[cf::pathRoom];
    if(isOpen.load())for(const char* leaf:{"Sightings.csv","Track.gpx","Summary.csv"})if(cf::drivePage(mine,sizeof mine,number.load(),leaf) && !strcasecmp(mine,page))return true;
    if(matchNumber.load()>=0 && cf::logPage(mine,sizeof mine,cf::alerts,cf::alertsStem,matchNumber.load()) && !strcasecmp(mine,page))return true;
    if(clientNumber.load()>=0 && cf::logPage(mine,sizeof mine,cf::clients,cf::clientsStem,clientNumber.load()) && !strcasecmp(mine,page))return true;
    if(capture::openNow(page))return true;
#ifdef S31_LOGS
    if(logs::openNow(page))return true;
#endif
    return false;
}
static void filesService() {
    const bool card=cardmount::usable();                           // With no card: nothing removed, and a list that says so.
    if(removeWanted.load()) {
        const bool gone=card && cf::removeFile(cardRoot,removeName,openNow);
        if(gone)metbefore::deleted(removeName);
        (gone?filesRemoved:filesRefused).fetch_add(1,std::memory_order_relaxed);removeWanted.store(false);removeDone.store(true);
    }
    if(purgeWanted.load()) {                                       // A few files a turn: what the nodes send for a drive waits meanwhile.
        static cf::Purge old;static bool begun=false;
        if(!begun){old.begin();begun=true;}
        if(!card || old.step(cardRoot,openNow)){purged.store(old.gone());begun=false;purgeWanted.store(false);purgeDone.store(true);}
    }
    const uint32_t wanted=listWanted.load();const bool again=listAgain.exchange(false);
    if(!listGuard || (wanted==listDone.load() && !again))return;
    static lookout::FilesApp::Entry found[lookout::FilesApp::most];
    xSemaphoreTake(listGuard,portMAX_DELAY);const auto asked=listAsked;xSemaphoreGive(listGuard);
    const cf::Listed got=card?cf::list(cardRoot,asked,found,openNow):cf::Listed{};
    xSemaphoreTake(listGuard,portMAX_DELAY);
    for(size_t i=0;i<got.count;++i)listed[i]=found[i];
    listCount=got.count;listTotal=got.total;listKilobytes=got.kilobytes;listRead=got.read || !card;listCard=card;
    listDone.store(wanted);listMoved.fetch_add(1);
    xSemaphoreGive(listGuard);
}
// A saved drive's page (src/manager_drive_read.h): the page's task says which drive under the guard, this
// namespace's task reads it a piece a turn and hands over what is known, and the way driven, by copy.
static lookout::manager::DriveRead* driveRead=nullptr;static const skateboard::core::Watchlist* driveList=nullptr;
static lookout::FilesApp::DriveFacts driveFacts{};static lookout::drives::Route* driveHanded=nullptr;static lookout::drives::Route* driveDrawn=nullptr;
static int driveWanted=-1;static uint32_t driveAsking=0,driveFor=0;static bool driveTrack=false,driveRouted=false;   // Under the guard.
static std::atomic<uint32_t> driveMoved{0};static std::atomic<bool> driveReading{false};
static lookout::manager::DriveRead::Counts driveReadShown;static std::atomic<uint32_t> driveLongestMs{0};
static lookout::manager::DriveAsked driveAsked;              // The card's task alone: which asking was answered, and from which mount.
static std::atomic<uint32_t> driveForgotten{0};             // Reads let go of because the card went.
// What is known of the page's drive now, handed to the page's task if it has changed.
static void driveHand() {
    static uint32_t handed=0;
    driveReading.store(driveRead->reading());
    if(driveRead->moved()==handed)return;
    handed=driveRead->moved();
    xSemaphoreTake(listGuard,portMAX_DELAY);
    driveFacts=driveRead->facts();driveRouted=driveRead->routed() && driveHanded;
    if(driveRouted)*driveHanded=driveRead->route();
    driveFor=driveAsked.asking();driveMoved.fetch_add(1);
    xSemaphoreGive(listGuard);
}
// The card is being let go: the read's file is forgotten, not closed, and the page told there is no card. It
// is told so of what it is asking now, not of the last asking answered: one made just before the loss, which
// no read had begun for, would otherwise never be answered.
static void driveLetGo() {
    if(!driveRead || !listGuard)return;
    xSemaphoreTake(listGuard,portMAX_DELAY);const uint32_t asking=driveAsking;xSemaphoreGive(listGuard);
    lookout::manager::driveNoCard(*driveRead,driveAsked,asking,cardmount::gate.generation());
    driveForgotten.fetch_add(1,std::memory_order_relaxed);
    driveHand();
}
static void driveService(uint32_t now) {
    if(!driveRead || !listGuard)return;
    xSemaphoreTake(listGuard,portMAX_DELAY);const int wanted=driveWanted;const uint32_t asking=driveAsking;const bool track=driveTrack;xSemaphoreGive(listGuard);
    const uint32_t card=cardmount::gate.generation();          // This task mounts: the last mount, and the card in now while it is usable.
    if(!cardmount::usable()) {                                  // With no card the page's drive waits for one, and a page opened meanwhile is told so, once.
        if(wanted>=0 && driveAsked.due(asking,card)){lookout::manager::driveNoCard(*driveRead,driveAsked,asking,card);driveHand();}
        return;
    }
    if(wanted<0)driveRead->stop();                             // The page has been left.
    else if(driveAsked.due(asking,card)){driveAsked.answering(asking,card);driveRead->start(wanted,track,isOpen.load()?number.load():-1,driveList);}   // Asked anew, or a card mounted since it was answered.
    else if(driveRead->reading()) {
        const uint32_t began=millis();driveRead->step(now);
        const uint32_t took=millis()-began;if(took>driveLongestMs.load())driveLongestMs.store(took);
    }
    driveHand();
}
#endif
static void run(void*) {
    static constexpr size_t slots=16384,room=8192;
    auto* table=static_cast<skateboard::core::RecordGate::Entry*>(heap_caps_calloc(slots,sizeof(skateboard::core::RecordGate::Entry),MALLOC_CAP_SPIRAM));
    auto* held=static_cast<char*>(heap_caps_malloc(room,MALLOC_CAP_SPIRAM));
    static lookout::manager::Record record(table,table?slots:0);
    // Beside the rows: the drive's track and what it came to. What tells things apart, and the points that
    // wait for the card, are in external memory; without it there is a track and no summary.
    const auto words=[](size_t count){return static_cast<uint32_t*>(heap_caps_malloc(count*sizeof(uint32_t),MALLOC_CAP_SPIRAM));};
    static lookout::drives::Distinct things(words(lookout::drives::Distinct::slots),lookout::drives::Distinct::slots),told(words(1024),1024);
    static constexpr size_t trackRoom=4096;
    static lookout::manager::DriveFiles drive(cardRoot,static_cast<char*>(heap_caps_malloc(trackRoom,MALLOC_CAP_SPIRAM)),trackRoom,&things,&told);
    // Rows that waited for the card and went with a write it refused, and what the page is told of the drive closed last.
    uint32_t rowsWaiting=0,rowsGone=0,drivesClosed=0,bytesBefore=0,tracksBefore=0;int closedNumber=-1;bool reached=false,closedRows=false,closedTrack=false;
    // Rows the card took and has not yet synced; which card (the count of mounts) the open drive and the last closed are on; a drive the card went from under.
    uint32_t rowsUnsynced=0,openedCard=0,syncedLength=0,triedLength=0;bool lostUnder=false;
    lookout::SavedCard savedDrive;                                      // Which card the last closed is on, and whether that one is back.
    const auto outside=[&] {return lookout::manager::Tally::Outside{writeFailed.load(),record.counts().notWritten+queueDropped.load()+ownDropped.load()+rowsGone};};
#ifdef S31_PAGES
    {   // A saved drive's page reads with these, all in external memory.
        static lookout::drives::Distinct readThings(words(lookout::drives::Distinct::slots),lookout::drives::Distinct::slots);
        const auto way=[] {return static_cast<lookout::drives::Route*>(heap_caps_calloc(1,sizeof(lookout::drives::Route),MALLOC_CAP_SPIRAM));};
        driveHanded=way();driveDrawn=way();
        static lookout::manager::DriveRead reads(cardRoot,&readThings,way(),static_cast<char*>(heap_caps_malloc(lookout::manager::DriveRead::pieceBytes,MALLOC_CAP_SPIRAM)));
        driveRead=&reads;
    }
#endif
    metbefore::begin();
    int file=-1,pending=-1;size_t used=0;uint32_t flushed=millis();
    int matchFile=-1;bool matchTried=false,matchUnsynced=false;uint32_t matchSynced=millis();
    static lookout::manager::ClientFile clientRows(static_cast<char*>(heap_caps_malloc(room,MALLOC_CAP_SPIRAM)),room);
    int clientFile=-1;bool clientTried=false,clientUnsynced=false;uint32_t clientSynced=millis();
    // The writers, as the card's watch numbers them (manager_mount_run.h): 1 a drive's rows, 2 its track, 3 the match log, 4 the clients' file.
    const auto clientWrite=[&](const char* text,size_t length) {
        if(clientFile<0 || !cardmount::usable())return false;
        errno=0;
        if(write(clientFile,text,length)!=static_cast<ssize_t>(length)){cardmount::refused(4,1,errno);return false;}
        clientUnsynced=true;return true;
    };
    const auto flush=[&]() {
        if(file<0 || !used)return true;
        const uint32_t began=millis();
        errno=0;
        const bool ok=cardmount::usable() && write(file,held,used)==static_cast<ssize_t>(used);
        const uint32_t took=millis()-began;if(took>longestMs.load())longestMs.store(took);
        if(ok){bytes.fetch_add(static_cast<uint32_t>(used),std::memory_order_relaxed);rowsUnsynced+=rowsWaiting;}
        else{writeFailed.fetch_add(1,std::memory_order_relaxed);rowsGone+=rowsWaiting;cardmount::refused(1,1,errno);}
        used=0;rowsWaiting=0;
        return ok;
    };
    // The card is lost (manager_mount_run.h): every file of this task's is forgotten as it is, nothing more is
    // sent to the card, and it is unmounted once no other task is using it. A drive cut short counts as
    // closed, with what had reached the card.
    const auto letGo=[&] {
        cardmount::shut();
        if(file>=0) {
            file=-1;isOpen.store(false);rowsGone+=rowsWaiting+rowsUnsynced;rowsWaiting=rowsUnsynced=0;used=0;
            ++drivesClosed;closedNumber=number.load();closedRows=reached;closedTrack=drive.counts().tracks!=tracksBefore;savedDrive.closed(closedRows?closedNumber:-1,syncedLength,openedCard,triedLength);
            drive.cardLost();lostUnder=true;
        }
        pending=-1;matchFile=-1;matchNumber.store(-1);matchTried=matchUnsynced=false;clientFile=-1;clientNumber.store(-1);clientTried=clientUnsynced=false;
#ifdef S31_PAGES
        driveLetGo();
        listAgain.store(true);
#endif
        if(cardput::work)cardput::work->card.forget();
        metbefore::cardGone();
#ifdef S31_LOGS
        logs::cardLost();
#endif
        cardmount::letGo();
    };
    const auto keep=[&](const char* text,size_t length) {
        if(file<0 || !held || length>room)return false;
        if(used+length>room && !flush())return false;
        std::memcpy(held+used,text,length);used+=length;++rowsWaiting;
        drive.kept(text,length);
        return true;
    };
    for(;;) {
        Item item;
        bool reading=false;
#ifdef S31_PAGES
        reading=driveReading.load();                               // A drive being read for its page: the next piece now, not in half a second.
#endif
        const bool got=xQueueReceive(queue,&item,pdMS_TO_TICKS(reading || cardput::active.load(std::memory_order_relaxed)?2:500))==pdTRUE;   // Nor while a file comes through the cable.
        // The card itself: looked for while there is none, asked how it is while nothing is written to it, let go once lost.
        switch(cardmount::watch.next(millis())) {
        case lookout::manager::CardWatch::Do::Mount:
            if(cardmount::attempt(millis(),true)) {                  // A card, the same or another: every writer begins anew on it.
                pending=-1;matchTried=clientTried=false;
#ifdef S31_PAGES
                listAgain.store(true);
#endif
            }
            break;
        case lookout::manager::CardWatch::Do::Ask: cardmount::ask(millis());break;
        case lookout::manager::CardWatch::Do::LetGo: letGo();break;
        default: break;
        }
        const uint32_t now=millis();
        if(got && item.frame[3]==nodelink::Position) {
            nodelink::Header h;nodelink::PositionNow p;
            if(nodelink::read(item.frame,item.length,network,h) && nodelink::readPosition(item.frame,item.length,p)) {
                const uint32_t before=record.counts().places;
                record.place(h.node,p,item.at);
                const bool followed=record.counts().places!=before;
                drive.position(p,followed,item.at);                // A point of the track, when it is the handheld listened to.
                if(followed)metbefore::at(p);
            }
        }
        const bool wanted=record.wanted(now);
        if(!wanted)lostUnder=false;
        if(wanted && file<0 && held && cardmount::usable()) {
            // A folder for the drive, the first number free. One whose rows could not be begun is tried again, not left behind for another.
            if(pending<0)pending=cf::newDrive(cardRoot);
            char name[cf::pathRoom];
            file=pending>=0 && cf::drivePath(name,sizeof name,cardRoot,pending,"Sightings.csv")?open(name,O_WRONLY|O_CREAT|O_EXCL,0666):-1;
            if(file>=0) {
                number.store(pending);pending=-1;files.fetch_add(1,std::memory_order_relaxed);isOpen.store(true);record.began();used=0;
                reached=false;bytesBefore=bytes.load(std::memory_order_relaxed);tracksBefore=drive.counts().tracks;
                rowsUnsynced=syncedLength=triedLength=0;openedCard=cardmount::gate.generation();
                if(!lostUnder)metbefore::began();                       // A drive a card went from under is the same drive on the next.
                lostUnder=false;
                drive.began(number.load(),now,outside());
                char head[skateboard::core::wigle::headerRoom];
                const int size=skateboard::core::wigle::header(head,sizeof head,"lookout","ws-s31-43c","LOOKOUT");
                if(size>0)keep(head,static_cast<size_t>(size));
                rowsWaiting=0;flushed=now;                                 // The file's opening lines are no rows.
            } else {
                writeFailed.fetch_add(1,std::memory_order_relaxed);cardmount::notBegun(1);
                if(pending>=0 && errno==EEXIST)pending=-1;             // Rows are there already: not this drive's folder.
            }
        }
        // The first time known is the drive's start. For what is met, a drive the card went from under goes on while none is in.
        if(drive.open() || lostUnder){skateboard::core::wigle::Stamp at;if(record.stamp(now,at)){if(drive.open())drive.dated(at);metbefore::known(at);}}
        if(got && item.frame[3]!=nodelink::Position)record.take(item.frame,item.length,network,item.at,keep);
        // By this task's clock, not the moment it was heard: a place said since would otherwise be later than
        // the sighting, and the record would take the handheld for silent. It waits here half a second at most.
        for(Own o;ownQueue && xQueueReceive(ownQueue,&o,0)==pdTRUE;)record.heard(o.address,o.name,o.signal,o.company,now,keep);
        if(file>=0 && cardmount::usable() && (!wanted || now-flushed>=5000)) {
            const bool put=flush(),safe=put && fsync(file)==0;flushed=now;
            if(put && !safe)cardmount::refused(1,2,errno);
            // How long the file is, asked of the file: a write cut short on a full card leaves its first part there and is not in `bytes`.
            const off_t end=lseek(file,0,SEEK_CUR);const uint32_t length=end>0?static_cast<uint32_t>(end):0;
            (safe?syncedLength:triedLength)=length;
            if(safe){rowsUnsynced=triedLength=0;cardmount::took(1,now);}
            if(cardmount::usable() && !drive.flush() && drive.refused())cardmount::refused(2,1,errno);
            if(put && safe && bytes.load(std::memory_order_relaxed)!=bytesBefore)reached=true;   // Rows of this drive are on the card.
            if(!wanted && cardmount::usable()) {                         // The track closed and the summary written before the drive counts as closed. A card lost just now: the drive is cut short at the next turn.
                triedLength=length;                                     // What closing may still bring it to.
                close(file);file=-1;drive.ended(outside());isOpen.store(false);
                ++drivesClosed;closedNumber=number.load();closedRows=reached;closedTrack=drive.counts().tracks!=tracksBefore;savedDrive.closed(closedRows?closedNumber:-1,syncedLength,openedCard,triedLength);
            }
        }
        const auto openMatches=[&] {
            if(matchFile>=0 || matchTried)return;
            matchTried=true;
            const int n=cf::newLog(cardRoot,cf::alerts,cf::alertsStem);
            char page[cf::pathRoom],name[cf::pathRoom];
            matchFile=n>=0 && cf::logPage(page,sizeof page,cf::alerts,cf::alertsStem,n) && cf::onCard(name,sizeof name,cardRoot,page)?open(name,O_WRONLY|O_CREAT|O_EXCL,0666):-1;
            if(matchFile>=0 && write(matchFile,lookout::manager::matches::header,sizeof lookout::manager::matches::header-1)==static_cast<ssize_t>(sizeof lookout::manager::matches::header-1))matchNumber.store(n);
            else {if(matchFile>=0)close(matchFile);matchFile=-1;cardmount::notBegun(3);}
        };
        // One line into the match log. False when it is not on its way to the card: no card (counted apart), no file, or a write refused.
        const auto matchLine=[&](const char* text,size_t length) {
            if(!cardmount::usable()){matchNoCard.fetch_add(1,std::memory_order_relaxed);return false;}
            openMatches();
            errno=0;
            if(matchFile>=0 && length && write(matchFile,text,length)==static_cast<ssize_t>(length)){matchLines.fetch_add(1,std::memory_order_relaxed);matchUnsynced=true;return true;}
            if(matchFile>=0 && length)cardmount::refused(3,1,errno);
            matchFailed.fetch_add(1,std::memory_order_relaxed);
            return false;
        };
        for(AirLine a;airQueue && xQueueReceive(airQueue,&a,0)==pdTRUE;) {
            const size_t length=strnlen(a.text,sizeof a.text);
            if(drive.open() || lostUnder)metbefore::told(a.text,length);
            drive.matched(a.text,length);                              // Told in this drive, whether or not the card takes the line.
            matchLine(a.text,length);
        }
        for(Match m;matchQueue && xQueueReceive(matchQueue,&m,0)==pdTRUE;) {
            lookout::manager::matches::Row r;
            r.ms=m.ms;r.radio=m.radio;r.label=m.label;r.alert=m.alert;r.warn=m.warn;std::memcpy(r.address,m.address,6);r.name=m.name;r.detail=m.detail;r.dbm=m.dbm;
            skateboard::core::wigle::Stamp at;
            if(record.stamp(now,at)){r.placed=true;r.latitude=at.latitude;r.longitude=at.longitude;}
            char text[lookout::manager::matches::rowRoom];
            const size_t length=lookout::manager::matches::line(text,sizeof text,r);
            if(drive.open() || lostUnder)metbefore::told(text,length);
            drive.matched(text,length);
            matchLine(text,length);
        }
        // A POI: the handheld's row in the match log, with the place a handheld last said; none without one.
        // Synced before the page is told it is saved.
        for(lookout::manager::poi::Ask ask;poiQueue && xQueueReceive(poiQueue,&ask,0)==pdTRUE;) {
            using lookout::manager::poi::Answer;
            skateboard::core::wigle::Stamp at;char text[lookout::manager::poi::rowRoom];
            const size_t length=lookout::manager::poi::row(text,sizeof text,ask,record.stamp(now,at)?&at:nullptr);
            Answer how=Answer::NoPlace;
            if(length) {
                const bool put=matchLine(text,length),safe=put && fsync(matchFile)==0;
                if(put && !safe){cardmount::refused(3,2,errno);matchLines.fetch_sub(1,std::memory_order_relaxed);matchFailed.fetch_add(1,std::memory_order_relaxed);}
                if(safe){matchSynced=now;matchUnsynced=false;cardmount::took(3,now);}
                how=safe?Answer::Saved:Answer::NotWritten;
            }
            const uint8_t said=static_cast<uint8_t>(how);xQueueSend(poiAnswers,&said,0);
        }
        if(matchUnsynced && cardmount::usable() && now-matchSynced>=5000) {
            if(fsync(matchFile)==0)cardmount::took(3,now);else cardmount::refused(3,2,errno);
            matchSynced=now;matchUnsynced=false;
        }
        for(lookout::manager::ClientLine l;clientQueue && xQueueReceive(clientQueue,&l,0)==pdTRUE;) {
            if(!cardmount::usable()){clientRows.turnedAway();continue;}
            if(clientFile<0 && !clientTried) {                           // Once: at the first row after a start, or after a card is mounted.
                clientTried=true;
                const int n=cf::newLog(cardRoot,cf::clients,cf::clientsStem);
                char page[cf::pathRoom],name[cf::pathRoom];
                clientFile=n>=0 && cf::logPage(page,sizeof page,cf::clients,cf::clientsStem,n) && cf::onCard(name,sizeof name,cardRoot,page)?open(name,O_WRONLY|O_CREAT|O_EXCL,0666):-1;
                if(clientFile>=0 && clientWrite(lookout::ClientRecord::header,sizeof lookout::ClientRecord::header-1)){clientNumber.store(n);clientSynced=now;}
                else {if(clientFile>=0 && cardmount::usable())close(clientFile);clientFile=-1;cardmount::notBegun(4);}
            }
            if(clientFile<0){clientRows.turnedAway();continue;}
            skateboard::core::wigle::Stamp at;
            const bool placed=record.stamp(now,at);
            clientRows.add(l,placed?&at:nullptr,clientWrite);
        }
        if(clientFile>=0 && cardmount::usable() && (clientRows.waiting() || clientUnsynced) && now-clientSynced>=5000) {
            clientRows.flush(clientWrite);
            if(cardmount::usable()){if(fsync(clientFile)==0)cardmount::took(4,now);else cardmount::refused(4,2,errno);}
            clientSynced=now;clientUnsynced=false;
        }
#ifdef S31_PAGES
        filesService();
        driveService(now);
        portENTER_CRITICAL(&guard);if(driveRead)driveReadShown=driveRead->counts();portEXIT_CRITICAL(&guard);
#endif
        // The card's small files through the cable (manager_cardput_run.h): not while a drive is kept or read.
        cardput::recording.store(wanted || file>=0,std::memory_order_relaxed);cardput::reading.store(reading,std::memory_order_relaxed);
        cardput::service();
        if(!wanted && file<0)metbefore::ended(now);
        metbefore::cardService(now,!reading && !cardput::active.load(std::memory_order_relaxed));
        cardholds::cardService(now);                               // The names file and the node images: a file a turn, once a card.
#ifdef S31_LOGS
        logs::cardService(now);                                    // The four diagnostic files: one thing for each a turn.
#endif
        metres.store(drive.track().metres(),std::memory_order_relaxed);
        // The finished drive's card put back: looked at once, and not while one is kept.
        if(!wanted && file<0 && cardmount::usable() &&
           savedDrive.look(cardmount::gate.generation(),now,[](int n) {return cf::rowsLength(cardRoot,n);}))
            std::printf("S31SAVED,looked_for=1,there=%d\n",savedDrive.on(cardmount::gate.generation()));
        lookout::manager::DriveCard says;
        says.open=file>=0;says.reached=reached;says.folder=number.load();says.metres=drive.track().metres();
        says.closed=drivesClosed;says.number=closedNumber;says.rows=closedRows;says.track=closedTrack;says.card=savedDrive.where(cardmount::gate.generation());says.lost=lostUnder;
        says.rowsLost=record.counts().notWritten+queueDropped.load()+ownDropped.load()+rowsGone;says.pointsLost=drive.counts().pointsLost;
        portENTER_CRITICAL(&guard);shown=record.counts();clientShown=clientRows.counts();trackShown=drive.track().counts();driveShown=drive.counts();driveNow=says;portEXIT_CRITICAL(&guard);
    }
}
static void line() {
    portENTER_CRITICAL(&guard);const auto c=shown;const auto w=clientShown;const auto t=trackShown;const auto d=driveShown;portEXIT_CRITICAL(&guard);
    std::printf("S31REC,open=%d,file=%d,files=%lu,wifi_rows=%lu,ble_rows=%lu,classic_rows=%lu,own_ble_rows=%lu,own_dropped=%lu,same=%lu,no_place=%lu,not_recording=%lu,bad=%lu,not_written=%lu,places=%lu,other_hands=%lu,queue_dropped=%lu,"
                "bytes=%lu,write_failed=%lu,longest_write_ms=%lu\n",isOpen.load(),number.load(),(unsigned long)files.load(),(unsigned long)c.wifiRows,(unsigned long)c.bleRows,(unsigned long)c.classicRows,(unsigned long)c.ownRows,(unsigned long)ownDropped.load(),(unsigned long)c.same,
                (unsigned long)c.noPlace,(unsigned long)c.notRecording,(unsigned long)c.bad,(unsigned long)c.notWritten,(unsigned long)c.places,(unsigned long)c.otherHands,
                (unsigned long)queueDropped.load(),(unsigned long)bytes.load(),(unsigned long)writeFailed.load(),(unsigned long)longestMs.load());
    std::printf("S31MATCH,file=%d,lines=%lu,failed=%lu,dropped=%lu,no_card=%lu\n",matchNumber.load(),(unsigned long)matchLines.load(),(unsigned long)matchFailed.load(),(unsigned long)matchDropped.load(),
                (unsigned long)matchNoCard.load());
    std::printf("S31CLIENTS,file=%d,client_rows=%lu,probe_rows=%lu,placed=%lu,dropped=%lu,refused=%lu,bytes=%lu\n",clientNumber.load(),(unsigned long)w.clients,(unsigned long)w.probes,
                (unsigned long)w.placed,(unsigned long)clientDropped.load(),(unsigned long)w.refused,(unsigned long)w.bytes);
    std::printf("S31TRACK,drive=%d,said=%lu,no_fix=%lu,held=%lu,points=%lu,not_written=%lu,metres=%lu,files=%lu,bytes=%lu,errors=%lu,closed_earlier=%lu,summaries=%lu,summaries_failed=%lu\n",
                isOpen.load()?number.load():-1,(unsigned long)t.said,(unsigned long)t.noFix,(unsigned long)t.held,(unsigned long)t.points,(unsigned long)t.notWritten,(unsigned long)metres.load(),
                (unsigned long)d.tracks,(unsigned long)d.trackBytes,(unsigned long)d.trackErrors,(unsigned long)d.closedEarlier,(unsigned long)d.summaries,(unsigned long)d.summariesFailed);
#ifdef S31_PAGES
    std::printf("S31FILES,lists=%lu,listed=%u,on_card=%u,kilobytes=%lu,read=%d,removed=%lu,refused=%lu\n",(unsigned long)listDone.load(),static_cast<unsigned>(listCount),static_cast<unsigned>(listTotal),
                (unsigned long)listKilobytes,listRead,(unsigned long)filesRemoved.load(),(unsigned long)filesRefused.load());
    portENTER_CRITICAL(&guard);const auto r=driveReadShown;portEXIT_CRITICAL(&guard);
    std::printf("S31DRIVEPAGE,asked=%lu,from_summary=%lu,read_through=%lu,failed=%lu,pieces=%lu,bytes=%lu,longest_ms=%lu,card_gone=%lu\n",(unsigned long)r.asked,(unsigned long)r.fromSummary,(unsigned long)r.readThrough,
                (unsigned long)r.failed,(unsigned long)r.pieces,(unsigned long)r.bytes,(unsigned long)driveLongestMs.load(),(unsigned long)driveForgotten.load());
#endif
}
}
#endif
// What was sent to everyone comes by the link; what one board sent to another is overheard. The radio is
// Skateboard's (platform/esp32-s31/node_radio.h): this only says whom each frame was for.
using Radio=skateboard::platform::esp32s31::NodeRadio;
// The radio has joined a network to send a drive (manager_upload_run.h) and the node link is put aside: no frame is taken or sent until it is back.
static std::atomic<bool> linkAside{false};
#ifdef S31_PAGES
static lookout::NodeComings* comings=nullptr;            // Which nodes go and come, for NODES (src/node_comings.h). The loop's.
#endif
#if defined(S31_PAGES) && defined(S31_MANAGE)
#include "manager_paired_run.h"                          // The owner's key, and the PAIRING page.
#define S31_PAIRED 1
#endif
#ifdef S31_MANAGE
// This board answers every node's Hello itself, heard or overheard, with the handheld's own
// dealing (src/manager_deal.h), so a node hands its reports to it. In the radio's task. Counts only.
static lookout::manager::Deal* deal=nullptr;                 // In external memory (app_main): each node's channel picture makes it some 44 KB.
static std::atomic<uint32_t> manageHellos{0},assigns{0},assignsRefused{0},tooMany{0},liveNow{0},blueNow{0},sweepNow{0};   // sweepNow: those of them that look for networks.
static portMUX_TYPE dealGuard=portMUX_INITIALIZER_UNLOCKED;   // The dealing is the radio task's; the loop reads each node's facts from it.
// The Classic device FIND shows, for a node that inquires (src/classic_seek.h): set by the loop, said at that node's Hello. Under dealGuard.
static uint8_t sought[6];static bool seeking=false;static std::atomic<uint32_t> seeksSaid{0},greeted{0};   // greeted: Hellos that may have been old ones, answered and given no place.
static void seekStep(const lookout::LookoutApp& app) {
    static bool was=false;uint8_t whom[6]{};const bool seeks=app.seeksClassic(whom);
    if(!seeks && !was)return;
    portENTER_CRITICAL(&dealGuard);seeking=seeks;if(seeks)std::memcpy(sought,whom,6);portEXIT_CRITICAL(&dealGuard);was=seeks;
    static uint32_t told=0;
    if(seeks && millis()-told>=5000){told=millis();std::printf("S31SEEK,classic=1,asked=%lu\n",(unsigned long)seeksSaid.load());}
}
// SCAN PLAN and PASSIVE SCAN as the NODES page shows them (src/node_scan_plan.h): set by the loop, read in the
// radio's task. With the pages the nodes only listen until the setting has been read; without them, as it was:
// BALANCE's round, asking.
static std::atomic<uint16_t> dealPlan{lookout::nodeplan::packed({})};
// SCAN PLAN in force (src/manager_pace.h): BALANCE while a recorded drive goes at a car's speed, else the
// setting. Said by the pages once a second; 255 until they have, when the setting is dealt.
static std::atomic<uint8_t> paceInForce{255};
#ifdef S31_PAGES
static std::atomic<bool> dealAsks{false};
#else
static std::atomic<bool> dealAsks{true};
#endif
// This board's standing among boards that manage: NODES at OFF, ON, or ON with TAKE ALL (src/board_standing.h).
// Held under `dealGuard`: set by the loop, asked here at each Hello.
static lookout::standing::Says says;static std::atomic<uint32_t> standingsSaid{0},lookingHeard{0};
static void sayStanding(const uint8_t node[3],uint8_t standing) {
    uint8_t out[nodelink::standingSize];nodelink::StandingNow now;now.standing=standing;
    if(nodelink::writeStanding(out,sizeof out,network,node,now) && Radio::send(out,sizeof out))standingsSaid.fetch_add(1,std::memory_order_relaxed);
}
// The NODES switch to the standing, by the switch's own rule (src/board_standing.h): to on at once; to take all
// or to off only once it has rested three seconds, so a tap taken back neither takes another board's nodes nor
// lets this board's go. Until the saved setting has been read (the loop's first turn) the board answers no
// Hello and no look: a board left off must not manage for the seconds its start takes, nor one left on say off.
#ifdef S31_PAGES
static std::atomic<bool> standingRead{false};
#else
static std::atomic<bool> standingRead{true};                   // No page, no setting: it manages, as it is built to.
#endif
static void standingStep(uint8_t set,uint32_t nowMs) {
    static lookout::standing::Switch taken;
    portENTER_CRITICAL(&dealGuard);
    const bool change=taken.step(set,nowMs,says);
    portEXIT_CRITICAL(&dealGuard);
    const bool first=!standingRead.exchange(true);
    if(change || first)std::printf("S31STANDING,set=%u\n",set);
}
// A Hello sent to this board and no other, while it is off: its standing again, every time. The node that sends
// it takes this board for its own, and one frame it missed would otherwise leave it waiting out fifteen visits.
static void offToItsOwn(const uint8_t* frame,size_t length) {
    nodelink::Header h;nodelink::Status status;
    if(!standingRead.load(std::memory_order_relaxed) || !nodelink::read(frame,length,network,h) || h.kind!=nodelink::Hello || !nodelink::readHello(frame,length,status))return;
    portENTER_CRITICAL(&dealGuard);
    const bool off=!says.manages();const bool tell=off && says.hello(h.node,status.upSeconds,true);const uint8_t mine=says.now();
    portEXIT_CRITICAL(&dealGuard);
    if(tell)sayStanding(h.node,mine);
}
#include "manager_busy_run.h"
#if defined(S31_LEND) && defined(S31_PAGES)
// With -DS31_LEND=1: FIND on 5 GHz through a node lent to sit on the target's channel. Off unless asked for.
#include "manager_lend_run.h"
#define S31_LENDING 1
#endif
// `byLink`: handed to this board or said to everyone. Otherwise it was overheard on its way to another board:
// that board's node, which this one neither counts, deals nor says its standing to.
#ifdef S31_PAGES
namespace pages {static void airHanded(const uint8_t* frame,size_t length);}
namespace dronerun {static void node(const uint8_t* frame,size_t length,uint8_t radio,uint32_t apartMs);static void other(const uint8_t* frame,size_t length);}
#endif
// A Hello with the key from a node that has not said this board's call: it may be a recording (src/node_greeting.h).
static bool mayBeOld(const uint8_t* frame,size_t length) {
    nodelink::Header h;
    return nodelink::read(frame,length,network,h) && h.kind==nodelink::Hello && Radio::door().heldUnproven(h.node);
}
static void managed(const uint8_t* frame,size_t length,int8_t signal,bool byLink,bool old=false) {
    nodelink::Header h;
    if(!nodelink::read(frame,length,network,h))return;
    if((h.kind==nodelink::Hello || h.kind==nodelink::Looking) && (!byLink || !standingRead.load(std::memory_order_relaxed)))return;
    if(h.kind==nodelink::Alerts) {                             // A run of deauth frames or a Pwnagotchi one of its nodes heard on its round. A handheld's own telling is taken in taken().
#ifdef S31_PAGES
        const uint32_t at=millis();
        portENTER_CRITICAL(&dealGuard);const bool own=byLink && deal->holds(h.node,at);portEXIT_CRITICAL(&dealGuard);
        if(own)pages::airHanded(frame,length);
#endif
        return;
    }
    if(h.kind==nodelink::Drone) {                              // What a drone said, as one of its own nodes heard it: for that drone's page (manager_drone_run.h).
#ifdef S31_PAGES
        const uint32_t at=millis();
        portENTER_CRITICAL(&dealGuard);const auto its=deal->seen(deal->place(h.node),at);portEXIT_CRITICAL(&dealGuard);
        if(byLink && its.live)dronerun::node(frame,length,its.radio,its.apartMs);
        else if(byLink)dronerun::other(frame,length);          // A handheld's, or nobody's this board knows: the loop says which.
#endif
        return;
    }
    if(h.kind==nodelink::Handheld)return;                      // How a handheld itself is: for its row (taken()).
    if(h.kind==nodelink::Position) {                           // A handheld close by is this board's node (src/hand_over.h): told so, and lent if it was asked for.
        if(!byLink || !standingRead.load(std::memory_order_relaxed))return;
        static lookout::handover::Word word;const uint32_t at=millis();
        portENTER_CRITICAL(&dealGuard);const uint8_t mine=says.now();portEXIT_CRITICAL(&dealGuard);
        if(word.due(h.node,mine,at))sayStanding(h.node,mine);
#ifdef S31_LENDING
        lendrun::hand::place(h.node,signal,at);lendrun::afterAssign(h.node,at);
#endif
        return;
    }
#ifdef S31_LENDING
    if(h.kind==nodelink::Report && byLink)lendrun::hand::report(h.node);
#endif
    if(h.kind==nodelink::Looking) {                            // A node asking whether a board stands higher than its own: answered only by one that does.
        nodelink::LookingNow looking;
        if(!nodelink::readLooking(frame,length,looking))return;
        lookingHeard.fetch_add(1,std::memory_order_relaxed);
        const uint32_t at=millis();
        // Its own node is answered if it has the standing wrong. Another board's only if there is a place for it
        // here: a node taken and then dealt nothing would go back and be taken again.
        portENTER_CRITICAL(&dealGuard);
        const bool hand=lookout::handover::handheldAsks(looking);          // A handheld with the key, asking to be spoken to: answered whatever this board's standing is.
        const bool own=!hand && deal->holds(h.node,at),place=own || hand || deal->room(at);
        const bool answer=hand || (place && says.looking(h.node,looking.standing,own));const uint8_t mine=says.now();
        portEXIT_CRITICAL(&dealGuard);
        if(!place)tooMany.fetch_add(1,std::memory_order_relaxed);
        if(answer)sayStanding(h.node,mine);
        return;
    }
    if(h.kind==nodelink::Radio){nodelink::RadioHas has;if(nodelink::readRadio(frame,length,has)){portENTER_CRITICAL(&dealGuard);deal->radio(h.node,has.marks);portEXIT_CRITICAL(&dealGuard);}return;}
    if(h.kind==nodelink::ScanTotals) {                         // A node's channel picture, for its page.
        nodelink::ScanTotalsReader reader;
        if(!reader.begin(frame,length))return;
        uint8_t channel;nodelink::ScanCounts counts;
        portENTER_CRITICAL(&dealGuard);while(reader.next(channel,counts))deal->scanTotals(h.node,channel,counts);portEXIT_CRITICAL(&dealGuard);
        return;
    }
    if(h.kind==nodelink::Activity) {                           // How busy each channel it visited was: CHANNELS' FRAMES/S, and its own channel lines.
        skateboard::core::ChannelCount counts[nodelink::activityMost];size_t count=0;
        bool known=nodelink::readActivity(frame,length,counts,nodelink::activityMost,count);
        if(known){portENTER_CRITICAL(&dealGuard);known=deal->activity(h.node,counts,count);portEXIT_CRITICAL(&dealGuard);}
        if(known)busy::add(counts,count);else busy::refused.fetch_add(1,std::memory_order_relaxed);   // Not this board's node, or not a frame: left, as the handheld leaves one.
        return;
    }
    if(h.kind==nodelink::Detail){nodelink::Diagnostics said;if(nodelink::readDetail(frame,length,said)){portENTER_CRITICAL(&dealGuard);deal->detail(h.node,said);portEXIT_CRITICAL(&dealGuard);}return;}
    if(h.kind==nodelink::Chip){nodelink::ChipNow said;if(nodelink::readChip(frame,length,said)){portENTER_CRITICAL(&dealGuard);deal->chip(h.node,said);portEXIT_CRITICAL(&dealGuard);}return;}   // How warm its chip is, for NODES.
#ifdef S31_LENDING
    if(h.kind==nodelink::Lent || h.kind==nodelink::Readings || h.kind==nodelink::Rows){if(byLink)lendrun::heard(frame,length,h);return;}   // A lent node's words: only those handed to this board.
#endif
    nodelink::Status status;
    if(h.kind!=nodelink::Hello || !nodelink::readHello(frame,length,status))return;
    manageHellos.fetch_add(1,std::memory_order_relaxed);
    const uint32_t now=millis();nodelink::Plan plan;
    {   // Its standing first, to a node that does not have it. With NODES off that is the whole answer: the node
        // lets go at once, and this board deals it nothing.
        // A board that manages says nothing to a node it has no place for.
        portENTER_CRITICAL(&dealGuard);
        const bool off=!says.manages(),place=off || deal->holds(h.node,now) || deal->room(now);
        const bool tell=place && says.hello(h.node,status.upSeconds,false);const uint8_t mine=says.now();
        if(off){liveNow.store(static_cast<uint32_t>(deal->live(now)),std::memory_order_relaxed);sweepNow.store(static_cast<uint32_t>(deal->sweeping(now)),std::memory_order_relaxed);blueNow.store(static_cast<uint32_t>(deal->bluetooth(now)),std::memory_order_relaxed);}
        portEXIT_CRITICAL(&dealGuard);
        if(tell)sayStanding(h.node,mine);
        if(!place)tooMany.fetch_add(1,std::memory_order_relaxed);
        if(off || !place)return;
    }
    if(old) {                                                  // Answered, and given no place until it has this board's call.
        uint8_t out[nodelink::maxFrame];
        if(const size_t size=nodelink::writeAssign(out,sizeof out,network,h.node,lookout::greeting::plan(status)))if(Radio::send(out,size))greeted.fetch_add(1,std::memory_order_relaxed);
        return;
    }
#ifdef S31_LENDING
    uint8_t lentNode[3];const bool lentOut=lendrun::out(lentNode);   // A lent node is left out of the dealing: the others cover its share.
    portENTER_CRITICAL(&dealGuard);const bool dealt=deal->hello(h.node,status,now,dealAsks.load(std::memory_order_relaxed),plan,signal,lookout::nodeplan::unpacked(dealPlan.load(std::memory_order_relaxed)),lentOut?lentNode:nullptr);portEXIT_CRITICAL(&dealGuard);
#else
    portENTER_CRITICAL(&dealGuard);const bool dealt=deal->hello(h.node,status,now,dealAsks.load(std::memory_order_relaxed),plan,signal,lookout::nodeplan::unpacked(dealPlan.load(std::memory_order_relaxed)));portEXIT_CRITICAL(&dealGuard);
#endif
    if(!dealt){tooMany.fetch_add(1,std::memory_order_relaxed);return;}
#ifdef S31_LENDING
    // The Lend, if one is due this node, BEFORE the Assign that answers its Hello: a node on its round leaves
    // the meeting channel once it has its Assign, and a Lend said after it was missed about six times in
    // seven.
    lendrun::afterAssign(h.node,now);
#endif
    uint8_t out[nodelink::maxFrame];
    if(plan.inquire) {                                // The Classic device FIND shows, said before the Assign (src/classic_seek.h).
        uint8_t whom[6];portENTER_CRITICAL(&dealGuard);const bool wanted=seeking;std::memcpy(whom,sought,6);portEXIT_CRITICAL(&dealGuard);
        if(const size_t size=lookout::classicseek::word(out,sizeof out,network,h.node,plan,wanted,whom,Radio::door().hasKey() && !Radio::door().knowsNode(h.node)))if(Radio::send(out,size))seeksSaid.fetch_add(1,std::memory_order_relaxed);
    }
    if(const size_t size=nodelink::writeAssign(out,sizeof out,network,h.node,plan))
        (Radio::send(out,size)?assigns:assignsRefused).fetch_add(1,std::memory_order_relaxed);
    portENTER_CRITICAL(&dealGuard);
    liveNow.store(static_cast<uint32_t>(deal->live(now)),std::memory_order_relaxed);sweepNow.store(static_cast<uint32_t>(deal->sweeping(now)),std::memory_order_relaxed);blueNow.store(static_cast<uint32_t>(deal->bluetooth(now)),std::memory_order_relaxed);
    portEXIT_CRITICAL(&dealGuard);
}
// How many of the live nodes have said how warm their chip is, and the coolest and warmest of them: what the
// NODES page's DEG F column holds, in Fahrenheit as the page shows it, read from the cable.
static std::atomic<int> chipsSaid{0},chipLow{0},chipHigh{0};
// The plans the Wi-Fi nodes were dealt and the plans they say they work to, as counts: how many Wi-Fi nodes, how
// many say their plan in full, how many of those work to what they were asked (channels, stay, order and asking),
// how many were asked a long stay and how many say one, and the shortest and longest stay and list among them.
// What a node's own page shows as asked and applied, read from the cable for the whole fleet.
static std::atomic<int> plansWifi{0},plansFull{0},plansAgree{0},lingerAsked{0},lingerApplied{0},stayLow{0},stayHigh{0},listLow{0},listHigh{0};
static void manageLine() {
    char planWord[lookout::nodeplan::wordRoom];lookout::nodeplan::word(planWord,sizeof planWord,lookout::nodeplan::unpacked(dealPlan.load(std::memory_order_relaxed)));
    std::printf("S31MANAGE,live=%lu,bluetooth=%lu,hellos=%lu,assigns=%lu,refused=%lu,too_many=%lu,frames_sent=%lu,not_delivered=%lu,plan=%s,asking=%d\n",(unsigned long)liveNow.load(),(unsigned long)blueNow.load(),
                (unsigned long)manageHellos.load(),(unsigned long)assigns.load(),(unsigned long)assignsRefused.load(),(unsigned long)tooMany.load(),
                (unsigned long)Radio::framesSent(),(unsigned long)Radio::framesNotDelivered(),planWord,dealAsks.load(std::memory_order_relaxed));
    {portENTER_CRITICAL(&dealGuard);const auto began=deal?deal->restarted():lookout::manager::Deal::Restarted{};const uint8_t mine=says.now();const unsigned told=static_cast<unsigned>(says.told());portEXIT_CRITICAL(&dealGuard);
     std::printf("S31RESTARTED,nodes=%lu,last_up_s=%lu,last_why=%u\n",(unsigned long)began.count,(unsigned long)began.upSeconds,unsigned(began.why));
     std::printf("S31STANDING,now=%u,said=%lu,looking=%lu,told=%u\n",mine,(unsigned long)standingsSaid.load(),(unsigned long)lookingHeard.load(),told);}
#ifdef S31_PAIRED
    {char pair[decltype(paired::run)::lineRoom];paired::run.line(pair,sizeof pair);std::printf("S31PAIRED,%s,not_paired=%d\n",pair,paired::desk.notPaired());}
#endif
#ifdef S31_PAGES
    if(comings) {   // Counts only: which ones is on the page.
        const auto f=comings->figures();
        std::printf("S31COMINGS,gone=%u,drops=%lu,nodes_that_dropped=%u,most_by_one=%lu,last_silence_ms=%lu\n",f.gone,(unsigned long)f.drops,f.went,(unsigned long)f.most,(unsigned long)f.lastSilentMs);
    }
#endif
    std::printf("S31CHIPS,said=%d,low_f=%d,high_f=%d\n",chipsSaid.load(),chipLow.load(),chipHigh.load());
    busy::line();
    std::printf("S31PLANS,wifi=%d,full=%d,agree=%d,long_asked=%d,long_applied=%d,stay_low_ms=%d,stay_high_ms=%d,list_low=%d,list_high=%d\n",plansWifi.load(),plansFull.load(),plansAgree.load(),
                lingerAsked.load(),lingerApplied.load(),stayLow.load(),stayHigh.load(),listLow.load(),listHigh.load());
}
#endif
#ifdef S31_PAGES
#include "manager_alerts_run.h"
#include "manager_drone_run.h"
#include "manager_ownwatch_run.h"
// Lookout's own pages on this board: its app as the handheld runs it, the lists fed by what nodes hand over
// (src/manager_feed.h), and the way driven over the map as DRIVE's body (src/manager_way.h). The old page
// above is kept for what it knows, the handheld's place and the nodes, and is not drawn.
#include "manager_radar_run.h"
#include "manager_radio_run.h"                           // FIND: this board's radio on a Wi-Fi target's channel.
#include "manager_solo_run.h"                            // Its own Wi-Fi scan while it holds no node.
#include "flock_probe.h"
#include "manager_clients_run.h"       // And its own ears for CLIENTS and PROBES.
#ifdef S31_SPECTRUM
#include "manager_spectrum_run.h"                        // SPECTRUM: sixteen energy readings in the arbiter's turns.
// The node link's counts as they stand, for what went by while SPECTRUM was open. Reports and the ones missed
// are counted only in a build that watches (S31_WATCH).
static void spectrumLink(uint32_t& frames,uint32_t& reports,uint32_t& missed) {
    frames=framesIn.load(std::memory_order_relaxed);reports=missed=0;
#ifdef S31_WATCH
    if(watchLock){xSemaphoreTake(watchLock,portMAX_DELAY);const auto t=watch.totals();xSemaphoreGive(watchLock);reports=t.reports;missed=t.reportsMissed;}
#endif
}
#endif
#ifdef S31_BENCH
#include "bench_kicks.h"                                 // Bench only: what a run of frames that throw clients off is made of.
#endif
namespace pages {
namespace recon=lookout::recon;
struct Item {uint16_t length;uint8_t frame[nodelink::maxFrame];};
static QueueHandle_t queue=nullptr;
static std::atomic<uint32_t> queueDropped{0};
static lookout::NetworkTracker* wifi=nullptr;static lookout::DeviceTracker* ble=nullptr;
static lookout::ProbeTracker* probers=nullptr;static skateboard::core::ClientTracker* clients=nullptr;   // What nodes heard asking for a network, and on one.
// What the air itself shows (src/air_alerts.h): a Pwnagotchi and a run of frames that throw clients off, from
// this board's own radio, on the meeting channel unless its own scan or FIND has it elsewhere; an open copy of a locked
// network, from the networks the nodes hand over, whatever their channel. No place is kept with one: the
// board has no fix of its own.
// Where the board is when one is found: the followed handheld's place, set by the loop (src/manager_alerts.h).
static lookout::manager::alerts::AirPlace airPlace;
static lookout::airalert::Findings air{[]{return airPlace.now();}};static std::atomic<uint32_t> airFrames{0};static uint32_t airLines=0;static bool airListening=false;
// In the radio's task, for every management frame on the channel.
static void airFrame(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {
    airFrames.fetch_add(1,std::memory_order_relaxed);
#ifdef S31_CAPTURE
    capture::tap(frame,length,signal,channel);
#endif
    air.frame(frame,length,signal,channel,millis());
#ifdef S31_BENCH
    kicks::frame(frame,length,signal,millis());
#endif
    const bool drone=alertrun::frame(frame,length);            // A drone's own broadcast, where this is one.
    radar::airFrame(frame,length,signal,channel);
    ownradio::frame(frame,length,signal);
    solo::airFrame(frame,length,signal,channel,drone);
    ownclients::airFrame(frame,length,signal,channel);
}
// A node's word of a run it heard, in the radio's task as the frames above are.
static void airHanded(const uint8_t* frame,size_t length) {
    const uint32_t now=millis();
    lookout::told::nodeRunsTo(air,frame,length,now);
}
// And for every data frame on it, whose sender is all that is looked at but by CAPTURE: a client is found by these
// (FIND), since what it sends to manage its link is seldom.
static void airData(const uint8_t* frame,size_t length,int8_t signal,uint8_t channel) {
#ifdef S31_CAPTURE
    capture::tap(frame,length,signal,channel);
#endif
    ownradio::frame(frame,length,signal);
    ownclients::dataFrame(frame,length,signal,channel);
}
// Each pass's networks, before the list takes them.
static void airNetworks(const lookout::NetworkTracker::Sighting* heard,std::size_t kept,uint32_t now) {
    static constexpr std::size_t most=lookout::manager::Feed::networksMost;
    static auto* nets=static_cast<lookout::airalert::Net*>(heap_caps_calloc(most,sizeof(lookout::airalert::Net),MALLOC_CAP_SPIRAM));
    static auto* signals=static_cast<int8_t*>(heap_caps_calloc(most,1,MALLOC_CAP_SPIRAM));
    static auto* channels=static_cast<uint8_t*>(heap_caps_calloc(most,1,MALLOC_CAP_SPIRAM));
    if(!nets || !signals || !channels)return;
    static char* names=nullptr;                               // The names of twins waiting for the card: given once, before the first can be found.
    if(!names && (names=static_cast<char*>(heap_caps_calloc(lookout::airalert::Findings::logCapacity,lookout::airalert::Findings::nameCap,MALLOC_CAP_SPIRAM))))air.logNames(names);
    static bool asked=false;                                  // And the open networks an evil twin is found among: asked for once. Refused, no twin is told, and S31AIR says so.
    if(!asked) {
        asked=true;
        if(auto* room=static_cast<lookout::airalert::TwinWatch::Room*>(heap_caps_calloc(1,sizeof(lookout::airalert::TwinWatch::Room),MALLOC_CAP_SPIRAM)))air.twinRoom(room);
    }
    const std::size_t count=kept<most?kept:most;
    for(std::size_t i=0;i<count;++i){nets[i]={heard[i].name,heard[i].bssid,heard[i].security==0};signals[i]=heard[i].signal;channels[i]=heard[i].channel;}
    air.networks(nets,count,signals,channels,now);
}
// A Bluetooth Classic device a node's inquiry found, as the feed takes it: in the loop, as the passes are.
static uint32_t classicHeard=0;
static void airClassic(const skateboard::core::ClassicHeard& one) {++classicHeard;air.classic(one,millis());}
static lookout::LookoutApp* app=nullptr;
// Once a turn of the loop: what a handheld that is this board's node told from the air is listed and told here as this
// board's own would be, with a line for the card, unless this board heard the same itself.
static uint32_t handShown=0,handOwn=0;
static void handsStep(uint32_t now) {
    static bool tried=false;
    if(!tried) {
        tried=true;
        if(void* memory=heap_caps_calloc(1,sizeof(lookout::told::Heard),MALLOC_CAP_SPIRAM))handsTold.store(new(memory) lookout::told::Heard(),std::memory_order_release);
    }
    lookout::told::Heard* heard=handsTold.load(std::memory_order_acquire);
    if(!heard || !app)return;
    // Lines the card has not had yet: with no card in, they wait for one, as this board's own do.
    struct Lines {char text[8][208];uint8_t first,count;};
    static auto* lines=static_cast<Lines*>(heap_caps_calloc(1,sizeof(Lines),MALLOC_CAP_SPIRAM));
    lookout::told::Heard::One one;
    for(int i=0;i<4;++i) {
        portENTER_CRITICAL(&handsGuard);const bool any=heard->next(one);portEXIT_CRITICAL(&handsGuard);
        if(!any)break;
        if(!lookout::told::handedOn(one.alert) || !page.heard().hand(one.from,now))continue;
        if(!app->managerTold(one.alert,one.list,one.toldMs)){++handOwn;continue;}
        ++handShown;
        char where[28]=",";const auto at=airPlace.now();
        if(at.fixed)std::snprintf(where,sizeof where,"%.6f,%.6f",at.latitudeE6/1000000.0,at.longitudeE6/1000000.0);
        if(lines && lines->count<8 && lookout::told::matchRow(lines->text[(lines->first+lines->count)%8],sizeof lines->text[0],one.toldMs,one.alert,app->toldLabel(one.alert,one.list),where,true))++lines->count;
    }
#ifdef S31_RECORD
    while(lines && lines->count && rec::offerAir(lines->text[lines->first])){lines->first=static_cast<uint8_t>((lines->first+1)%8);--lines->count;++airLines;}
#endif
}
// Once a turn of the loop: each time something was told from the air, a row for the card, once.
static void airStep() {
    static uint32_t saidAt=0;                                  // Counts only: devices handed over, sightings of one like a skimmer's, times told.
    if(millis()-saidAt>=5000){saidAt=millis();std::printf("S31CLASSIC,devices=%lu,suspect=%lu,told=%lu,no_room=%lu,modules_told=%lu,modules_no_room=%lu\n",(unsigned long)classicHeard,(unsigned long)air.skimmersSeen(),(unsigned long)air.skimmersTold(),(unsigned long)air.skimmersNoRoom(),(unsigned long)air.modulesTold(),(unsigned long)air.modulesNoRoom());}
#ifdef S31_BENCH
    kicks::line(millis(),air.floods());
#endif
#ifdef S31_RECORD
    air.drainLog([](const lookout::airalert::Findings::Event& e)->bool {
        char text[208];
        if(!lookout::airalert::matchRow(text,sizeof text,e))return true;      // Unformattable: let it go rather than wedge the log.
        if(!rec::offerAir(text))return false;
        ++airLines;return true;
    });
#endif
}
static lookout::manager::Feed* feed=nullptr;
// Which nodes this board has had, and whether their scans move (src/manager_roster.h): shown the dealing's list
// each second, in this task only. Without the memory for it nothing is ever missing, as it was.
static lookout::manager::Roster* roster=nullptr;
static_assert(lookout::manager::Roster::most>=lookout::manager::Deal::most,"the roster must hold every node the dealing keeps");
// What this board tells its holder, said on to the handhelds beside it (src/told_alerts.h, the node link's
// Alerts frame): their nodes hand what they hear to this board, so their own pages would be silent about it.
// A frame a second while anything is unfinished, to everyone, unanswered. Counts only on serial.
static lookout::told::Teller* teller=nullptr;static uint8_t tellerEnd[3]{};
static void toldStep(uint32_t now) {
    if(!teller || !paired::run.board().alerts() || ownradio::away() || linkAside.load(std::memory_order_relaxed))return;                 // Off the meeting channel no handheld would hear it: held until the radio is back.
    uint8_t out[nodelink::maxFrame];
    if(const size_t size=teller->step(out,sizeof out,network,tellerEnd,app->listSum(),now))
        if(!Radio::send(out,size))teller->notSent();
}
static void toldLine() {
    if(teller)std::printf("S31TOLD,alerts=%lu,frames=%lu,sayings=%lu,refused=%lu,gave_way=%lu,unfinished=%u\n",(unsigned long)teller->told(),(unsigned long)teller->frames(),
                          (unsigned long)teller->said(),(unsigned long)teller->refused(),(unsigned long)teller->gaveWay(),static_cast<unsigned>(teller->unfinished()));
}
static uint8_t bridgeState=0;                                // The phone link, for the header: 0 off to 3 sending (phone, below, sets it).
#ifdef S31_RECORD
// After a pass: each row of the two lists that pass heard, and that the card's file has not had under its
// device and name, to the card's task (src/manager_clients.h). The probes first, as the handheld. A list a
// pass did not publish stands as it was, and its rows have gone already.
static lookout::manager::ClientRows* cardRows=nullptr;
static void clientsToCard(uint32_t now) {
    if(!cardRows || !rec::clientQueue)return;
    if(probers)if(const auto lease=probers->store().acquire())cardRows->pass(true,lease->rows.data(),lease->count,now,rec::offerClient);
    if(clients)if(const auto lease=clients->store().acquire())cardRows->pass(false,lease->rows.data(),lease->count,now,rec::offerClient);
}
#endif
#ifdef S31_BURST
static lookout::manager::Way& way=*new(room(sizeof(lookout::manager::Way))) lookout::manager::Way;
#else
static lookout::manager::Way way;
#endif
#ifdef S31_RECORD
static lookout::manager::poi::Marks poiMarks;
#endif
static bool driveAsking=false;                              // The handheld is being asked to record or to stop: the radio stays where it hears.
static uint32_t driveSaid=0,driveAskings=0,driveGivenUp=0,nodesListed=0,drivesTold=0;static uint8_t driveStage=0;static std::atomic<uint32_t> driveRefused{0};
static lookout::manager::DriveReporter driveReporter;        // DRIVE's report of this board's own drive (src/manager_drive_report.h).
static lookout::manager::Pace pace;                          // SCAN PLAN on the move, from the followed handheld's places (src/manager_pace.h).
static uint8_t paceChosen=255,paceNow=255;static uint32_t paceTurns=0;   // As last worked out, and how many times the drive itself has made the plan BALANCE.
static constexpr std::size_t makers=sizeof lookout::watchdata::entries/sizeof lookout::watchdata::entries[0];
static constexpr std::size_t listed=makers+lookout::bleWatchShipped+lookout::nameWatchShipped;
static recon::Watchlist shipped{lookout::watchdata::entries,makers,lookout::bleWatchShippedEntries,lookout::bleWatchShipped,
                                      lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
static uint8_t families[listed],kinds[listed];
#ifdef S31_RECORD
// A Wi-Fi device's line of the match log. The name is the network it asked for, or the address of the one it is joined to.
static void clientMatch(void*,const recon::DeviceRow& r,uint16_t which) {
    rec::Match m{};m.ms=millis();m.radio="WIFI CLIENT";m.label=shipped.label(which);m.alert=r.hit!=0;m.warn=shipped.tier(which)==recon::watchWarn;
    std::memcpy(m.address,r.address,6);std::snprintf(m.name,sizeof m.name,"%s",r.name);m.dbm=r.signal;
    rec::offerMatch(m);
}
#endif
// Settings kept across a restart, in the chip's own store, as the handheld keeps its own: the same record
// (src/settings_storage.h), written two seconds after the last change (src/manager_keep.h). A store that
// cannot be read is not written over: it is asked again when there is something to save.
static lookout::manager::Keeper keeper;
static bool keepReadable=false,keepLoaded=false;static std::size_t keepBytes=0;
static bool keepRead(lookout::settings_storage::Saved& saved) {
    keepBytes=0;nvs_handle_t handle;
    esp_err_t status=nvs_open("lookout",NVS_READONLY,&handle);
    if(status==ESP_OK){keepBytes=sizeof saved;status=nvs_get_blob(handle,"settings",&saved,&keepBytes);nvs_close(handle);}
    if(status!=ESP_OK)keepBytes=0;
    keepReadable=status==ESP_OK || status==ESP_ERR_NVS_NOT_FOUND || status==ESP_ERR_NVS_INVALID_LENGTH;
    return status==ESP_OK;
}
static void keepLoad() {
    esp_err_t started=nvs_flash_init();
    if(started==ESP_ERR_NVS_NO_FREE_PAGES || started==ESP_ERR_NVS_NEW_VERSION_FOUND){nvs_flash_erase();started=nvs_flash_init();}
    lookout::settings_storage::Saved saved{};lookout::settings_storage::Values kept{};
    if(started==ESP_OK && keepRead(saved) && lookout::settings_storage::decode(&saved,keepBytes,kept)) {
        if(saved.layout<15)kept.nodes=true;        // Saved before NODES was obeyed here: this board managed whatever the switch said, and still does.
        app->loadSettings(kept);keepLoaded=true;
    } else {lookout::settings_storage::Values fresh=app->settings().values();fresh.nodes=true;app->loadSettings(fresh);}   // A new board manages: that is what it is for.
    keeper.loaded(app->settings().revision());
    std::printf("S31KEEP,loaded=%d,bytes=%u,readable=%d\n",keepLoaded,static_cast<unsigned>(keepBytes),keepReadable);
}
static void keepStep(uint32_t now) {
    const uint32_t revision=app->settings().revision();
    if(!keeper.due(revision,now))return;
    lookout::settings_storage::Saved saved{lookout::settings_storage::layout,app->settings().values()};
    if(!keepReadable){lookout::settings_storage::Saved was{};keepRead(was);}
    bool ok=false;nvs_handle_t handle;
    const int64_t began=esp_timer_get_time();
    if(keepReadable && nvs_open("lookout",NVS_READWRITE,&handle)==ESP_OK) {
        ok=nvs_set_blob(handle,"settings",&saved,sizeof saved)==ESP_OK && nvs_commit(handle)==ESP_OK;
        nvs_close(handle);
    }
    keeper.wrote(ok,revision,now);
    std::printf("S31KEEP,saved=%d,revision=%lu,write_us=%lld,writes=%lu,refused=%lu\n",ok,(unsigned long)revision,(long long)(esp_timer_get_time()-began),
                (unsigned long)keeper.writes(),(unsigned long)keeper.refused());
}
template<class T,class... A> static T* make(A&&... a) {
    void* room=heap_caps_aligned_alloc(alignof(T)<16?16:alignof(T),sizeof(T),MALLOC_CAP_SPIRAM);
    return room?new(room) T(static_cast<A&&>(a)...):nullptr;
}
// In the radio's task: a Report or a Bluetooth frame handed to this board.
static void offer(const uint8_t* frame,size_t length) {
    if(!queue || length<4 || length>nodelink::maxFrame || (frame[3]!=nodelink::Report && frame[3]!=nodelink::Bluetooth && frame[3]!=nodelink::Devices && frame[3]!=nodelink::Classic))return;
    Item item;item.length=static_cast<uint16_t>(length);std::memcpy(item.frame,frame,length);
    if(xQueueSend(queue,&item,0)!=pdTRUE)queueDropped.fetch_add(1,std::memory_order_relaxed);
}
// ABOUT says whose map it is, as the card in now says it: at a start, and again after each mount. With map
// packs on the card it says each one too, and DRIVE, where no pack holds the place, how many the card holds.
// A card with no map takes the last card's words away. A list of mapped plate readers on it (src/manager_cameras.h)
// has a line of its own among them; without one the lines are as they were.
static lookout::manager::MapTrail* trackDrawing=nullptr;
static void mapsSaid(lookout::manager::Squares* maps,lookout::manager::Packs* packs,lookout::manager::MappedCameras* cameras,const lookout::manager::cameras::Header& readers) {
    static lookout::SettingsApp::AboutLine about[lookout::manager::Packs::linesMost+lookout::manager::cameras::aboutMost];   // The list, and its credit where no map says the same.
    static lookout::manager::cameras::Words words;
    if(packs && packs->count()) {
        const lookout::manager::Packs::Line* lines=nullptr;
        const std::size_t count=packs->lines(&lines);
        app->mapCredit("");app->aboutLines(about,lookout::manager::cameras::about(readers,words,"",lines,count,about,std::size(about)));
        way.holding(packs->holding());
    } else {
        app->aboutLines(about,lookout::manager::cameras::about(readers,words,maps?maps->credit():"",nullptr,0,about,std::size(about)));way.holding("");
        app->mapCredit(maps?maps->credit():"");
    }
    way.changed();
    app->trackMap(trackDrawing,maps,cameras);                  // A saved drive's TRACK, from the same squares and the same list.
}
// The card in now has a map: DRIVE is the map then, and the channels while there is none, as on the 3.5" handheld.
static bool mapThere(const lookout::manager::Squares* maps) {
#ifndef S31_MADE_UP_MAP
    if(!cardmount::in())return false;
#endif
    return maps && maps->zooms();
}
static bool start(lookout::manager::Squares* maps,lookout::manager::Packs* packs,lookout::manager::MappedCameras* cameras,const lookout::manager::cameras::Header& readers) {
    solo::start();
    std::size_t at=0;
    for(std::size_t i=0;i<makers;++i){kinds[at]=lookout::watchdata::kinds[i];families[at++]=lookout::watchdata::families[i];}
    for(std::size_t i=0;i<lookout::bleWatchShipped;++i)families[at++]=lookout::family::ofLabel(lookout::bleWatchShippedEntries[i].label);
    for(std::size_t i=0;i<lookout::nameWatchShipped;++i)families[at++]=lookout::family::ofLabel(lookout::nameWatchShippedEntries[i].label);
    wifi=make<lookout::NetworkTracker>();ble=make<lookout::DeviceTracker>();
    if(!wifi || !ble)return false;
    S31_MEMSTEP("page_lists");
    ownlist::begin(shipped);                                   // The holder's own names, from the card (manager_ownwatch_run.h).
    wifi->watch(&shipped);ble->watch(&shipped);
    // Without the memory for either there is no such list, and the rest goes on.
    probers=make<lookout::ProbeTracker>();clients=make<skateboard::core::ClientTracker>();
    if(probers)probers->watch(&shipped);
#ifdef S31_RECORD
    // Each row the list marks or raises goes to the card's match log, as the handheld's does.
    wifi->onMarked([](void*,const recon::NetworkRow& r,uint16_t which) {
        rec::Match m{};m.ms=millis();m.radio="WIFI";m.label=shipped.label(which);m.alert=r.hit!=0;m.warn=shipped.tier(which)==recon::watchWarn;
        std::memcpy(m.address,r.bssid,6);std::snprintf(m.name,sizeof m.name,"%s",r.name);std::snprintf(m.detail,sizeof m.detail,"%u",r.channel);m.dbm=r.signal;
        rec::offerMatch(m);
    },nullptr);
    ble->onMarked([](void*,const recon::DeviceRow& r,uint16_t which) {
        rec::Match m{};m.ms=millis();m.radio=lookout::DeviceKind::classicOnly(r)?"BT CLASSIC":"BLE";m.label=shipped.label(which);m.alert=r.hit!=0;m.warn=shipped.tier(which)==recon::watchWarn;
        std::memcpy(m.address,r.address,6);std::snprintf(m.name,sizeof m.name,"%s",r.name);
        if(r.company!=recon::noCompany)std::snprintf(m.detail,sizeof m.detail,"0x%04X",r.company);
        m.dbm=r.signal;
        rec::offerMatch(m);
    },nullptr);
    if(probers)probers->onMarked(clientMatch,nullptr);
    if(probers || clients)cardRows=make<lookout::manager::ClientRows>();     // Without the memory, no file; the lists go on.
#endif
    feed=make<lookout::manager::Feed>(*wifi,*ble);
    if(feed){feed->wifiDevices(probers,clients);feed->beforePass(airNetworks);feed->eachClassic(airClassic);}
    lookout::LookoutFeeds feeds;
    feeds.watchlist=&shipped;feeds.families=families;feeds.familyCount=at;feeds.kinds=kinds;
    feeds.networks=&wifi->store();feeds.networkPins=&wifi->pins();feeds.devices=&ble->store();feeds.devicePins=&ble->pins();
    if(probers)feeds.probes=&probers->store();
    if(clients)feeds.clients=&clients->store();
    feeds.air=&air;
#ifdef S31_RECORD
    feeds.metBefore=metbefore::ask;
#endif
    alertrun::begin(feeds,*wifi,*ble,probers,page.heard());    // Told again, a tag's places, a drone's own words: as the handheld (manager_alerts_run.h).
    dronerun::begin();                                         // Those between this board and the handhelds beside it (manager_drone_run.h).
    S31_MEMSTEP("page_feeds");
    app=make<lookout::LookoutApp>(input,Board::initialScreen,feeds);
    S31_MEMSTEP("page_app");
    if(!feed || !app || !app->valid())return false;
    app->files().enableFolders();                              // FILES as the handheld's: the Lookout folder, a folder for each drive.
    app->managerBoard();                                       // No ROTATION, SHARE POSITION or Chameleon here, and RESTORE leaves NODES on.
#if defined(S31_SENDS) && defined(S31_MANAGE) && defined(S31_RECORD)
    app->driveSends(true,true);                                // A finished drive's page has SEND, as its folder in FILES has (manager_upload_run.h).
#else
    app->driveSends(false);                                    // Nothing in this build sends a drive.
#endif
    radar::start(*app);                                        // RADAR's room and its readings (manager_radar_run.h).
#ifdef S31_MANAGE
    if(busy::at)app->channelSource(busy::of,nullptr);          // CHANNELS' FRAMES/S, from what the nodes say of each channel (manager_busy_run.h).
    roster=make<lookout::manager::Roster>();
#endif
#ifdef S31_RECORD
    rec::driveList=&shipped;
    app->onOwnClient(clientMatch,nullptr);                     // One of the holder's own in CLIENTS, whose table is tried against no list (src/told_things.h).
#endif
    // Each alert the pages come to is said on. Without the memory for it there is no saying on, and the rest goes on.
    if((teller=make<lookout::told::Teller>(static_cast<uint16_t>(esp_random())))) {
        uint8_t mac[6]{};if(esp_read_mac(mac,ESP_MAC_WIFI_STA)==ESP_OK)std::memcpy(tellerEnd,mac+3,3);
        app->onTold([](void*,const nodelink::Alert& alert){teller->tell(alert,millis());dronerun::told(alert);},nullptr);
    }
    S31_MEMSTEP("page_radar_roster_teller");
    keepLoad();                                                // Before the first paint: the theme and the rest are the kept ones.
    S31_MEMSTEP("page_kept");
#ifdef S31_MANAGE
    standingStep(app->settings().standing(),millis());         // The standing as it was left, as soon as it is read: until then the board answers no Hello.
#endif
    alertrun::mineLoad(app->alerts().mine());                  // And THIS IS MINE as it was kept.
    way.from(&page.heard().route(),maps);
    way.cameras(cameras);
    app->driveMap(&way);app->driveMapThere(mapThere(maps));    // The 3.5" handheld's page.
    // ABOUT: which build this is, and the one address this board is seen by (it sends nothing on Bluetooth).
    app->version(LOOKOUT_BUILD);
    {uint8_t wifi[6]{};if(esp_read_mac(wifi,ESP_MAC_WIFI_STA)==ESP_OK)app->deviceAddress(wifi,nullptr);}
    trackDrawing=make<lookout::manager::MapTrail>();
    mapsSaid(maps,packs,cameras,readers);
    hosted=make<skateboard::Runtime>(*app,Board::initialScreen,strip,800*stripRows,stripRows);
#ifdef S31_BURST
    queue=roomy::queue(32,sizeof(Item));                       // In external memory. The radio's task sends to it, no interrupt.
#else
    queue=xQueueCreate(32,sizeof(Item));
#endif
    S31_MEMSTEP("page_runtime");
    return hosted && queue;
}
// In the page's task, every turn of its loop: what was handed over since, a pass when one is due, and once a
// second what the header and DRIVE say.
// FILES asks; the card's task answers (rec::filesService), and says in its answer whether a card is in. When
// one comes or goes it answers the list on show again, unasked.
static void filesStep(bool carded) {
    auto& files=app->files();
    static uint32_t asked=0,shown=0;
#if !(defined(S31_SENDS) && defined(S31_MANAGE) && defined(S31_RECORD))   // With all three, sending is manager_upload_run.h's.
    {   // Sending to the services: this board has no network to send over and nothing that sends. The page is
        // told so in its own words, at a start and again each time SEND is tapped, so that no SEND is left waiting.
        static uint32_t sendAsked=0;static bool said=false;
        if(!said || files.wantsUpload()!=sendAsked) {
            lookout::FilesApp::Uploads none;none.state=lookout::FilesApp::Uploads::Idle;
            if(said)none.ended=lookout::FilesApp::Uploads::NoNetworkName;
            sendAsked=files.wantsUpload();said=true;app->filesUploads(none);
        }
    }
#endif
#ifdef S31_RECORD
    if(rec::listGuard) {
        {   // A drive's own page: which drive is asked about, and what the card's task knows of it so far.
            static uint32_t shownDrive=0,asking=0,lastAsk=0;static bool open=false;
            const int number=app->driveWanted();const uint32_t ask=files.driveAsked();
            if(number<0)open=false;
            else if(!open || ask!=lastAsk){open=true;lastAsk=ask;++asking;}
            lookout::FilesApp::DriveFacts now;bool moved=false;
            xSemaphoreTake(rec::listGuard,portMAX_DELAY);
            rec::driveWanted=open?number:-1;rec::driveAsking=asking;rec::driveTrack=files.wantsTrack();
            if(open && rec::driveFor==asking && rec::driveMoved.load()!=shownDrive) {
                shownDrive=rec::driveMoved.load();now=rec::driveFacts;moved=true;
                if(rec::driveRouted && rec::driveDrawn){*rec::driveDrawn=*rec::driveHanded;now.route=rec::driveDrawn;}
            }
            xSemaphoreGive(rec::listGuard);
            if(moved)app->filesDrive(now);
        }
        if(const char* name=files.wantsDelete()) {
            if(!rec::removeWanted.load() && !rec::removeDone.load()){std::snprintf(rec::removeName,sizeof rec::removeName,"%s",name);rec::removeWanted.store(true);}
            if(rec::removeDone.load()){rec::removeDone.store(false);files.deleted();}
        }
        if(files.wantsPurge() && !rec::purgeWanted.load() && !rec::purgeDone.load())rec::purgeWanted.store(true);
        if(rec::purgeDone.load()){rec::purgeDone.store(false);files.purged(rec::purged.load());}
        if(files.wantsList()!=asked) {
            asked=files.wantsList();
            xSemaphoreTake(rec::listGuard,portMAX_DELAY);rec::listAsked=files.listing();rec::listWanted.store(asked);xSemaphoreGive(rec::listGuard);
        }
        if(rec::listMoved.load()!=shown) {
            xSemaphoreTake(rec::listGuard,portMAX_DELAY);
            shown=rec::listMoved.load();
            if(rec::listDone.load()==files.wantsList())app->filesList(rec::listed,rec::listCount,rec::listTotal,rec::listKilobytes,rec::listCard,!rec::listRead);
            xSemaphoreGive(rec::listGuard);
        }
        return;
    }
#endif
    if(files.wantsList()!=asked){asked=files.wantsList();shown=asked;app->filesList(nullptr,0,0,0,false);}
    (void)carded;
}
// A handheld with no node of its own handing this board its sweep (src/hand_over.h). One caller, the loop.
static lookout::handover::Helped helped;
static void step(uint32_t now,bool carded,unsigned nodesLive,bool recording,uint32_t wifiRows,uint32_t bleRows) {
    filesStep(carded);
    Item item;
    radar::step(*app,now);
    for(int i=0;i<8 && xQueueReceive(queue,&item,0)==pdTRUE;++i){
        lookout::manager::Feed::Taken taken;
        feed->take(item.frame,item.length,network,&taken);
        // Counted for its node too, as the handheld counts a node's frames and rows: the nodes and channels files' (manager_logs_run.h).
        if(taken.rows && deal && item.frame[3]==nodelink::Report){portENTER_CRITICAL(&dealGuard);const bool own=deal->holds(taken.node,now);portEXIT_CRITICAL(&dealGuard);if(!own)helped.heard(now);}
        if(taken.counted && deal){portENTER_CRITICAL(&dealGuard);deal->took(taken.node,taken.rows,taken.rowsNew,taken.rowsRepeat,taken.rowsNoRoom,taken.channels,taken.channelCount);portEXIT_CRITICAL(&dealGuard);}
        radar::take(item.frame,item.length,network,now);
    }
    ownclients::step(network,[](const uint8_t* frame,size_t length) {feed->take(frame,length,network);});
    solo::round([](const uint8_t* frame,size_t length) {feed->take(frame,length,network);});   // And its own scan's, a round at a time.
    // A pass is told to STATUS as one of the Wi-Fi scan's only if it had word of Wi-Fi in it: a node's frame, or
    // a node saying it finished a sweep (src/manager_feed.h). The feed makes a pass every two seconds regardless.
    if(feed->due(now)){portENTER_CRITICAL(&dealGuard);const auto swept=deal->sweeps();portEXIT_CRITICAL(&dealGuard);feed->sweeps(swept.wifi+solo::rounds(),swept.bluetooth);}
    const uint32_t wifiBefore=feed->counts().wifiPasses;
    if(feed->step(now)) {
        if(feed->counts().wifiPasses!=wifiBefore)app->wifiPass(now,0);
#ifdef S31_RECORD
        clientsToCard(now);
#endif
    }
    keepStep(now);
    alertrun::mineStep(app->alerts().mine(),now);
    airPlace.set(lookout::manager::alerts::placeOf(page.heard(),now));
    airStep();
    handsStep(now);
    toldStep(now);
    dronerun::step(now,page.heard(),paired::run.board().alerts() && !ownradio::away() && !linkAside.load(std::memory_order_relaxed));
    // REC, START and STOP here ask the handheld followed to record or to stop (src/manager_drive.h), and the
    // page then shows what that handheld says it is doing.
    const auto& h=page.heard();const bool hand=h.any() && h.sinceMs(now)<lookout::manager::Heard::otherFreshMs;
    static lookout::manager::DriveAsker asker(static_cast<uint16_t>(esp_random()));
    const auto ask=asker.step(app->recording(),hand,recording,now);
    driveAsking=asker.pending();
    if(ask.say) {
        uint8_t out[nodelink::driveSize];
        const size_t size=nodelink::writeDrive(out,sizeof out,network,h.from(),ask.ask);
        if(linkAside.load(std::memory_order_relaxed)){}        // On a network's channel no handheld would hear it: not sent, and not counted as refused.
        else if(!size || !skateboard::platform::esp32s31::NodeRadio::send(out,size))driveRefused.fetch_add(1,std::memory_order_relaxed);
    }
    // DRIVE's report (src/manager_drive_report.h): the handheld's recording as this board follows it, and
    // what this board's own files of it came to. A recording that ends with one owed leaves the page waiting for it.
    lookout::manager::follow(*app,ask,driveReporter);
    driveSaid=asker.said;driveAskings=asker.askings();driveGivenUp=asker.givenUp();
#ifdef S31_RECORD
    {   // POI: each new mark the page counts is asked of the card's task once, and the page told how it went.
        using Tell=lookout::manager::poi::Marks::Tell;
        Tell tell=poiMarks.step(app->poiMarks(),now,static_cast<uint32_t>(app->recon().networkTotal()),static_cast<uint32_t>(app->recon().deviceTotal()),rec::offerPoi);
        for(uint8_t how;tell==Tell::Nothing && rec::poiAnswers && xQueueReceive(rec::poiAnswers,&how,0)==pdTRUE;)tell=poiMarks.answered(static_cast<lookout::manager::poi::Answer>(how));
        if(tell!=Tell::Nothing)app->markResult(tell==Tell::Saved?lookout::DriveApp::Mark::Logged:lookout::DriveApp::Mark::Failed);
    }
#endif
    static uint32_t told=0;static lookout::manager::Figures figures;       // DRIVE's time, distance and rows: this drive's, then the one just finished.
    if(told && now-told<1000)return;
    told=now?now:1;
    page.tick(now);                                            // Not drawn: this is its clock for forgetting what has gone quiet.
    lookout::LookoutApp::Power p;
    {   // The NODES pages: each live node as the dealing knows it.
        auto* list=app->fleetRosterBuffer();
        portENTER_CRITICAL(&dealGuard);std::size_t listed=deal->diagnostics(list,std::min(lookout::mostNodes,lookout::manager::Deal::most),now,app->connections().selectedNode(),&app->fleetChannelSnapshot());sweepNow.store(static_cast<uint32_t>(deal->sweeping(now)),std::memory_order_relaxed);portEXIT_CRITICAL(&dealGuard);
        {int warm=0,low=0,high=0;
         for(std::size_t i=0;i<listed;++i)if(list[i].chipSaid){const int c=lookout::NodeDiagnostics::fahrenheit(list[i].chipCelsius);if(!warm || c<low)low=c;if(!warm || c>high)high=c;++warm;}
         chipsSaid.store(warm);chipLow.store(low);chipHigh.store(high);}
        {int wifi=0,full=0,agree=0,longAsked=0,longApplied=0,low=0,high=0,few=0,many=0;
         for(std::size_t i=0;i<listed;++i) {
             const auto& d=list[i];if(d.askedBluetooth)continue;
             if(!wifi || d.appliedChannels<few)few=d.appliedChannels;if(!wifi || d.appliedChannels>many)many=d.appliedChannels;++wifi;
             longAsked+=d.askedDwellMs>=500;if(!d.detailed)continue;
             if(!full || d.appliedDwellMs<low)low=d.appliedDwellMs;if(!full || d.appliedDwellMs>high)high=d.appliedDwellMs;++full;
             longApplied+=d.appliedDwellMs>=500;
             agree+=d.appliedChannels==d.askedChannels && d.appliedDwellMs==d.askedDwellMs && d.appliedSum==d.askedSum && d.appliedActive==d.askedActive;
         }
         plansWifi.store(wifi);plansFull.store(full);plansAgree.store(agree);lingerAsked.store(longAsked);lingerApplied.store(longApplied);
         stayLow.store(low);stayHigh.store(high);listLow.store(few);listHigh.store(many);}
        // The roster is shown the same nodes, and they are counted now: the radio's task counts them only when
        // one says Hello, so the last node to go quiet was counted from then on.
        if(roster)roster->step(list,listed,now);
        nodesLive=static_cast<unsigned>(listed);liveNow.store(static_cast<uint32_t>(listed),std::memory_order_relaxed);
        listed+=h.hands(list+listed,lookout::mostNodes-listed,now);       // Handhelds heard have rows too, after the nodes.
        paired::run.mark(list,listed);
        app->nodeDiagnostics(list,listed);nodesListed=static_cast<uint32_t>(listed);
    }
    p.battery=gauge::percent();p.charging=gauge::charging();p.external=p.charging || p.battery<0;
    p.card=carded?1:0;p.cardError=cardmount::failing.load();p.gps=hand;p.fix=hand && (h.last().marks&nodelink::HasFix)?1:0;p.satellites=p.inView=hand?h.last().satellites:0;
    p.gpsDated=hand && (h.last().marks&nodelink::HasTime);
    // Where that handheld is, for the pages that say it (the GPS page, how far off a drone is). None without a fix.
    if(p.fix){p.latitude=nodelink::degreesOf(h.last().latitudeE7);p.longitude=nodelink::degreesOf(h.last().longitudeE7);}
    p.memoryFreeKb=static_cast<uint16_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)/1024);
    // The two scans as they are: passes that had word of Wi-Fi in them, and passes that had word of Bluetooth
    // (the nodes', and this board's own radio listening). Neither is the feed's clock.
    // Wi-Fi is the nodes', or this board's own scan while it holds none (manager_solo_run.h). In the moments between
    // the two there is no scan to judge, and the pages say so in place of a fault.
    
#ifdef S31_LENDING
    if(lendrun::hand::lent())helped.lent(now);
#endif
    const bool help=helped.on(now);feed->holding(sweepNow.load(std::memory_order_relaxed)>0 || help || solo::on(),now);p.wifiOwn=solo::on();
    {const auto s=feed->scans(now);p.wifiPasses=s.wifiPasses;p.blePasses=s.blePasses;p.wifiFailed=s.wifiFailed;p.bleFailed=s.bleFailed;p.wifiNone=s.wifiNone;}
    {   // Saved and dropped since a start, from every source, and which has dropped most, as the handheld
        // counts them: sightings that reached a row or the card's log, and sightings that found no room. A
        // source's dropped are its list's and this board's own pass before it (src/manager_feed.h); the
        // card log's are lines with no room to wait in, lines the card refused, and lines told with no card in.
        const auto& c=feed->counts();
        uint32_t logged=0,logLost=static_cast<uint32_t>(air.logDropped());
#ifdef S31_RECORD
        logged=rec::matchLines.load();logLost+=rec::matchFailed.load()+rec::matchDropped.load()+rec::matchNoCard.load();
#endif
        const struct {const char* name;uint32_t saved,dropped,unbalanced;} from[4]={
            {"NETWORKS",wifi->saved(),wifi->lostToRoom()+c.networksNoRoom,wifi->unbalanced()},
            {"PROBES",probers?probers->saved():0,(probers?probers->lostToRoom():0)+c.probesNoRoom,probers?probers->unbalanced():0},
            {"BLE",ble->saved(),ble->lostToRoom()+c.devicesNoRoom,ble->unbalanced()},
            {"CARD LOG",logged,logLost,0},
        };
        uint32_t worst=0;
        for(const auto& f:from){p.saved+=f.saved;p.dropped+=f.dropped;p.unbalanced+=f.unbalanced;if(f.dropped>worst){worst=f.dropped;p.worstSource=f.name;}}
    }
    p.nodesOn=app->settings().nodes();p.nodes=static_cast<uint8_t>(nodesLive+h.counted(now));       // Every board reporting here, a handheld among them.
    p.bridge=bridgeState;
    // Whether the live nodes are finishing sweeps, by the counts in their Hellos, as the handheld judges it.
    portENTER_CRITICAL(&dealGuard);p.nodeScan=deal->scanState(now);portEXIT_CRITICAL(&dealGuard);
    if(!nodesLive && help)p.nodeScan=lookout::NodeScanState::Healthy;    // Its sweep is what the lists have, and it comes.
    if(roster) {   // A node this board has had and no longer hears is missing until the loss is accepted (ACCEPT LOSS on
                   // NODES, ACCEPT on STATUS); live nodes scan as well as their sweeps say. With NODES off nothing is remembered.
        static uint32_t accepted=0;
#ifdef S31_LOGS
        logs::said.store((p.nodesOn?1u:0u)|(p.gps?2u:0u)|(p.fix?4u:0u)|(p.gpsDated?8u:0u)|(static_cast<uint32_t>(p.satellites)<<8),std::memory_order_relaxed);
#endif
        if(!p.nodesOn){roster->reset();if(comings)comings->clear();}
        if(const uint32_t asked=app->acceptNodesRequests();asked!=accepted){accepted=asked;roster->accept();if(comings)comings->clear();}   // With no node left the warning stays.
        p.nodesMissing=p.nodesOn && roster->missing();
        if(nodesLive)p.nodeScan=roster->scan(now);
    }
    app->power(p,now);
    // The handheld's recording, which this board asks for and follows, and this board's own files of it: the
    // rows and what the card's task says of the drive read together, so that a drive just closed has its last rows.
    lookout::manager::DriveCard files;
#ifdef S31_RECORD
    portENTER_CRITICAL(&rec::guard);files=rec::driveNow;wifiRows=rec::shown.wifiRows;bleRows=rec::shown.bleRows;portEXIT_CRITICAL(&rec::guard);
#endif
    lookout::manager::DriveReporter::In in;
    in.hand=hand;in.says=recording;in.asking=asker.pending();in.askingRecord=asker.pendingRecord();in.waiting=app->drive().waitingForFinish();
    in.fixed=p.fix;in.dated=p.gpsDated;in.card=carded?1:0;in.cardNow=cardmount::gate.generation();
    // One drive while the handheld says it records, and on while this board's files wait for its word. The
    // distance is along the track this board writes: between the places heard.
    const bool saying=hand && recording,underway=saying || (driveReporter.owed() && files.open);
    {   // SCAN PLAN in force: the setting, or BALANCE while this drive goes at a car's speed by the places the
        // handheld followed says. It is what the nodes are dealt from their next Hello, and what DRIVE says.
        const uint8_t chosen=app->settings().wifiDwell();
        const auto inForce=pace.step(chosen,hand,h.sinceMs(now),h.last(),underway,now);
        const bool turnedBefore=paceNow!=255 && paceNow!=paceChosen;
        if(inForce.automatic && !turnedBefore)++paceTurns;
        paceChosen=chosen%lookout::wifidwell::Count;paceNow=inForce.pace;
        paceInForce.store(inForce.pace,std::memory_order_relaxed);
        in.pace=inForce.pace;in.paceAuto=inForce.automatic;
    }
    const lookout::DriveReport drive=driveReporter.step(in,files,figures.step(now,underway,files.open,files.metres,wifiRows,bleRows,files.folder,saying));
    app->driveReport(drive);
    driveStage=static_cast<uint8_t>(drive.stage);if(drive.completed())++drivesTold;
}
static void line() {
    const auto& c=feed->counts();
#ifdef S31_RECORD
    {   // DRIVE's page: the stage it was last told (DriveReport::Stage as a number), finished drives told, and the card's side of the drive.
        portENTER_CRITICAL(&rec::guard);const auto f=rec::driveNow;portEXIT_CRITICAL(&rec::guard);
        std::printf("S31DRIVE,stage=%u,told=%lu,owed=%d,open=%d,reached=%d,lost=%d,closed=%lu,rows_lost=%lu,points_lost=%lu\n",driveStage,(unsigned long)drivesTold,driveReporter.owed(),
                    f.open,f.reached,f.lost,(unsigned long)f.closed,(unsigned long)f.rowsLost,(unsigned long)f.pointsLost);
    }
    {const auto& m=poiMarks.counts();
     std::printf("S31POI,asked=%lu,saved=%lu,no_place=%lu,not_written=%lu,no_room=%lu\n",(unsigned long)m.asked,(unsigned long)m.saved,(unsigned long)m.noPlace,(unsigned long)m.notWritten,(unsigned long)m.noRoom);}
#endif
    toldLine();
    alertrun::line(*app);dronerun::line();
    radar::line(*app,millis());
    if(roster)std::printf("S31ROSTER,live=%u,remembered=%u,lost=%u,missing=%d,scan=%u,accepts=%lu,restarts=%lu\n",static_cast<unsigned>(roster->live()),static_cast<unsigned>(roster->remembered()),
                          static_cast<unsigned>(roster->lost()),roster->missing(),static_cast<unsigned>(roster->scan(millis())),(unsigned long)roster->accepts(),(unsigned long)roster->restarts());
    // SCAN PLAN on the move: the plan set and the plan in force as numbers (wifi_dwell.h), whether the drive is
    // going at a car's speed or was within two minutes, the handheld's places taken, and the times a drive has turned the plan.
    std::printf("S31PACE,chosen=%u,in_force=%u,fast=%d,places=%lu,turned=%lu\n",paceChosen,paceNow,pace.fast(millis()),(unsigned long)pace.places(),(unsigned long)paceTurns);
    {   // STATUS's two scans as told: the passes that had word of each, of all the passes made; a scan with none
        // a minute after a start; the nodes' sweeps as judged (NodeScanState as a number) and as counted from Hellos.
        const uint32_t now=millis();const auto s=feed->scans(now);
        portENTER_CRITICAL(&dealGuard);const auto swept=deal->sweeps();const auto judged=deal->scanState(now);portEXIT_CRITICAL(&dealGuard);
        std::printf("S31SCANS,wifi_passes=%lu,ble_passes=%lu,of=%lu,wifi_failed=%d,ble_failed=%d,wifi_none=%d,node_scan=%u,node_sweeps=%lu,node_ble_sweeps=%lu\n",
                    (unsigned long)s.wifiPasses,(unsigned long)s.blePasses,(unsigned long)c.passes,s.wifiFailed,s.bleFailed,s.wifiNone,static_cast<unsigned>(judged),
                    (unsigned long)swept.wifi,(unsigned long)swept.bluetooth);
    }
    std::printf("S31AIR,listening=%d,frames=%lu,pwnagotchi=%lu,floods=%lu,floods_handed=%lu,pwn_handed=%lu,twins=%lu,twins_held=%lu,twins_dropped=%lu,thrown_off=%lu,card_lines=%lu,log_dropped=%lu,from_hands=%lu,own_too=%lu,twins_pushed_out=%lu,twin_memory=%d\n",airListening,
                (unsigned long)airFrames.load(),(unsigned long)air.pwnBeacons(),(unsigned long)air.floods(),(unsigned long)air.floodsHanded(),(unsigned long)air.pwnHanded(),(unsigned long)air.twinsSeen(),(unsigned long)air.twinsHeld(),
                (unsigned long)air.twinsDropped(),(unsigned long)air.thrownOff(),(unsigned long)airLines,(unsigned long)air.logDropped(),(unsigned long)handShown,(unsigned long)handOwn,
                (unsigned long)air.twinsPushedOut(),air.twinsWatched());
    std::printf("S31WIFIDEV,frames=%lu,probes=%lu,probes_again=%lu,probes_no_room=%lu,clients=%lu,clients_again=%lu,clients_no_room=%lu,own_bluetooth=%lu\n",
                (unsigned long)c.deviceFrames,(unsigned long)c.probes,(unsigned long)c.probesAgain,(unsigned long)c.probesNoRoom,
                (unsigned long)c.clients,(unsigned long)c.clientsAgain,(unsigned long)c.clientsNoRoom,(unsigned long)c.own);
    std::printf("S31PAGES,reports=%lu,bluetooth=%lu,bad=%lu,networks=%lu,networks_again=%lu,networks_no_room=%lu,devices=%lu,devices_again=%lu,devices_no_room=%lu,"
                "passes=%lu,not_published=%lu,queue_dropped=%lu,app_bytes=%u,way_mapped=%d,following=%d,drive_askings=%lu,drive_said=%lu,drive_given_up=%lu,drive_refused=%lu,nodes_listed=%lu\n",
                (unsigned long)c.reports,(unsigned long)c.bluetooth,(unsigned long)c.bad,(unsigned long)c.networks,(unsigned long)c.networksAgain,(unsigned long)c.networksNoRoom,
                (unsigned long)c.devices,(unsigned long)c.devicesAgain,(unsigned long)c.devicesNoRoom,(unsigned long)c.passes,(unsigned long)c.notPublished,
                (unsigned long)queueDropped.load(),static_cast<unsigned>(sizeof(lookout::LookoutApp)),way.mapped(),way.following(),
                (unsigned long)driveAskings,(unsigned long)driveSaid,(unsigned long)driveGivenUp,(unsigned long)driveRefused.load(),(unsigned long)nodesListed);
}
}
#endif

#if defined(S31_PAGES) && defined(S31_SOUND)
// Sound: the handheld's tones on this board's speaker (the kit's tone.h makes the samples, src/manager_sound.h
// says which). The sound chip (ES8389) is driven through Espressif's esp_codec_dev component, named in
// main/idf_component.yml. The bus is clocked from the sound PLL: from the crystal, which is what ESP-IDF picks on
// this chip, the chip gave hiss and scratch. The chip's volume is fixed and the tone's height
// follows VOLUME, as on the handheld.
#include "manager_sound.h"
#include "skateboard/core/tone.h"
#include <driver/i2s_std.h>
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "es8389_codec.h"
#ifndef S31_SOUND_PEAK
#define S31_SOUND_PEAK 20000             // The tone's height at VOLUME 100, of 32767.
#endif
#ifndef S31_SOUND_CHIP_VOLUME
#define S31_SOUND_CHIP_VOLUME 90         // Of 100, half a decibel a step. 12000 at 70 was clear by the owner's ear, and quiet.
#endif
namespace sound {
namespace tones=skateboard::core;
constexpr uint32_t rate=48000;constexpr std::size_t frames=256;
static esp_codec_dev_handle_t device=nullptr;static TaskHandle_t task=nullptr;
static std::atomic<const tones::ToneStep*> wanted{nullptr};
static std::atomic<uint8_t> wantedCount{0},wantedVolume{0};
static std::atomic<uint32_t> asked{0},played{0},shortWrites{0};static std::atomic<bool> busy{false};
static int16_t pcm[frames*2];
static int opened=-1;static bool there=false;
static lookout::manager::SoundPick pick;
// One small task, as the kit's tone player for the handheld has: it waits to be asked, then writes the pattern
// a buffer at a time, and four buffers of quiet after it so the output ends on nothing.
static void run(void*) {
    tones::ToneGenerator tone(rate,S31_SOUND_PEAK);
    uint32_t seen=0;
    for(;;) {
        if(!tone.playing())ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        const uint32_t now=asked.load(std::memory_order_acquire);
        if(now!=seen) {
            seen=now;
            tone.start({wanted.load(std::memory_order_relaxed),wantedCount.load(std::memory_order_relaxed)},wantedVolume.load(std::memory_order_relaxed));
            if(tone.playing()){played.fetch_add(1,std::memory_order_relaxed);busy.store(true,std::memory_order_relaxed);}
        }
        if(!tone.playing()){busy.store(false,std::memory_order_relaxed);continue;}
        const std::size_t made=tone.fill(pcm,frames);
        for(std::size_t i=made*2;i<frames*2;++i)pcm[i]=0;
        if(esp_codec_dev_write(device,pcm,sizeof pcm)!=ESP_CODEC_DEV_OK)shortWrites.fetch_add(1,std::memory_order_relaxed);
        if(!tone.playing() && asked.load(std::memory_order_acquire)==seen) {
            std::memset(pcm,0,sizeof pcm);
            for(int i=0;i<4;++i)esp_codec_dev_write(device,pcm,sizeof pcm);
            busy.store(false,std::memory_order_relaxed);
        }
    }
}
static void play(tones::TonePattern pattern,uint8_t volume) {
    if(!there || !volume || !pattern.count)return;
    wanted.store(pattern.steps,std::memory_order_relaxed);wantedCount.store(pattern.count,std::memory_order_relaxed);
    wantedVolume.store(volume,std::memory_order_relaxed);
    asked.fetch_add(1,std::memory_order_release);
    xTaskNotifyGive(task);
}
static bool begin(i2c_master_bus_handle_t bus) {
    if(!bus)return false;
    i2s_chan_handle_t out=nullptr;
    i2s_chan_config_t channel=I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0,I2S_ROLE_MASTER);
    channel.auto_clear=true;
    i2s_std_config_t standard{};
    standard.clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(rate);
    standard.clk_cfg.clk_src=I2S_CLK_SRC_APLL;
    standard.slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT,I2S_SLOT_MODE_STEREO);
    standard.gpio_cfg.mclk=I2S_GPIO_UNUSED;standard.gpio_cfg.bclk=GPIO_NUM_37;standard.gpio_cfg.ws=GPIO_NUM_38;
    standard.gpio_cfg.dout=GPIO_NUM_39;standard.gpio_cfg.din=I2S_GPIO_UNUSED;
    if(i2s_new_channel(&channel,&out,nullptr)!=ESP_OK || i2s_channel_init_std_mode(out,&standard)!=ESP_OK || i2s_channel_enable(out)!=ESP_OK)return false;
    audio_codec_i2s_cfg_t wires{};wires.port=I2S_NUM_0;wires.tx_handle=out;wires.clk_src=I2S_CLK_SRC_APLL;
    audio_codec_i2c_cfg_t control{};control.addr=ES8389_CODEC_DEFAULT_ADDR;control.bus_handle=bus;
    es8389_codec_cfg_t chip{};
    chip.ctrl_if=audio_codec_new_i2c_ctrl(&control);chip.gpio_if=audio_codec_new_gpio();
    chip.codec_mode=ESP_CODEC_DEV_WORK_MODE_DAC;            // The speaker alone: no microphone is opened.
    chip.use_mclk=false;                                    // No master clock is wired: the chip runs from the bit clock.
    chip.no_dac_ref=true;
    chip.pa_pin=57;chip.hw_gain.pa_voltage=5.0f;chip.hw_gain.codec_dac_voltage=3.3f;
    const audio_codec_data_if_t* data=audio_codec_new_i2s_data(&wires);
    if(!data || !chip.ctrl_if || !chip.gpio_if)return false;
    esp_codec_dev_cfg_t made{};made.dev_type=ESP_CODEC_DEV_TYPE_OUT;made.codec_if=es8389_codec_new(&chip);made.data_if=data;
    if(!made.codec_if)return false;
    device=esp_codec_dev_new(&made);
    if(!device)return false;
    esp_codec_dev_sample_info_t format{};
    format.bits_per_sample=16;format.channel=2;format.channel_mask=0x3;format.sample_rate=rate;format.mclk_multiple=256;
    S31_MEMSTEP("sound_codec_made");
    opened=esp_codec_dev_open(device,&format);
    S31_MEMSTEP("sound_codec_open");
    if(opened!=ESP_CODEC_DEV_OK || esp_codec_dev_set_out_vol(device,S31_SOUND_CHIP_VOLUME)!=ESP_CODEC_DEV_OK)return false;
#ifdef S31_BURST
    there=roomy::task(run,"tone",4096,nullptr,3,&task)==pdPASS;   // Its stack in external memory. What it plays is in fixed memory.
#else
    there=xTaskCreate(run,"tone",4096,nullptr,3,&task)==pdPASS;
#endif
    return there;
}
// Once a turn of the loop: what the pages have told since the last one decides the sound.
static void step(uint32_t now,bool tapped) {
    if(!there)return;
    using Tone=lookout::manager::SoundPick::Tone;
    const auto& s=pages::app->settings();
    lookout::manager::SoundPick::Now told;
    told.alerts=pages::app->alertsTold();told.warns=pages::app->warnsTold();told.notices=pages::app->noticesTold();
    told.readers=pages::app->mappedTones();told.cities=pages::app->mappedCityTones();
    told.volume=s.volume();told.sound=s.sound();told.keyClick=s.keyClick();told.tapped=tapped;told.playing=busy.load(std::memory_order_relaxed);
    told.findLevel=pages::app->huntLevel();told.nowMs=now;
    static tones::ToneStep beep[1];static uint32_t finds=0;
    static constexpr tones::ToneStep falling[]={{1175,120},{0,60},{880,180}},low[]={{880,120}};   // The handheld's own.
    switch(pick.step(told)) {
    case Tone::Find: beep[0]={pick.findHz(),lookout::FindBeep::lengthMs};play({beep,1},told.volume);++finds;break;
    case Tone::Alert: play(tones::alertTone,told.volume);break;
    case Tone::Warn: play(tones::warnTone,told.volume);break;
    case Tone::Notice: play(tones::noticeTone,told.volume);break;
    case Tone::Click: play(tones::clickTone,told.volume);break;
    case Tone::Reader: play({falling,3},told.volume);break;
    case Tone::City: play({low,1},told.volume);break;
    case Tone::None: break;
    }
    static uint32_t lines=0,lastLine=0;
    if(now-lastLine>=60000 || !lines) {
        lastLine=now;++lines;
        std::printf("S31SOUND,there=1,played=%lu,short_writes=%lu,stack_left=%lu,volume=%u,sound=%d,key_click=%d,alerts=%lu,warns=%lu,find_beeps=%lu\n",
                    (unsigned long)played.load(),(unsigned long)shortWrites.load(),(unsigned long)uxTaskGetStackHighWaterMark(task),told.volume,told.sound,told.keyClick,
                    (unsigned long)told.alerts,(unsigned long)told.warns,(unsigned long)finds);
    }
}
}
#endif

#if defined(S31_PAGES) && defined(S31_MANAGE)
// NODES > UPDATE: the nodes this board manages given a signed image from its card, as a handheld gives one.
#include "manager_update_run.h"
#define S31_UPDATES 1
#if defined(S31_RECORD) && defined(S31_SENDS)
// FILES > UPLOAD: a drive sent to the services as a handheld sends one, the node link put aside meanwhile.
// Only in a build asked for with -DS31_SENDS=1.
#include "manager_upload_run.h"
#define S31_SENDING 1
#endif
#endif
#if defined(S31_OTA) && defined(S31_UPDATES) && defined(S31_RECORD)
// With -DS31_OTA=1: this board given a new image of its own firmware from a file on its card, by the cable's
// words. Off unless asked for.
#include "manager_ota_run.h"
#define S31_OTA_RUN 1
#include "manager_charge_run.h"                        // CHARGE MODE: BOOT held. With the update, whose trial it must not cut.
#endif
#ifdef S31_BURST
// SPECTRUM: the handheld's page, swept from bursts of raw receiver samples taken beside the node link.
#include "manager_burst_run.h"
#endif
#ifdef S31_BENCH
#include "bench_run.h"                                   // Bench only: the cable's words that no other build knows.
#endif

static void received(const uint8_t* frame,size_t length,int8_t signal,const uint8_t*) {
    static const uint8_t everyone[6]={0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    framesIn.fetch_add(1,std::memory_order_relaxed);
    if(linkAside.load(std::memory_order_relaxed))return;   // On a network's channel to send a drive: the node link is aside.
#ifdef S31_UPDATES
    if(nodeupdate::taking(frame,length))return;            // While it updates its nodes the board does nothing else with a frame.
#endif
#ifdef S31_WATCH
    watched(frame,length);
#endif
#ifdef S31_MANAGE
    const bool old=mayBeOld(frame,length);
    managed(frame,length,signal,true,old);
    if(old)return;                                         // Nor does it show as a node on any page.
#endif
#ifdef S31_RECORD
    rec::offer(frame,length);                              // Only what came by the link: handed to this board, or said to everyone.
#endif
#ifdef S31_PAGES
    pages::offer(frame,length);
#endif
    taken(frame,length,everyone,signal);
}
static void overheard(const uint8_t* frame,size_t length,int8_t signal,const uint8_t*,const uint8_t to[6]) {
    if(linkAside.load(std::memory_order_relaxed))return;
#ifdef S31_UPDATES
    if(nodeupdate::quiet.load(std::memory_order_relaxed))return;   // Nor with what one board says to another.
#endif
#ifdef S31_MANAGE
    // A frame sent to this board comes by the link as well: taken there, once.
    static uint8_t mine[6];static const bool known=Radio::address(mine);
    if(known && !std::memcmp(to,mine,6)){offToItsOwn(frame,length);return;}
#endif
    // What comes this way has passed no lock. A board with a key takes nothing by it: its own set's frames cannot be read here, and
    // one in the clear is a stranger's, whatever name it has.
    if(Radio::door().hasKey() || Radio::door().isClosed())return;
    overheardIn.fetch_add(1,std::memory_order_relaxed);
#ifdef S31_WATCH
    watched(frame,length);
#endif
#ifdef S31_MANAGE
    managed(frame,length,signal,false);
#endif
    taken(frame,length,to,signal);
}
// --- The card: on the SD host, four data lines; its power is switched, low for on. Read only, but for the bench.
namespace card {
namespace squares=lookout::manager::squares;
static constexpr const char* maps="/card/maps";
// `mounted` and `theCard` are as they were at the start, for what is done once there (the bench).
// Whether a card is in now is cardmount::in(), and a square is read through its gate (manager_mount_run.h).
static bool mounted=false;static uint32_t zooms=0;static char credit[40]="";static sdmmc_card_t* theCard=nullptr;
static uint32_t asked=0,found=0;static uint64_t readUs=0;
// Map packs (src/manager_packs.h): what each folder in maps says it holds, read into external memory once
// for each mount of a card (look(), by the loop, inside the gate), so a card put in late has its map and a
// card swapped is read by its own manifests. Folders looked at on the card in now; squares asked for that no
// pack holds (the card is not troubled for those), that a pack says it has and has not, and that were asked
// of squares with no manifest. `packsRead` is which mount the packs are from; how long the last look took.
static lookout::manager::Packs* packs=nullptr;
static lookout::manager::CardRead packsRead;
static uint32_t packFolders=0,uncovered=0,missing=0,looseReads=0,lookMs=0;
// Plate readers as mapped (src/manager_cameras.h): what the list on the card in now says of itself, read with
// the manifests; nothing in it when the card has none. How long the last reading from it took.
static constexpr const char* camerasFile="/card/maps/cameras.cam";
static lookout::manager::cameras::Header cameras;
static uint32_t camerasMs=0;
static bool start() {
    mounted=cardmount::attempt(millis(),false);            // The first look; the card's task makes the rest.
    theCard=cardmount::theCard;
    return mounted;
}
// Which zooms there are squares for, and whose map it is; and the map packs, each folder's manifest read once
// for the card in now. Inside the gate, so the card is not unmounted under it. False with no card in: what was
// read of the last one stays (its squares cannot be asked for meanwhile) until another is in. True once in,
// whether or not the read came to its end: what was read is what the pages are then told.
// A square out of a pack's one file: its room is asked for once, when a card first has such a pack.
static tinfl_decompressor* unpacker=nullptr;static uint8_t* packed=nullptr;
static uint32_t oneFileReads=0,oneFileFailed=0;
static bool packedRoom() {
    if(!unpacker)unpacker=static_cast<tinfl_decompressor*>(heap_caps_malloc(sizeof(tinfl_decompressor),MALLOC_CAP_SPIRAM));
    if(!packed)packed=static_cast<uint8_t*>(heap_caps_aligned_alloc(4096,squares::bytes,MALLOC_CAP_SPIRAM));   // On a page's edge, as the squares' own room.
    return unpacker && packed;
}
static bool unpackSquare(const lookout::manager::packs::Pack& pack,uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {
    if(!packedRoom())return false;
    char name[72];std::snprintf(name,sizeof name,"%s/%s.map",maps,pack.folder);
    const int file=open(name,O_RDONLY);
    if(file<0)return false;
    // Whole blocks of 512, or the driver goes through a small buffer of its own.
    const auto take=[&](uint64_t at,size_t bytes) {
        if(lseek(file,static_cast<off_t>(at),SEEK_SET)<0)return size_t(0);
        size_t have=0;
        while(have<bytes){const ssize_t n=::read(file,packed+have,bytes-have);if(n<=0)break;have+=static_cast<size_t>(n);}
        return have;
    };
    struct stat is{};lookout::manager::packs::Place where;
    const uint64_t entry=pack.placeAt(zoom,column,row);const size_t in=static_cast<size_t>(entry&511);
    const bool good=!fstat(file,&is) && take(entry-in,512)==512 && lookout::manager::packs::place(packed+in,static_cast<uint32_t>(is.st_size),where) &&
                    take(where.at,(where.length+511)&~size_t(511))>=where.length;
    close(file);
    if(!good)return false;
    size_t length=where.length,out=squares::bytes;tinfl_init(unpacker);
    auto* bytes=reinterpret_cast<uint8_t*>(into);
    return tinfl_decompress(unpacker,packed,&length,bytes,bytes,&out,TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_COMPUTE_ADLER32|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF)==TINFL_STATUS_DONE && out==squares::bytes;
}
static bool look() {
    namespace pk=lookout::manager::packs;
    // The packs' room is asked for once, whether or not a card is in at the start.
    if(!packs)if(void* room=heap_caps_calloc(1,sizeof(lookout::manager::Packs),MALLOC_CAP_SPIRAM))packs=new(room) lookout::manager::Packs();
    if(!cardmount::gate.enter())return false;
    const int64_t began=esp_timer_get_time();
    const uint32_t from=cardmount::gate.generation();      // No mount is made while anyone is inside.
    zooms=0;credit[0]=0;packFolders=0;cameras={};
    if(packs)packs->clear();
    // The loop waits while this reads, so it goes no further than the card lets it: it stops once the gate is
    // shut (the card's task has found the card gone and waits for this to leave) and at the first open the card
    // refuses. A file or folder that is not there is an answer, not a refusal.
    unsigned failedOpens=0;
    const auto stopped=[&] {return failedOpens || !cardmount::gate.isOpen();};
    const auto refused=[&] {if(!lookout::manager::CardRead::absent(errno))++failedOpens;};
    // Folders that may be packs: their names first, so no file is opened while the folder is. No more than
    // these are looked into, however many the card has.
    static constexpr unsigned foldersMost=24;
    static char names[foldersMost][pk::folderMost+1];static bool files[foldersMost];unsigned folders=0;uint32_t loose=0;
    errno=0;
    if(DIR* top=opendir(maps)) {
        for(struct dirent* entry;cardmount::gate.isOpen() && (entry=readdir(top));) {
            if(entry->d_type!=DT_DIR) {                        // Or a pack in one file: its name without the .map.
                if(const size_t length=pk::fileNamed(entry->d_name)){++packFolders;if(folders<foldersMost){files[folders]=true;std::snprintf(names[folders++],sizeof names[0],"%.*s",int(length),entry->d_name);}}
                continue;
            }
            unsigned zoom=0;bool number=entry->d_name[0]!=0;
            for(const char* c=entry->d_name;*c && number;++c){number=*c>='0' && *c<='9';zoom=zoom*10+static_cast<unsigned>(*c-'0');if(zoom>squares::deepest)number=false;}
            if(number)loose|=1u<<zoom;
            else if(pk::folderNamed(entry->d_name)){++packFolders;if(folders<foldersMost){files[folders]=false;std::snprintf(names[folders++],sizeof names[0],"%s",entry->d_name);}}
        }
        closedir(top);
    } else refused();
    if(!stopped()) {
        errno=0;
        if(FILE* f=fopen("/card/maps/credit.txt","r")) {
            if(fgets(credit,sizeof credit,f))for(char* c=credit;*c;++c){if(*c=='\r' || *c=='\n'){*c=0;break;}if(*c>='a' && *c<='z')*c=static_cast<char>(*c-32);}
            fclose(f);
        } else refused();
    }
    zooms=loose;
    auto* text=static_cast<char*>(heap_caps_malloc(pk::manifestMost,MALLOC_CAP_SPIRAM));
    if(packs && text) {
        const auto manifest=[&](const char* folder,bool file=false) {
            char name[72];
            std::snprintf(name,sizeof name,"%s%s%s%s",maps,folder[0]?"/":"",folder,file?".map":"/pack.txt");
            if(stopped())return;
            errno=0;
            if(FILE* f=fopen(name,"r")) {
                const size_t have=fread(text,1,pk::manifestMost,f);struct stat is{};
                const uint64_t takes=file && !fstat(fileno(f),&is)?static_cast<uint32_t>(is.st_size):0;fclose(f);   // A file here is under 4 GB; the size it is told in has a sign.
                if(!file || packedRoom())packs->add(folder,text,have,file?pk::oneFile:pk::format,takes);
            }
            else refused();
        };
        // Maps in one file first: a card may hold the same map as a folder too, and there is room for only so many.
        for(unsigned i=0;i<folders && !stopped();++i)if(files[i])manifest(names[i],true);
        const auto met=packs->count()+packs->over();
        manifest("");                                          // The maps folder's own squares, if a manifest says what they are.
        const bool own=packs->count()+packs->over()>met;
        for(unsigned i=0;i<folders && !stopped();++i)if(!files[i])manifest(names[i]);
        if(loose && !own)packs->loose(loose,credit);           // With no manifest they are as before: any place, asked last.
        zooms=packs->zooms();
    }
    // The list of mapped plate readers, after the maps. Not there, or not good: none, and all is as without it.
    if(text && !stopped()) {
        errno=0;
        if(FILE* f=fopen(camerasFile,"r")) {
            const size_t have=fread(text,1,lookout::manager::cameras::block,f);struct stat is{};
            const uint64_t takes=!fstat(fileno(f),&is)?static_cast<uint32_t>(is.st_size):0;
            if(ferror(f))++failedOpens;                        // The card's fault, not the file's: looked at again, as an open refused.
            fclose(f);
            lookout::manager::cameras::parse(text,have,takes,cameras);
        } else refused();
    }
    if(text)heap_caps_free(text);
    // Read whole: this mount's. Cut short by the card with the card still in: not this mount's yet, and a later
    // turn tries again, a few times (CardRead). Left because the card went: nothing recorded, and the next mount's to read.
    const bool in=cardmount::gate.isOpen();
    if(in && !failedOpens)packsRead.readFrom(from);
    else if(in)packsRead.cutShort(from,millis());
    cardmount::gate.leave();
    lookMs=static_cast<uint32_t>((esp_timer_get_time()-began)/1000);
    std::printf("S31PACKS,read,card=%lu,reads=%lu,whole=%d,failed_opens=%u,card_gone=%d,cut_short=%lu,given_up=%d,ms=%lu,folders=%lu,packs=%u,refused=%lu,over=%lu,squares=%lu,megabytes=%lu,loose_zooms=%d\n",(unsigned long)from,(unsigned long)packsRead.reads(),
                in && !failedOpens,failedOpens,!in,(unsigned long)packsRead.cut(),packsRead.givenUp(from),(unsigned long)lookMs,(unsigned long)packFolders,
                packs?static_cast<unsigned>(packs->count()):0u,(unsigned long)(packs?packs->refused():0),(unsigned long)(packs?packs->over():0),
                (unsigned long)(packs?packs->squares():0),(unsigned long)(packs?packs->bytes()/1000000ull:0),__builtin_popcount(packs?packs->looseZooms():loose));
    return true;
}
// Every five seconds, counts only: what the packs are and what was asked of them.
static void line() {
    std::printf("S31PACKS,packs=%u,refused=%lu,over=%lu,squares=%lu,asked=%lu,found=%lu,uncovered=%lu,missing=%lu,loose_reads=%lu,card=%lu,reads=%lu,read_ms=%lu,one_file=%lu,one_file_failed=%lu\n",packs?static_cast<unsigned>(packs->count()):0u,
                (unsigned long)(packs?packs->refused():0),(unsigned long)(packs?packs->over():0),(unsigned long)(packs?packs->squares():0),
                (unsigned long)asked,(unsigned long)found,(unsigned long)uncovered,(unsigned long)missing,(unsigned long)looseReads,
                (unsigned long)packsRead.from(),(unsigned long)packsRead.reads(),(unsigned long)lookMs,(unsigned long)oneFileReads,(unsigned long)oneFileFailed);
}
// The list's own reads, for the loop that draws: the file opened and closed inside the gate, so a run of them at a time.
struct CameraReader {
    int file=-1;int64_t began=0;
    bool begin() {
        if(!cardmount::gate.enter())return false;
        began=esp_timer_get_time();file=open(camerasFile,O_RDONLY);
        if(file<0)cardmount::gate.leave();
        return file>=0;
    }
    bool read(uint64_t offset,void* into,size_t bytes) {
        if(!cardmount::gate.isOpen() || lseek(file,static_cast<off_t>(offset),SEEK_SET)<0)return false;   // The card's task waits for this to leave.
        size_t have=0;
        while(have<bytes){const ssize_t n=::read(file,static_cast<uint8_t*>(into)+have,bytes-have);if(n<=0)break;have+=static_cast<size_t>(n);}
        return have==bytes;
    }
    void end() {close(file);file=-1;camerasMs=static_cast<uint32_t>((esp_timer_get_time()-began)/1000);cardmount::gate.leave();}
};
static bool whole(const char* name,uint16_t* into) {
    const int file=open(name,O_RDONLY);
    if(file<0)return false;
    size_t have=0;
    while(have<squares::bytes){const ssize_t n=::read(file,reinterpret_cast<uint8_t*>(into)+have,squares::bytes-have);if(n<=0)break;have+=static_cast<size_t>(n);}
    close(file);
    return have==squares::bytes;
}
struct Reader {
    bool read(uint8_t zoom,uint32_t column,uint32_t row,uint16_t* into) {
        ++asked;
#ifdef S31_MADE_UP_MAP
        // Pale ground, a grid of streets, a wide road every fourth: nowhere, drawn wherever it is asked for.
        const int64_t began=esp_timer_get_time();
        const uint32_t every=zoom>=16?96:zoom>=14?48:24;
        for(uint32_t y=0;y<256;++y)for(uint32_t x=0;x<256;++x) {
            const uint64_t wx=static_cast<uint64_t>(column)*256+x,wy=static_cast<uint64_t>(row)*256+y,bx=wx/every,by=wy/every;
            uint16_t c=(bx*7+by*13)%11==0?squares::rgb565(0x16,0x2A,0x1E):(bx*5+by*3)%7==0?squares::rgb565(0x20,0x27,0x2F):squares::rgb565(0x16,0x1B,0x21);
            if(wx%every<3 || wy%every<3)c=squares::rgb565(0x48,0x50,0x5A);
            if(wx%(every*4)<6 || wy%(every*4)<6)c=squares::rgb565(0xA8,0x7C,0x3C);
            into[y*256+x]=c;
        }
        readUs+=static_cast<uint64_t>(esp_timer_get_time()-began);++found;
        return true;
#else
        if(!cardmount::gate.enter())return false;          // No card now, or one being let go.
        char name[96],root[48];bool ok=false,covered=false;
        const int64_t began=esp_timer_get_time();
        // Each pack that says it has the square, in the order found; then squares with no manifest, as before.
        if(packs)for(int i=packs->next(zoom,column,row);i>=0 && !ok;i=packs->next(zoom,column,row,i)) {
            covered=true;
            const auto& pack=packs->pack(static_cast<std::size_t>(i));const char* folder=pack.folder;
            if(pack.file){++oneFileReads;ok=unpackSquare(pack,zoom,column,row,into);oneFileFailed+=!ok;continue;}
            std::snprintf(root,sizeof root,"%s%s%s",maps,folder[0]?"/":"",folder);
            ok=squares::name(name,sizeof name,root,zoom,column,row) && whole(name,into);
        }
        if(covered && !ok)++missing;
        if(!ok) {
            if((packs?packs->looseZooms():zooms)>>zoom&1){++looseReads;ok=squares::name(name,sizeof name,maps,zoom,column,row) && whole(name,into);}
            else if(!covered)++uncovered;                      // No pack holds it: nothing was asked of the card.
        }
        readUs+=static_cast<uint64_t>(esp_timer_get_time()-began);found+=ok;
        cardmount::gate.leave();
        return ok;
#endif
    }
};
#ifdef S31_CARD_BENCH
// Nine made-up squares written, read back and compared, then removed: how long the card takes for a screenful.
static void bench(uint16_t* room) {
    if(!mounted){std::printf("S31MGR,card_bench,mounted=0\n");return;}
    mkdir("/card/lookout-bench",0777);
    char name[48];unsigned written=0,readBack=0,equal=0;
    int64_t began=esp_timer_get_time();
    for(unsigned i=0;i<9;++i) {
        for(size_t p=0;p<squares::pixels;++p)room[p]=static_cast<uint16_t>(p*31+i*977);
        std::snprintf(name,sizeof name,"/card/lookout-bench/%u.565",i);
        const int file=open(name,O_WRONLY|O_CREAT|O_TRUNC,0666);
        if(file<0)continue;
        size_t put=0;
        while(put<squares::bytes){const ssize_t n=::write(file,reinterpret_cast<const uint8_t*>(room)+put,squares::bytes-put);if(n<=0)break;put+=static_cast<size_t>(n);}
        close(file);written+=put==squares::bytes;
    }
    const unsigned writeMs=static_cast<unsigned>((esp_timer_get_time()-began)/1000);
    began=esp_timer_get_time();
    for(unsigned i=0;i<9;++i) {
        std::snprintf(name,sizeof name,"/card/lookout-bench/%u.565",i);
        if(!whole(name,room))continue;
        ++readBack;bool same=true;
        for(size_t p=0;p<squares::pixels && same;++p)same=room[p]==static_cast<uint16_t>(p*31+i*977);
        equal+=same;
    }
    const unsigned readMs=static_cast<unsigned>((esp_timer_get_time()-began)/1000);
    unsigned removed=0;
    for(unsigned i=0;i<9;++i){std::snprintf(name,sizeof name,"/card/lookout-bench/%u.565",i);removed+=unlink(name)==0;}
    const bool gone=rmdir("/card/lookout-bench")==0;
    std::printf("S31MGR,card_bench,mounted=1,written=%u,write_ms=%u,read=%u,equal=%u,read_ms=%u,a_square_ms=%u,removed=%u,folder_gone=%d\n",
                written,writeMs,readBack,equal,readMs,readBack?readMs/readBack:0,removed,gone);
}
// The same squares as they would be in one file for a whole map: each packed by zlib and found by its place, near the
// file's start and near its end. This file system walks a file's chain to a place in it, so the end is the dear one.
// The file is as long as a wide map's would be, made here and removed.
static void benchOneFile(const char (*names)[112],unsigned files,uint16_t* room) {
    constexpr size_t length=64u<<20,slot=64u<<10;
    const char* path="/card/lookout-bench/one.map";
    auto* packer=static_cast<tdefl_compressor*>(heap_caps_malloc(sizeof(tdefl_compressor),MALLOC_CAP_SPIRAM));
    auto* unpacker=static_cast<tinfl_decompressor*>(heap_caps_malloc(sizeof(tinfl_decompressor),MALLOC_CAP_SPIRAM));
    auto* packed=static_cast<uint8_t*>(heap_caps_aligned_alloc(64,squares::bytes,MALLOC_CAP_SPIRAM));
    auto* back=static_cast<uint8_t*>(heap_caps_aligned_alloc(64,squares::bytes,MALLOC_CAP_SPIRAM));
    if(packer && unpacker && packed && back && files) {
        mkdir("/card/lookout-bench",0777);
        static size_t lengths[9];size_t most=0,sum=0;unsigned put=0;
        int64_t began=esp_timer_get_time();
        int file=open(path,O_WRONLY|O_CREAT|O_TRUNC,0666);
        const bool made=file>=0 && lseek(file,length-1,SEEK_SET)==off_t(length-1) && ::write(file,"",1)==1;
        for(unsigned i=0;made && i<files;++i) {
            if(!whole(names[i],room))continue;
            size_t in=squares::bytes,out=squares::bytes;
            tdefl_init(packer,nullptr,nullptr,TDEFL_WRITE_ZLIB_HEADER|TDEFL_DEFAULT_MAX_PROBES);
            if(tdefl_compress(packer,room,&in,packed,&out,TDEFL_FINISH)!=TDEFL_STATUS_DONE || out>slot)continue;
            lengths[i]=out;sum+=out;most=std::max(most,out);bool good=true;
            for(const size_t from:{size_t(0),length-files*slot})good=good && lseek(file,from+i*slot,SEEK_SET)>=0 && ::write(file,packed,out)==ssize_t(out);
            put+=good;
        }
        if(file>=0)close(file);
        std::printf("S31MGR,one_file,made=%d,megabytes=64,squares=%u,put=%u,packed_mean=%u,packed_most=%u,make_ms=%u\n",made,files,put,unsigned(put?sum/put:0),unsigned(most),unsigned((esp_timer_get_time()-began)/1000));
        for(unsigned end=0;made && end<2;++end) {
            int64_t finding=0,reading=0,unpacking=0,longest=0;unsigned same=0;
            for(unsigned i=0;i<files;++i) {
                if(!lengths[i])continue;
                const int64_t t0=esp_timer_get_time();
                file=open(path,O_RDONLY);if(file<0)continue;
                const bool there=lseek(file,(end?length-files*slot:0)+i*slot,SEEK_SET)>=0;
                const int64_t t1=esp_timer_get_time();
                const size_t ask=(lengths[i]+511)&~size_t(511);
                const ssize_t have=there?::read(file,packed,ask):-1;close(file);
                const int64_t t2=esp_timer_get_time();
                size_t in=lengths[i],out=squares::bytes;tinfl_init(unpacker);
                const bool well=have>=ssize_t(lengths[i]) && tinfl_decompress(unpacker,packed,&in,back,back,&out,TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_COMPUTE_ADLER32|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF)==TINFL_STATUS_DONE;
                const int64_t t3=esp_timer_get_time();
                finding+=t1-t0;reading+=t2-t1;unpacking+=t3-t2;longest=std::max(longest,t3-t0);
                same+=well && out==squares::bytes && whole(names[i],room) && !std::memcmp(room,back,squares::bytes);
            }
            std::printf("S31MGR,one_file,at=%s,squares=%u,same=%u,find_us=%u,read_us=%u,unpack_us=%u,longest_us=%u\n",end?"end":"start",files,same,
                        unsigned(finding/files),unsigned(reading/files),unsigned(unpacking/files),unsigned(longest));
        }
        unlink(path);rmdir("/card/lookout-bench");
    }
    heap_caps_free(packer);heap_caps_free(unpacker);heap_caps_free(packed);heap_caps_free(back);
}
// Nine squares of the first map on the card, at its closest zoom: of a few from each of its columns, those with the
// most in them, by how many of their pixels differ from the one before.
static void benchOneFile(uint16_t* room) {
    static char names[9][112];static unsigned busy[9];char at[80]="",column[100],name[112];unsigned files=0,looked=0;long top=-1;
    const auto each=[](const char* folder,bool folders,auto&& with) {
        if(DIR* d=opendir(folder)){for(struct dirent* e;(e=readdir(d));)if((e->d_type==DT_DIR)==folders && e->d_name[0]!='.')with(e->d_name);closedir(d);}
    };
    const auto digits=[](const char* n){return n[0]>='0' && n[0]<='9';};
    each(maps,true,[&](const char* n){if(!at[0] && !digits(n))std::snprintf(at,sizeof at,"%s/%.39s",maps,n);});
    each(at,true,[&](const char* n){if(digits(n))top=std::max(top,std::strtol(n,nullptr,10));});
    const size_t have=std::strlen(at);std::snprintf(at+have,sizeof at-have,"/%ld",top);
    if(top>=0)each(at,true,[&](const char* n) {
        std::snprintf(column,sizeof column,"%.70s/%.20s",at,n);unsigned k=0;
        each(column,false,[&](const char* q) {
            if(++k%16)return;
            std::snprintf(name,sizeof name,"%.90s/%.16s",column,q);
            if(!whole(name,room))return;
            ++looked;unsigned differ=0;for(size_t p=1;p<squares::pixels;++p)differ+=room[p]!=room[p-1];
            unsigned least=files;
            if(files<9)++files;else {least=0;for(unsigned i=1;i<9;++i)if(busy[i]<busy[least])least=i;if(busy[least]>=differ)return;}
            busy[least]=differ;std::snprintf(names[least],sizeof names[0],"%s",name);
        });
    });
    if(!files){std::printf("S31MGR,one_file,squares=0\n");return;}
    int64_t began=esp_timer_get_time();unsigned good=0;
    for(unsigned i=0;i<files;++i)good+=whole(names[i],room);
    std::printf("S31MGR,one_file,at=folder,looked=%u,squares=%u,same=%u,whole_us=%u\n",looked,files,good,unsigned((esp_timer_get_time()-began)/files));
    benchOneFile(names,files,room);
}
// And nine of the squares the card really holds, at its deepest zoom, from one folder: where the time goes. Read
// twice into the room the page uses and once into internal memory. Counts and times only, no square named.
static void benchReal(uint16_t* room) {
    if(!mounted || !zooms){std::printf("S31MGR,card_real,squares=0\n");return;}
    unsigned zoom=0;for(unsigned z=0;z<=squares::deepest;++z)if(zooms>>z&1)zoom=z;
    char folder[40],column[80]="";static char names[9][112];unsigned files=0,inFolder=0,folders=0;
    std::snprintf(folder,sizeof folder,"%s/%u",maps,zoom);
    int64_t began=esp_timer_get_time();
    if(DIR* d=opendir(folder)){for(struct dirent* e;(e=readdir(d));)if(e->d_type==DT_DIR && e->d_name[0]!='.'){if(!folders)std::snprintf(column,sizeof column,"%s/%.20s",folder,e->d_name);++folders;}closedir(d);}
    const unsigned zoomListMs=static_cast<unsigned>((esp_timer_get_time()-began)/1000);
    began=esp_timer_get_time();
    if(column[0])if(DIR* d=opendir(column)){for(struct dirent* e;(e=readdir(d));)if(e->d_type!=DT_DIR){if(files<9)std::snprintf(names[files++],sizeof names[0],"%s/%.20s",column,e->d_name);++inFolder;}closedir(d);}
    const unsigned listMs=static_cast<unsigned>((esp_timer_get_time()-began)/1000);
    auto* inside=static_cast<uint16_t*>(heap_caps_malloc(squares::bytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA));
    unsigned openMs[3]={},readMs[3]={},calls[3]={},good[3]={};
    for(unsigned pass=0;pass<3;++pass) {
        uint16_t* into=pass==2?inside:room;
        if(!into)continue;
        int64_t opening=0,reading=0;
        for(unsigned i=0;i<files;++i) {
            int64_t at=esp_timer_get_time();
            const int file=open(names[i],O_RDONLY);
            opening+=esp_timer_get_time()-at;
            if(file<0)continue;
            at=esp_timer_get_time();
            size_t have=0;
            while(have<squares::bytes){const ssize_t n=::read(file,reinterpret_cast<uint8_t*>(into)+have,squares::bytes-have);if(n<=0)break;have+=static_cast<size_t>(n);++calls[pass];}
            reading+=esp_timer_get_time()-at;
            close(file);good[pass]+=have==squares::bytes;
        }
        openMs[pass]=static_cast<unsigned>(opening/1000);readMs[pass]=static_cast<unsigned>(reading/1000);
    }
    // Under the file system: a square's worth of sectors asked for 1, 8, 32, 64 and 256 at a time, read only.
    static constexpr unsigned sizes[]={1,8,32,64,256};unsigned rawMs[2][5]={};bool rawGood=theCard!=nullptr;
    for(unsigned where=0;where<2 && theCard;++where) {
        auto* into=reinterpret_cast<uint8_t*>(where?inside:room);
        if(!into)continue;
        for(unsigned k=0;k<5;++k) {
            const size_t first=2000000+where*4096+k*512;
            const int64_t at=esp_timer_get_time();
            for(unsigned done=0;done<256;done+=sizes[k])rawGood=sdmmc_read_sectors(theCard,into+done*512,first+done,sizes[k])==ESP_OK && rawGood;
            rawMs[where][k]=static_cast<unsigned>((esp_timer_get_time()-at)/1000);
        }
    }
    std::printf("S31MGR,card_raw,good=%d,khz=%lu,psram_ms_by_1=%u,by_8=%u,by_32=%u,by_64=%u,by_256=%u,internal_ms_by_1=%u,by_8=%u,by_32=%u,by_64=%u,by_256=%u\n",rawGood,
                theCard?static_cast<unsigned long>(theCard->real_freq_khz):0ul,rawMs[0][0],rawMs[0][1],rawMs[0][2],rawMs[0][3],rawMs[0][4],rawMs[1][0],rawMs[1][1],rawMs[1][2],rawMs[1][3],rawMs[1][4]);
    // How the nine lie on the card: read a cluster at a time, is each cluster the one after the last, and how
    // long does a cluster take when it is and when it is not.
    {
        unsigned clusters=0,breaks=0,betweenFiles=0,sectors=0,opened=0;int64_t inOrder=0,afterBreak=0;unsigned nInOrder=0,nAfter=0;uint32_t last=0;
        for(unsigned i=0;i<files;++i) {
            static FIL f;char path[120];
            std::snprintf(path,sizeof path,"0:%s",names[i]+5);                  // "/card" off the front.
            if(f_open(&f,path,FA_READ)!=FR_OK)continue;
            ++opened;sectors=f.obj.fs->csize;
            const UINT a_cluster=static_cast<UINT>(sectors)*512;
            for(size_t have=0;have<squares::bytes;) {
                UINT got=0;const int64_t at=esp_timer_get_time();
                if(f_read(&f,reinterpret_cast<uint8_t*>(room)+have,a_cluster,&got)!=FR_OK || !got)break;
                const int64_t took=esp_timer_get_time()-at;
                const bool first=have==0,follows=f.clust==last+1;
                if(first){betweenFiles+=clusters && !follows;}
                else if(!follows){++breaks;afterBreak+=took;++nAfter;}
                else{inOrder+=took;++nInOrder;}
                last=f.clust;++clusters;have+=got;
            }
            f_close(&f);
        }
        std::printf("S31MGR,card_chain,opened=%u,cluster_sectors=%u,clusters=%u,breaks_in_files=%u,files_not_after_the_last=%u,in_order_us=%u,after_break_us=%u\n",opened,sectors,clusters,breaks,
                    betweenFiles,nInOrder?static_cast<unsigned>(inOrder/nInOrder):0,nAfter?static_cast<unsigned>(afterBreak/nAfter):0);
    }
    if(inside)heap_caps_free(inside);
    std::printf("S31MGR,card_real,zoom=%u,folders=%u,in_folder=%u,squares=%u,zoom_list_ms=%u,folder_list_ms=%u,first_good=%u,first_open_ms=%u,first_read_ms=%u,"
                "again_good=%u,again_open_ms=%u,again_read_ms=%u,internal=%d,internal_good=%u,internal_open_ms=%u,internal_read_ms=%u,read_calls=%u\n",
                zoom,folders,inFolder,files,zoomListMs,listMs,good[0],openMs[0],readMs[0],good[1],openMs[1],readMs[1],inside!=nullptr,good[2],openMs[2],readMs[2],calls[0]);
}
#endif
}
static card::Reader reader;
static lookout::manager::SquareCache<card::Reader>* kept=nullptr;
static constexpr size_t squaresKept=48;                // 6.3 MB of PSRAM: a screenful four times over.
// The cameras of the zoom 12 squares under the map shown, DRIVE's or a saved drive's, and their room. Without the memory there are no marks.
static card::CameraReader cameraReader;
using Cameras=lookout::manager::CameraCache<card::CameraReader>;
static Cameras* keptCameras=nullptr;
static void camerasRoom() {
    auto* memory=static_cast<lookout::manager::MappedCamera*>(heap_caps_calloc(Cameras::most,sizeof(lookout::manager::MappedCamera),MALLOC_CAP_SPIRAM));
    auto* block=static_cast<uint8_t*>(heap_caps_aligned_alloc(64,lookout::manager::cameras::block,MALLOC_CAP_SPIRAM));   // On a cache line, as the squares' room.
    void* cache=heap_caps_calloc(1,sizeof(Cameras),MALLOC_CAP_SPIRAM);
    if(memory && block && cache)keptCameras=new(cache) Cameras(cameraReader,memory,Cameras::most,block);
    else {heap_caps_free(memory);heap_caps_free(block);heap_caps_free(cache);}
}
// Every five seconds, counts only: whether the card has the list and how many it holds, what of it is kept for
// the map now shown, what there was no room for, and the reads.
static void camerasLine() {
    const auto* c=keptCameras;unsigned marks=0;uint32_t over=0;
#ifdef S31_PAGES
    const auto& map=pages::app && pages::app->trackMapShown()?*pages::trackDrawing:pages::way.map();marks=static_cast<unsigned>(map.markCount());over=map.marksOver();
#endif
    std::printf("S31CAMS,file=%d,cameras=%lu,squares=%u,kept=%u,left_out=%lu,marks=%u,marks_over=%lu,others_left_out=%lu,reads=%lu,failed=%lu,spoiled=%lu,read_ms=%lu\n",card::cameras.any,(unsigned long)card::cameras.cameras,
                c?static_cast<unsigned>(c->squaresKept()):0u,c?static_cast<unsigned>(c->kept()):0u,(unsigned long)(c?c->leftOut():0),marks,(unsigned long)over,(unsigned long)(c?c->othersLeftOut():0),(unsigned long)(c?c->reads():0),
                (unsigned long)(c?c->failures():0),(unsigned long)(c?c->spoiled():0),(unsigned long)card::camerasMs);
}
#ifdef S31_PAGES
#include "manager_ahead_run.h"                         // A mapped camera just ahead: a bar and no sound.
#endif
// The squares kept are told what the card in now holds, as card::look() last read it: at a start, and after
// each mount. Nothing of the card before is kept.
static void mapsRead() {
    if(keptCameras)keptCameras->card(card::cameras);
#ifdef S31_PAGES
    aheadrun::list(card::cameras);
#endif
#ifdef S31_MADE_UP_MAP
    card::zooms=1u<<12 | 1u<<14 | 1u<<15 | 1u<<16 | 1u<<17;std::snprintf(card::credit,sizeof card::credit,"MADE-UP MAP, NOT A PLACE");
    if(kept)kept->card(card::zooms,card::credit,nullptr);
#else
    // Packs know where they are; squares with no manifest are as before.
    if(kept)kept->card(card::zooms,card::credit,card::packs && card::packs->count()?card::packs:nullptr);
#endif
}

static bool overhearing=false;
// Listening only: the station interface up on the meeting channel, the link's frames taken, nothing sent.
static bool listen(bool& wifi) {
    wifi=Radio::wifi(true);                            // Listening only, so always.
#ifdef S31_PAIRED
    paired::run.start();                               // Before the link: a board with a key says nothing without it.
#endif
    if(!wifi || !Radio::channel(nodelink::reportChannel) || !Radio::begin(received))return false;
    overhearing=Radio::overhear(overheard);
#ifdef S31_WATCH_AIR
    airUp=Radio::onAir(onAir,answered);
#endif
    S31_MEMSTEP("overhearing");
    return true;
}

#ifdef S31_PLACE_BENCH
// How long the page's layout and its painting take as the way grows: a made-up way near nought, one square
// given for every square asked, laid out whole, following, and by the plain drawing, then painted strip by strip.
static void placeBench(uint16_t* square) {
    struct One final : lookout::manager::Squares {
        const uint16_t* given=nullptr;
        uint32_t zooms() const override {return 1u<<12 | 1u<<14 | 1u<<16;}
        const char* credit() const override {return "";}
        void view() override {}
        const uint16_t* square(uint8_t,uint32_t,uint32_t) override {return given;}
    } one;
    one.given=square;
    for(std::size_t i=0;i<lookout::manager::squares::pixels;++i)square[i]=0x10A2;
    static lookout::drives::Route route;static lookout::manager::MapTrail map;static lookout::TrackPage track;
    const skateboard::Rect room{240,44,560,436};const auto theme=skateboard::sized(skateboard::slick,{800,480});
    using View=lookout::manager::MapTrail::View;
    for(int count:{64,128,256,512}) {
        route.clear();
        for(int i=0;i<count;++i)route.point(0.5+i*0.00002,0.5+(i%16)*0.00003,false);
        const int runs=5;int64_t whole=0,following=0,plain=0,paintWhole=0,paintFollowing=0;
        auto paint=[&]() {
            const int64_t began=esp_timer_get_time();
            for(int top=0;top<480;top+=stripRows){skateboard::RasterPainter p(strip,800,top,stripRows);map.paint(p,theme);}
            return esp_timer_get_time()-began;
        };
        unsigned dotsWhole=0,dotsFollowing=0;
        for(int r=0;r<runs;++r) {
            int64_t t=esp_timer_get_time();map.place(room,theme.textScale,route,&one,View::Following);following+=esp_timer_get_time()-t;
            dotsFollowing=static_cast<unsigned>(map.dotCount());paintFollowing+=paint();
            t=esp_timer_get_time();map.place(room,theme.textScale,route,&one,View::Whole);whole+=esp_timer_get_time()-t;
            dotsWhole=static_cast<unsigned>(map.dotCount());paintWhole+=paint();
            t=esp_timer_get_time();track.place({560,480},theme,&route,nullptr,nullptr,0,"");plain+=esp_timer_get_time()-t;
        }
        std::printf("S31MGR,place_bench,points=%u,whole_us=%u,following_us=%u,plain_us=%u,dots_whole=%u,dots_following=%u,paint_whole_us=%u,paint_following_us=%u\n",
                    static_cast<unsigned>(route.pointCount),static_cast<unsigned>(whole/runs),static_cast<unsigned>(following/runs),static_cast<unsigned>(plain/runs),
                    dotsWhole,dotsFollowing,static_cast<unsigned>(paintWhole/runs),static_cast<unsigned>(paintFollowing/runs));
    }
}
#endif

#ifdef S31_PAGES
// Makers' names: the handhelds' vendors.bin from this board's card, read whole into external memory at a start
// (src/manager_names.h). With no file every name is blank, as on a handheld with none. Read again for each
// card mounted after that (the pages stand still while it is read: a third of a second for the file measured
// at a start); the names held are those of the last card that had the file.
namespace makers {
static lookout::manager::Names names;
static constexpr std::size_t most=16u*1024*1024,leaveFree=1024*1024;
static uint32_t loadedFor=0;static uint8_t* holding=nullptr;     // Which card (the count of mounts) was last read, and the room its names are in.
static void load() {
    const int64_t began=esp_timer_get_time();
    std::size_t bytes=0;bool held=false;
    loadedFor=cardmount::gate.generation();
    if(cardmount::gate.enter()) {
        const int file=open("/card/vendors.bin",O_RDONLY);
        struct stat facts{};
        if(file>=0 && fstat(file,&facts)==0 && facts.st_size>=8 && static_cast<std::size_t>(facts.st_size)<=most &&
           heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>=static_cast<std::size_t>(facts.st_size)+leaveFree) {
            bytes=static_cast<std::size_t>(facts.st_size);
            if(auto* room=static_cast<uint8_t*>(heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT))) {
                std::size_t got=0;
                while(got<bytes){const ssize_t n=read(file,room+got,std::min<std::size_t>(bytes-got,64*1024));if(n<=0)break;got+=static_cast<std::size_t>(n);}
                if(got==bytes){names.hold(room,bytes);held=true;if(holding)heap_caps_free(holding);holding=room;}
                else heap_caps_free(room);
            }
        }
        if(file>=0)close(file);
        cardmount::gate.leave();
    }
    std::printf("S31NAMES,held=%d,bytes=%u,took_ms=%u,psram_free=%u\n",held,static_cast<unsigned>(bytes),static_cast<unsigned>((esp_timer_get_time()-began)/1000),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
// Once a turn of the loop: the name the open page wants, if it wants a new one.
static void step(uint32_t now) {
    if(cardmount::gate.generation()!=loadedFor)load();     // Another card, or the same one put back.
    lookout::vendor::Result empty,found;
    if(names.step(pages::app->vendorKey(),empty,found)){pages::app->vendorResult(empty);pages::app->vendorResult(found);}
    static uint32_t lastLine=0,saidLookups=0;
    if(now-lastLine>=5000 && names.lookups()!=saidLookups) {
        lastLine=now;saidLookups=names.lookups();
        std::printf("S31NAMES,lookups=%lu,named=%lu\n",(unsigned long)names.lookups(),(unsigned long)names.named());
    }
}
}
#endif

#if defined(S31_BLE) && defined(S31_PAGES)
// This board listening for Bluetooth itself, beside the node link on the meeting channel (the kit's
// platform/esp32-s31/ble_listen.h). What it hears goes into the same pass as what the nodes hand over, so a
// device both heard is one row. PASSIVE SCAN says whether it asks for scan responses. Counts only on serial.
#include "esp32-s31/ble_listen.h"
// The phone link: this board shows up in the phone application as the handheld does and streams it what
// the nodes hand over and what its own radio hears. The radio half is the kit's (platform/esp32-s31/
// ble_bridge.h), on the one Bluetooth host the listening below starts; what waits to go is the handheld's
// own two lines (src/manager_phone.h). NODES + PHONE's switch and its choice of application are obeyed,
// kept with the other settings. All of it in this board's one loop. Counts only on serial.
#include "esp32-s31/ble_bridge.h"
#include "manager_phone.h"
namespace phone {
using skateboard::platform::esp32s31::BleBridge;
static lookout::manager::Phone* lines=nullptr;
static uint32_t passUs=0;                                    // The longest the loop spent taking in one pass, since the last line.
static lookout::manager::PhoneLink linkNow;                  // As the loop last read it: the coverage file's too (manager_logs_run.h).
static void took(int64_t began) {const uint32_t us=static_cast<uint32_t>(esp_timer_get_time()-began);if(us>passUs)passUs=us;}
// Each pass's networks, then its Bluetooth devices, before the lists take them. A pass has one call for
// its networks, which was the air's: that goes on first, as before.
static void networks(const lookout::NetworkTracker::Sighting* heard,std::size_t kept,uint32_t now) {
    pages::airNetworks(heard,kept,now);
    const int64_t began=esp_timer_get_time();lines->networks(heard,kept,now);took(began);
}
static void devices(const lookout::DeviceTracker::Sighting* heard,std::size_t kept,uint32_t now) {
    const int64_t began=esp_timer_get_time();lines->devices(heard,kept,now);took(began);
}
static int nextNetwork(uint32_t& cursor,skateboard::core::ghostlink::Ap& ap,uint32_t now) {return lines->nextNetwork(cursor,ap,now);}
static int nextDevice(skateboard::core::ghostlink::Bt& bt,uint32_t now) {return lines->nextDevice(bt,now);}
// Before the Bluetooth host starts. Without the memory there is no phone link, and the listening goes on.
static void start() {
    lines=pages::make<lookout::manager::Phone>();
    std::printf("S31BRIDGE,start,room=%d,bytes=%u\n",lines!=nullptr,static_cast<unsigned>(sizeof(lookout::manager::Phone)));
    if(!lines)return;
    BleBridge::configure("Lookout","Lookout_S31_43C",nextNetwork);
    BleBridge::bluetooth(nextDevice,4);                      // A line in four while networks are flowing, as the handheld.
    BleBridge::pace(15,2);                                   // The handheld's pace, measured there with one phone; not measured here.
    BleBridge::reserve(1536);                                // And its reserve of the radios' memory, under which a line waits.
    skateboard::platform::esp32s31::BleListen::beforeHost(BleBridge::hostHook);
    pages::feed->beforePass(networks);pages::feed->beforeDevices(devices);
    // ABOUT: with a phone link there is an address on Bluetooth to say, and the name it is advertised under.
    {uint8_t wifi[6]{},ble[6]{};if(esp_read_mac(wifi,ESP_MAC_WIFI_STA)==ESP_OK && esp_read_mac(ble,ESP_MAC_BT)==ESP_OK)pages::app->deviceAddress(wifi,ble);}
}
// Every turn of the loop: advertise to a phone or not, as the settings page says, and keep the link served.
static void step(uint32_t now) {
    if(!lines)return;
    const auto& settings=pages::app->settings();
    BleBridge::setApp(settings.bridgeApp()==lookout::SettingsApp::BridgeApp::Biscuit?BleBridge::App::Biscuit:BleBridge::App::WarDriveGo);
#ifdef S31_BURST
    BleBridge::enable(settings.bridge() && !burstrun::holdsBridge());   // SPECTRUM keeps the phone link off while it is open, as on the handheld.
#else
    BleBridge::enable(settings.bridge());
#endif
    const auto b=BleBridge::stats();
    lookout::manager::PhoneLink l;
    l.available=BleBridge::available();l.enabled=b.enabled;l.connected=b.connected;l.streaming=b.streaming;l.bluetoothOnly=b.bluetoothOnly;l.bluetoothAgain=b.bluetoothAgain;l.classicAsked=b.classicAsked;
    l.queued=b.queued;l.interval=b.interval;l.sent=b.sent;l.sentBt=b.sentBt;l.rxDrops=b.rxDrops;l.txRetries=b.txRetries;l.txHeld=b.txHeld;
    l.connections=b.connections;l.runs=b.runs;l.disconnects=b.disconnects;l.lastDisconnectReason=b.lastDisconnectReason;l.signal=b.signal;
    lines->link(l);linkNow=l;
    pages::bridgeState=lookout::manager::phoneState(l);
    {portENTER_CRITICAL(&dealGuard);const bool classic=deal && deal->classicNow(now);portEXIT_CRITICAL(&dealGuard);BleBridge::classic(classic);}
    BleBridge::tick(now);
    {static char last[sizeof b.command]{};static uint32_t runs=0;
     if(std::strcmp(last,b.command) || runs!=b.runs){std::memcpy(last,b.command,sizeof last);runs=b.runs;std::printf("S31BISCUIT,asked=%s,refused=%d,scans=%lu\n",b.command,b.refused,static_cast<unsigned long>(b.runs));}}
    static uint32_t told=0;
    if(!l.enabled || now-told<10000)return;
    told=now;
    char text[768];
    if(lines->line(text,sizeof text,l,passUs))std::printf("%s",text);
    std::printf("S31BRIDGECLASSIC,asked=%d,sent=%lu\n",l.classicAsked,static_cast<unsigned long>(b.sentClassic));
    passUs=0;
}
}
#include "manager_blefind_run.h"                       // FIND on a Bluetooth device.
namespace ownble {
using skateboard::platform::esp32s31::BleListen;
#ifndef S31_BLE_WINDOW
#define S31_BLE_WINDOW 64                                  // Of each 160 ms, in units of 0.625 ms: a quarter. Measured beside six nodes
                                                           // all of it lost the nodes 2 % of their reports, a quarter none.
#endif
static uint32_t taken=0;
static void start() {
    phone::start();                                          // Its service is handed to the host before the host runs.
    S31_MEMSTEP("bridge");
    const std::size_t before=heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const bool made=BleListen::begin(!pages::app->settings().listenOnly(),256,lookout::BleFind::interval,S31_BLE_WINDOW);
    std::printf("S31BLE,start,host=%d,window=%d,internal_taken=%d,heap=%u\n",made,S31_BLE_WINDOW,static_cast<int>(before)-static_cast<int>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
}
static void step(uint32_t now) {
    blefind::step(now,*pages::app);
#if defined(S31_UPDATES) && !defined(S31_BLE_BENCH)
    BleListen::window(nodeupdate::quiet.load(std::memory_order_relaxed) || linkAside.load(std::memory_order_relaxed)?0:blefind::window(S31_BLE_WINDOW));   // Nothing else on the radio while nodes fetch an image.
#endif
#ifdef S31_BURST
    {   // Not listening either while SPECTRUM's sweep has a turn of the radio (manager_burst_run.h).
        [[maybe_unused]] static bool was=false;const bool none=burstrun::bleHeld();
        if(none)BleListen::window(0);
#if !defined(S31_UPDATES) || defined(S31_BLE_BENCH)
        else if(was)BleListen::window(S31_BLE_WINDOW);     // Nothing above puts it back in such a build.
#endif
        was=none;
    }
#endif
    BleListen::active(!pages::app->settings().listenOnly());
#ifdef S31_BLE_BENCH
    // Bench only: each share of the time in turn, a minute each, said as it changes, so that one run on one
    // start says what each costs the node link.
    {static constexpr uint16_t shares[]={0,256,128,64,32};static uint32_t at=0,since=0;static bool begun=false;
     if(!begun || now-since>=60000){if(begun)at=(at+1)%5;begun=true;since=now;BleListen::window(shares[at]);
        std::printf("S31BLE,bench,window=%u,reports=%lu\n",shares[at],(unsigned long)BleListen::counts().reports);}}
#endif
    BleListen::step();
    pages::feed->listening(BleListen::counts().listening);   // STATUS's Bluetooth scan: this radio listening is a scan, heard anything or not.
    skateboard::core::BleHeard one;
    for(int i=0;i<64 && BleListen::next(one);++i) {
        pages::feed->heard(one);radar::heard(one,now);blefind::heard(one,now,*pages::app);++taken;
#ifdef S31_RECORD
        rec::offerOwn(one);
#endif
    }
    static uint32_t told=0,last=0;
    if(now-told<10000)return;
    const auto c=BleListen::counts();
    std::printf("S31BLE,ready=%d,listening=%d,active=%d,refused=%lu,reports=%lu,in_ten_s=%lu,over=%lu,taken=%lu,heap=%u,heap_low=%u\n",c.ready,c.listening,c.active,(unsigned long)c.refused,
                (unsigned long)c.reports,(unsigned long)(c.reports-last),(unsigned long)c.over,(unsigned long)taken,
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    told=now;last=c.reports;
}
}
#endif
#ifdef S31_LOGS
#include "manager_logs_run.h"                          // The four diagnostic files: the loop's half.
#endif

#ifdef S31_PAGES
// Whether the board's own scan may have the radio: not while a handheld is being asked something, nor while
// SPECTRUM is on the screen, nor while FIND follows a Wi-Fi target, on whatever channel.
static bool soloMay() {
#ifdef S31_BURST
    if(burstrun::watched())return false;
#endif
    return !pages::driveAsking && !ownradio::sweepWanted && !ownradio::finding.load(std::memory_order_relaxed);
}
#endif
extern "C" void app_main() {
    restart::atStart();                                    // A plain restart leaves the glass dark: make it a whole one.
    std::printf("\nLOOKOUT-S31-MANAGER page=3 strip_rows=%d\n",stripRows);
#ifdef S31_OTA_RUN
    if(chargerun::take()){if(board.begin())chargerun::run();restart::whole();}   // CHARGE MODE: its page alone, and none of what follows.
#endif
#ifdef S31_MEMSTEPS
    memsteps::begin();                                     // Each heap once, then the first count.
#if defined(S31_BURST) && defined(S31_PAGES)
    // Whether the three fixed things asked of external memory before app_main were had from it (1) or fell back to internal (0).
    std::printf("S31MEMFIXED,page_external=%d,strip_external=%d,way_external=%d\n",esp_ptr_external_ram(&page),esp_ptr_external_ram(strip),esp_ptr_external_ram(&pages::way));
#endif
#endif
#ifdef S31_MANAGE
    if(void* room=heap_caps_aligned_alloc(16,sizeof(lookout::manager::Deal),MALLOC_CAP_SPIRAM))deal=new(room) lookout::manager::Deal();
    else deal=new lookout::manager::Deal();                // No external memory to be had: where it was before.
    busy::begin();
    S31_MEMSTEP("deal");
#endif
#ifdef S31_BURST
    said=roomy::queue(48,sizeof(Said));                    // In external memory. The radio's task sends to it, no interrupt.
#else
    said=xQueueCreate(48,sizeof(Said));                    // Seven nodes and a handheld say more in one painted frame than eight.
#endif
#ifdef S31_WATCH
    watchLock=xSemaphoreCreateMutex();
#endif
    S31_MEMSTEP("queues");
    const bool began=board.begin();
    S31_MEMSTEP("board");                                  // The panel and its frame, the light, the bus, the clock, the gauge and the touch chip.
    boardclock::start();
    S31_MEMSTEP("clock");
    bool wifi=false;const bool linked=said && listen(wifi);
    S31_MEMSTEP("link");
    uint8_t primary=0;wifi_second_chan_t second=WIFI_SECOND_CHAN_NONE;esp_wifi_get_channel(&primary,&second);
    std::printf("S31MGR,start,board=%d,touch=%d,wifi=%d,link=%d,overhearing=%d,channel=%u,heap=%u,psram_free=%u\n",began,board.touched(),wifi,linked,overhearing,primary,
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    if(!began)return;
    // The map, if there is one. The squares' room is asked for once and kept.
    const bool carded=card::start();
    S31_MEMSTEP("card");
    card::look();
    S31_MEMSTEP("card_look");
#ifdef S31_RECORD
    // Whether or not a card is in at the start: the card's task looks for one from here on (manager_mount_run.h).
#ifdef S31_BURST
    rec::matchQueue=roomy::queue(64,sizeof(rec::Match));   // In external memory. The loop's task sends to both.
    rec::airQueue=roomy::queue(8,sizeof(rec::AirLine));
#else
    rec::matchQueue=xQueueCreate(64,sizeof(rec::Match));
    rec::airQueue=xQueueCreate(8,sizeof(rec::AirLine));
#endif
#ifdef S31_PAGES
    rec::listGuard=xSemaphoreCreateMutex();
#endif
    rec::ownStart();
    rec::clientStart();
    rec::poiStart();
    S31_MEMSTEP("record_queues");
#ifdef S31_BURST
    // The queue the radio's task sends to and the task's stack in external memory. The queue is counted by
    // itself: before, it was in the cable's line, whose own room ESP-IDF's driver already asks of external memory.
    if((rec::queue=roomy::queue(48,sizeof(rec::Item)))){S31_MEMSTEP("record_queue");cardput::start();S31_MEMSTEP("cable");roomy::task(rec::run,"record",10240,nullptr,3,nullptr);}
#else
    if((rec::queue=xQueueCreate(48,sizeof(rec::Item)))){cardput::start();S31_MEMSTEP("cable");xTaskCreate(rec::run,"record",10240,nullptr,3,nullptr);}   // 2 KB more than before the folders: their paths are the task's own. 2 KB more again for a file taken through the cable.
#endif
#endif
    // On a page's edge: the card's driver reads straight into memory that lies on a cache line, and through a
    // buffer of its own, many times slower, into memory that does not. A square is a whole number of pages.
    S31_MEMSTEP("record");
    auto* room=static_cast<uint16_t*>(heap_caps_aligned_alloc(4096,squaresKept*lookout::manager::squares::bytes,MALLOC_CAP_SPIRAM));
#ifdef S31_CARD_BENCH
    if(room){card::benchReal(room);card::bench(room);card::benchOneFile(room);}
#endif
#ifdef S31_PLACE_BENCH
    if(room)placeBench(room);
#endif
    // The squares kept exist whether or not a card with a map was in at the start: one put in later is shown
    // without a restart. What keeps count of them is in external memory beside them.
    if(room)if(void* cache=heap_caps_calloc(1,sizeof(lookout::manager::SquareCache<card::Reader>),MALLOC_CAP_SPIRAM))
        kept=new(cache) lookout::manager::SquareCache<card::Reader>(reader,room,squaresKept,0,"");
    camerasRoom();
#ifdef S31_PAGES
    aheadrun::begin();
#endif
    mapsRead();
    S31_MEMSTEP("map");
    if(kept && card::zooms) {                                      // These two only with a map at the start, as before.
#ifndef S31_PAGES
        page.maps(kept);
#endif
#ifdef S31_FOLLOW
        page.follow(true);                                         // Bench: the following view with no tap on FOLLOW.
#endif
    }
    unsigned zoomCount=0;for(uint32_t z=card::zooms;z;z>>=1)zoomCount+=z&1;
    std::printf("S31MGR,map,card=%d,room=%d,kept=%d,kept_bytes=%u,packs_bytes=%u,zooms=%u,credit=%d,psram_free=%u\n",carded,room!=nullptr,kept!=nullptr,
                static_cast<unsigned>(sizeof(lookout::manager::SquareCache<card::Reader>)),static_cast<unsigned>(card::packs?sizeof(lookout::manager::Packs):0),zoomCount,card::credit[0]!=0,
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
#ifdef S31_PAGES
    const bool paged=pages::start(kept,card::packs,keptCameras,card::cameras);
    S31_MEMSTEP("pages");
#ifdef S31_LOGS
    if(paged)logs::start();
    S31_MEMSTEP("logs");
#endif
    std::printf("S31PAGES,start,made=%d,app_bytes=%u,psram_free=%u\n",paged,static_cast<unsigned>(sizeof(lookout::LookoutApp)),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    if(!paged)return;
    if(void* room=heap_caps_calloc(1,sizeof(lookout::NodeComings),MALLOC_CAP_SPIRAM))pages::app->followNodes(comings=new(room) lookout::NodeComings);   // NODES then says which node has gone and which has come.
#ifdef S31_PAIRED
    paired::begin(*pages::app);
#endif
    pages::airListening=skateboard::platform::esp32s31::NodeRadio::management(pages::airFrame);   // Once the pages are there to tell it.
    if(pages::airListening)ownclients::start(pages::airData);
    S31_MEMSTEP("air");
#ifdef S31_BURST
    burstrun::start(linked,*pages::app);
    S31_MEMSTEP_TASK("burst",sizeof burstrun::stack);       // In fixed memory: no heap is asked for it.
#endif
#ifdef S31_SPECTRUM
#ifdef S31_BURST
    if(!burstrun::offered.load())                          // SPECTRUM is the handheld's page, swept from bursts, and the energy readings are not started.
#endif
    {const bool made=energyrun::start(*pages::app,input,Board::initialScreen);     // Only with its memory is SPECTRUM in the menu.
     std::printf("S31SPECTRUM,start,made=%d,room_bytes=%u,readings_a_place=%d\n",made,static_cast<unsigned>(sizeof(lookout::manager::EnergyRoom)),energyrun::readingsAPlace);}
    S31_MEMSTEP("spectrum");                               // Its room and its task. The 802.15.4 driver is switched on only when the page is opened.
#endif
    makers::load();
    S31_MEMSTEP("names");
#ifdef S31_CAPTURE
    if(capture::start(carded))pages::app->captureSource(capture::status,capture::turn,nullptr);   // Only with its memory can the page offer CAPTURE.
    S31_MEMSTEP("capture");
#endif
#ifdef S31_SOUND
    {const bool sounding=sound::begin(board.bus());std::printf("S31SOUND,start,there=%d,opened=%d\n",sounding,sound::opened);}
    S31_MEMSTEP("sound");
#endif
#endif
#if defined(S31_BLE) && defined(S31_PAGES)
#ifdef S31_MEMSTEPS
    if(memsteps::bleMay())                                 // Bench: not started under the floor, so that the count is whole.
#endif
    {ownble::start();S31_MEMSTEP("ble");}
#endif
#ifdef S31_OTA_RUN
    otarun::start(millis());                               // Which place this image runs from, and whether it is on trial.
#endif
    display.attach(board.panel(),board.screen());
    S31_MEMSTEP("display");
    runtime().start();
    S31_MEMSTEP("loop");
#ifdef S31_MEMSTEPS
    memsteps::starting.store(false);
#ifdef S31_BURST
    roomy::line();                                         // What was asked of external memory for Bluetooth's room, and what was had.
#endif
#endif

    unsigned long frames=0,downs=0,ups=0;
    uint64_t frameUs=0,longestUs=0;
    int64_t frameBegan=0,told=esp_timer_get_time();
    bool painting=false;
    for(;;) {
#ifdef S31_MEMSTEPS
        {static const uint32_t loopBegan=millis();static bool settled=false;     // Once, ten seconds into the loop: what the radios took once running.
         if(!settled && millis()-loopBegan>=10000){settled=true;S31_MEMSTEP("settled");}}
#endif
        Said s;
        while(said && xQueueReceive(said,&s,0)==pdTRUE) {
            if(s.about){page.about(s.from,s.self);continue;}
            if(s.hello)page.hello(s.from,s.to,s.toAll,s.status,s.signal,millis());else page.take(s.from,s.now,millis(),s.signal);
#ifdef S31_PAGES
            if(!s.hello)pages::way.changed();
            if(!s.hello && !std::memcmp(s.from,page.heard().from(),3))solo::word(s.at,s.now.sequence);
#endif
        }
#ifdef S31_PAGES
        {                                                      // An arrow or a dot where the handheld followed is, by the speed and the course it says (src/way_heading.h); a finished drive's flag until its end is left.
            // About half of what a handheld says is heard here: it is thirty seconds before silence is a dot, as before another is taken.
            static lookout::WayHeading heading(lookout::manager::Heard::otherAfterMs);static uint32_t taken=0;static uint8_t whose[3]{};
            const auto& h=page.heard();const auto& p=h.last();
            const bool another=h.any() && std::memcmp(whose,h.from(),3);
            if(another){std::memcpy(whose,h.from(),3);heading.forget();}
            if(h.any() && (another || h.heard()!=taken)) {
                taken=h.heard();
                if(p.marks&nodelink::HasFix)heading.said(millis(),p.marks&nodelink::HasSpeed,p.speedCms/100.0,p.marks&nodelink::HasCourse,p.courseCdeg/100.0);
            }
            heading.step(millis());
            using End=lookout::manager::MapTrail::End;
            const int way=heading.way();pages::way.end(h.finished()?End::Flag:way<0?End::Dot:End::Arrow,way<0?0:static_cast<unsigned>(way));
        }
        {
            const auto& h=page.heard();
            unsigned live=static_cast<unsigned>(page.fleet().freshCount(millis())),sweeping=live;uint32_t wifiRows=0,bleRows=0;
#ifdef S31_MANAGE
            live=static_cast<unsigned>(liveNow.load(std::memory_order_relaxed));sweeping=static_cast<unsigned>(sweepNow.load(std::memory_order_relaxed));
            {   // What the nodes are dealt from their next Hello: the page's PASSIVE and SCAN PLAN.
                const auto& set=pages::app->settings();
                dealAsks.store(!set.listenOnly(),std::memory_order_relaxed);
                portENTER_CRITICAL(&dealGuard);if(deal)deal->inquires(set.values().skimmers);portEXIT_CRITICAL(&dealGuard);   // SKIMMER SEARCH: whatever PASSIVE says.
                // The plan in force (BALANCE on a recorded drive at speed, src/manager_pace.h), or the setting until the pages have said one.
                const uint8_t inForce=paceInForce.load(std::memory_order_relaxed);
                dealPlan.store(lookout::nodeplan::packed({inForce!=255?inForce:set.wifiDwell(),set.scanCustom(),set.scanLongStay()}),std::memory_order_relaxed);
                standingStep(set.standing(),millis());         // NODES, and TAKE ALL with it.
            }
#endif
#ifdef S31_RECORD
            portENTER_CRITICAL(&rec::guard);wifiRows=rec::shown.wifiRows;bleRows=rec::shown.bleRows;portEXIT_CRITICAL(&rec::guard);
#endif
            {   // A card mounted since the last turn, the same one or another: no square kept, nor any found missing while it was out, is to be trusted.
                static uint32_t cardSeen=cardmount::gate.generation();
                const uint32_t card=cardmount::gate.generation();
                if(card!=cardSeen){cardSeen=card;if(kept)kept->forget();if(keptCameras)keptCameras->forget();aheadrun::forget();pages::way.changed();}
                // And its map is read again, here and inside the gate: this loop is the one that asks the packs for squares and draws what they say.
                if(card::packsRead.due(card,millis()) && card::look()){mapsRead();pages::mapsSaid(kept,card::packs,keptCameras,card::cameras);}
                pages::app->driveMapThere(pages::mapThere(kept));   // After the read: the same again changes nothing.
            }
            aheadrun::step(*pages::app,page.heard(),millis());
#ifdef S31_PAIRED
            paired::step(*pages::app,millis());
#endif
            pages::step(millis(),cardmount::in(),live,h.any() && (h.last().marks&nodelink::Recording),wifiRows,bleRows);
#ifdef S31_CAPTURE
            capture::step(pages::app->settings().captureWithRec(),rec::isOpen.load(std::memory_order_relaxed),boardclock::sets);   // REC CAPTURE, and the clock's settings.
#endif
#ifdef S31_UPDATES
            nodeupdate::step(millis(),cardmount::in());
#ifdef S31_LOGS
            logs::step(millis());
#endif
#ifdef S31_SENDING
            sending::step(millis(),cardmount::in());
#endif
            cardput::updating.store(nodeupdate::quiet.load(std::memory_order_relaxed) || nodeupdate::hostUp.load(std::memory_order_relaxed) || linkAside.load(std::memory_order_relaxed) ||
                                    nodeupdate::checkAsked.load()!=nodeupdate::checkDone.load(),std::memory_order_relaxed);   // No file of the card's is replaced while nodes are given one.
            solo::step(millis(),sweeping+(pages::helped.on(millis())?1u:0u),soloMay());
            seekStep(*pages::app);
            ownradio::step(millis(),*pages::app,nodeupdate::quiet.load(std::memory_order_relaxed) || nodeupdate::hostUp.load(std::memory_order_relaxed) || linkAside.load(std::memory_order_relaxed));   // Nor does the radio leave.
#ifdef S31_LENDING
            lendrun::step(millis(),*pages::app,nodeupdate::quiet.load(std::memory_order_relaxed) || nodeupdate::hostUp.load(std::memory_order_relaxed) || linkAside.load(std::memory_order_relaxed) ||
                          nodeupdate::checkAsked.load()!=nodeupdate::checkDone.load());   // Nor is a node asked for.
#endif
#else
            solo::step(millis(),sweeping+(pages::helped.on(millis())?1u:0u),soloMay());
            seekStep(*pages::app);
            ownradio::step(millis(),*pages::app,false);
#ifdef S31_LENDING
            lendrun::step(millis(),*pages::app,linkAside.load(std::memory_order_relaxed));
#endif
#endif
#ifdef S31_LENDING
            lendrun::line(millis());
#endif
#ifdef S31_SPECTRUM
            {static uint32_t spectrumAsked=0;const uint32_t at=millis();       // The link's counts ten times a second: they are behind a lock.
             static uint32_t frames=0,reports=0,missed=0;
             if(at-spectrumAsked>=100){spectrumAsked=at;spectrumLink(frames,reports,missed);}
             energyrun::step(at,*pages::app,frames,reports,missed);}
#endif
#ifdef S31_BURST
            burstrun::step(millis(),*pages::app,runtime().renderer().busy());              // The bursts' page and its sweep, which asks its turn and gives it back.
#endif
        }
#endif
        skateboard::PointerEvent event{};
        static bool revealed=false;
#ifdef S31_PAGES
        static skateboard::BacklightPolicy lamp;static int lampShown=-1;static uint32_t lampSets=0;
#endif
        if(board.touchEvent(millis(),input.generation(),event)) {
            using P=skateboard::PointerPhase;
            if(event.phase==P::Down)++downs;else if(event.phase==P::Up)++ups;
#ifdef S31_PAGES
            if(!lamp.pointer(event.phase,millis()))                  // A touch on a dimmed screen only wakes it.
#endif
            runtime().pointer(event);
        }
#if defined(S31_BLE) && defined(S31_PAGES)
        ownble::step(millis());
        phone::step(millis());
#endif
#ifdef S31_PAGES
        // The pages choose which way up (SETTINGS, DISPLAY, ROTATION); the glass and its touch follow. One refusal is enough.
        if(static bool refused=false;!refused && pages::app->portrait()!=board.isUpright()) {
            const bool up=pages::app->portrait();
            if(display.upright(up)){board.upright(up);runtime().resize(board.screen());}else refused=true;
            std::printf("S31TURNED,upright=%d,refused=%d\n",board.isUpright(),refused);
        }
#endif
        const int64_t before=esp_timer_get_time();
        if(runtime().step(millis(),display).reveal){board.show();revealed=true;}     // The backlight stays off until the first frame is on the glass.
#if defined(S31_PAGES) && defined(S31_SOUND)
        {static unsigned appliedSeen=0;const unsigned applied=runtime().appliedCount();sound::step(millis(),applied!=appliedSeen);appliedSeen=applied;}
#endif
#ifdef S31_OTA_RUN
        {   // The board's own update: what it must not cut across, and what an image on trial is kept for.
            lookout::manager::ota::Busy doing;
            doing.recording=nodeupdate::recordingNow(millis());
            doing.nodesUpdating=nodeupdate::quiet.load(std::memory_order_relaxed) || nodeupdate::hostUp.load(std::memory_order_relaxed) || nodeupdate::checkAsked.load()!=nodeupdate::checkDone.load();
            doing.sending=linkAside.load(std::memory_order_relaxed);
#ifdef S31_SENDING
            doing.sending=doing.sending || sending::sendingNow.load();
#endif
            otarun::step(millis(),revealed,cardmount::in(),linked,doing);
            chargerun::watch(millis(),doing.recording || doing.nodesUpdating || doing.sending || otarun::working.load() || otarun::onTrial.load());
        }
#endif
#ifdef S31_PAGES
        makers::step(millis());
        ownlist::step(*pages::app,millis());
#ifdef S31_RECORD
        cardholds::step(*pages::app);                              // ABOUT and NODE UPDATE are told what the card's task found.
#endif
        // SCREEN's BRIGHTNESS and DIM, as the handheld keeps them (the kit's BacklightPolicy).
        if(alertrun::newNotice(pages::app->noticesTold()))lamp.wake(millis());   // A new notice lights a dimmed screen, as on the handheld.
        if(aheadrun::light())lamp.wake(millis());                  // And a mapped camera just ahead.
        lamp.after(pages::app->dimAfterMs());
        if(radar::watched())lamp.wake(millis());                   // RADAR is there to be watched.
#ifdef S31_BURST
        if(burstrun::watched())lamp.wake(millis());                // And SPECTRUM while it sweeps.
#endif
        if(const uint8_t level=lamp.level(millis(),pages::app->brightness());revealed && level!=lampShown){lampShown=level;board.brightness(level);++lampSets;}
#endif
        const int64_t after=esp_timer_get_time();
        const bool busy=runtime().renderer().busy();
        if(busy && !painting){painting=true;frameBegan=before;}
        if(painting && !busy) {
            painting=false;++frames;
            const uint64_t took=static_cast<uint64_t>(after-frameBegan);
            frameUs+=took;if(took>longestUs)longestUs=took;
        }
        boardclock::step();gauge::step(millis());
        if(after-told>=5000000) {
            boardclock::line();gauge::line();
#ifdef S31_PAGES
            std::printf("S31LAMP,level=%d,sets=%lu,dim_after_ms=%lu\n",lampShown,(unsigned long)lampSets,(unsigned long)pages::app->dimAfterMs());
#endif
            const auto& h=page.heard();
            std::printf("S31MGR,frames_in=%lu,positions=%lu,bad=%lu,dropped=%lu,heard=%lu,missed=%lu,others=%lu,other_hands=%u,other_fresh=%u,spots=%u,places=%lu,points=%u,fix=%d,recording=%d,"
                        "overheard=%lu,hellos=%lu,nodes=%u,nodes_fresh=%u,nodes_over=%lu,mapped=%d,following=%d,zoom=%u,squares=%d,squares_wanted=%d,square_reads=%lu,squares_found=%lu,read_ms=%lu,painted=%lu,frame_ms=%u,longest_ms=%u,downs=%lu,ups=%lu,acted=%u,heap=%u,heap_low=%u\n",
                        static_cast<unsigned long>(framesIn.load()),static_cast<unsigned long>(positions.load()),static_cast<unsigned long>(bad.load()),
                        static_cast<unsigned long>(dropped.load()),static_cast<unsigned long>(h.heard()),static_cast<unsigned long>(h.missed()),
                        static_cast<unsigned long>(h.others()),static_cast<unsigned>(h.otherCount()),static_cast<unsigned>(h.othersFresh(millis())),
                        page.mapped()?static_cast<unsigned>(page.map().spotCount()):0u,static_cast<unsigned long>(h.places()),static_cast<unsigned>(h.route().pointCount),
                        h.any() && (h.last().marks&nodelink::HasFix),h.any() && (h.last().marks&nodelink::Recording),
                        static_cast<unsigned long>(overheardIn.load()),static_cast<unsigned long>(hellos.load()),static_cast<unsigned>(page.fleet().count()),
                        static_cast<unsigned>(page.fleet().freshCount(millis())),static_cast<unsigned long>(page.fleet().over()),
                        page.mapped(),page.following(),page.mapped()?static_cast<unsigned>(page.map().zoom()):0u,page.mapped()?page.map().squaresHeld():0,page.mapped()?page.map().squaresWanted():0,
                        static_cast<unsigned long>(card::asked),static_cast<unsigned long>(card::found),static_cast<unsigned long>(card::readUs/1000),
                        frames,frames?static_cast<unsigned>(frameUs/frames/1000):0,static_cast<unsigned>(longestUs/1000),downs,ups,runtime().appliedCount(),
                        static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
            {   // The builds the nodes heard lately say, lowest and highest: whether an update is owed, read from the cable.
                unsigned low=0,high=0,told=0;const uint32_t at=millis();
                for(std::size_t i=0;i<page.fleet().count();++i) {
                    const unsigned b=page.fleet().node(i).build;
                    if(!b || !page.fleet().fresh(i,at))continue;
                    if(!told || b<low)low=b;
                    if(b>high)high=b;
                    ++told;
                }
                std::printf("S31BUILDS,nodes=%u,low=%u,high=%u\n",told,low,high);
            }
#ifdef S31_WATCH
            {static unsigned lines=0;watchLines(++lines%6==0);}
#endif
#ifdef S31_MANAGE
            manageLine();
#endif
            card::line();camerasLine();cardmount::line();
#ifdef S31_PAGES
            aheadrun::line();
#endif
#ifdef S31_RECORD
            rec::line();metbefore::line();
#endif
#ifdef S31_PAGES
            pages::line();
#ifdef S31_LOGS
            logs::line();
#endif
            ownradio::line();solo::line();ownclients::line();std::printf("S31HELPED,on=%d,frames=%lu\n",pages::helped.on(millis()),(unsigned long)pages::helped.frames());
#ifdef S31_SPECTRUM
            {uint32_t frames,reports,missed;spectrumLink(frames,reports,missed);energyrun::line(millis(),frames,reports,missed);}
#endif
#ifdef S31_BURST
            {static unsigned lines=0;if(++lines%2==0)burstrun::line();}   // Every ten seconds.
#endif
#endif
#ifdef S31_WATCH_AIR
            {static unsigned lines=0;if(++lines%6==0)airLines();}
#endif
            told=after;
        }
        if(busy)taskYIELD();else vTaskDelay(1);                    // Between strips only step aside; at rest, a millisecond.
    }
}
