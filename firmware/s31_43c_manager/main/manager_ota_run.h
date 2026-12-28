// This board given a new image of its own firmware, from a FILE ON ITS CARD or FETCHED FROM THE RELEASE PAGE,
// with -DS31_OTA=1 (off unless asked for). What a description says, which build is the later, when an update
// may begin, where one stands and whether an image on trial is kept are src/manager_ota.h; where the release
// page's files are, what is asked of it and which of its answers are followed are src/manager_ota_fetch.h; the
// page is src/board_update_app.h: all three tested at the desk. This reads the card, joins the network, writes
// the flash's other place, checks, makes that place the one to start from and restarts. Included by manager.cpp
// after manager_update_run.h and manager_upload_run.h, whose words of what the board is doing it reads and
// whose joining and checked connection it uses. DESK-BUILT: compiled, on no board.
//
// WHAT IS TAKEN. Nothing is written unless the description reads and is this board's, the image fits the
// flash's other place, and the signature is the key's whose public half this build carries
// (src/board_update_key.h; while that is the placeholder, all zeros, every image is refused NO KEY before
// anything is read). The image is hashed as it is written and once more read back from the flash; only when
// both are the SHA-256 the signed description says is the new place made the one to start from. The image
// that is running is never written. The cable and the browser flasher write what they are given, signed or
// not: nothing here is burned into the chip.
//
// THE CARD. /lookout_board_1.upd and /lookout_board_1.bin in the card's top folder. The image is read through
// and compared before anything is written, and again as it is written.
//
// THE RELEASE PAGE. Only at a tap (CHECK ONLINE, then UPDATE), never by itself. The network is the one saved
// for sending a drive, read from the card's keys file and joined as a drive's sending joins it
// (manager_upload_run.h): this board has one radio, 2.4 GHz alone, and joining a network takes it off the
// channel the nodes meet on. So IT RUNS IN PLACE, WITH THE NODE LINK PUT ASIDE, as SEND does on this board: no
// restart into a mode of its own. The link is aside only while a file is being fetched: for the description,
// a few seconds; for the image, until its last byte, then the network is left and the link brought back before
// the read-back and the restart. Nodes let go of what they hold after three visits unanswered and are dealt
// with again once the board is back. The connection is checked (TLS, the build's certificate bundle, its
// memory in external memory as SEND's is). The description is fetched first and checked as the card's is,
// short of the image; the image goes straight into the other place, a piece at a time, and is taken only at
// the very size the signed description says. One file may be answered from elsewhere up to three times, once
// by another host. A fetch that stops part way is not taken up again: UPDATE starts it over. Without
// -DS31_SENDS=1 there is no way to a network, and the page says so.
//
// A BOARD ON THE TABLE FROM BEFORE has no other place: it says NO SLOT and nothing is tried.
//
// ON TRIAL. With the bootloader sdkconfig.ota builds, a new image starts on trial. It is kept once the board
// has run a minute on end with its screen lit, its node link listening and, for an image that came from the
// card, a card in; without that in three minutes it gives itself up and the board restarts into the image
// before it; a restart for any reason before it is kept goes back by itself. Where the image came from is
// kept across the restart in the saved settings' part of the flash (one byte, its own name); if that does not
// read, the card is asked for.
//
// NEVER while a recording is on, nodes are given an image, a drive is sent, or the running image is itself on
// trial; a recording begun while it writes stops it, and nothing is made to start. The restart at the end
// waits for nodes being given an image, a drive being sent and a recording begun in its last moment. Never an
// earlier build, nor one that cannot be said to be later, unless asked for by name on the cable.
//
// THE PAGE is SETTINGS > NODES + PHONE > BOARD UPDATE, beside NODE UPDATE, held while anything is in hand as
// NODE UPDATE's is. The cable has the same words, whole lines taken by the card's task between a file's lines
// (manager_cardput_run.h):
//   OTA,STATUS   OTA,CHECK   OTA,CHECK,ONLINE   OTA,APPLY   OTA,APPLY,NOT-LATER   OTA,STOP
// Each is answered with one S31OTA line, and each fetch ends in one S31OTAFETCH line: numbers only, never a
// file's name, a network's name, an address or a byte of a file.
//
// The work is a task of its own, made for one job and ended after it. Its stack and its one buffer of 4 KB are
// in internal memory: the flash is written from memory the chip can reach with its cache off, and a buffer in
// external memory is written 32 bytes at a time (read in ESP-IDF 6.1's esp_flash_api.c).
#pragma once
#include "manager_ota.h"
#include "manager_ota_fetch.h"
#include "board_update_app.h"
#include "board_update_key.h"
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_system.h>
#include <esp_sleep.h>
#include "manager_restart.h"
#include <nvs.h>
#include <psa/crypto.h>

namespace otarun {
namespace ota=lookout::manager::ota;
static constexpr size_t ioBytes=4096;
static constexpr uint32_t stackBytes=12288;        // The signature is checked on it. What was left is on every line (stack_left).
static constexpr uint32_t onlineStackBytes=20480;
#ifdef S31_BURST
// Beside the bursts' SPECTRUM (-DS31_BURST=1) internal memory has no piece this large to give: measured on the
// board, 19 KB free and 13.8 KB the largest piece, and the look and the write were both refused for it. The
// bursts keep a quarter of internal memory out of the heap that lies idle whenever no burst is taken, so the
// worker's stack and its buffer are lent from the middle of it, bursts held off meanwhile (manager_burst_run.h).
namespace borrow {
constexpr uintptr_t from=0x2F068000u;              // 32 KB into the quarter, clear of a burst's own 2 KB.
constexpr uint32_t bytes=32768;                    // The larger stack and the buffer, and room over.
constexpr uint32_t markerWord=0xF5A3C196u;         // lookout::manager::burst::marker: put back when it is given back.
static std::atomic<bool> held{false};
static StaticTask_t taskRoom;
static_assert(onlineStackBytes+ioBytes<=bytes,"the lent piece holds the larger stack and the buffer");
}
#endif  // And the checked connection is made on it. Internal: this task writes the flash.
// What a tool reads out of an image to know which board and build it is, as a node's image carries one
// (tools/node_image.py). The stamp the board says of itself is read from this too, so that it is kept.
static constexpr char markLead[]="LOOKOUT-BOARD-IMAGE board=1 build=";
static const char mark[]="LOOKOUT-BOARD-IMAGE board=1 build=" LOOKOUT_BUILD;

static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;      // Around `update`: the worker and the loop both speak to it.
static ota::Update update;static ota::Trial trial;
static ota::Stamp running;static bool runningReads=false,started=false;
static std::atomic<uint8_t> asked{0};                        // An ota::Word from the cable, for the loop.
static std::atomic<bool> working{false},stopAsked{false},recordingSeen{false},onTrial{false};
static std::atomic<uint32_t> slotBytes{0},checkMs{0},writeMs{0},readBackMs{0},lastError{0},stackLeft{0},kept{0},wentBack{0};
enum class Job : uint8_t {Check,Apply,CheckOnline};
using Page=lookout::BoardUpdateApp;
static Page* page=nullptr;                                   // Made at the start, in external memory. Without it the cable's words still work.
static Page::Found foundCard,foundOnline;                    // What each place held when last looked at, for the page. The loop's.
// What one fetch cost, said by the loop once the worker has ended. `what`: 1 the description, 2 the image.
static ota::fetch::Tally fetched;static std::atomic<uint8_t> fetchedWhat{0},fetchedWhy{0};static std::atomic<uint32_t> lowBefore{0};
// Where the image on trial came from, kept across the restart: one byte in the saved settings' part of the flash.
static constexpr char keptSpace[]="lookout_ota",keptName[]="from_card";
static bool sourceKeep(bool card) {
    nvs_handle_t held=0;
    if(nvs_open(keptSpace,NVS_READWRITE,&held)!=ESP_OK)return false;
    const bool ok=nvs_set_u8(held,keptName,card?1:0)==ESP_OK && nvs_commit(held)==ESP_OK;
    nvs_close(held);
    return ok;
}
// True unless it reads as fetched: an image whose source is not known is asked for its card.
static bool sourceWasCard() {
    nvs_handle_t held=0;uint8_t card=1;
    if(nvs_open(keptSpace,NVS_READONLY,&held)!=ESP_OK)return true;
    const bool read=nvs_get_u8(held,keptName,&card)==ESP_OK;
    nvs_close(held);
    return !read || card!=0;
}

// The cable's side, in the card's task: the word is left for the loop, and nothing waits here.
// The restart after an update. esp_restart() alone left the glass dark on this board (seen once, 2026-12-27: lit,
// no picture, the program running, and a reset by the cable brought it back): the screen is driven by the
// chip's own display part, which that restart does not bring back to its start. A short deep sleep does more:
// the chip wakes as from power.
static void restartWhole() {restart::whole();esp_restart();}
[[maybe_unused]] static void cable(const char* text,size_t length) {
    const ota::Word word=ota::said(text,length);
    if(word!=ota::Word::Nothing)asked.store(static_cast<uint8_t>(word));
}
// A word from the page, where the cable left none.
static ota::Word tapped() {
    static uint32_t card=0,online=0,take=0,stop=0;
    if(!page)return ota::Word::Nothing;
    ota::Word word=ota::Word::Nothing;
    if(page->wantsStop()!=stop)word=ota::Word::Stop;
    else if(page->wantsUpdate()!=take)word=ota::Word::Apply;
    else if(page->wantsCard()!=card)word=ota::Word::Check;
    else if(page->wantsOnline()!=online)word=ota::Word::CheckOnline;
    card=page->wantsCard();online=page->wantsOnline();take=page->wantsUpdate();stop=page->wantsStop();
    return word;
}

// ---- The worker's side ----
static void cardPath(char* out,size_t room,bool description) {
    char name[32];
    if(description)ota::descriptionPath(name,sizeof name,ota::boardManager43);else ota::imagePath(name,sizeof name,ota::boardManager43);
    std::snprintf(out,room,"/card%s",name);
}
// This task is not the card's own: it comes in by the card's gate for each use (manager_mount_run.h).
static int readDescription(char* text,size_t room) {
    char path[48];cardPath(path,sizeof path,true);
    if(!cardmount::gate.enter())return -1;
    const int file=open(path,O_RDONLY);
    if(file<0){cardmount::gate.leave();return -1;}
    size_t have=0;
    while(have<room){const ssize_t n=read(file,text+have,room-have);if(n<=0)break;have+=static_cast<size_t>(n);}
    close(file);
    cardmount::gate.leave();
    return static_cast<int>(have);
}
// ECDSA on P-256 over the SHA-256 of what a description says, the signature r then s: as a node's image is
// checked (the kit's platform/esp32-s31/node_update_host.h), with this board's own key and its own letters.
static bool signedBy(const ota::Image& image,const uint8_t key[65]) {
    if(!ota::keySet(key))return false;
    uint8_t message[ota::signedSize];
    ota::signedBytes(image,message);
    if(psa_crypto_init()!=PSA_SUCCESS)return false;
    psa_key_attributes_t how=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&how,PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&how,256);
    psa_set_key_usage_flags(&how,PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&how,PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t held=0;
    if(psa_import_key(&how,key,65,&held)!=PSA_SUCCESS)return false;
    const bool good=psa_verify_message(held,PSA_ALG_ECDSA(PSA_ALG_SHA_256),message,sizeof message,image.signature,sizeof image.signature)==PSA_SUCCESS;
    psa_destroy_key(held);
    return good;
}
// The image on the card, a buffer at a time and through the gate for each, from one end to the other. `take`
// is given each piece and may say stop. The card going, or another card put in, part way is a failure.
template<class Take>
static bool readImage(uint8_t* io,uint32_t most,uint32_t& bytes,Take&& take) {
    char path[48];cardPath(path,sizeof path,false);
    int file=-1;uint32_t card=0;bytes=0;
    bool ok=true;
    while(ok && bytes<most) {
        if(!cardmount::gate.enter()){ok=false;file=-1;break;}
        if(file>=0 && card!=cardmount::gate.generation()){file=-1;ok=false;}     // Another mount: the number may be another file's. Forgotten, not closed.
        if(ok && file<0){file=open(path,O_RDONLY);card=cardmount::gate.generation();ok=file>=0;}
        ssize_t n=-1;
        if(ok){n=read(file,io,std::min<size_t>(ioBytes,most-bytes));ok=n>=0;}
        cardmount::gate.leave();
        if(!ok || n==0)break;
        ok=take(io,static_cast<size_t>(n));
        bytes+=static_cast<uint32_t>(n);
    }
    if(file>=0 && cardmount::gate.enter()){if(card==cardmount::gate.generation())close(file);cardmount::gate.leave();}
    return ok;
}
static bool hashImage(uint8_t* io,uint32_t most,uint32_t& bytes,uint8_t digest[32]) {
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    if(psa_crypto_init()!=PSA_SUCCESS || psa_hash_setup(&hash,PSA_ALG_SHA_256)!=PSA_SUCCESS)return false;
    bool ok=readImage(io,most,bytes,[&](const uint8_t* piece,size_t count){return !stopAsked.load() && psa_hash_update(&hash,piece,count)==PSA_SUCCESS;});
    size_t length=0;
    if(ok)ok=psa_hash_finish(&hash,digest,32,&length)==PSA_SUCCESS && length==32;
    else psa_hash_abort(&hash);
    return ok;
}
static ota::Busy busyNow() {ota::Busy b;b.recording=recordingSeen.load();return b;}   // The worker's: only a recording cuts a write short.
static void said(ota::Why why) {portENTER_CRITICAL(&guard);update.fetched(why);portEXIT_CRITICAL(&guard);}

static void check(uint8_t* io) {
    const int64_t from=esp_timer_get_time();
    ota::Image image;
    const ota::Why why=!cardmount::in()?ota::Why::NoCard:ota::examine(ota::boardManager43,slotBytes.load(),ota::keySet(lookout::boardUpdateKey),
        [](char* text,size_t room){return readDescription(text,room);},
        [](const ota::Image& described){return signedBy(described,lookout::boardUpdateKey);},
        [&](uint32_t most,uint32_t& bytes,uint8_t digest[32]){return hashImage(io,most,bytes,digest);},
        image);
    checkMs.store(static_cast<uint32_t>((esp_timer_get_time()-from)/1000));
    portENTER_CRITICAL(&guard);update.found(why,image,runningReads?&running:nullptr);portEXIT_CRITICAL(&guard);
}
#ifdef S31_SENDING
// ---- The release page (src/manager_ota_fetch.h), over the joining and the checked connection a drive is sent by.
// Some of what the server sends: more than nothing, nothing for a connection closed, less for one that failed,
// went quiet too long, ran past `until`, or was stopped. The socket's own wait is two seconds
// (manager_upload_run.h), so STOP is seen within that.
static int some(uint8_t* out,size_t room,uint32_t until) {
    esp_tls_t* tls=sending::air->tls;
    if(!tls)return -1;
    for(const uint32_t since=millis();;) {
        const ssize_t n=esp_tls_conn_read(tls,out,room);
        if(n>0)return static_cast<int>(n);
        if(n==0)return 0;
        if(n!=ESP_TLS_ERR_SSL_WANT_READ && n!=ESP_TLS_ERR_SSL_WANT_WRITE)return -1;
        if(stopAsked.load() || millis()-since>=ota::fetch::quietMostMs || static_cast<int32_t>(millis()-until)>=0)return -1;
        vTaskDelay(1);
    }
}
// The network saved for sending a drive, from the card's keys file. Wiped by whoever asked, once joined.
static bool network(lookout::upload::Keys& keys) {
    if(!cardmount::gate.enter())return false;
    sending::View::Ended why=sending::View::Never;
    const bool ok=sending::snd::loadKeys(cardmount::root,true,keys,why) && keys.network();
    cardmount::gate.leave();
    return ok;
}
// One of the two files, from joining the network to leaving it. `take` is given each piece of the file in
// order, in `io`, and may say stop; `least` to `most` is how long the file may be. None: all of it was taken.
template<class Take>
static ota::Why fetchFile(bool description,uint32_t least,uint32_t most,uint32_t mostMs,uint8_t* io,Take&& take) {
    namespace net=ota::fetch;
    struct Work {net::Address at;net::Head head;char request[net::requestRoom];char first[net::headMost];};
    fetched=net::Tally{};lowBefore.store(static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    const uint32_t from=millis();
    const auto ended=[&](ota::Why why){fetched.tookMs=millis()-from;fetched.joinTries=sending::joinTries.load();fetchedWhy.store(static_cast<uint8_t>(why));fetchedWhat.store(description?1:2);return why;};
    if(!sending::air)return ended(ota::Why::NoMemory);
    auto* w=static_cast<Work*>(heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM));
    if(!w)return ended(ota::Why::NoMemory);
    auto& air=*sending::air;
    ota::Why why=ota::Why::NotFetched;
    lookout::upload::Keys keys;
#ifdef S31_BENCH_FILES_AT
    static constexpr char filesAt[]=S31_BENCH_FILES_AT;       // Bench only: the desk's own computer (bench/bench_server.h).
#else
    static constexpr auto& filesAt=net::releaseAddress;
#endif
    if(!net::fileAddress(filesAt,ota::boardManager43,description,w->at))why=ota::Why::NotFetched;
    else if(!network(keys))why=ota::Why::NoNetwork;
    else {
        const bool joined=air.join(keys,stopAsked,net::joinMostMs);
        keys.wipe();
        fetched.joinMs=millis()-from;
        if(!joined)why=ota::Why::NotJoined;
        else {
            const uint32_t until=millis()+mostMs;net::Turns turns;
            for(bool again=true;again && !stopAsked.load();) {
                again=false;
                bool open=false;
                for(unsigned tries=0;tries<net::connectTries && !open && !stopAsked.load();++tries){if(tries)++fetched.retries;open=air.open(w->at.host,net::openMostMs);}
                const size_t asking=open?net::request(w->at,w->request,sizeof w->request):0;
                if(!asking || !air.write(w->request,asking,net::openMostMs))break;
                // The answer's first lines.
                size_t have=0;net::HeadRead read=net::HeadRead::More;
                while(read==net::HeadRead::More && have<net::headMost) {
                    const int n=some(reinterpret_cast<uint8_t*>(w->first)+have,net::headMost-have,until);
                    if(n<=0)break;
                    have+=static_cast<size_t>(n);read=net::parseHead(w->first,have,w->head);
                }
                if(read!=net::HeadRead::Good)break;
                fetched.status=w->head.status;
                const net::Next next=net::after(w->head,w->at,turns,least,most);
                fetched.turns=turns.turns;
                if(next==net::Next::Turn){air.close();again=true;continue;}
                if(next!=net::Next::Body)break;
                // The file: what came with the first lines, then the rest, never more than was said.
                const uint32_t total=w->head.length,began=millis();uint32_t done=0;
                bool going=true;
                if(const size_t with=have-w->head.bodyAt) {
                    if(with>total)break;
                    for(size_t at=0;going && at<with;) {
                        const size_t count=std::min(ioBytes,with-at);
                        std::memcpy(io,w->first+w->head.bodyAt+at,count);
                        going=take(io,count);at+=count;done+=static_cast<uint32_t>(count);
                    }
                }
                while(going && done<total) {
                    const int n=some(io,std::min<size_t>(ioBytes,total-done),until);
                    if(n<=0)break;
                    going=take(io,static_cast<size_t>(n));done+=static_cast<uint32_t>(n);
                }
                fetched.bytes=done;fetched.bodyMs=millis()-began;
                if(going && done==total)why=ota::Why::None;
            }
        }
        air.leave();                                         // The connection closed, the network left, and the node link back before this returns.
    }
    keys.wipe();
    heap_caps_free(w);
    if(why!=ota::Why::None && stopAsked.load())why=ota::Why::Stopped;
    return ended(why);
}
// The release page's description, fetched and checked as the card's is, short of the image.
static void checkOnline(uint8_t* io) {
    const int64_t from=esp_timer_get_time();
    char text[ota::descriptionMost+1];size_t have=0;
    ota::Image image;
    ota::Why why=fetchFile(true,1,ota::descriptionMost,ota::fetch::descriptionMostMs,io,[&](const uint8_t* piece,size_t count) {
        if(have+count>ota::descriptionMost)return false;
        std::memcpy(text+have,piece,count);have+=count;
        return true;
    });
    if(why==ota::Why::None)why=ota::described(ota::boardManager43,slotBytes.load(),ota::keySet(lookout::boardUpdateKey),text,static_cast<int>(have),
        [](const ota::Image& described){return signedBy(described,lookout::boardUpdateKey);},image);
    checkMs.store(static_cast<uint32_t>((esp_timer_get_time()-from)/1000));
    portENTER_CRITICAL(&guard);update.found(why,image,runningReads?&running:nullptr);portEXIT_CRITICAL(&guard);
}
#endif
// The offered image into the flash's other place, read back, and made the one to start from. From the card
// or fetched: the same hashing, the same reading back.
static void apply(uint8_t* io) {
    portENTER_CRITICAL(&guard);const ota::Image image=update.image();const ota::Source source=update.source();portEXIT_CRITICAL(&guard);
    const esp_partition_t* place=esp_ota_get_next_update_partition(nullptr);
    esp_ota_handle_t handle=0;
    psa_crypto_init();
    esp_err_t error=place && place->size>=image.size?esp_ota_begin(place,OTA_WITH_SEQUENTIAL_WRITES,&handle):ESP_ERR_NOT_FOUND;   // Erased as it is written, so that it can be stopped.
    if(error!=ESP_OK){lastError.store(static_cast<uint32_t>(error));said(ota::Why::NotWritten);return;}
    // Written, and hashed on the way: what is written is the image that was signed, or nothing is made to start.
    int64_t from=esp_timer_get_time();
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    bool hashing=psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS,flashed=true,go=true;
    uint32_t bytes=0;uint8_t digest[32];size_t length=0;
    const auto take=[&](const uint8_t* piece,size_t count) {
        if(stopAsked.load())return go=false;
        if(bytes+count>image.size){bytes+=static_cast<uint32_t>(count);return false;}   // Longer than was signed: not the same, and not written.
        if(psa_hash_update(&hash,piece,count)!=PSA_SUCCESS)return hashing=false;
        if((error=esp_ota_write(handle,piece,count))!=ESP_OK)return flashed=false;
        bytes+=static_cast<uint32_t>(count);
        portENTER_CRITICAL(&guard);go=update.wrote(static_cast<uint32_t>(count),busyNow());portEXIT_CRITICAL(&guard);
        return go;
    };
    ota::Why fed=ota::Why::None;                             // Why the image did not all come, if it did not.
    if(!hashing){}
    else if(source==ota::Source::Card){uint32_t read=0;if(!readImage(io,image.size+1,read,take) && go && flashed && hashing && bytes<=image.size)fed=ota::Why::CardLost;}
#ifdef S31_SENDING
    else {fed=fetchFile(false,image.size,image.size,ota::fetch::imageMostMs,io,take);if(fed!=ota::Why::None && (bytes>image.size || !go || !flashed || !hashing))fed=ota::Why::None;}
#else
    else fed=ota::Why::NoNetwork;
#endif
    const bool same=fed==ota::Why::None && go && flashed && hashing && psa_hash_finish(&hash,digest,32,&length)==PSA_SUCCESS && length==32 && bytes==image.size && !std::memcmp(digest,image.sha256,32);
    if(!same)psa_hash_abort(&hash);
    writeMs.store(static_cast<uint32_t>((esp_timer_get_time()-from)/1000));
    if(!same) {
        esp_ota_abort(handle);
        if(!flashed)lastError.store(static_cast<uint32_t>(error));
        if(go)said(!flashed || !hashing?ota::Why::NotWritten:fed!=ota::Why::None?fed:ota::Why::NotTheSame);   // Not go: the update has said why itself, or it was stopped.
        return;
    }
    if((error=esp_ota_end(handle))!=ESP_OK){lastError.store(static_cast<uint32_t>(error));said(ota::Why::NotWritten);return;}   // Not an image this chip starts.
    said(ota::Why::None);
    // Read back from the flash, all of it.
    from=esp_timer_get_time();
    bool back=psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS;
    for(uint32_t at=0;back && at<image.size;) {
        const size_t count=std::min<size_t>(ioBytes,image.size-at);
        back=!stopAsked.load() && esp_partition_read(place,at,io,count)==ESP_OK && psa_hash_update(&hash,io,count)==PSA_SUCCESS;
        at+=static_cast<uint32_t>(count);
    }
    if(back)back=psa_hash_finish(&hash,digest,32,&length)==PSA_SUCCESS && length==32 && !std::memcmp(digest,image.sha256,32);
    else psa_hash_abort(&hash);
    readBackMs.store(static_cast<uint32_t>((esp_timer_get_time()-from)/1000));
    portENTER_CRITICAL(&guard);update.verified(back);const bool ready=update.state()==ota::Update::State::Ready;portEXIT_CRITICAL(&guard);
    if(!ready)return;
    // A recording begun, or STOP, since the last piece: nothing is made to start.
    if(recordingSeen.load() || stopAsked.load()){portENTER_CRITICAL(&guard);update.stop();portEXIT_CRITICAL(&guard);return;}
    sourceKeep(source==ota::Source::Card);                   // For the trial after the restart. Not kept: the card is asked for.
    error=esp_ota_set_boot_partition(place);
    if(error!=ESP_OK)lastError.store(static_cast<uint32_t>(error));
    portENTER_CRITICAL(&guard);update.set(error==ESP_OK);const bool going=update.state()==ota::Update::State::Restarting;portEXIT_CRITICAL(&guard);
    // Stopped in the moment between: the place that is running is the one to start from again.
    if(error==ESP_OK && !going)if(const esp_partition_t* here=esp_ota_get_running_partition())esp_ota_set_boot_partition(here);
}
static void worker(void* what) {
    const Job job=static_cast<Job>(reinterpret_cast<uintptr_t>(what));
    // On a cache line: the card's driver reads straight into it, and the flash is written straight from it.
#ifdef S31_BURST
    auto* io=reinterpret_cast<uint8_t*>(borrow::from+onlineStackBytes);       // Above the stack, on a cache line.
#else
    auto* io=static_cast<uint8_t*>(heap_caps_aligned_alloc(64,ioBytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA));
#endif
    if(!io){portENTER_CRITICAL(&guard);if(job!=Job::Apply)update.found(ota::Why::NoMemory,ota::Image{},nullptr);else update.fetched(ota::Why::NoMemory);portEXIT_CRITICAL(&guard);}
    else if(job==Job::Check)check(io);
#ifdef S31_SENDING
    else if(job==Job::CheckOnline)checkOnline(io);
#endif
    else if(job==Job::Apply)apply(io);
#ifndef S31_BURST
    heap_caps_free(io);
#endif
    stackLeft.store(uxTaskGetStackHighWaterMark(nullptr));
    working.store(false);
    vTaskDelete(nullptr);
}
// `online`: the job makes a checked connection, and wants the stack for one.
static bool give(Job job,bool online=false) {
    working.store(true);stopAsked.store(false);
#ifdef S31_BURST
    // No burst from here until the piece is given back; one in hand is over within a millisecond.
    borrow::held.store(true);vTaskDelay(pdMS_TO_TICKS(20));
    if(xTaskCreateStatic(worker,"ota",online?onlineStackBytes:stackBytes,reinterpret_cast<void*>(static_cast<uintptr_t>(job)),2,
                         reinterpret_cast<StackType_t*>(borrow::from),&borrow::taskRoom))return true;
    borrow::held.store(false);
#else
    if(xTaskCreate(worker,"ota",online?onlineStackBytes:stackBytes,reinterpret_cast<void*>(static_cast<uintptr_t>(job)),2,nullptr)==pdPASS)return true;
#endif
    working.store(false);
    return false;
}

// ---- The loop's side ----
static void line(const char* what,uint32_t now) {
    portENTER_CRITICAL(&guard);
    const auto state=update.state();const auto why=update.why();const auto than=update.than();const auto counts=update.counts();const uint8_t percent=update.percent();const ota::Stamp offered=update.image().stamp;
    portEXIT_CRITICAL(&guard);
    const bool offer=state!=ota::Update::State::Idle && state!=ota::Update::State::Checking && counts.offers;
    std::printf("S31OTA,%s,state=%u,why=%u,than=%u,percent=%u,written=%lu,total=%lu,checks=%lu,offers=%lu,applies=%lu,refusals=%lu,restarts=%lu,slot_bytes=%lu,key=%d,"
                "running=%u.%u.%u,running_reads=%d,offered=%u.%u.%u,trial=%d,well_ms=%lu,kept=%lu,went_back=%lu,check_ms=%lu,write_ms=%lu,read_back_ms=%lu,last_error=%lu,working=%d,stack_left=%lu,heap=%u,heap_low=%u\n",
                what,static_cast<unsigned>(state),static_cast<unsigned>(why),static_cast<unsigned>(than),percent,(unsigned long)counts.written,(unsigned long)counts.total,(unsigned long)counts.checks,
                (unsigned long)counts.offers,(unsigned long)counts.applies,(unsigned long)counts.refusals,(unsigned long)counts.restarts,(unsigned long)slotBytes.load(),ota::keySet(lookout::boardUpdateKey),
                running.major,running.minor,running.patch,runningReads,offer?offered.major:0u,offer?offered.minor:0u,offer?offered.patch:0u,trial.pending(),(unsigned long)trial.wellMs(now),
                (unsigned long)kept.load(),(unsigned long)wentBack.load(),(unsigned long)checkMs.load(),(unsigned long)writeMs.load(),(unsigned long)readBackMs.load(),(unsigned long)lastError.load(),
                working.load(),(unsigned long)stackLeft.load(),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}
// Once, at the start: which place this image runs from, whether it is on trial, and the room of the other place.
static void start(uint32_t now) {
    runningReads=ota::parseStamp(mark+sizeof markLead-1,running);
    const esp_partition_t* here=esp_ota_get_running_partition();
    const esp_partition_t* next=esp_ota_get_next_update_partition(nullptr);
    esp_ota_img_states_t state=ESP_OTA_IMG_UNDEFINED;
    const bool pending=here && esp_ota_get_state_partition(here,&state)==ESP_OK && state==ESP_OTA_IMG_PENDING_VERIFY;
    slotBytes.store(next && next!=here?next->size:0);
    const bool fromCard=!pending || sourceWasCard();           // An image that was fetched is kept without a card.
    trial.begin(now,pending,fromCard);onTrial.store(pending);
    // The page, beside NODE UPDATE. Without its memory the cable's words are all there is.
    if(pages::app)if(void* room=heap_caps_aligned_alloc(16,sizeof(Page),MALLOC_CAP_SPIRAM)) {
        page=new(room) Page(input,skateboard::navBarContent(Board::initialScreen));
        if(page->valid())pages::app->boardUpdate(page);else page=nullptr;
    }
    started=true;
    std::printf("S31OTA,start,places=%u,running_place=%d,image_state=%d,trial=%d,trial_card=%d,slot_bytes=%lu,key=%d,running_reads=%d,page=%d,online=%d\n",static_cast<unsigned>(esp_ota_get_app_partition_count()),
                here?static_cast<int>(here->subtype):-1,static_cast<int>(state),pending,fromCard,(unsigned long)slotBytes.load(),ota::keySet(lookout::boardUpdateKey),runningReads,page!=nullptr,
#ifdef S31_SENDING
                1
#else
                0
#endif
                );
}
// What the page says, from where the update stands. The loop's.
static void show(bool recording) {
    if(!page)return;
    using Now=Page::Now;using State=ota::Update::State;
    portENTER_CRITICAL(&guard);
    const auto state=update.state();const auto why=update.why();const auto than=update.than();const auto source=update.source();const uint8_t percent=update.percent();
    portEXIT_CRITICAL(&guard);
    Page::View view;
    std::snprintf(view.running,sizeof view.running,"%s",mark+sizeof markLead-1);
    view.card=foundCard;view.online=foundOnline;view.from=source;view.percent=percent;view.recording=recording;view.why=why;
#ifndef S31_SENDING
    view.network=false;
#endif
    switch(state) {
    case State::Checking: view.now=Now::Checking;(source==ota::Source::Card?view.card:view.online).checking=true;break;
    case State::Offered: view.now=Now::Offered;view.later=than==ota::Than::Later;break;
    case State::Fetching: view.now=Now::Fetching;break;
    case State::Verifying: case State::Ready: view.now=Now::Verifying;break;
    case State::Restarting: view.now=Now::Restarting;break;
    case State::Refused: view.now=Now::Refused;break;
    default: view.now=trial.pending()?Now::OnTrial:kept.load()?Now::Kept:Now::Idle;break;
    }
    page->view(view);
    // Held while anything is in hand, and brought back if another page was reached first: as NODE UPDATE's is.
    const bool held=Page::inHand(view.now);
    pages::app->holdBoardUpdate(held);
    if(held && !pages::app->onBoardUpdate())pages::app->showBoardUpdate();
}
// Every turn of the loop. `screen`: the first frame is on the glass. `carded`: a card is in now. `link`: the node link is listening.
static void step(uint32_t now,bool screen,bool carded,bool link,const ota::Busy& doing) {
    if(!started)return;
    recordingSeen.store(doing.recording);
    // The image on trial: kept, or given up.
    switch(trial.step(now,screen,carded,link)) {
    case ota::Trial::Do::Keep: {
        const esp_err_t error=esp_ota_mark_app_valid_cancel_rollback();
        onTrial.store(false);kept.fetch_add(1);
        std::printf("S31OTA,kept,done=%d\n",error==ESP_OK);
        break;
    }
    case ota::Trial::Do::GoBack:
        wentBack.fetch_add(1);
        std::printf("S31OTA,giving_up,screen=%d,card=%d,link=%d\n",screen,carded,link);
        std::fflush(stdout);
        esp_ota_mark_app_invalid_rollback_and_reboot();      // Does not come back if there is an image to go back to.
        onTrial.store(false);
        break;
    default: break;
    }
    ota::Busy busy=doing;busy.onTrial=onTrial.load();
    static bool wasWorking=false,restartDue=false,looking=false;static uint32_t toldAt=0;
    auto word=static_cast<ota::Word>(asked.exchange(0));
    if(const ota::Word tap=tapped();word==ota::Word::Nothing)word=tap;      // The cable's word first; a tap in the same turn is let go.
    switch(word) {
    case ota::Word::Status: line("status",now);break;
    case ota::Word::Stop:
        if(working.load())stopAsked.store(true);             // The worker ends at its next piece, and the update is told there.
        portENTER_CRITICAL(&guard);update.stop();portEXIT_CRITICAL(&guard);
        line("stop",now);
        break;
    case ota::Word::Check: case ota::Word::CheckOnline: {
        const bool online=word==ota::Word::CheckOnline;
        bool begun=false;
        if(!working.load()){portENTER_CRITICAL(&guard);begun=update.check(busy,online?ota::Source::Online:ota::Source::Card);portEXIT_CRITICAL(&guard);}
        ota::Why none=ota::Why::None;                        // Why no worker was given the look.
#ifndef S31_SENDING
        if(begun && online)none=ota::Why::NoNetwork;         // This build has no way to a network.
#endif
        if(begun && none==ota::Why::None && !give(online?Job::CheckOnline:Job::Check,online))none=ota::Why::NoMemory;
        if(begun && none!=ota::Why::None) {
            portENTER_CRITICAL(&guard);update.found(none,ota::Image{},nullptr);portEXIT_CRITICAL(&guard);
            Page::Found& found=online?foundOnline:foundCard;found=Page::Found{};found.looked=true;found.why=none;
        }
        looking=begun && none==ota::Why::None;
        line(online?"check_online":"check",now);
        break;
    }
    case ota::Word::Apply: case ota::Word::ApplyNotLater: {
        ota::Why why=ota::Why::None;bool begun=false;
        bool online=false;
        if(!working.load()){portENTER_CRITICAL(&guard);why=update.apply(busy,word==ota::Word::ApplyNotLater);begun=why==ota::Why::None;online=update.source()==ota::Source::Online;portEXIT_CRITICAL(&guard);}
        if(begun && !give(Job::Apply,online)){portENTER_CRITICAL(&guard);update.fetched(ota::Why::NoMemory);portEXIT_CRITICAL(&guard);}
        line("apply",now);
        break;
    }
    default: break;
    }
    const bool nowWorking=working.load();
#ifdef S31_BURST
    // The lent piece given back a second after the worker ended (the idle task has let go of it by then), every
    // word the marker again so that the bursts' look finds it as it left it.
    {static uint32_t endedAt=0;
     if(wasWorking && !nowWorking)endedAt=now|1u;
     if(endedAt && !nowWorking && now-endedAt>=1000) {
        auto* words=reinterpret_cast<volatile uint32_t*>(borrow::from);
        for(uint32_t i=0;i<borrow::bytes/4u;++i)words[i]=borrow::markerWord;
        borrow::held.store(false);endedAt=0;}
     if(nowWorking)endedAt=0;}
#endif
    if(nowWorking && now-toldAt>=2000){toldAt=now;line("working",now);}
    if(wasWorking && !nowWorking) {
        // One line for a fetch, whatever came of it: what the bench reads to measure the radio's settings.
        if(const uint8_t what=fetchedWhat.exchange(0)) {
            std::printf("S31OTAFETCH,what=%u,why=%u,http=%d,bytes=%lu,join_ms=%lu,body_ms=%lu,took_ms=%lu,turns=%lu,retries=%lu,join_tries=%lu,join_reason=%lu,heap_low_before=%lu,heap_low=%u,ampdu_rx=%d,stack_left=%lu\n",
                        what,static_cast<unsigned>(fetchedWhy.load()),fetched.status,(unsigned long)fetched.bytes,(unsigned long)fetched.joinMs,(unsigned long)fetched.bodyMs,(unsigned long)fetched.tookMs,
                        (unsigned long)fetched.turns,(unsigned long)fetched.retries,(unsigned long)fetched.joinTries,
#ifdef S31_SENDING
                        (unsigned long)sending::lastReason.load(),
#else
                        0ul,
#endif
                        (unsigned long)lowBefore.load(),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
#ifdef CONFIG_ESP_WIFI_AMPDU_RX_ENABLED
                        1,
#else
                        0,
#endif
                        (unsigned long)stackLeft.load());
        }
        // A look is over: what that place held, for its row on the page.
        if(looking) {
            looking=false;
            portENTER_CRITICAL(&guard);
            const auto state=update.state();const auto why=update.why();const auto than=update.than();const auto source=update.source();const ota::Stamp offered=update.image().stamp;
            portEXIT_CRITICAL(&guard);
            Page::Found found;found.looked=true;
            if(state==ota::Update::State::Offered){found.stamp=offered;found.than=than;}
            else {found.why=state==ota::Update::State::Refused?why:ota::Why::Stopped;if(why==ota::Why::UpToDate)found.stamp=running;}
            (source==ota::Source::Card?foundCard:foundOnline)=found;
        }
        line("ended",now);
        portENTER_CRITICAL(&guard);const bool restart=update.state()==ota::Update::State::Restarting;portEXIT_CRITICAL(&guard);
        if(restart)restartDue=true;
    }
    wasWorking=nowWorking;
    show(doing.recording);
    // The new place is the one to start from. The restart waits for whatever the board is in the middle of.
    if(restartDue && !doing.recording && !doing.nodesUpdating && !doing.sending) {
        std::printf("S31OTA,restarting\n");std::fflush(stdout);vTaskDelay(pdMS_TO_TICKS(300));restartWhole();
    }
}
}
