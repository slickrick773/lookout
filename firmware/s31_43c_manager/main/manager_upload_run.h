// A drive sent to the services from this board, as a handheld sends one (docs/UPLOADS.md). The keys file,
// what is due, the run and its marks are src/manager_upload.h, tested at the desk; which request and what an
// answer means are the handheld's own src/upload_plan.h; the pages are the handheld's (FILES > UPLOAD,
// WI-FI + KEYS). This joins the network, makes the checked connection, packs with the chip's compressor and
// passes words between the pages and the run. Included by manager.cpp after manager_update_run.h, whose
// radio, dealing, pages and card gate it uses.
//
// WHAT IT COSTS. This board has one radio, 2.4 GHz alone, and it is where the nodes meet on channel 1. A
// network is joined on the network's own channel, so from JOINING until the network is left the node link
// is put aside: no Hello is answered, no report acknowledged, nothing listed, recorded or told, its own
// Bluetooth listening stopped, FIND's radio kept where it is. A recording a handheld begins meanwhile is
// not heard of until the run is over. Nodes let go of what they hold after three visits unanswered and
// forget this board after fifteen (firmware/xiao_c5_node); they are dealt with again once it is back. The
// page asks first and says so (NODE LINK PAUSES.), and is held while the run is on.
// A network that is only on 5 GHz cannot be joined at all: the run ends NOT JOINED.
// SEND is refused while a recording is on, waits while nodes are being given an image, and a run ends after
// the body in hand when a recording begins.
//
// WHERE IT DIFFERS FROM THE HANDHELD. A handheld restarts to send and restarts back; this board stays up.
// The packed bytes are unpacked again and compared before they are sent: the compressor in this chip's ROM
// has not been measured.
//
// The card is read by a task of its own, through the card's gate for each turn. The radio is joined and left
// by the loop's task, at that task's asking. The cable gets one line a run, numbers only: never the
// network's name, its passphrase, a key, a file's name or an address. Nothing is said of the keys file.
#pragma once
#include "manager_upload.h"
#include <esp_crt_bundle.h>
#ifdef S31_BENCH
#include "bench_server.h"                            // Bench only: the board's own update fetched from a computer on the desk.
#endif
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_tls.h>
#include <esp_wifi.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
#include <lwip/sockets.h>
#include <mbedtls/platform.h>
#include <miniz.h>
#include <new>

namespace sending {
namespace snd=lookout::manager::sending;
namespace up=lookout::upload;
using View=snd::View;
static constexpr uint32_t stackBytes=24576,quietWaitMs=30000;
static constexpr size_t windowBytes=32768;

// ---- The radio: asked for by the worker, done by the loop's task ----
enum class RadioAsk : uint8_t {None,Join,Leave};
static std::atomic<uint8_t> radioAsk{0};
static std::atomic<bool> radioDone{false},radioOk{false},wanted{false},addressed{false},recordingSeen{false},linkBack{true};
static std::atomic<uint32_t> joinTries{0},lastReason{0},firstReason{0},awayMs{0},packRefused{0};
// Of the last packing, for the line on the cable: what it came to and how long it took, and where it stopped if it did
// (1 no memory to begin, 2 while feeding: the card took no more or it would not pay, 3 at the end; 0 it did not).
static std::atomic<uint32_t> packKb{0},packMs{0},packStop{0};
static struct {char name[33];char password[65];} network;    // From the worker to the loop for one joining, then wiped.

// In the event task: the network lost or not joined is tried again while it is wanted; an address is the joining done.
static void onEvent(void*,esp_event_base_t base,int32_t id,void* data) {
    if(base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        addressed.store(false);
        // Only while the network is wanted: the board's own leaving ends in this event too, and its reason (36, station leaving)
        // was put over the one that said why the joining failed (2026-12-27).
        if(data && wanted.load()) {
            const uint32_t why=static_cast<wifi_event_sta_disconnected_t*>(data)->reason;
            uint32_t none=0;firstReason.compare_exchange_strong(none,why);lastReason.store(why);
        }
        if(wanted.load()){joinTries.fetch_add(1);esp_wifi_connect();if(!wanted.load())esp_wifi_disconnect();}   // Left meanwhile: not joined again behind the leaving.
    } else if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        if(wanted.load())addressed.store(true);
    }
}
static wifi_ps_type_t psBefore=WIFI_PS_NONE;static bool listened=false;static uint32_t asideSince=0;
static void joinNow(uint32_t now) {
    static bool handlers=false;
    if(!handlers)handlers=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,onEvent,nullptr)==ESP_OK &&
                          esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,onEvent,nullptr)==ESP_OK;
    // Never while nodes fetch an image over this radio, nor while FIND has it on another channel.
    bool ok=handlers && ownradio::home() && !nodeupdate::quiet.load() && !nodeupdate::hostUp.load() && esp_wifi_set_storage(WIFI_STORAGE_RAM)==ESP_OK;
    if(ok) {
        esp_wifi_get_ps(&psBefore);esp_wifi_get_promiscuous(&listened);
        linkAside.store(true);linkBack.store(false);asideSince=now;
        esp_wifi_set_promiscuous(false);
        wifi_config_t c{};
        std::memcpy(c.sta.ssid,network.name,std::min(sizeof c.sta.ssid,std::strlen(network.name)));
        std::memcpy(c.sta.password,network.password,std::min(sizeof c.sta.password,std::strlen(network.password)));
        c.sta.scan_method=WIFI_ALL_CHANNEL_SCAN;c.sta.sort_method=WIFI_CONNECT_AP_BY_SIGNAL;
        c.sta.threshold.authmode=network.password[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;
        c.sta.pmf_cfg.capable=true;c.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
        ok=esp_wifi_set_config(WIFI_IF_STA,&c)==ESP_OK;
        snd::wipe(&c,sizeof c);
        if(ok) {
#ifdef S31_BLE
            esp_wifi_set_ps(WIFI_PS_MIN_MODEM);            // Beside Bluetooth a joined radio is to sleep between beacons.
#endif
            addressed.store(false);joinTries.store(1);firstReason.store(0);lastReason.store(0);wanted.store(true);
            ok=esp_wifi_connect()==ESP_OK;
        }
    }
    snd::wipe(&network,sizeof network);
    radioOk.store(ok);radioDone.store(true);
}
// The network left and the node link brought back, over as many turns of the loop as it takes (LinkReturn,
// src/manager_upload.h): nothing here waits, and nothing says the link is back until the meeting channel is
// taken. While it is not, the page stays on LEAVING WI-FI or BACK WITH NODES' joining, and the cable says so.
static snd::LinkReturn linkReturn;static std::atomic<uint32_t> returnTries{0},notBackSaid{0};
static void leaveStep(uint32_t now,bool begin) {
    using Do=snd::LinkReturn::Do;
    static uint32_t saidAt=0;
    if(begin) {
        wanted.store(false);addressed.store(false);
        if(!linkAside.load()){radioDone.store(true);return;}  // It was never put aside.
        linkReturn.begin(now);saidAt=now;
    }
    if(!linkReturn.going())return;
    switch(linkReturn.next(now)) {
    case Do::Disconnect: esp_wifi_disconnect();break;
    case Do::Forget: {wifi_config_t blank{};esp_wifi_set_config(WIFI_IF_STA,&blank);esp_wifi_set_ps(psBefore);break;}   // The passphrase is not kept in the radio.
    case Do::Channel: linkReturn.channel(Radio::channel(nodelink::reportChannel));break;
    default: break;
    }
    returnTries.store(linkReturn.tries());
    if(linkReturn.going()) {
        if(now-saidAt>=5000){saidAt=now;notBackSaid.fetch_add(1);std::printf("S31SEND,not_back=1,tries=%lu,away_ms=%lu\n",(unsigned long)linkReturn.tries(),(unsigned long)(now-asideSince));}
        return;
    }
    ownradio::where=nodelink::reportChannel;                   // The arbiter's own word of where the radio is: true again.
    if(listened)esp_wifi_set_promiscuous(true);
    awayMs.fetch_add(now-asideSince);linkBack.store(true);linkAside.store(false);
    radioDone.store(true);
}

// ---- The worker's side ----
// TLS's memory from external memory while a run is on: internal memory has not the room for a handshake
// beside the node link and Bluetooth. Given back to the build's own allocator after.
static void* roomy(size_t n,size_t size) {return heap_caps_calloc_prefer(n,size,2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
// The build's own, as its settings have it (CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC, mbedtls/port/esp_mem.c): internal memory.
static void* inside(size_t n,size_t size) {return heap_caps_calloc(n,size,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
static void letGo(void* at) {heap_caps_free(at);}
struct Air final : snd::Wire {
    SemaphoreHandle_t viewLock=xSemaphoreCreateMutex();
    esp_tls_t* tls=nullptr;
    tdefl_compressor* squeeze=nullptr;snd::PackedStore* store=nullptr;uint32_t packSince=0;
    void lock() override {xSemaphoreTake(viewLock,portMAX_DELAY);}
    void unlock() override {xSemaphoreGive(viewLock);}
    uint32_t ms() override {return millis();}
    void wait(uint32_t ms) override {vTaskDelay(pdMS_TO_TICKS(ms));}
    bool recording() override {return recordingSeen.load();}
    bool cardEnter() override {return cardmount::gate.enter();}
    void cardLeave() override {cardmount::gate.leave();}
    uint32_t cardGeneration() override {return cardmount::gate.generation();}
    void ask(RadioAsk what) {radioDone.store(false);radioAsk.store(static_cast<uint8_t>(what));while(!radioDone.load())vTaskDelay(pdMS_TO_TICKS(10));}
    bool join(const up::Keys& keys,const std::atomic<bool>& stop,uint32_t mostMs) override {
        std::snprintf(network.name,sizeof network.name,"%s",keys.wifiName);std::snprintf(network.password,sizeof network.password,"%s",keys.wifiPassword);
        ask(RadioAsk::Join);
        if(!radioOk.load())return false;
        for(const uint32_t since=millis();!addressed.load();vTaskDelay(pdMS_TO_TICKS(50)))if(stop.load() || millis()-since>=mostMs)return false;
        mbedtls_platform_set_calloc_free(roomy,letGo);
        return true;
    }
    void leave() override {
        close();
        mbedtls_platform_set_calloc_free(inside,letGo);
        ask(RadioAsk::Leave);
    }
    bool joined() override {return addressed.load();}
    bool open(const char* host,uint32_t mostMs) override {
        close();
        if(!mostMs)return false;
        tls=esp_tls_init();
        if(!tls)return false;
        esp_tls_cfg_t cfg{};cfg.crt_bundle_attach=esp_crt_bundle_attach;cfg.timeout_ms=static_cast<int>(std::min<uint32_t>(mostMs,20000));
#ifdef S31_BENCH_FILES_AT
        if(const int desk=benchserver::open(host,cfg,tls);desk>=0){if(!desk)return false;} else
#endif
        if(esp_tls_conn_new_sync(host,static_cast<int>(std::strlen(host)),443,&cfg,tls)!=1)return false;
        int socket=-1;
        if(esp_tls_get_conn_sockfd(tls,&socket)==ESP_OK && socket>=0) {
            const timeval most{2,0};                         // Short, so a wait is looked at again often: the spell's end is kept.
            setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&most,sizeof most);setsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&most,sizeof most);
        }
        return true;
    }
    bool write(const void* bytes,size_t count,uint32_t mostMs) override {
        if(!tls)return false;
        const auto* from=static_cast<const uint8_t*>(bytes);uint32_t moved=millis();const uint32_t since=moved;
        for(size_t done=0;done<count;) {
            if(millis()-since>=mostMs)return false;            // The spell is over.
            const ssize_t n=esp_tls_conn_write(tls,from+done,count-done);
            if(n>0){done+=static_cast<size_t>(n);moved=millis();}
            else if((n==ESP_TLS_ERR_SSL_WANT_READ || n==ESP_TLS_ERR_SSL_WANT_WRITE) && millis()-moved<quietWaitMs)vTaskDelay(1);
            else return false;
        }
        return true;
    }
    size_t answer(char* out,size_t room,const std::atomic<bool>& stop,uint32_t mostMs) override {
        size_t got=0;
        if(!tls)return 0;
        for(const uint32_t since=millis();got<room && !stop.load() && millis()-since<mostMs;) {
            const ssize_t n=esp_tls_conn_read(tls,out+got,room-got);
            if(n>0)got+=static_cast<size_t>(n);
            else if(n==ESP_TLS_ERR_SSL_WANT_READ || n==ESP_TLS_ERR_SSL_WANT_WRITE)vTaskDelay(1);
            else break;                                     // Closed, as it was asked to be, or broken.
        }
        return got;
    }
    void close() override {if(tls)esp_tls_conn_destroy(tls);tls=nullptr;}
    // Packing: the compressor in the chip's ROM, its state in external memory and what it makes on the card.
    static mz_bool keep(const void* bytes,int n,void* to) {return n>=0 && static_cast<Air*>(to)->store->keep(bytes,static_cast<size_t>(n));}
    bool packBegin(uint32_t,snd::PackedStore& to) override {
        packFree();store=&to;packSince=millis();packKb.store(0);packMs.store(0);packStop.store(0);
        squeeze=static_cast<tdefl_compressor*>(heap_caps_malloc(sizeof(tdefl_compressor)+64,MALLOC_CAP_SPIRAM));
        const bool ok=squeeze && tdefl_init(squeeze,keep,this,8|TDEFL_GREEDY_PARSING_FLAG)==TDEFL_STATUS_OKAY;
        if(!ok){packStop.store(1);packFree();}
        return ok;
    }
    bool packFeed(const uint8_t* bytes,size_t count) override {
        const bool ok=squeeze && tdefl_compress_buffer(squeeze,bytes,count,TDEFL_NO_FLUSH)==TDEFL_STATUS_OKAY;
        if(!ok)packStop.store(2);
        return ok;
    }
    // Read from the card and unpacked again, a window at a time: the same length and the same checksum as went in, or it is not sent packed.
    bool unpacksTo(uint32_t rawBytes,uint32_t crc) {
        auto* unpack=static_cast<tinfl_decompressor*>(heap_caps_malloc(sizeof(tinfl_decompressor),MALLOC_CAP_SPIRAM));
        auto* window=static_cast<uint8_t*>(heap_caps_malloc(windowBytes,MALLOC_CAP_SPIRAM));
        bool ok=unpack && window;uint32_t total=0,sum=0;
        if(ok) {
            tinfl_init(unpack);
            const uint32_t all=store->bytes();
            for(uint32_t in=0,at=0;;) {
                const uint8_t* from=nullptr;const int there=in<all?store->read(in,from):0;
                if(there<0){ok=false;break;}
                size_t taken=static_cast<size_t>(there),made=windowBytes-at;
                const bool more=in+taken<all;
                const tinfl_status status=tinfl_decompress(unpack,from,&taken,window,window+at,&made,more?TINFL_FLAG_HAS_MORE_INPUT:0);
                in+=static_cast<uint32_t>(taken);sum=lookout::zip::crc32(sum,window+at,made);total+=static_cast<uint32_t>(made);at=(at+made)&(windowBytes-1);
                if(status==TINFL_STATUS_DONE){ok=in==all;break;}
                if((status!=TINFL_STATUS_HAS_MORE_OUTPUT && !(status==TINFL_STATUS_NEEDS_MORE_INPUT && more)) || total>rawBytes){ok=false;break;}
            }
        }
        heap_caps_free(unpack);heap_caps_free(window);
        return ok && total==rawBytes && sum==crc;
    }
    bool packEnd(uint32_t rawBytes,uint32_t crc) override {
        if(!squeeze || tdefl_compress_buffer(squeeze,nullptr,0,TDEFL_FINISH)!=TDEFL_STATUS_DONE || !store->kept()){packStop.store(3);return false;}
        packKb.store(store->bytes()>>10);
        const bool ok=unpacksTo(rawBytes,crc);
        packMs.store(millis()-packSince);
        if(!ok)packRefused.fetch_add(1);
        return ok;
    }
    void packFree() override {heap_caps_free(squeeze);squeeze=nullptr;store=nullptr;}
};

enum class Job : uint8_t {None,Count,Send,KeysRead,KeysSave};
static std::atomic<uint8_t> job{0};static std::atomic<bool> busy{false};
static Air* air=nullptr;static snd::Run* run=nullptr;static snd::KeysWork* keysWork=nullptr;static up::KeyEdits* keysEdits=nullptr;
static snd::KeysAnswer keysAnswer;static TaskHandle_t workerTask=nullptr;
static std::atomic<uint32_t> stackLeft{0};

static void worker(void*) {
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        switch(static_cast<Job>(job.load())) {
        case Job::Count: run->run(false);break;
        case Job::Send: run->run(true);break;
        case Job::KeysRead: case Job::KeysSave: {
            const bool in=cardmount::gate.enter();
            keysAnswer=snd::keysPage(cardmount::root,in,static_cast<Job>(job.load())==Job::KeysSave?keysEdits:nullptr,*keysWork);
            if(in)cardmount::gate.leave();
            keysEdits->wipe();
            break;
        }
        default: break;
        }
        stackLeft.store(uxTaskGetStackHighWaterMark(nullptr));
        job.store(0);busy.store(false);
    }
}
// Made at a start, in external memory. Without it the page is told there is no memory, and the rest goes on.
static bool ready() {
    static bool tried=false,made=false;
    if(tried)return made;
    tried=true;
    const auto room=[](size_t bytes,size_t edge=16){return heap_caps_aligned_alloc(edge,bytes,MALLOC_CAP_SPIRAM);};
    void* airRoom=room(sizeof(Air));void* runRoom=room(sizeof(snd::Run));void* workRoom=room(sizeof(snd::KeysWork));void* editsRoom=room(sizeof(up::KeyEdits));
    auto* found=static_cast<snd::Found*>(room(snd::mostFound*sizeof(snd::Found)));
    auto* work=static_cast<uint8_t*>(room(snd::workBytes,4096));   // On a page's edge: the card's driver reads straight into it.
    if(!airRoom || !runRoom || !workRoom || !editsRoom || !found || !work)return false;
    air=new(airRoom) Air;keysWork=new(workRoom) snd::KeysWork;keysEdits=new(editsRoom) up::KeyEdits;
    if(!air->viewLock)return false;
    run=new(runRoom) snd::Run(cardmount::root,*air,found,work);
    made=xTaskCreateWithCaps(worker,"sending",stackBytes,nullptr,2,&workerTask,MALLOC_CAP_SPIRAM)==pdPASS;
    return made;
}
static void give(Job what) {busy.store(true);job.store(static_cast<uint8_t>(what));xTaskNotifyGive(workerTask);}

// ---- The loop's side ----
// One line for one run. Numbers only.
static void line(uint32_t tookMs) {
    const snd::Tally& t=run->tally();
    std::printf("S31SEND,ended=%u,drives=%u,asked=%u,left=%u,recordings=%u,tries=%lu,sent=%lu,refused=%lu,later=%lu,cut=%lu,spells=%lu,aside_longest_ms=%lu,not_marked=%lu,bytes=%lu,packed=%lu,pack_refused=%lu,pack_kb=%lu,pack_ms=%lu,pack_stop=%lu,stopped=%u,"
                "http_last=%d,joined=%d,join_tries=%lu,join_first=%lu,join_reason=%lu,link_away_ms=%lu,link_back=%d,return_tries=%lu,took_ms=%lu,stack_left=%lu,heap=%u,heap_low=%u\n",
                static_cast<unsigned>(t.ended),t.drives,t.asked,t.left,t.recordings,(unsigned long)t.tries,(unsigned long)t.sent,(unsigned long)t.refused,(unsigned long)t.later,
                (unsigned long)t.cut,(unsigned long)t.spells,(unsigned long)t.asideLongestMs,(unsigned long)t.notMarked,(unsigned long)t.bytes,(unsigned long)t.packed,(unsigned long)packRefused.load(),(unsigned long)packKb.load(),(unsigned long)packMs.load(),(unsigned long)packStop.load(),t.stopped,t.lastStatus,t.joined,
                (unsigned long)joinTries.load(),(unsigned long)firstReason.load(),(unsigned long)lastReason.load(),(unsigned long)awayMs.load(),linkBack.load(),(unsigned long)returnTries.load(),(unsigned long)tookMs,(unsigned long)stackLeft.load(),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    // And one for each service that was tried: 0 WiGLE, 1 WarDrift, 2 WDG Wars.
    for(size_t s=0;s<up::serviceCount;++s)if(const auto& e=t.each[s];e.verdict)
        std::printf("S31SEND,service=%u,verdict=%u,status=%d,tries=%lu,opened=%lu,whole=%lu,early=%lu,cut=%lu,bytes=%lu,ms=%lu\n",static_cast<unsigned>(s),e.verdict,e.status,
                    (unsigned long)e.tries,(unsigned long)e.opened,(unsigned long)e.whole,(unsigned long)e.early,(unsigned long)e.cut,(unsigned long)e.bytes,(unsigned long)e.ms);
}
// A run is on, from SEND until the node link is back: nothing else is to take the radio or replace a file.
static std::atomic<bool> sendingNow{false};
// Every turn of the loop. `carded`: a card is in now.
static void step(uint32_t now,bool carded) {
    auto& app=*pages::app;auto& files=app.files();auto& keys=app.uploadSettings();
    static uint32_t sendAsked=0,cancelAsked=0,countAsked=0,statusAsked=0,saveAsked=0,shown=0,began=0;
    static bool first=true,keysWaiting=false,keysSaving=false;
    recordingSeen.store(nodeupdate::recordingNow(now));
    if(!ready()) {
        if(first || files.wantsUpload()!=sendAsked) {
            View none;none.state=View::Idle;none.stays=true;if(!first)none.ended=View::NoMemory;
            first=false;sendAsked=files.wantsUpload();app.filesUploads(none);
        }
        if(keys.wantsSave()!=saveAsked){saveAsked=keys.wantsSave();keys.saved(snd::KeysCard::Failed);}
        if(keys.wantsStatus()!=statusAsked){statusAsked=keys.wantsStatus();keys.status(snd::KeysCard::Failed);}
        return;
    }
    // The radio, for the worker.
    if(const auto ask=static_cast<RadioAsk>(radioAsk.exchange(0));ask==RadioAsk::Join)joinNow(now);
    else leaveStep(now,ask==RadioAsk::Leave);
    if(files.wantsCancel()!=cancelAsked){cancelAsked=files.wantsCancel();if(sendingNow.load())run->cancel();}
    if(sendingNow.load()) {
        if(!app.onUploads())app.showUploads();                 // Only this page while it sends: any other looks like a board with no nodes.
        // What the header says of nodes is the dealing's, which hears none of them meanwhile.
        portENTER_CRITICAL(&dealGuard);liveNow.store(static_cast<uint32_t>(deal->live(now)),std::memory_order_relaxed);sweepNow.store(static_cast<uint32_t>(deal->sweeping(now)),std::memory_order_relaxed);blueNow.store(static_cast<uint32_t>(deal->bluetooth(now)),std::memory_order_relaxed);portEXIT_CRITICAL(&dealGuard);
    }
    if(!busy.load()) {
        if(sendingNow.load()){sendingNow.store(false);app.holdUploads(false);line(now-began);}
        if(keysWaiting) {
            keysWaiting=false;
            if(keysSaving)keys.saved(keysAnswer.card,keysAnswer.status);
            else if(keysAnswer.card==snd::KeysCard::Ready)keys.status(keysAnswer.status);
            else keys.status(keysAnswer.card);
            keysAnswer=snd::KeysAnswer{};
        }
        const bool updating=nodeupdate::quiet.load() || nodeupdate::hostUp.load() || nodeupdate::checkAsked.load()!=nodeupdate::checkDone.load();
        const int open=rec::isOpen.load()?rec::number.load():-1;
        if(files.wantsUpload()!=sendAsked) {
            // Begun now or refused now with a word: never while recording, nodes being given an image, or FIND with the
            // radio elsewhere, and never left to begin by itself later.
            {
                sendAsked=files.wantsUpload();
                const snd::Begin how=snd::begin(recordingSeen.load(),updating,ownradio::taken());
                if(how!=snd::Begin::Start)run->refuse(how==snd::Begin::Recording?View::Recording:View::RadioBusy);
                else {
                    run->ask(snd::Asked::of(files),carded,open);
                    packRefused.store(0);packKb.store(0);packMs.store(0);packStop.store(0);joinTries.store(0);firstReason.store(0);lastReason.store(0);awayMs.store(0);linkBack.store(true);
                    sendingNow.store(true);began=now;
                    app.showUploads();app.holdUploads(true);
                    give(Job::Send);
                }
            }
        } else if(keys.wantsSave()!=saveAsked) {
            saveAsked=keys.wantsSave();*keysEdits=keys.edits();
            keysWaiting=keysSaving=true;give(Job::KeysSave);
        } else if(keys.wantsStatus()!=statusAsked) {
            statusAsked=keys.wantsStatus();
            keysWaiting=true;keysSaving=false;give(Job::KeysRead);
        } else if(files.wantsCount()!=countAsked && app.child()==lookout::LookoutApp::Files && files.page()==lookout::FilesApp::Upload && !recordingSeen.load()) {
            // A count of what is due, each time the page asks. Not while recording: then it waits.
            countAsked=files.wantsCount();
            run->ask({},carded,open);give(Job::Count);
        }
    }
    if(const uint32_t revision=run->revision();first || revision!=shown){first=false;shown=revision;app.filesUploads(run->view());}
}
}
