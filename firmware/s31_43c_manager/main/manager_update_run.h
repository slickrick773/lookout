// The nodes this board manages given a new image over the air, as a handheld gives one (docs/NODE_UPDATES.md).
// Whose turn it is and what a description says are the handheld's own (src/node_update_plan.h); the page is
// the handheld's (src/node_update_app.h), opened by UPDATE on NODES; what is checked, answered, counted and
// when a run ends are src/manager_update.h, tested at the desk; the access point and the serving are
// Skateboard's platform/esp32-s31/node_update_host.h. This reads the card, starts and stops the radio's part
// and passes words between the node link, the run and the page. Included by manager.cpp, whose radio, dealing
// and pages it uses.
//
// WHERE IT DIFFERS FROM THE HANDHELD. A handheld restarts to update and restarts again to go back. This board
// stays up: START checks the card while it goes on managing, and only with a good image in hand does it stop
// managing, raise the access point beside the node link on the meeting channel, and offer each node its image
// in turn. While that runs the board does nothing else with a frame: no dealing, nothing listed, nothing
// recorded, its own Bluetooth listening stopped. STOP, no node left to update, five minutes with no node at
// all, or half an hour takes the access point down and the board manages again. The page is held while it
// runs, as on the handheld.
//
// An image is offered only if its description reads, the image beside it is the size and the SHA-256 the
// description says, and the signature is the key's whose public half this build carries
// (src/node_update_key.h). The files are the handheld's, in the card's top folder.
//
// The card is read and the image served by a task of its own, never by the loop that draws; its buffer and
// its stack are in external memory. The cable gets counts, builds and steps only: never a node's address,
// nor the network's name or passphrase, which are made at random for each run and kept nowhere.
#pragma once
#include "manager_update.h"
#include "node_update_key.h"
#include "esp32-s31/node_update_host.h"
#include <cerrno>
#include <esp_random.h>
#include <freertos/idf_additions.h>
#include <psa/crypto.h>

namespace nodeupdate {
namespace upd=lookout::manager::update;
namespace plan=lookout::nodeupdate;
using Host=skateboard::platform::esp32s31::NodeUpdateHost;
using UpdatePage=lookout::NodeUpdateApp;
using View=UpdatePage::View;
static constexpr size_t ioBytes=16384;
static constexpr uint32_t stackBytes=12288;

static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;      // Around `session`: the radio's task and the loop both speak to it.
static upd::Session session;
static plan::Image image[plan::boardCount];
static std::atomic<uint8_t> found[plan::boardCount];         // An UpdatePage::Image for each board.
static std::atomic<uint32_t> checkAsked{0},checkDone{0};
// quiet: the board has stopped managing and every frame is this run's or nobody's. offering: Hellos are answered.
static std::atomic<bool> cardThere{false},quiet{false},offering{false},hostUp{false},stopping{false},inServe{false};
static std::atomic<uint8_t> servingBoard{0};
static std::atomic<uint32_t> served{0},connections{0},whole{0},bytesServed{0};
static char networkName[upd::networkRoom],passphrase[upd::passphraseRoom];
static uint8_t* io=nullptr;static TaskHandle_t workerTask=nullptr;

// ---- The node link's side: in the radio's task, quick, and nothing that waits ----
// True while the board is updating: the frame was this run's or nobody's, and nothing else is to take it.
static bool taking(const uint8_t* frame,size_t length) {
    if(!quiet.load(std::memory_order_relaxed))return false;
    if(!offering.load(std::memory_order_relaxed))return true;
    const uint32_t now=millis();
    portENTER_CRITICAL(&guard);const upd::Session::Answer answer=session.take(frame,length,now);portEXIT_CRITICAL(&guard);
    if(!answer.hello)return true;
    uint8_t out[nodelink::maxFrame];bool assigned=false,offered=false;
    if(const size_t size=session.assign(out,sizeof out,answer))assigned=Radio::send(out,size);
    if(answer.offer) {
        servingBoard.store(answer.image.board);
        if(const size_t size=session.offer(out,sizeof out,answer))offered=Radio::send(out,size);
    }
    portENTER_CRITICAL(&guard);session.sent(answer,assigned,offered);portEXIT_CRITICAL(&guard);
    return true;
}

// ---- The worker's side: the card, then the serving ----
static void cardPath(char* out,size_t room,uint8_t board,bool description) {
    char name[32];
    if(description)plan::descriptionPath(name,sizeof name,board);else plan::imagePath(name,sizeof name,board);
    std::snprintf(out,room,"/card%s",name);
}
// This task is not the card's own: it comes in by the card's gate for each use (manager_mount_run.h), so that
// the card is never unmounted under a read, and uses no file across two mounts.
static int readDescription(uint8_t board,char* text,size_t room,int& error) {
    char path[48];cardPath(path,sizeof path,board,true);
    if(!cardmount::gate.enter()){error=ENODEV;return -1;}
    const int file=open(path,O_RDONLY);
    if(file<0){error=errno;cardmount::gate.leave();return -1;}
    size_t have=0;
    while(have<room){const ssize_t n=read(file,text+have,room-have);if(n<=0)break;have+=static_cast<size_t>(n);}
    close(file);
    cardmount::gate.leave();
    return static_cast<int>(have);
}
// The image read through, at most `most` bytes of it: how long it was found to be, and its SHA-256.
static bool hashImage(uint8_t board,uint32_t most,uint32_t& bytes,uint8_t digest[32],int& error) {
    char path[48];cardPath(path,sizeof path,board,false);
    if(!cardmount::gate.enter()){error=ENODEV;return false;}
    const int file=open(path,O_RDONLY);
    if(file<0){error=errno;cardmount::gate.leave();return false;}
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    bool ok=psa_crypto_init()==PSA_SUCCESS && psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS;
    uint32_t at=0;
    while(ok && at<most) {
        const ssize_t n=read(file,io,std::min<size_t>(ioBytes,most-at));
        if(n<0){error=errno;ok=false;break;}
        if(!n)break;
        ok=psa_hash_update(&hash,io,static_cast<size_t>(n))==PSA_SUCCESS;at+=static_cast<uint32_t>(n);
    }
    close(file);
    cardmount::gate.leave();
    size_t length=0;
    if(ok)ok=psa_hash_finish(&hash,digest,32,&length)==PSA_SUCCESS && length==32;
    else psa_hash_abort(&hash);
    bytes=at;
    return ok;
}
// The image being served, opened at a node's first piece and read on from where it is.
// `card`: which card (the count of mounts) the file was opened on. After another mount its number may be another file's: it is forgotten, not closed.
struct Reading {int file=-1;uint8_t board=0;uint32_t at=0,card=0;};
static int readImage(void* context,uint32_t offset,uint8_t* out,size_t room) {
    auto& r=*static_cast<Reading*>(context);
    if(!cardmount::gate.enter())return -1;
    if(r.file>=0 && r.card!=cardmount::gate.generation())r.file=-1;
    if(r.file<0) {
        char path[48];cardPath(path,sizeof path,r.board,false);
        r.file=open(path,O_RDONLY);r.at=0;r.card=cardmount::gate.generation();
        if(r.file<0){cardmount::gate.leave();return -1;}
    }
    ssize_t n=-1;
    if(offset==r.at || lseek(r.file,static_cast<off_t>(offset),SEEK_SET)>=0){r.at=offset;n=read(r.file,out,room);}
    if(n>0)r.at+=static_cast<uint32_t>(n);
    cardmount::gate.leave();
    return static_cast<int>(n);
}
static void doneReading(Reading& r) {
    if(r.file>=0 && cardmount::gate.enter()){if(r.card==cardmount::gate.generation())close(r.file);cardmount::gate.leave();}
    r.file=-1;
}
static void worker(void*) {
    Reading reading;
    for(;;) {
        const uint32_t asked=checkAsked.load();
        if(checkDone.load()!=asked) {
            for(uint8_t board=1;board<=plan::boardCount;++board) {
                const int64_t from=esp_timer_get_time();
                int error=0;plan::Image described;
                UpdatePage::Image state=UpdatePage::Image::None;
                if(cardThere.load())state=upd::check(board,
                    [&](char* text,size_t room){return readDescription(board,text,room,error);},
                    [](const nodelink::Offer& offer){return Host::signedBy(offer,lookout::nodeUpdateKey);},
                    [&](uint32_t most,uint32_t& bytes,uint8_t digest[32]){return hashImage(board,most,bytes,digest,error);},
                    described);
                const bool good=state==UpdatePage::Image::Good;
                if(good)image[board-1]=described;
                found[board-1].store(static_cast<uint8_t>(state));
                // errno 2 is no such file: the ordinary word for a board the card holds nothing for.
                std::printf("S31UPDATE,image,board=%u,found=%u,build=%u,bytes=%lu,check_ms=%lu,errno=%d\n",board,static_cast<unsigned>(state),good?described.build:0,
                            static_cast<unsigned long>(good?described.size:0),static_cast<unsigned long>((esp_timer_get_time()-from)/1000),error);
            }
            checkDone.store(asked);
            continue;
        }
        if(!hostUp.load() || stopping.load()){ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(stopping.load()?20:1000));continue;}
        const uint8_t board=servingBoard.load();
        if(!board){vTaskDelay(pdMS_TO_TICKS(100));continue;}
        // Said before looking again, so that the loop, which says `stopping` and then waits for this to be
        // false, never takes the access point down under a serve() that has begun.
        inServe.store(true);
        if(hostUp.load() && !stopping.load()) {
            const int64_t from=esp_timer_get_time();
            reading=Reading{};reading.board=board;
            const Host::Served result=Host::serve(image[board-1].size,readImage,&reading,io,ioBytes,served,500,&stopping);
            doneReading(reading);
            if(result!=Host::Served::Nobody) {
                connections.fetch_add(1);bytesServed.fetch_add(served.load());
                if(result==Host::Served::Whole)whole.fetch_add(1);
                std::printf("S31UPDATE,served,board=%u,result=%u,bytes=%lu,ms=%lu,stack_left=%u\n",board,static_cast<unsigned>(result),static_cast<unsigned long>(served.load()),
                            static_cast<unsigned long>((esp_timer_get_time()-from)/1000),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
            }
        }
        inServe.store(false);
    }
}
// Made at the first START, so a board that never updates has neither the task nor its buffer.
static bool startWorker() {
    if(!io)io=static_cast<uint8_t*>(heap_caps_aligned_alloc(4096,ioBytes,MALLOC_CAP_SPIRAM));   // On a page's edge: the card's driver reads straight into it.
    if(io && !workerTask && xTaskCreateWithCaps(worker,"nodeupdate",stackBytes,nullptr,2,&workerTask,MALLOC_CAP_SPIRAM)!=pdPASS)workerTask=nullptr;
    return io && workerTask;
}

// ---- The loop's side ----
// A recording is on: one a handheld followed says it is making, or this board's own file open.
static bool recordingNow(uint32_t now) {
    const auto& h=page.heard();
    bool on=h.any() && h.sinceMs(now)<lookout::manager::Heard::otherFreshMs && (h.last().marks&nodelink::Recording);
#ifdef S31_RECORD
    on=on || rec::isOpen.load();
#endif
    return on;
}
static void countsLine(const View& view,const upd::Tally& t,uint32_t turnedAway) {
    const auto& c=view.counts;
    const auto build=[&](size_t b){return found[b].load()==static_cast<uint8_t>(UpdatePage::Image::Good)?static_cast<unsigned>(image[b].build):0u;};
    std::printf("S31UPDATE,now=%u,heard=%u,kept=%u,current=%u,to_do=%u,too_old=%u,no_image=%u,failed=%u,last_failure=%u,percent=%u,hellos=%lu,offers=%lu,offers_refused=%lu,assigns_refused=%lu,"
                "words=%lu,taken=%lu,fetched=%lu,said_kept=%lu,went_back=%lu,wrong_board=%lu,not_newer=%lu,bad_signature=%lu,too_large=%lu,not_joined=%lu,not_fetched=%lu,not_the_same=%lu,"
                "not_written=%lu,connections=%lu,whole=%lu,bytes_served=%lu,joined=%u,turned_away=%lu,xiao_build=%u,dongle_build=%u,s31_build=%u,heap=%u,heap_low=%u\n",
                static_cast<unsigned>(view.now),c.heard,c.kept,c.current,c.toDo,c.tooOld,c.noImage,c.failed,view.lastFailure,view.percent,
                (unsigned long)t.hellos,(unsigned long)t.offers,(unsigned long)t.offersRefused,(unsigned long)t.assignsRefused,(unsigned long)t.words,(unsigned long)t.taken,
                (unsigned long)t.fetched,(unsigned long)t.kept,(unsigned long)t.wentBack,(unsigned long)t.wrongBoard,(unsigned long)t.notNewer,(unsigned long)t.badSignature,
                (unsigned long)t.tooLarge,(unsigned long)t.notJoined,(unsigned long)t.notFetched,(unsigned long)t.notTheSame,(unsigned long)t.notWritten,
                (unsigned long)connections.load(),(unsigned long)whole.load(),(unsigned long)bytesServed.load(),hostUp.load()?Host::joined():0u,(unsigned long)turnedAway,
                build(0),build(1),build(2),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}
// Every turn of the loop. `carded`: a card is in now.
static void step(uint32_t now,bool carded) {
    enum class Stage : uint8_t {Idle,Checking,Running,Leaving,Shown};
    static Stage stage=Stage::Idle;
    static uint32_t startAsked=0,stopAsked=0,shownAt=0,toldAt=0;static View shown;static bool first=true;
    static upd::Ending ending;static const char* leaving="";static bool showAfter=false;
    auto& app=*pages::app;
    const bool start=app.nodeUpdate().wantsStart()!=startAsked,stop=app.nodeUpdate().wantsStop()!=stopAsked;
    startAsked=app.nodeUpdate().wantsStart();stopAsked=app.nodeUpdate().wantsStop();
    const auto show=[&](const View& view){if(first || !upd::same(view,shown)){first=false;shown=view;app.nodeUpdateView(view);}};
    const auto images=[&](View& view) {
        for(size_t b=0;b<plan::boardCount;++b){view.image[b]=static_cast<UpdatePage::Image>(found[b].load());view.build[b]=view.image[b]==UpdatePage::Image::Good?image[b].build:0;}
    };
    // The run is over with something to say: the board is managing, and the page says what came of it until OK.
    const auto over=[&](UpdatePage::Now what,const char* why) {
        View view=shown;view.running=true;view.stays=true;view.over=true;view.recording=false;view.percent=0;images(view);
        if(what!=UpdatePage::Now::AllDone)view.now=what;
        app.holdNodeUpdate(false);show(view);stage=Stage::Shown;
        std::printf("S31UPDATE,back=%s\n",why);
    };
    switch(stage) {
    case Stage::Idle: {
        View view;view.stays=true;view.recording=recordingNow(now);
        if(!start || view.recording){show(view);return;}
        for(auto& f:found)f.store(static_cast<uint8_t>(UpdatePage::Image::Checking));
        cardThere.store(carded);
        const bool made=startWorker();
        std::printf("S31UPDATE,start,worker=%d,card=%d,heap=%u\n",made,carded,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
        if(!made){show(view);return;}
        app.showNodeUpdate();app.holdNodeUpdate(true);
        view.running=true;images(view);show(view);
        checkAsked.fetch_add(1);xTaskNotifyGive(workerTask);
        stage=Stage::Checking;
        return;
    }
    case Stage::Checking: {
        if(!app.onNodeUpdate())app.showNodeUpdate();
        if(stop){app.holdNodeUpdate(false);stage=Stage::Idle;std::printf("S31UPDATE,back=stopped_checking\n");return;}
        if(checkDone.load()!=checkAsked.load())return;
        View view;view.running=true;view.stays=true;images(view);
        const auto good=[](size_t b){return found[b].load()==static_cast<uint8_t>(UpdatePage::Image::Good)?&image[b]:nullptr;};
        if(!good(0) && !good(1) && !good(2)){shown=view;over(carded?UpdatePage::Now::NoImages:UpdatePage::Now::NoCard,carded?"no_images":"no_card");return;}
        // A recording begun while the card was read: it is not cut short for this.
        if(recordingNow(now)){app.holdNodeUpdate(false);stage=Stage::Idle;std::printf("S31UPDATE,back=recording\n");return;}
        // Only now does the board stop managing.
        upd::makeNetwork(networkName,passphrase,esp_random);
        portENTER_CRITICAL(&dealGuard);const size_t expected=deal->live(now);portEXIT_CRITICAL(&dealGuard);
        portENTER_CRITICAL(&guard);session.begin(network,good(0),good(1),good(2),networkName,passphrase);portEXIT_CRITICAL(&guard);
        served.store(0);connections.store(0);whole.store(0);bytesServed.store(0);servingBoard.store(0);stopping.store(false);
        quiet.store(true);
        const bool host=Host::begin(networkName,passphrase,nodelink::reportChannel,upd::port);
        std::printf("S31UPDATE,radio,access_point=%d,managed=%u,heap=%u,heap_low=%u\n",host,static_cast<unsigned>(expected),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                    static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
        if(!host) {
            const bool back=Host::end(nodelink::reportChannel);
            quiet.store(false);
            std::memset(networkName,0,sizeof networkName);std::memset(passphrase,0,sizeof passphrase);
            std::printf("S31UPDATE,radio_back=%d\n",back);
            shown=view;over(UpdatePage::Now::NoRadio,"no_radio");
            return;
        }
        hostUp.store(true);offering.store(true);xTaskNotifyGive(workerTask);
        ending.began(now,expected);
        view.now=UpdatePage::Now::Waiting;show(view);
        shownAt=toldAt=now;stage=Stage::Running;
        return;
    }
    case Stage::Running: {
        if(!app.onNodeUpdate())app.showNodeUpdate();           // Only this page while updating: any other looks like a board with no nodes.
        if(!stop && now-shownAt<500)return;
        shownAt=now;
        View view;view.running=true;view.stays=true;images(view);
        portENTER_CRITICAL(&guard);session.tick(now);session.fill(view);const upd::Tally tally=session.tally();const uint32_t turnedAway=session.run().turnedAway();portEXIT_CRITICAL(&guard);
        const uint8_t board=servingBoard.load();const uint32_t size=board?image[board-1].size:0;
        view.percent=view.now==UpdatePage::Now::Fetching && size?static_cast<uint8_t>(std::min<uint64_t>(100,100ull*served.load()/size)):0;
        // What the header says of nodes is the dealing's, which hears none of them meanwhile.
        portENTER_CRITICAL(&dealGuard);liveNow.store(static_cast<uint32_t>(deal->live(now)),std::memory_order_relaxed);sweepNow.store(static_cast<uint32_t>(deal->sweeping(now)),std::memory_order_relaxed);blueNow.store(static_cast<uint32_t>(deal->bluetooth(now)),std::memory_order_relaxed);portEXIT_CRITICAL(&dealGuard);
        show(view);
        const upd::Ending::Why why=stop?upd::Ending::Why::No:ending.step(view.counts,now);
        if(stop || why!=upd::Ending::Why::No || now-toldAt>=10000){toldAt=now;countsLine(view,tally,turnedAway);}
        if(!stop && why==upd::Ending::Why::No)return;
        leaving=stop?"stopped":why==upd::Ending::Why::Done?"done":why==upd::Ending::Why::NoNodes?"no_nodes":"too_long";
        showAfter=!stop && why==upd::Ending::Why::Done;
        offering.store(false);stopping.store(true);xTaskNotifyGive(workerTask);
        stage=Stage::Leaving;
        return;
    }
    case Stage::Leaving: {
        if(!app.onNodeUpdate())app.showNodeUpdate();
        if(inServe.load())return;                              // A piece on its way to a node: the serving ends at the next one.
        hostUp.store(false);
        const bool back=Host::end(nodelink::reportChannel);
        quiet.store(false);stopping.store(false);
        std::memset(networkName,0,sizeof networkName);std::memset(passphrase,0,sizeof passphrase);
        std::printf("S31UPDATE,radio_back=%d,heap=%u,heap_low=%u\n",back,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                    static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
        if(showAfter){over(UpdatePage::Now::AllDone,leaving);return;}
        app.holdNodeUpdate(false);stage=Stage::Idle;
        std::printf("S31UPDATE,back=%s\n",leaving);
        return;
    }
    case Stage::Shown:
        if(stop || start)stage=Stage::Idle;                    // OK: the first page again.
        return;
    }
}
}
