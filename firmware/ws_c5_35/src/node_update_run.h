// The radio nodes given a new image over the air, on the board. What is on the card and whose
// turn it is are src/node_update_plan.h, tested at the desk; the access point and the serving
// are Skateboard's platform/esp32-c5/node_update_host.h. This reads the card, starts the radio
// and passes words between the node link, the plan and the page. docs/NODE_UPDATES.md is how
// to use it. Included by main.cpp after upload_run.h, whose way of asking the card task it uses.
//
// WHERE THE IMAGES ARE. In the firmware's own flash, in the part named `nodes` (src/node_pack.h,
// filled by tools/node_pack.py), and on the card. Each is checked the same way; of two good
// images for a board the later build is offered, and the firmware's when they are the same, so
// a card is needed only for a build later than the handheld came with. A board whose flash has
// no such part, or nothing in it, uses the card as before.
//
// NODE-UPDATE MODE. Like sending recordings, this is done by a board that has restarted to do
// nothing else: START on the page sets a mark in memory a restart keeps and restarts. A board
// that starts with the mark set clears it before anything else, starts no scan and no
// Bluetooth, opens the page, checks the images on the card, brings up the node link beside an
// access point on the meeting channel, and offers each node its image in turn. STOP, or half
// an hour, restarts into Lookout.
//
// An image is offered only if its description reads, the image beside it is the size and the
// SHA-256 the description says, and the signature is the key's whose public half this build
// carries. A node checks the same for itself; this is so that a bad copy, on the card or in the
// flash, is found before any node is asked to fetch it.
//
// The serial port gets counts, builds and steps only: never a node's address, nor the
// network's name or passphrase, which are made at random for each run and kept nowhere.
#pragma once
#include "node_pack.h"
#include "node_update_app.h"
#include "node_update_key.h"
#include "esp32-c5/node_update.h"
#include "esp32-c5/node_update_host.h"
#include <esp_random.h>
#include <mbedtls/sha256.h>

namespace nodeupdate {
namespace plan=lookout::nodeupdate;
namespace pack=lookout::nodepack;
namespace link=skateboard::core::nodelink;
using Page=lookout::NodeUpdateApp;
using View=Page::View;
static constexpr uint32_t markSet=0x4E555044;
static constexpr uint16_t port=8011;
static constexpr size_t ioBytes=16384;
static RTC_NOINIT_ATTR uint32_t bootMark;
static bool takeBootFlag() {const bool wanted=bootMark==markSet;bootMark=0;return wanted;}

static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;      // Around `run`: the Wi-Fi task and the UI loop both speak to it.
static plan::Run run;
static plan::Image image[plan::boardCount];
static std::atomic<uint8_t> found[plan::boardCount];         // A Page::Image for each board: of the one offered, or of the one the page speaks of.
static std::atomic<uint8_t> from[plan::boardCount];          // A pack::From for each board: which of the two `found` and `image` are of.
static std::atomic<uint8_t> otherFound[plan::boardCount];    // A Page::Image for the other of the two.
static uint16_t otherBuild[plan::boardCount];
static uint8_t* packHead=nullptr;                            // The first sector of the firmware's own images, in external memory; the worker's alone.
static pack::Pack carried;
static std::atomic<bool> packThere{false};                   // The flash has the part and the part holds a pack.
static std::atomic<bool> checked{false},cardThere{false},hostUp{false},stopping{false};
static std::atomic<uint8_t> servingBoard{0};
static std::atomic<uint32_t> served{0};
static std::atomic<uint32_t> hellos{0},offers{0},words{0},connections{0},whole{0};
static char networkName[16],passphrase[20];
static uint8_t* io=nullptr;

// ---- The firmware's own images ----
// The `nodes` part of the flash, read a piece at a time and never mapped whole. The worker's stack
// is in external memory, and by this firmware's rule (see the access point below) what reaches the
// flash driver is called from a task whose stack is internal: so each stretch is asked of the card
// task, as a card's file is (uploads::Op::Part, upload_run.h). Only the first sector is kept, for
// what is where and the descriptions. A table with no such part, a part that would not read, and a
// part that holds anything but a pack (blank, or another product's program left there) all leave
// packThere false, and the card is used alone.
static int partBytes(uint32_t at,uint8_t* out,size_t bytes) {return uploads::card(uploads::Op::Part,pack::partitionName,at,out,bytes);}
static void readPack() {
    const int room=uploads::card(uploads::Op::Part,pack::partitionName);
    auto* head=room>=static_cast<int>(pack::headBytes)?static_cast<uint8_t*>(heap_caps_malloc(pack::headBytes,MALLOC_CAP_SPIRAM)):nullptr;
    const bool got=head && partBytes(0,head,pack::headBytes)==static_cast<int>(pack::headBytes);
    const bool good=got && pack::read(head,pack::headBytes,static_cast<uint32_t>(room),carried);
    if(good){packHead=head;packThere.store(true);}
    else heap_caps_free(head);
    Serial.printf("NODEUPDATE,firmware_images,part=%d,read=%d,pack=%d,images=%u,bytes=%lu\n",room>0,got,good,good?carried.count:0,static_cast<unsigned long>(good?carried.bytes:0));
}

// ---- The worker's side: the firmware's images and the card's, then the serving ----
// A board's image, in the firmware or on the card, from `offset`: how many bytes, nought at its end, less for none.
static int imageBytes(bool firmware,uint8_t board,uint32_t offset,uint8_t* out,size_t room) {
    if(!firmware){char path[32];plan::imagePath(path,sizeof path,board);return uploads::card(uploads::Op::Plain,path,offset,out,room);}
    const pack::Entry* entry=packHead?carried.of(board):nullptr;
    if(!entry)return -1;
    const size_t n=pack::take(*entry,offset,room);
    if(n && partBytes(entry->imageAt+offset,out,n)!=static_cast<int>(n))return -1;
    return static_cast<int>(n);
}
// Its description, whole: how many bytes, or less than nought for none.
static int descriptionText(bool firmware,uint8_t board,char* out,size_t room) {
    if(!firmware){char path[32];plan::descriptionPath(path,sizeof path,board);return uploads::card(uploads::Op::Plain,path,0,out,room);}
    const pack::Entry* entry=packHead?carried.of(board):nullptr;
    if(!entry || entry->textBytes>room)return -1;
    memcpy(out,packHead+entry->textAt,entry->textBytes);
    return entry->textBytes;
}
static int readImage(void*,uint32_t offset,uint8_t* out,size_t room) {
    const uint8_t board=servingBoard.load();
    return imageBytes(from[board-1].load()==static_cast<uint8_t>(pack::From::Firmware),board,offset,out,room);
}
static Page::Image check(bool firmware,uint8_t board,plan::Image& out) {
    char text[1024];
    const int n=descriptionText(firmware,board,text,sizeof text);
    if(n<0)return Page::Image::None;
    plan::Image described;
    if(!plan::parseDescription(text,static_cast<size_t>(n),described) || described.board!=board)return Page::Image::BadFile;
    Page::Image state=Page::Image::Good;
    if(!c5::NodeUpdate::signedBy(described.offer(port,"-",""),lookout::nodeUpdateKey))state=Page::Image::NotSigned;
    // The image itself, read through: its length and its SHA-256.
    mbedtls_sha256_context hash;mbedtls_sha256_init(&hash);mbedtls_sha256_starts(&hash,0);
    uint32_t at=0;bool readable=true;
    while(at<=described.size) {
        const int got=imageBytes(firmware,board,at,io,ioBytes);
        if(got<0){readable=false;break;}
        if(!got)break;
        mbedtls_sha256_update(&hash,io,static_cast<size_t>(got));at+=static_cast<uint32_t>(got);
    }
    uint8_t digest[32];mbedtls_sha256_finish(&hash,digest);mbedtls_sha256_free(&hash);
    if(!readable || !at)return Page::Image::BadFile;
    if(state==Page::Image::Good && (at!=described.size || memcmp(digest,described.sha256,32)))state=Page::Image::NotTheSame;
#ifdef LOOKOUT_NODE_UPDATE_BENCH_UNCHECKED
    // Bench only: offered whatever this found, so that what refuses a bad image is the node.
    if(state==Page::Image::NotSigned || state==Page::Image::NotTheSame){out=described;Serial.printf("NODEUPDATE,unchecked=1,board=%u,firmware=%d,found=%u\n",board,firmware,static_cast<unsigned>(state));return Page::Image::Good;}
#endif
    if(state==Page::Image::Good)out=described;
    return state;
}
static void worker(void*) {
    readPack();
    const uint32_t began=millis();
    // Nothing else reaches for the card in this start: asking for a file is what mounts it. A
    // little patience before saying there is none.
    while(!matchlog::cardMounted.load() && millis()-began<8000) {
        char path[40],one;
        plan::descriptionPath(path,sizeof path,1);
        uploads::card(uploads::Op::Plain,path,0,&one,0);
        if(!matchlog::cardMounted.load())vTaskDelay(pdMS_TO_TICKS(500));
    }
    cardThere.store(matchlog::cardMounted.load());
    for(uint8_t board=1;board<=plan::boardCount;++board) {
        const uint32_t began=millis();
        // Both are checked whole, then one is chosen (src/node_pack.h): the later build, the firmware's when they are the same.
        plan::Image onCard,inFirmware;
        const Page::Image card=cardThere.load()?check(false,board,onCard):Page::Image::None;
        const Page::Image firmware=packHead?check(true,board,inFirmware):Page::Image::None;
        const auto good=[](Page::Image state){return state==Page::Image::Good;};
        const pack::From offered=pack::choose(good(card),onCard.build,good(firmware),inFirmware.build);
        const pack::From told=pack::shown(offered,card!=Page::Image::None,firmware!=Page::Image::None);
        const bool fromFirmware=told==pack::From::Firmware;
        const Page::Image state=fromFirmware?firmware:card,other=fromFirmware?card:firmware;
        if(good(state))image[board-1]=fromFirmware?inFirmware:onCard;
        otherBuild[board-1]=good(other)?(fromFirmware?onCard:inFirmware).build:0;
        from[board-1].store(static_cast<uint8_t>(told));otherFound[board-1].store(static_cast<uint8_t>(other));
        found[board-1].store(static_cast<uint8_t>(state));
        Serial.printf("NODEUPDATE,image,board=%u,found=%u,build=%u,bytes=%lu,from=%u,card=%u,firmware=%u,check_ms=%lu\n",board,static_cast<unsigned>(state),good(state)?image[board-1].build:0,
                      static_cast<unsigned long>(good(state)?image[board-1].size:0),static_cast<unsigned>(told),static_cast<unsigned>(card),static_cast<unsigned>(firmware),static_cast<unsigned long>(millis()-began));
    }
    uploads::card(uploads::Op::Close);
    portENTER_CRITICAL(&guard);
    const auto good=[](size_t b){return found[b].load()==static_cast<uint8_t>(Page::Image::Good)?&image[b]:nullptr;};
    run.images(good(0),good(1),good(2));
    portEXIT_CRITICAL(&guard);
    checked.store(true);
    for(;;) {
        if(!hostUp.load() || stopping.load()){vTaskDelay(pdMS_TO_TICKS(200));continue;}
        const uint8_t board=servingBoard.load();
        if(!board){vTaskDelay(pdMS_TO_TICKS(100));continue;}
        const uint32_t began=millis();
        const auto result=c5::NodeUpdateHost::serve(image[board-1].size,readImage,nullptr,io,ioBytes,served,500);
        if(result==c5::NodeUpdateHost::Served::Nobody)continue;
        connections.fetch_add(1);
        if(result==c5::NodeUpdateHost::Served::Whole)whole.fetch_add(1);
        uploads::card(uploads::Op::Close);
        Serial.printf("NODEUPDATE,served,board=%u,result=%u,bytes=%lu,ms=%lu,stack_left=%u\n",board,static_cast<unsigned>(result),static_cast<unsigned long>(served.load()),
                      static_cast<unsigned long>(millis()-began),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    }
}
static bool startWorker() {
    if(!uploads::answered)uploads::answered=xSemaphoreCreateBinary();
    if(!io)io=static_cast<uint8_t*>(heap_caps_malloc(ioBytes,MALLOC_CAP_SPIRAM));
    static TaskHandle_t handle=nullptr;static StaticTask_t control;static constexpr uint32_t stackBytes=12288;
    if(!handle && uploads::answered && io) {
        if(auto* stack=static_cast<StackType_t*>(heap_caps_malloc(stackBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)))
            handle=xTaskCreateStatic(worker,"nodeupdate",stackBytes,nullptr,1,stack,&control);
    }
    return handle!=nullptr;
}

// ---- The node link's side: in the Wi-Fi task, quick, and nothing that waits ----
static void onFrame(const uint8_t* frame,size_t length,int8_t,const uint8_t*) {
    link::Header header;
    if(stopping.load() || !link::read(frame,length,nodes::network,header))return;
    const uint32_t now=millis();
    if(header.kind==link::Hello) {
        link::Status status;
        if(!link::readHello(frame,length,status))return;
        hellos.fetch_add(1);
        plan::Image offered;bool offer=false;
        portENTER_CRITICAL(&guard);
        if(const plan::Image* next=run.hello(header.node,status.build,now)){offered=*next;offer=true;}
        portEXIT_CRITICAL(&guard);
        // Every hello is answered with an assignment, as in Lookout: that is how a node learns
        // which handheld it works for. Two channels to listen on, so that it is back in two seconds.
        uint8_t out[link::maxFrame];
        link::Plan listen;listen.count=2;listen.channels[0]=6;listen.channels[1]=11;listen.active=false;
        if(const size_t size=link::writeAssign(out,sizeof out,nodes::network,header.node,listen))c5::NodeRadio::send(out,size);
        if(offer) {
            servingBoard.store(offered.board);
            if(const size_t size=link::writeUpdate(out,sizeof out,nodes::network,header.node,offered.offer(port,networkName,passphrase)))
                if(c5::NodeRadio::send(out,size))offers.fetch_add(1);
        }
        return;
    }
    if(header.kind==link::Updated) {
        link::UpdateState said;
        if(!link::readUpdated(frame,length,said))return;
        words.fetch_add(1);
        portENTER_CRITICAL(&guard);run.updated(header.node,said,now);portEXIT_CRITICAL(&guard);
    }
}

// ---- The UI loop's side ----
static void restartSoon(const char* why) {
    Serial.printf("NODEUPDATE,restart=%s\n",why);
    ::selfupdate::leaving();
    stopping.store(true);
    if(hostUp.load())c5::NodeUpdateHost::end();
    delay(300);
    ESP.restart();
}
// A name and a passphrase for this run alone, from the chip's random numbers.
static void makeNetwork() {
    static constexpr char letters[]="abcdefghjkmnpqrstuvwxyz23456789";
    std::snprintf(networkName,sizeof networkName,"LKU-%04X",static_cast<unsigned>(esp_random()&0xFFFF));
    for(size_t i=0;i<16;++i)passphrase[i]=letters[esp_random()%(sizeof letters-1)];
    passphrase[16]=0;
}
static Page::Now nowOf(const plan::Run::Node* target,const plan::Run::Counts& counts) {
    using S=plan::Run::State;
    if(!target)return counts.heard && !counts.toDo?Page::Now::AllDone:Page::Now::Waiting;
    switch(target->state) {
    case S::Fetching: return Page::Now::Fetching;
    case S::Restarting: return Page::Now::Restarting;
    case S::Trial: return Page::Now::OnTrial;
    default: return Page::Now::Offering;
    }
}
static bool same(const View& a,const View& b) {
    for(size_t i=0;i<plan::boardCount;++i)
        if(a.image[i]!=b.image[i] || a.build[i]!=b.build[i] || a.from[i]!=b.from[i] || a.other[i]!=b.other[i] || a.otherBuild[i]!=b.otherBuild[i])return false;
    const auto &x=a.counts,&y=b.counts;
    return a.running==b.running && a.recording==b.recording && a.now==b.now && a.percent==b.percent && a.lastFailure==b.lastFailure &&
           x.heard==y.heard && x.kept==y.kept && x.current==y.current && x.tooOld==y.tooOld && x.noImage==y.noImage && x.failed==y.failed && x.toDo==y.toDo;
}
static void step() {
    auto& screen=theScreen();
    static uint32_t startAsked=0,stopAsked=0,shownAt=0;static View shown;
    View view=shown;
    if(!updateOnly) {
        // The page SETTINGS opens: START restarts the board to update, unless a recording is on.
        view=View{};
        view.recording=matchlog::recording.load() || matchlog::recClosing.load() || matchlog::trackClosing.load();
        if(screen.nodeUpdate().wantsStart()!=startAsked) {
            startAsked=screen.nodeUpdate().wantsStart();
            if(!view.recording){bootMark=markSet;restartSoon("to_update_nodes");}
        }
        if(view.recording!=shown.recording){shown=view;screen.nodeUpdateView(view);}
        return;
    }
    // Started to update.
    static uint8_t stage=0;
    view.running=true;
    if(stage==0 && millis()>3000) {
        screen.showNodeUpdate();screen.holdNodeUpdate(true);
        for(auto& f:found)f.store(static_cast<uint8_t>(Page::Image::Checking));
        makeNetwork();
        stage=startWorker()?1:9;
        Serial.printf("NODEUPDATE,start,worker=%d,internal_free=%u\n",stage==1,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    } else if(stage==1 && checked.load()) {
        const bool any=found[0].load()==static_cast<uint8_t>(Page::Image::Good) || found[1].load()==static_cast<uint8_t>(Page::Image::Good) ||
                       found[2].load()==static_cast<uint8_t>(Page::Image::Good);
        if(!any)stage=cardThere.load() || packThere.load()?8:7;
        else {
            // From this task, whose stack is in internal memory: starting the access point reaches the flash.
            const bool host=c5::NodeUpdateHost::begin(networkName,passphrase,link::reportChannel,port);
            const bool radio=host && c5::NodeRadio::begin(onFrame);
            hostUp.store(host && radio);
            stage=host && radio?2:9;
            Serial.printf("NODEUPDATE,radio,access_point=%d,link=%d,internal_free=%u,internal_low=%u\n",host,radio,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                          static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
        }
    }
    if(screen.nodeUpdate().wantsStop()!=stopAsked)restartSoon("back_to_lookout");
    if(stage!=0 && !screen.onNodeUpdate())screen.showNodeUpdate();     // Only this page while updating: any other looks like Lookout with no nodes.
    if(millis()>1800000)restartSoon("too_long");                       // Never stuck here: half an hour at most.
    if(millis()-shownAt<500)return;
    shownAt=millis();
    for(size_t b=0;b<plan::boardCount;++b) {
        view.image[b]=static_cast<Page::Image>(found[b].load());view.build[b]=view.image[b]==Page::Image::Good?image[b].build:0;
        view.from[b]=static_cast<pack::From>(from[b].load());view.other[b]=static_cast<Page::Image>(otherFound[b].load());
        view.otherBuild[b]=view.other[b]==Page::Image::Good?otherBuild[b]:0;
    }
    plan::Run::Node target;bool haveTarget=false;
    portENTER_CRITICAL(&guard);
    run.tick(millis());
    view.counts=run.counts();view.lastFailure=run.lastFailure();
    if(const auto* now=run.target()){target=*now;haveTarget=true;}
    portEXIT_CRITICAL(&guard);
    view.now=stage<2?Page::Now::Starting:stage==7?Page::Now::NoCard:stage==8?Page::Now::NoImages:stage==9?Page::Now::NoRadio:nowOf(haveTarget?&target:nullptr,view.counts);
    const uint8_t board=servingBoard.load();
    const uint32_t size=board?image[board-1].size:0;
    view.percent=view.now==Page::Now::Fetching && size?static_cast<uint8_t>(std::min<uint64_t>(100,100ull*served.load()/size)):0;
    if(!same(view,shown)){shown=view;screen.nodeUpdateView(view);}
    static uint32_t told=0;
    if(millis()-told>=10000) {
        told=millis();
        Serial.printf("NODEUPDATE,heard=%u,kept=%u,current=%u,to_do=%u,too_old=%u,no_image=%u,failed=%u,last_failure=%u,now=%u,percent=%u,hellos=%lu,offers=%lu,words=%lu,connections=%lu,whole=%lu,joined=%u,turned_away=%lu,internal_free=%u\n",
                      view.counts.heard,view.counts.kept,view.counts.current,view.counts.toDo,view.counts.tooOld,view.counts.noImage,view.counts.failed,view.lastFailure,
                      static_cast<unsigned>(view.now),view.percent,static_cast<unsigned long>(hellos.load()),static_cast<unsigned long>(offers.load()),static_cast<unsigned long>(words.load()),
                      static_cast<unsigned long>(connections.load()),static_cast<unsigned long>(whole.load()),hostUp.load()?c5::NodeUpdateHost::joined():0,
                      static_cast<unsigned long>(run.turnedAway()),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    }
}
}
