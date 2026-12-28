// The handheld given a new image of its own firmware, from its card or from the project's release page: the
// 4.3" board's way (firmware/s31_43c_manager/main/manager_ota_run.h) on this one. What a description says, what
// is refused, which build is the later, when an update may begin and whether an image on trial is kept are
// src/manager_ota.h; the release page's files are src/manager_ota_fetch.h; the page is src/board_update_app.h:
// all three tested at the desk. Included by main.cpp after node_update_run.h, whose card and whose joining of a
// network (upload_run.h) it uses.
//
// A START OF ITS OWN. Lookout running has 10 to 18 KB of internal memory to spare, and a checked connection takes
// 13 to 16 KB of it, a task that writes the flash its stack besides. So, as sending and NODE UPDATE do: CHECK CARD
// or CHECK ONLINE sets a mark in memory a restart keeps and restarts. A board that starts with the mark set clears
// it before anything else (a crash cannot loop), starts no scan, no Bluetooth and no node link, makes the look, and
// holds the page until UPDATE, or BACK TO LOOKOUT, or five minutes with nothing asked.
//
// WHAT IS TAKEN. Nothing is written unless the description reads and is this board's (2), the image fits the
// flash's other place, and the signature is the key's whose public half this build carries. The image is hashed as
// it is written and once more read back; only when both are the SHA-256 that was signed is the new place made the
// one to start from. The image that is running is never written.
//
// ON TRIAL. The bootloader starts a new image once. It is kept after a minute on end with the screen running, a
// whole Wi-Fi pass done and, for one that came from the card, a card in; without that in three minutes it gives
// itself up. A power cut or a crash before then goes back to the image before by itself. A restart asked for on
// the screen (SEND, NODE UPDATE, CHARGE MODE) keeps it first: whoever could ask has seen it work.
//
// AFTER AN UPDATE the program may run from the flash's second place. A cable write of the program alone goes to
// the first: write the 8 KB at 0xE000 (which place to start from) with it, as the browser flasher does.
//
// The images of the nodes that the flash carries are not changed by this: they come with the browser flasher, or
// a later build from the card.
//
// The cable has the page's words, whole lines: OTA,STATUS  OTA,CHECK  OTA,CHECK,ONLINE  OTA,APPLY
// OTA,APPLY,NOT-LATER  OTA,STOP. Counts and numbers only: never a network's name, an address or a file's bytes.
#pragma once
#include "manager_ota.h"
#include "manager_ota_fetch.h"
#include "board_update_app.h"
#include "board_update_key.h"
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <mbedtls/ecdsa.h>
#include <mbedtls/sha256.h>
#include <fcntl.h>
#include <nvs.h>

// The framework keeps a new image the moment it starts unless told that the program decides.
extern "C" bool verifyRollbackLater() {return true;}

namespace selfupdate {
namespace ota=lookout::manager::ota;
using Page=lookout::BoardUpdateApp;
static constexpr size_t ioBytes=4096;
static constexpr uint32_t stackBytes=20480;         // The signature is checked and the connection made on it. Internal: this task writes the flash.
static constexpr uint32_t leaveAfterMs=300000,workMostMs=1200000;
// What the tools read out of an image to know which board and build it is (tools/board_image.py).
extern const char boardMark[];
const char boardMark[]="LOOKOUT-BOARD-IMAGE board=2 build=" LOOKOUT_BUILD;
static constexpr size_t markLead=sizeof "LOOKOUT-BOARD-IMAGE board=2 build="-1;
static_assert(ota::boardHandheld35==2,"the mark names this board");

static constexpr uint32_t markCard=0x53554341,markOnline=0x53554F4E;
static RTC_NOINIT_ATTR uint32_t bootMark;
static bool firstOnline=false;
static bool takeBootFlag() {
    const bool wanted=bootMark==markCard || bootMark==markOnline;firstOnline=bootMark==markOnline;bootMark=0;
    return wanted;
}

static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;      // Around `update`: the worker and the loop both speak to it.
static ota::Update update;static ota::Trial trial;
static ota::Stamp running;static bool runningReads=false;
static std::atomic<uint8_t> asked{0};
static std::atomic<bool> working{false},stopAsked{false},onTrial{false};
static std::atomic<uint32_t> slotBytes{0},writeMs{0},checkMs{0},readBackMs{0},lastError{0},stackLeft{0},kept{0};
static std::atomic<bool> fetchedAny{false};static ota::fetch::Tally fetched;
enum class Job : uint8_t {Check,CheckOnline,Apply};
static Page* page=nullptr;static Page::Found foundCard,foundOnline;

// Where the image on trial came from, kept across the restart: one byte in the saved settings' part of the flash.
static constexpr char keptSpace[]="lookout_ota",keptName[]="from_card";
static void sourceKeep(bool card) {
    nvs_handle_t held=0;
    if(nvs_open(keptSpace,NVS_READWRITE,&held)!=ESP_OK)return;
    if(nvs_set_u8(held,keptName,card?1:0)==ESP_OK)nvs_commit(held);
    nvs_close(held);
}
static bool sourceWasCard() {
    nvs_handle_t held=0;uint8_t card=1;
    if(nvs_open(keptSpace,NVS_READONLY,&held)!=ESP_OK)return true;
    const bool read=nvs_get_u8(held,keptName,&card)==ESP_OK;
    nvs_close(held);
    return !read || card!=0;
}
static void keep(const char* why) {
    const esp_err_t error=esp_ota_mark_app_valid_cancel_rollback();
    onTrial.store(false);kept.fetch_add(1);
    Serial.printf("OTA,kept=%d,why=%s\n",error==ESP_OK,why);
}
// Before a restart asked for on the screen, from the loop.
static void leaving() {if(onTrial.load())keep("asked");}
// The cable's side, in the card's task: the word is left for the loop.
static bool heard(const char* text,size_t length) {
    const ota::Word word=ota::said(text,length);
    if(word==ota::Word::Nothing)return false;
    asked.store(static_cast<uint8_t>(word));
    return true;
}

// ---- The worker's side ----
static int cardRead(bool description,uint32_t offset,uint8_t* out,size_t room) {
    char path[32];
    if(description)ota::descriptionPath(path,sizeof path,ota::boardHandheld35);else ota::imagePath(path,sizeof path,ota::boardHandheld35);
    return uploads::card(uploads::Op::Plain,path,offset,out,room);
}
static bool signedBy(const ota::Image& image) {
    uint8_t message[ota::signedSize],digest[32];
    ota::signedBytes(image,message);
    if(!ota::keySet(lookout::boardUpdateKey) || mbedtls_sha256(message,sizeof message,digest,0))return false;
    mbedtls_ecp_group group;mbedtls_ecp_point point;mbedtls_mpi r,s;
    mbedtls_ecp_group_init(&group);mbedtls_ecp_point_init(&point);mbedtls_mpi_init(&r);mbedtls_mpi_init(&s);
    const bool good=!mbedtls_ecp_group_load(&group,MBEDTLS_ECP_DP_SECP256R1) &&
                    !mbedtls_ecp_point_read_binary(&group,&point,lookout::boardUpdateKey,65) && !mbedtls_ecp_check_pubkey(&group,&point) &&
                    !mbedtls_mpi_read_binary(&r,image.signature,32) && !mbedtls_mpi_read_binary(&s,image.signature+32,32) &&
                    !mbedtls_ecdsa_verify(&group,digest,sizeof digest,&point,&r,&s);
    mbedtls_mpi_free(&s);mbedtls_mpi_free(&r);mbedtls_ecp_point_free(&point);mbedtls_ecp_group_free(&group);
    return good;
}
static void said(ota::Why why) {portENTER_CRITICAL(&guard);update.fetched(why);portEXIT_CRITICAL(&guard);}
static void found(ota::Why why,const ota::Image& image) {portENTER_CRITICAL(&guard);update.found(why,image,runningReads?&running:nullptr);portEXIT_CRITICAL(&guard);}
// Asking for a file is what mounts the card in this start: a little patience before saying there is none.
static bool cardIn() {
    for(const uint32_t began=millis();!matchlog::cardMounted.load() && millis()-began<8000 && !stopAsked.load();) {
        uint8_t one;cardRead(true,0,&one,0);
        if(!matchlog::cardMounted.load())vTaskDelay(pdMS_TO_TICKS(500));
    }
    return matchlog::cardMounted.load();
}
template<class Take> static bool readImage(uint8_t* io,uint32_t most,Take&& take) {
    for(uint32_t at=0;at<most;) {
        const int n=cardRead(false,at,io,std::min<size_t>(ioBytes,most-at));
        if(n<0)return false;
        if(!n)return true;
        if(!take(io,static_cast<size_t>(n)))return false;
        at+=static_cast<uint32_t>(n);
    }
    return true;
}
static void check(uint8_t* io) {
    const uint32_t from=millis();
    ota::Image image;
    const ota::Why why=!cardIn()?ota::Why::NoCard:ota::examine(ota::boardHandheld35,slotBytes.load(),ota::keySet(lookout::boardUpdateKey),
        [](char* text,size_t room){return cardRead(true,0,reinterpret_cast<uint8_t*>(text),room);},signedBy,
        [&](uint32_t most,uint32_t& bytes,uint8_t digest[32]) {
            mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);mbedtls_sha256_starts(&hash,0);bytes=0;
            const bool ok=readImage(io,most,[&](const uint8_t* piece,size_t count){bytes+=static_cast<uint32_t>(count);return !stopAsked.load() && !mbedtls_sha256_update(&hash,piece,count);});
            mbedtls_sha256_finish(&hash,digest);mbedtls_sha256_free(&hash);
            return ok;
        },image);
    uploads::card(uploads::Op::Close);
    checkMs.store(millis()-from);
    found(why,image);
}
// ---- The release page, over the network a drive is sent by (upload_run.h).
struct Net {
    esp_tls_t* tls=nullptr;
    void close() {if(tls)esp_tls_conn_destroy(tls);tls=nullptr;}
    bool open(const char* host,uint32_t mostMs) {
        close();
        esp_tls_cfg_t config{};config.crt_bundle_attach=esp_crt_bundle_attach;config.timeout_ms=static_cast<int>(mostMs);
        tls=esp_tls_init();
        if(!tls)return false;
        int socket=-1;
        if(esp_tls_conn_new_sync(host,static_cast<int>(strlen(host)),443,&config,tls)!=1 || esp_tls_get_conn_sockfd(tls,&socket)!=ESP_OK || socket<0){close();return false;}
        fcntl(socket,F_SETFL,fcntl(socket,F_GETFL,0)|O_NONBLOCK);     // So that STOP is seen while nothing comes.
        return true;
    }
    // More than nothing; nothing for a connection closed; less for one that failed, went quiet, ran past `until` or was stopped.
    int some(uint8_t* out,size_t room,uint32_t until) {
        for(const uint32_t since=millis();tls;) {
            const ssize_t n=esp_tls_conn_read(tls,out,room);
            if(n>=0)return static_cast<int>(n);
            if(n!=ESP_TLS_ERR_SSL_WANT_READ && n!=ESP_TLS_ERR_SSL_WANT_WRITE)return -1;
            if(stopAsked.load() || millis()-since>=ota::fetch::quietMostMs || static_cast<int32_t>(millis()-until)>=0)return -1;
            vTaskDelay(1);
        }
        return -1;
    }
};
// One of the two files, from joining the network to leaving it. None: all of it was taken.
template<class Take> static ota::Why fetchFile(bool description,uint32_t least,uint32_t most,uint32_t mostMs,uint8_t* io,Take&& take) {
    namespace net=ota::fetch;
    static constexpr uint8_t board=ota::boardHandheld35;
    struct Work {net::Address at;net::Head head;char request[net::requestRoom];char first[net::headMost];lookout::upload::Keys keys;};
    fetched=net::Tally{};fetchedAny.store(true);
    const uint32_t from=millis();
    void* room=heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM);
    if(!room)return ota::Why::NoMemory;
    auto* w=new(room) Work;
    ota::Why why=ota::Why::NotFetched;uploads::View::Ended ended=uploads::View::Never;
    if(!net::fileAddress(net::releaseAddress,board,description,w->at)){}
    else if(!cardIn())why=ota::Why::NoCard;                    // The network's name and password are on it.
    else if(!uploads::loadKeys(w->keys,ended) || !w->keys.network())why=ota::Why::NoNetwork;
    else {
        uploads::cancelled.store(false);
        const bool joined=uploads::join(w->keys);
        w->keys.wipe();fetched.joinMs=millis()-from;
        if(!joined)why=ota::Why::NotJoined;
        else {
            const uint32_t until=millis()+mostMs;net::Turns turns;Net line;
            for(bool again=true;again && !stopAsked.load();) {
                again=false;
                bool open=false;
                for(unsigned tries=0;tries<net::connectTries && !open && !stopAsked.load();++tries){if(tries)++fetched.retries;open=line.open(w->at.host,net::openMostMs);}
                const size_t asking=open?net::request(w->at,w->request,sizeof w->request):0;
                if(!asking || !uploads::writeAll(line.tls,w->request,asking))break;
                size_t have=0;net::HeadRead read=net::HeadRead::More;
                while(read==net::HeadRead::More && have<net::headMost) {
                    const int n=line.some(reinterpret_cast<uint8_t*>(w->first)+have,net::headMost-have,until);
                    if(n<=0)break;
                    have+=static_cast<size_t>(n);read=net::parseHead(w->first,have,w->head);
                }
                if(read!=net::HeadRead::Good)break;
                fetched.status=w->head.status;
                const net::Next next=net::after(w->head,w->at,turns,least,most);
                fetched.turns=turns.turns;
                if(next==net::Next::Turn){again=true;continue;}
                if(next!=net::Next::Body)break;
                const uint32_t total=w->head.length,began=millis();uint32_t done=0;
                const size_t with=have-w->head.bodyAt;
                if(with>total)break;                         // More than was said.
                bool going=true;
                for(size_t at=0;going && at<with;) {
                    const size_t count=std::min(ioBytes,with-at);
                    memcpy(io,w->first+w->head.bodyAt+at,count);
                    going=take(io,count);at+=count;done+=static_cast<uint32_t>(count);
                }
                while(going && done<total) {
                    const int n=line.some(io,std::min<size_t>(ioBytes,total-done),until);
                    if(n<=0)break;
                    going=take(io,static_cast<size_t>(n));done+=static_cast<uint32_t>(n);
                }
                fetched.bytes=done;fetched.bodyMs=millis()-began;
                if(going && done==total)why=ota::Why::None;
            }
            line.close();
        }
        uploads::leave();
    }
    w->keys.wipe();w->~Work();heap_caps_free(room);
    fetched.tookMs=millis()-from;
    return why!=ota::Why::None && stopAsked.load()?ota::Why::Stopped:why;
}
static void checkOnline(uint8_t* io) {
    const uint32_t from=millis();
    char text[ota::descriptionMost+1];size_t have=0;
    ota::Image image;
    ota::Why why=fetchFile(true,1,ota::descriptionMost,ota::fetch::descriptionMostMs,io,[&](const uint8_t* piece,size_t count) {
        if(have+count>ota::descriptionMost)return false;
        memcpy(text+have,piece,count);have+=count;
        return true;
    });
    static constexpr uint8_t board=ota::boardHandheld35;
    if(why==ota::Why::None)why=ota::described(board,slotBytes.load(),ota::keySet(lookout::boardUpdateKey),text,static_cast<int>(have),signedBy,image);
    checkMs.store(millis()-from);
    found(why,image);
}
// The offered image into the flash's other place, read back, and made the one to start from.
static void apply(uint8_t* io) {
    portENTER_CRITICAL(&guard);const ota::Image image=update.image();const ota::Source source=update.source();portEXIT_CRITICAL(&guard);
    const esp_partition_t* place=esp_ota_get_next_update_partition(nullptr);
    esp_ota_handle_t handle=0;
    esp_err_t error=place && place->size>=image.size?esp_ota_begin(place,OTA_WITH_SEQUENTIAL_WRITES,&handle):ESP_ERR_NOT_FOUND;   // Erased as it is written, so that it can be stopped.
    if(error!=ESP_OK){lastError.store(static_cast<uint32_t>(error));said(ota::Why::NotWritten);return;}
    uint32_t from=millis(),bytes=0;bool flashed=true,go=true;uint8_t digest[32];
    mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);mbedtls_sha256_starts(&hash,0);
    const auto take=[&](const uint8_t* piece,size_t count) {
        if(stopAsked.load())return go=false;
        if(bytes+count>image.size){bytes+=static_cast<uint32_t>(count);return false;}      // Longer than was signed: not written.
        mbedtls_sha256_update(&hash,piece,count);
        if((error=esp_ota_write(handle,piece,count))!=ESP_OK)return flashed=false;
        bytes+=static_cast<uint32_t>(count);
        portENTER_CRITICAL(&guard);go=update.wrote(static_cast<uint32_t>(count),ota::Busy{});portEXIT_CRITICAL(&guard);
        return go;
    };
    ota::Why fed=ota::Why::None;
    if(source==ota::Source::Card){if(!readImage(io,image.size+1,take) && go && flashed && bytes<=image.size)fed=ota::Why::CardLost;uploads::card(uploads::Op::Close);}
    else {fed=fetchFile(false,image.size,image.size,ota::fetch::imageMostMs,io,take);if(bytes>image.size || !go || !flashed)fed=ota::Why::None;}
    mbedtls_sha256_finish(&hash,digest);mbedtls_sha256_free(&hash);
    writeMs.store(millis()-from);
    if(fed!=ota::Why::None || !go || !flashed || bytes!=image.size || memcmp(digest,image.sha256,32)) {
        esp_ota_abort(handle);
        if(!flashed)lastError.store(static_cast<uint32_t>(error));
        said(!go?ota::Why::Stopped:!flashed?ota::Why::NotWritten:fed!=ota::Why::None?fed:ota::Why::NotTheSame);
        return;
    }
    if((error=esp_ota_end(handle))!=ESP_OK){lastError.store(static_cast<uint32_t>(error));said(ota::Why::NotWritten);return;}   // Not an image this chip starts.
    said(ota::Why::None);
    // Read back from the flash, all of it.
    from=millis();bool back=true;
    mbedtls_sha256_init(&hash);mbedtls_sha256_starts(&hash,0);
    for(uint32_t at=0;back && at<image.size;) {
        const size_t count=std::min<size_t>(ioBytes,image.size-at);
        back=!stopAsked.load() && esp_partition_read(place,at,io,count)==ESP_OK && !mbedtls_sha256_update(&hash,io,count);
        at+=static_cast<uint32_t>(count);
    }
    mbedtls_sha256_finish(&hash,digest);mbedtls_sha256_free(&hash);
    readBackMs.store(millis()-from);
    portENTER_CRITICAL(&guard);
    if(stopAsked.load())update.stop();else update.verified(back && !memcmp(digest,image.sha256,32));
    const bool ready=update.state()==ota::Update::State::Ready;
    portEXIT_CRITICAL(&guard);
    if(!ready)return;
    sourceKeep(source==ota::Source::Card);
    error=esp_ota_set_boot_partition(place);
    if(error!=ESP_OK)lastError.store(static_cast<uint32_t>(error));
    portENTER_CRITICAL(&guard);update.set(error==ESP_OK);const bool going=update.state()==ota::Update::State::Restarting;portEXIT_CRITICAL(&guard);
    // Stopped in the moment between: the place that is running is the one to start from again.
    if(error==ESP_OK && !going)if(const esp_partition_t* here=esp_ota_get_running_partition())esp_ota_set_boot_partition(here);
}
static void worker(void* what) {
    const Job job=static_cast<Job>(reinterpret_cast<uintptr_t>(what));
    auto* io=static_cast<uint8_t*>(heap_caps_malloc(ioBytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA));     // The flash is written straight from it.
    if(!io){if(job==Job::Apply)said(ota::Why::NoMemory);else found(ota::Why::NoMemory,ota::Image{});}
    else if(job==Job::Check)check(io);
    else if(job==Job::CheckOnline)checkOnline(io);
    else apply(io);
    heap_caps_free(io);
    stackLeft.store(uxTaskGetStackHighWaterMark(nullptr));
    working.store(false);
    vTaskDelete(nullptr);
}
static bool give(Job job) {
    if(!uploads::answered)uploads::answered=xSemaphoreCreateBinary();
    working.store(true);stopAsked.store(false);
    if(uploads::answered && xTaskCreate(worker,"selfupdate",stackBytes,reinterpret_cast<void*>(static_cast<uintptr_t>(job)),1,nullptr)==pdPASS)return true;
    working.store(false);
    return false;
}

// ---- The loop's side ----
static void line(const char* what) {
    portENTER_CRITICAL(&guard);
    const auto state=update.state();const auto why=update.why();const auto than=update.than();const auto counts=update.counts();const unsigned percent=update.percent();
    portEXIT_CRITICAL(&guard);
    Serial.printf("OTA,%s,apart=%d,state=%u,why=%u,than=%u,percent=%u,written=%lu,total=%lu,slot_bytes=%lu,trial=%d,well_ms=%lu,kept=%lu,check_ms=%lu,write_ms=%lu,read_back_ms=%lu,last_error=%lu,working=%d,stack_left=%lu,internal_free=%u,internal_low=%u\n",
                  what,boardOnly,static_cast<unsigned>(state),static_cast<unsigned>(why),static_cast<unsigned>(than),percent,static_cast<unsigned long>(counts.written),static_cast<unsigned long>(counts.total),
                  static_cast<unsigned long>(slotBytes.load()),trial.pending(),static_cast<unsigned long>(trial.wellMs(millis())),static_cast<unsigned long>(kept.load()),static_cast<unsigned long>(checkMs.load()),
                  static_cast<unsigned long>(writeMs.load()),static_cast<unsigned long>(readBackMs.load()),static_cast<unsigned long>(lastError.load()),working.load(),static_cast<unsigned long>(stackLeft.load()),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}
// `now`: the turn's own, which the trial is stepped with next. A later one read here made its three minutes pass at once.
static void start(uint32_t now) {
    runningReads=ota::parseStamp(boardMark+markLead,running);
    const esp_partition_t* here=esp_ota_get_running_partition();const esp_partition_t* next=esp_ota_get_next_update_partition(nullptr);
    esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;
    const bool pending=here && esp_ota_get_state_partition(here,&state)==ESP_OK && state==ESP_OTA_IMG_PENDING_VERIFY;
    slotBytes.store(next && next!=here?next->size:0);
    trial.begin(now,pending,!pending || sourceWasCard());onTrial.store(pending);
    if(void* room=heap_caps_aligned_alloc(16,sizeof(Page),MALLOC_CAP_SPIRAM)) {
        page=new(room) Page(input,skateboard::navBarContent(board.screen()));
        if(page->valid())theScreen().boardUpdate(page);else page=nullptr;
    }
    Serial.printf("OTA,start,running_place=%d,image_state=%d,trial=%d,slot_bytes=%lu,key=%d,running_reads=%d,page=%d,apart=%d\n",here?static_cast<int>(here->subtype):-1,static_cast<int>(state),pending,
                  static_cast<unsigned long>(slotBytes.load()),ota::keySet(lookout::boardUpdateKey),runningReads,page!=nullptr,boardOnly);
}
static void restartSoon(const char* why) {
    Serial.printf("OTA,restart=%s\n",why);
    delay(300);
    ESP.restart();
}
static ota::Word tapped() {
    static uint32_t card=0,online=0,take=0,stop=0;
    if(!page)return ota::Word::Nothing;
    const ota::Word word=page->wantsStop()!=stop?ota::Word::Stop:page->wantsUpdate()!=take?ota::Word::Apply:page->wantsCard()!=card?ota::Word::Check:
                         page->wantsOnline()!=online?ota::Word::CheckOnline:ota::Word::Nothing;
    card=page->wantsCard();online=page->wantsOnline();take=page->wantsUpdate();stop=page->wantsStop();
    return word;
}
static void show(bool recording) {
    if(!page)return;
    using Now=Page::Now;using State=ota::Update::State;
    portENTER_CRITICAL(&guard);
    const auto state=update.state();const auto why=update.why();const auto than=update.than();const auto source=update.source();const uint8_t percent=update.percent();
    portEXIT_CRITICAL(&guard);
    Page::View view;
    std::snprintf(view.running,sizeof view.running,"%s",boardMark+markLead);
    view.card=foundCard;view.online=foundOnline;view.from=source;view.percent=percent/5*5;view.recording=recording;view.why=why;view.restarts=true;view.apart=boardOnly;
    switch(state) {
    case State::Checking: view.now=Now::Checking;(source==ota::Source::Card?view.card:view.online).checking=true;break;
    case State::Offered: view.now=Now::Offered;view.later=than==ota::Than::Later;break;
    case State::Fetching: view.now=Now::Fetching;break;
    case State::Verifying: case State::Ready: view.now=Now::Verifying;break;
    case State::Restarting: view.now=Now::Restarting;break;
    case State::Refused: view.now=Now::Refused;break;
    default: view.now=onTrial.load()?Now::OnTrial:kept.load()?Now::Kept:Now::Idle;break;
    }
    page->view(view);
}
static void step() {
    static bool started=false,wasWorking=false,looking=false;static uint32_t movedAt=0,toldAt=0,backSeen=0;static uint8_t stage=0;
    const uint32_t now=millis();
    if(!started){started=true;start(now);movedAt=now;}
    const bool recording=matchlog::recording.load() || matchlog::recClosing.load() || matchlog::trackClosing.load();
    auto word=static_cast<ota::Word>(asked.exchange(0));
    if(const ota::Word tap=tapped();word==ota::Word::Nothing)word=tap;
    if(word!=ota::Word::Nothing)movedAt=now;
    if(!boardOnly) {
        // Lookout itself: the image on trial, and a look asked for, which is a start of its own.
        if(!updateOnly && !uploadOnly)switch(trial.step(now,now>3000 && theScreen().valid(),matchlog::cardMounted.load(),wifiCompletedPass!=0)) {
        case ota::Trial::Do::Keep: if(onTrial.load())keep("a_minute_well");break;
        case ota::Trial::Do::GoBack:
            if(!onTrial.load())break;
            Serial.printf("OTA,giving_up,card=%d,passes=%lu\n",matchlog::cardMounted.load(),static_cast<unsigned long>(wifiCompletedPass));delay(200);
            esp_ota_mark_app_invalid_rollback_and_reboot();  // Does not come back if there is an image to go back to.
            onTrial.store(false);
            break;
        default: break;
        }
        if(word==ota::Word::Status)line("status");
        if((word==ota::Word::Check || word==ota::Word::CheckOnline) && !uploadOnly) {
            if(recording)line("recording");
            else {leaving();bootMark=word==ota::Word::Check?markCard:markOnline;restartSoon("to_look");}
        }
        show(recording);
        return;
    }
    // The start that does only this.
    if(stage==0) {
        if(now<3000)return;
        stage=1;theScreen().showBoardUpdate();theScreen().holdBoardUpdate(true);
        word=firstOnline?ota::Word::CheckOnline:ota::Word::Check;
    }
    if(!theScreen().onBoardUpdate())theScreen().showBoardUpdate();
    switch(word) {
    case ota::Word::Status: line("status");break;
    case ota::Word::Stop:
        if(working.load()){stopAsked.store(true);uploads::cancelled.store(true);}
        portENTER_CRITICAL(&guard);update.stop();portEXIT_CRITICAL(&guard);
        line("stop");
        break;
    case ota::Word::Check: case ota::Word::CheckOnline: {
        const bool online=word==ota::Word::CheckOnline;bool begun=false;
        if(!working.load()){portENTER_CRITICAL(&guard);begun=update.check(ota::Busy{},online?ota::Source::Online:ota::Source::Card);portEXIT_CRITICAL(&guard);}
        looking=begun;
        if(begun && !give(online?Job::CheckOnline:Job::Check)){found(ota::Why::NoMemory,ota::Image{});wasWorking=true;}
        line(online?"check_online":"check");
        break;
    }
    case ota::Word::Apply: case ota::Word::ApplyNotLater: {
        bool begun=false;
        if(!working.load()){portENTER_CRITICAL(&guard);begun=update.apply(ota::Busy{},word==ota::Word::ApplyNotLater)==ota::Why::None;portEXIT_CRITICAL(&guard);}
        if(begun && !give(Job::Apply))said(ota::Why::NoMemory);
        line("apply");
        break;
    }
    default: break;
    }
    const bool nowWorking=working.load();
    if(nowWorking && now-toldAt>=5000){toldAt=now;line("working");}
    if(wasWorking && !nowWorking) {
        movedAt=now;
        if(fetchedAny.exchange(false))Serial.printf("OTA,fetch,http=%d,bytes=%lu,join_ms=%lu,body_ms=%lu,took_ms=%lu,turns=%lu,retries=%lu\n",fetched.status,static_cast<unsigned long>(fetched.bytes),static_cast<unsigned long>(fetched.joinMs),
                      static_cast<unsigned long>(fetched.bodyMs),static_cast<unsigned long>(fetched.tookMs),static_cast<unsigned long>(fetched.turns),static_cast<unsigned long>(fetched.retries));
        portENTER_CRITICAL(&guard);
        const auto state=update.state();const auto why=update.why();const auto than=update.than();const auto source=update.source();const ota::Stamp offered=update.image().stamp;
        portEXIT_CRITICAL(&guard);
        if(looking) {
            looking=false;
            Page::Found seen;seen.looked=true;
            if(state==ota::Update::State::Offered){seen.stamp=offered;seen.than=than;}
            else {seen.why=state==ota::Update::State::Refused?why:ota::Why::Stopped;if(why==ota::Why::UpToDate)seen.stamp=running;}
            (source==ota::Source::Card?foundCard:foundOnline)=seen;
        }
        line("ended");
        if(state==ota::Update::State::Restarting){show(false);restartSoon("into_the_new_build");}
    }
    wasWorking=nowWorking;
    show(false);
    if(page && page->wantsBack()!=backSeen && !nowWorking)restartSoon("back_to_lookout");
    if(!nowWorking && now-movedAt>=leaveAfterMs)restartSoon("nothing_asked");
    if(nowWorking && now-movedAt>=workMostMs)restartSoon("too_long");     // Nothing half written is ever started from.
}
}
