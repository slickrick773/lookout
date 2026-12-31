// Sending recordings to the services, on the board. What is due, the marks, the requests and
// what an answer means are src/upload_plan.h, tested at the desk; this joins the network, opens
// the connection and moves the bytes.
//
// Two tasks. The card task does every card read and write, as for every other file here: the
// upload task asks it (card()) and waits. The upload task does the network. It lives only for
// one run, started by SEND on the FILES page, or for one count of what is due when the UPLOAD
// tab is opened.
//
// The upload task is made the first time it is wanted and then waits. Its stack is in external
// memory, and during a run so is what the TLS library asks for (two 16 KB buffers and the
// handshake): internal memory here has about 19 KB to spare.
//
// UPLOAD-ONLY MODE. Lookout running has about 18 KB of internal memory to spare and one TLS
// connection needs 13 to 16 KB at its peak even with every TLS allocation outside (measured on
// a bare board): with the scans, Bluetooth and the node link up, every handshake
// failed. So SEND restarts the board with a mark in memory a restart keeps. A board that starts
// with the mark set clears it before anything else (a crash cannot loop), starts no scan, no
// Bluetooth and no node link, opens the UPLOAD page, makes one run and restarts into Lookout.
//
// (Kept for a run made with the scans up, which no build does now:) During a run the Wi-Fi scan is held between passes and the radio joins the network named in
// the keys file; the node link hears nothing meanwhile. Afterwards the network is left, the
// meeting channel put back and the scan let go. Nothing is sent while a recording is on.
//
// The serial port gets counts, statuses and file numbers only: never a key, a network name or
// anything from a recording. The server's certificate is checked against the built-in bundle.
#include "upload_plan.h"
#include "node_pack.h"
#include <esp_partition.h>
#include <esp_heap_caps.h>
#include <esp_tls.h>
#include <esp_crt_bundle.h>
#include <lwip/sockets.h>
#include <mbedtls/platform.h>
#include <miniz.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstdio>
#include <new>

namespace uploads {
namespace up=lookout::upload;
using View=lookout::FilesApp::Uploads;
static constexpr char keysPath[]="/lookout_upload.cfg";
static constexpr char keysTempPath[]="/lookout_upload.tmp",keysOldPath[]="/lookout_upload.old";
// The card, as the keys file's three names (src/upload_plan.h). A read is the whole file or nothing.
struct KeysDisk {
    using Kind=up::KeysFile;
    // Only the three file names have slots. Neither None nor Error can select a file.
    struct Slot {Kind kind;const char* path;bool present=false;};
    Slot files[3]{{Kind::Main,keysPath},{Kind::Temp,keysTempPath},{Kind::Old,keysOldPath}};
    Slot* slot(Kind f) {
        for(auto& file:files)if(file.kind==f)return &file;
        return nullptr;
    }
    const char* name(Kind f) {auto* file=slot(f);return file?file->path:nullptr;}
    bool exists(Kind f) {auto* file=slot(f);return file && file->present;}
    bool rename(Kind from,Kind to) {
        auto* a=slot(from);auto* b=slot(to);
        if(!a || !b || !SD.rename(a->path,b->path))return false;
        a->present=false;b->present=true;return true;
    }
    bool remove(Kind f) {
        auto* file=slot(f);
        if(!file || !SD.remove(file->path))return false;
        file->present=false;return true;
    }
    bool write(Kind f,const char* text,size_t bytes) {
        auto* file=slot(f);if(!file)return false;
        File t=SD.open(file->path,FILE_WRITE);if(!t)return false;
        file->present=true;
        const bool ok=t.write(reinterpret_cast<const uint8_t*>(text),bytes)==bytes;t.close();return ok;
    }
    int read(Kind f,char* out,size_t room) {
        const char* path=name(f);if(!path)return -1;
        File file=SD.open(path);if(!file)return -1;
        const size_t size=file.size();
        const int n=size<=room?static_cast<int>(file.read(reinterpret_cast<uint8_t*>(out),size)):-1;
        file.close();return n==static_cast<int>(size)?n:-1;
    }
    Kind source() {
        // SD.begin registers its allocated drive at cardMount. Ask through that mount
        // so a lookup follows the card even when another volume has drive zero.
        for(auto& file:files){
            char path[64];
            const int n=snprintf(path,sizeof path,"%s%s",matchlog::cardMount,file.path);
            if(n<0 || size_t(n)>=sizeof path)return Kind::Error;
            struct stat info{};
            file.present=::stat(path,&info)==0;
            if(!file.present && errno!=ENOENT)return Kind::Error;
        }
        return up::keysSource(exists(Kind::Main),exists(Kind::Temp),exists(Kind::Old));
    }
};
// The services in the order a run asks them.
static constexpr up::Service order[]={up::Service::Wardrift,up::Service::Wigle,up::Service::WdgWars};
#ifdef LOOKOUT_UPLOAD_DRY_RUN
static constexpr bool dryRun=true;
#else
static constexpr bool dryRun=false;
#endif

// ---- The card's side: runs in the card task ----
enum class Op : uint8_t {None,Keys,List,Marks,Read,Mark,Close,Join,Leave,Plain,Part};
struct Found {uint16_t number;uint32_t size;};
static constexpr size_t mostFound=512,ioBytes=16384;
static struct {
    std::atomic<Op> op{Op::None};
    const char* name;uint32_t offset;uint8_t* buffer;size_t length;int result;
} ask;
static SemaphoreHandle_t answered=nullptr;
static Found* found=nullptr;static size_t foundCount=0;
static File held;static char heldName[40];
static up::Cuts* cuts=nullptr;                           // The recording in hand's bodies, from one service to the next. In external memory, with io.
static std::atomic<bool> running{false};
static TaskHandle_t cardTask=nullptr;
// The card task's wait between passes: its usual 50 ms, cut short when the upload task asks for
// something. (Passing every 2 ms for a whole run, as this first did, left the UI loop no time:
// the screen froze.)
static void cardWait() {
    if(!cardTask)cardTask=xTaskGetCurrentTaskHandle();
    ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(50));
}
static wifi_ps_type_t powerSaveBefore=WIFI_PS_NONE,powerSaveJoined=WIFI_PS_NONE;
static void letGo() {if(held)held.close();heldName[0]=0;}
// Before a shared unmount: the recording being read is let go with the other files, and what was found out
// about it is not taken for the next card's.
static std::atomic<uint32_t> cardsGone{0};
static void cardGone() {letGo();cardsGone.fetch_add(1);}
// How long a marks file is: nought when there is none yet, less than nought when the card will not say.
// (SD.exists() says no to both, and marks taken for none would have it all sent twice.)
static long marksBytes(const char* page) {
    char path[128];const int n=std::snprintf(path,sizeof path,"%s%s",matchlog::cardMount,page);struct stat info{};
    if(n<0 || size_t(n)>=sizeof path)return -1;
    return ::stat(path,&info)==0?static_cast<long>(info.st_size):errno==ENOENT?0:-1;
}
static void cardService() {
    const Op op=ask.op.load();
    if(op==Op::None)return;
    int result=-1;
    char path[96];
    // The radio is asked from this task, whose stack is in internal memory: the upload task's is
    // not, and a call that reaches the flash (the Wi-Fi library's settings) must not come from it.
    if(op==Op::Join) {
        esp_wifi_get_ps(&powerSaveBefore);
        esp_wifi_scan_stop();
        // Tries again by itself until joined: at a weak signal the first try can fail (a board
        // at -73 dBm did not join in 25 s with one try).
        // The name and password go to the driver only once it keeps them in memory: left to its default it
        // writes them to the flash, where a join cut short would leave them (wifi_ram.h). Not joined otherwise.
        if(!c5::wifiInMemory())Serial.println("UPLOAD,join_refused=1,why=wifi_storage");
        else {
            WiFi.setAutoReconnect(true);
            WiFi.begin(ask.name,ask.length?reinterpret_cast<const char*>(ask.buffer):nullptr);
            // No dozing between a piece sent and its receipt: the far service's receipts (about 70 ms) came
            // after the radio's 50 ms of patience. Only with Bluetooth off, which cannot share the radio without it.
            if(uploadOnly)WiFi.setSleep(WIFI_PS_NONE);
            result=0;
        }
    } else if(op==Op::Leave) {
        esp_wifi_get_ps(&powerSaveJoined);
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false,true);
        vTaskDelay(pdMS_TO_TICKS(300));
        esp_wifi_set_ps(powerSaveBefore);                 // Joining a network can turn modem sleep on: put back what was.
        if(nodes::on)c5::NodeRadio::channel(nodes::link::reportChannel);
        result=0;
    } else if(op==Op::Part) {
        // A stretch of a part of the flash, by the part's name: the node images the firmware carries
        // (node_update_run.h). From this task for the reason above. A kilobyte at a time through
        // internal memory that is given back, and never mapped whole: the mapping's entries are
        // shared with external memory, and what asks keeps its buffer there. No card is needed.
        // Asked for no bytes, the answer is the part's size; less than nought for no such part.
        namespace pack=lookout::nodepack;
        const esp_partition_t* part=esp_partition_find_first(static_cast<esp_partition_type_t>(pack::partitionType),ESP_PARTITION_SUBTYPE_ANY,ask.name);
        if(part && !ask.length)result=static_cast<int>(part->size);
        else if(part) {
            auto* piece=static_cast<uint8_t*>(heap_caps_malloc(pack::pieceBytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
            if(pack::inPieces([part](uint32_t at,uint8_t* into,size_t bytes){return esp_partition_read(part,at,into,bytes)==ESP_OK;},
                              part->size,ask.offset,ask.buffer,ask.length,piece,pack::pieceBytes))result=static_cast<int>(ask.length);
            heap_caps_free(piece);
        }
    } else if(matchlog::Sink::mount()) switch(op) {
    case Op::Keys: {
        // A change made on the board that power-off cut short leaves the keys under another name. All of the
        // file or none of it: a part of one would be sent as if it were the keys.
        KeysDisk disk;const up::KeysFile from=disk.source();
        if(from!=up::KeysFile::None && from!=up::KeysFile::Error)result=disk.read(from,reinterpret_cast<char*>(ask.buffer),ask.length);
        break;
    }
    case Op::List: {
        foundCount=0;
        bool readable=matchlog::cardlist::visitFiles([](const FILINFO& info) {
            char marks[40];
            if(foundCount<mostFound && strlen(info.fname)==24 && up::marksName(marks,sizeof marks,info.fname) && !matchlog::cardlist::openNow(info.fname))
                found[foundCount++]={static_cast<uint16_t>(atoi(info.fname+17)),static_cast<uint32_t>(info.fsize)};
        });
        FILINFO parent{};
        auto exists=f_stat(lookout::folders::drives,&parent);
        if(readable && exists==FR_OK){
            bool complete=true;
            readable=matchlog::cardlist::visitFiles([&](const FILINFO& folder){
                int n=lookout::folders::driveNumber(folder.fname);
                if(!(folder.fattrib&AM_DIR) || n<0)return;
                const int id=n+lookout::folders::firstFolderId;
                lookout::folders::recordingPath(path,sizeof path,id,false);
                if(matchlog::cardlist::openNow(path))return;
                FILINFO file{};auto status=f_stat(path,&file);
                if(status==FR_NO_FILE)return;
                if(status!=FR_OK || foundCount>=mostFound){complete=false;return;}
                if(!(file.fattrib&AM_DIR))found[foundCount++]={static_cast<uint16_t>(id),static_cast<uint32_t>(file.fsize)};
            },lookout::folders::drives,true) && complete;
        } else if(exists!=FR_NO_FILE && exists!=FR_NO_PATH)readable=false;
        if(!readable){foundCount=0;break;}
        std::sort(found,found+foundCount,[](const Found& a,const Found& b){return a.number<b.number;});
        result=static_cast<int>(foundCount);
        break;
    }
    case Op::Marks: {
        lookout::folders::recordingPath(path,sizeof path,atoi(ask.name+17),false,op!=Op::Read);
        // The whole of them or a failure: a part taken for all would have the rest sent twice.
        const long all=marksBytes(path);
        if(!all)result=0;
        if(all<=0)break;
        File f=SD.open(path);
        if(!f)break;
        const size_t want=std::min(static_cast<size_t>(all),ask.length);
        if(f.seek(static_cast<size_t>(all)-want) && f.read(ask.buffer,want)==want)result=static_cast<int>(want);     // The newest lines; a line cut in two does not parse.
        f.close();
        break;
    }
    case Op::Read: {
        if(!held || std::strcmp(heldName,ask.name)) {
            letGo();
            lookout::folders::recordingPath(path,sizeof path,atoi(ask.name+17),false,op!=Op::Read);
            held=SD.open(path);
            if(!held)break;
            // As long as the one the cuts are of, or it is another card's of the same number: one body would be made of both.
            if(!cuts || held.size()!=cuts->size){letGo();break;}
            std::snprintf(heldName,sizeof heldName,"%s",ask.name);
        }
        if(held.position()!=ask.offset && !held.seek(ask.offset))break;
        result=static_cast<int>(held.read(ask.buffer,ask.length));
        break;
    }
    case Op::Mark: {
        letGo();
        lookout::folders::recordingPath(path,sizeof path,atoi(ask.name+17),false,op!=Op::Read);
        // After a line that power-off cut short (or an end that will not be read) it begins on a new one: joined
        // to that, it would not parse either.
        const long all=marksBytes(path);bool ended=!all;
        if(all>0) {
            File was=SD.open(path);uint8_t end=0;
            ended=was && was.seek(static_cast<size_t>(all)-1) && was.read(&end,1)==1 && end=='\n';
            if(was)was.close();
        }
        File f=SD.open(path,FILE_APPEND);
        if(!f)break;
        const bool ok=(ended || f.write('\n')==1) && f.write(ask.buffer,ask.length)==ask.length;
        f.flush();f.close();
        result=ok?1:-1;
        break;
    }
    case Op::Close: letGo();result=0;break;
    case Op::Plain: {
        // Any file by its own path, read as a recording is: a node image and its description (node_update_run.h).
        if(!held || std::strcmp(heldName,ask.name)) {
            letGo();
            held=SD.open(ask.name);
            if(!held)break;
            std::snprintf(heldName,sizeof heldName,"%s",ask.name);
        }
        if(held.position()!=ask.offset && !held.seek(ask.offset))break;
        result=static_cast<int>(held.read(ask.buffer,ask.length));
        break;
    }
    default: break;
    }
    ask.result=result;
    ask.op.store(Op::None);
    xSemaphoreGive(answered);
}

// ---- The upload task's side ----
static int card(Op op,const char* name=nullptr,uint32_t offset=0,void* buffer=nullptr,size_t length=0) {
    ask.name=name;ask.offset=offset;ask.buffer=static_cast<uint8_t*>(buffer);ask.length=length;ask.result=-1;
    ask.op.store(op);
    if(cardTask)xTaskNotifyGive(cardTask);
    xSemaphoreTake(answered,portMAX_DELAY);
    return ask.result;
}
static View shared;static SemaphoreHandle_t viewLock=nullptr;static std::atomic<uint32_t> revision{0};
template<typename Change> static void show(Change change) {
    xSemaphoreTake(viewLock,portMAX_DELAY);change(shared);xSemaphoreGive(viewLock);
    revision.fetch_add(1);
}
static uint8_t* io=nullptr;
static std::atomic<bool> cancelled{false};
static std::atomic<uint32_t> movedAt{0};        // When the reading through, the packing or a body last got a tenth further, or a body was sent or given up.
// Memory a restart keeps and a power-up does not. `bootMark` asks for upload-only mode; `last`
// carries the run's result over the restart back into Lookout.
static constexpr uint32_t markSet=0x55504C44,lastSet=0x4C415354;
static RTC_NOINIT_ATTR uint32_t bootMark;
static RTC_NOINIT_ATTR struct {uint32_t set;uint8_t ended;uint16_t sent,asked;uint8_t stopped;} last;
static RTC_NOINIT_ATTR uint32_t autoDone;
// One recording only, by its number plus one; 0 for all that are due. Read with the mark.
static RTC_NOINIT_ATTR uint32_t bootFile;static uint32_t onlyFile=0;
// The closed size accompanies a file selected directly from the drive summary.
static RTC_NOINIT_ATTR uint32_t bootFileBytes;static uint32_t onlyFileBytes=0;
// Several drives ticked on the page, by the number their recordings go by here.
static RTC_NOINIT_ATTR uint32_t bootDriveCount;static RTC_NOINIT_ATTR uint16_t bootDrives[lookout::FilesApp::mostPicked];
static uint16_t ticked[lookout::FilesApp::mostPicked];static size_t tickedCount=0;
static bool takeBootFlag() {
    const bool wanted=bootMark==markSet;bootMark=0;
    onlyFile=wanted?bootFile:0;onlyFileBytes=onlyFile?bootFileBytes:0;
    tickedCount=wanted && bootDriveCount<=lookout::FilesApp::mostPicked?bootDriveCount:0;
    for(size_t i=0;i<tickedCount;++i)ticked[i]=bootDrives[i];
    bootFile=bootFileBytes=bootDriveCount=0;return wanted;
}
// Whether the owner named what to send: one recording, or the drives ticked. Otherwise all that are due.
static bool named() {return onlyFile || tickedCount;}
static bool chosen(const Found& f) {
    if(tickedCount)return std::find(ticked,ticked+tickedCount,f.number)!=ticked+tickedCount;
    return !onlyFile || (f.number+1u==onlyFile && (!onlyFileBytes || f.size==onlyFileBytes));
}
// Whether this run sends to this service: `one`, the recording was asked for by itself. A dry run
// sends nothing, so it also tries the connection of a service SEND ALL leaves out, once (`first`).
static bool takesPart(up::Service s,bool one,bool first) {return up::takesPart(s,one) || (dryRun && first);}
static struct {uint8_t stage;int error,code,flags;unsigned answered;uint32_t connectMs,cardMs,sendMs,answerMs;} lastTry;   // Where the time of a try went.   // 1 no memory, 2 not connected, 3 not all sent, 4 no status line, 0 answered.
static constexpr size_t answerBytes=2048,bodyBytes=1024;
static char* answer=nullptr;static char* body=nullptr;   // In external memory, with io.
static_assert(ioBytes>=up::marksRoom && (ioBytes+answerBytes+bodyBytes)%alignof(up::Cuts)==0);
static void recordingName(char* out,size_t room,unsigned number) {std::snprintf(out,room,"lookout_wardrive_%03u.csv",number);}
// `known`: the card gave them whole, or said there are none yet. Counted as due when not, and nothing is sent on that.
static up::Marks marksOf(unsigned number,uint32_t size,bool* known=nullptr) {
    char name[40],marks[40];
    recordingName(name,sizeof name,number);up::marksName(marks,sizeof marks,name);
    const int n=card(Op::Marks,marks,0,io,ioBytes);       // Nothing else is in that room while marks are asked for.
    if(known)*known=n>=0;
    return n>0?up::parseMarks(reinterpret_cast<const char*>(io),static_cast<size_t>(n),size):up::Marks{};
}
// What a crash must not leave in the flash: made once, in external memory, by the first run.
struct Secrets {up::Keys keys;up::Request request;char text[up::keysFileLongest];};
static Secrets* secrets=nullptr;
static bool loadKeys(up::Keys& keys,View::Ended& why) {
    char (&text)[up::keysFileLongest]=secrets->text;
    const int n=card(Op::Keys,nullptr,0,text,sizeof text);
    if(n<0){why=matchlog::cardMounted?View::NoKeysFile:View::NoCard;return false;}
    const unsigned unused=up::parseKeys(text,static_cast<size_t>(n),keys);
    volatile char* wipe=text;for(size_t i=0;i<sizeof text;++i)wipe[i]=0;
    Serial.printf("UPLOAD,keys_file=1,lines_not_used=%u,network=%d,wigle=%d,wardrift=%d,wdgwars=%d\n",unused,keys.network(),
                  keys.present(up::Service::Wigle),keys.present(up::Service::Wardrift),keys.present(up::Service::WdgWars));
    return true;
}
// What is on the card for each service, by the marks. Returns how many recordings are due: those SEND
// ALL would send to any service, and one asked for by name if any service at all is owed it.
static unsigned count(const up::Keys& keys,bool listAgain=true) {
    if(listAgain && card(Op::List)<0)foundCount=0;
    View::Service totals[up::serviceCount];unsigned due=0;
    const uint32_t header=static_cast<uint32_t>(strlen(matchlog::recHeader));
    for(size_t s=0;s<up::serviceCount;++s){totals[s].key=keys.present(static_cast<up::Service>(s));totals[s].described=up::described[s];totals[s].sendAll=up::inSendAll[s];}
    for(size_t i=0;i<foundCount;++i) {
        const up::Marks marks=marksOf(found[i].number,found[i].size);bool owes=false;
        for(size_t s=0;s<up::serviceCount;++s) {
            switch(up::due(static_cast<up::Service>(s),keys,{found[i].size,false,header},marks)) {
            case up::Due::Yes: ++totals[s].due;if(takesPart(static_cast<up::Service>(s),named() && chosen(found[i]),totals[s].due==1))owes=true;break;
            case up::Due::Sent: ++totals[s].sent;break;
            case up::Due::Refused: case up::Due::TooLarge: ++totals[s].refused;break;
            default: break;
            }
        }
        if(owes)++due;
    }
    show([&](View& v){v.network=keys.network();for(size_t s=0;s<up::serviceCount;++s){const bool stopped=v.service[s].stopped;v.service[s]=totals[s];v.service[s].stopped=stopped;}});
    return due;
}

static bool writeAll(esp_tls_t* tls,const void* data,size_t length) {
    const auto* at=static_cast<const uint8_t*>(data);const uint32_t began=millis();
    while(length) {
        const ssize_t n=esp_tls_conn_write(tls,at,length);
        if(n>0){at+=n;length-=static_cast<size_t>(n);continue;}
        if((n!=ESP_TLS_ERR_SSL_WANT_READ && n!=ESP_TLS_ERR_SSL_WANT_WRITE) || millis()-began>30000)return false;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return true;
}
// So much further. The page is drawn again for each change, over the bus the card is being read on: every
// tenth of the way is enough.
static void moved(up::Way& way,uint32_t by) {
    const uint8_t was=way.percent();
    if(way.moved(by))movedAt.store(millis());
    if(way.percent()!=was)show([&](View& v){v.percent=way.percent();});
}
// What is done with a body now, for the page: the percent goes on from where it was.
static void phase(View::Phase what,const up::Way& way) {show([&](View& v){v.phase=what;v.percent=way.percent();});}
static bool writeFile(esp_tls_t* tls,const char* name,uint32_t begin,uint32_t end,up::Way& way) {
    for(uint32_t at=begin;at<end;) {
        const size_t want=std::min<uint32_t>(ioBytes,end-at);
        const uint32_t t0=millis();
        const int n=card(Op::Read,name,at,io,want);
        const uint32_t t1=millis();lastTry.cardMs+=t1-t0;
        if(n<=0 || cancelled.load())return false;
        const bool written=writeAll(tls,io,static_cast<size_t>(n));
        lastTry.sendMs+=millis()-t1;
        if(!written)return false;
        at+=static_cast<uint32_t>(n);moved(way,static_cast<uint32_t>(n));
    }
    return true;
}
// A recording packed for the way, in external memory: the opening lines and the rows as one zipped
// file (zip_one.h). Let go when it goes out of scope.
struct Packed {
    uint8_t* data=nullptr;size_t room=0;lookout::zip::Contents is;uint32_t tookMs=0;
    ~Packed() {free(data);}
};
// With the compressor in the chip's ROM. False when there is not the room, or it would not pay: the
// recording then goes as it is.
static bool pack(const char* name,uint32_t headEnd,uint32_t begin,uint32_t end,Packed& packed,up::Way& way) {
    static constexpr size_t most=3u<<20,spare=512u<<10;
    auto* squeeze=static_cast<tdefl_compressor*>(heap_caps_malloc(sizeof(tdefl_compressor),MALLOC_CAP_SPIRAM));
    const size_t largest=heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    if(squeeze && largest>spare)packed.data=static_cast<uint8_t*>(heap_caps_malloc(packed.room=std::min(most,largest-spare),MALLOC_CAP_SPIRAM));
    bool ok=squeeze && packed.data;const uint32_t began=millis(),total=headEnd+(end-begin);
    if(ok) {
        const auto keep=[](const void* bytes,int n,void* to) -> mz_bool {
            auto& p=*static_cast<Packed*>(to);
            if(n<0 || p.is.packedBytes+static_cast<size_t>(n)>p.room)return 0;
            std::memcpy(p.data+p.is.packedBytes,bytes,static_cast<size_t>(n));p.is.packedBytes+=static_cast<uint32_t>(n);return 1;
        };
        ok=tdefl_init(squeeze,keep,&packed,8|TDEFL_GREEDY_PARSING_FLAG)==TDEFL_STATUS_OKAY;
        way.step({begin,end},up::Way::Packing,total);phase(View::Packing,way);
        const struct {uint32_t from,to;} pieces[]={{0,headEnd},{begin,end}};
        for(const auto& piece:pieces)for(uint32_t at=piece.from;ok && at<piece.to;) {
            const int n=card(Op::Read,name,at,io,std::min<uint32_t>(ioBytes,piece.to-at));
            ok=n>0 && !cancelled.load() && tdefl_compress_buffer(squeeze,io,static_cast<size_t>(n),TDEFL_NO_FLUSH)==TDEFL_STATUS_OKAY;
            if(!ok)break;
            packed.is.crc=lookout::zip::crc32(packed.is.crc,io,static_cast<size_t>(n));
            packed.is.rawBytes+=static_cast<uint32_t>(n);at+=static_cast<uint32_t>(n);moved(way,static_cast<uint32_t>(n));
        }
        ok=ok && tdefl_compress_buffer(squeeze,nullptr,0,TDEFL_FINISH)==TDEFL_STATUS_DONE && packed.is.packedBytes<packed.is.rawBytes;
    }
    free(squeeze);packed.tookMs=millis()-began;
    if(!ok){free(packed.data);packed.data=nullptr;}
    return ok;
}
// Packed bytes, sent from memory.
static bool writePacked(esp_tls_t* tls,const Packed& packed,up::Way& way) {
    for(uint32_t at=0;at<packed.is.packedBytes;) {
        const uint32_t n=std::min<uint32_t>(ioBytes,packed.is.packedBytes-at),t0=millis();
        if(cancelled.load() || !writeAll(tls,packed.data+at,n))return false;
        lastTry.sendMs+=millis()-t0;at+=n;moved(way,n);
    }
    return true;
}
// One request and its answer. The body is the request's `before`, the file from 0 to `headEnd`,
// the file from `begin` to `end` (or, with `packed`, those bytes instead of both), and the request's `after`. Returns the HTTP status, or 0 if
// the connection failed; what was read of the answer's body is left in `body`.
static int exchange(up::Request& request,const char* name,uint32_t headEnd,uint32_t begin,uint32_t end,const Packed* packed,up::Way& way,char* body,size_t bodyRoom) {
    body[0]=0;
    esp_tls_cfg_t config{};
    config.crt_bundle_attach=esp_crt_bundle_attach;config.timeout_ms=20000;
    esp_tls_t* tls=esp_tls_init();
    lastTry={1,0,0,0,0,0,0,0,0};
    const uint32_t connectBegan=millis();
    if(!tls){request.wipe();return 0;}
    int status=0;
    const unsigned freeBefore=heap_caps_get_free_size(MALLOC_CAP_INTERNAL),largestBefore=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    const bool connected=esp_tls_conn_new_sync(request.host,static_cast<int>(strlen(request.host)),443,&config,tls)==1;
    lastTry.connectMs=millis()-connectBegan;
    Serial.printf("UPLOAD,handshake=%d,internal_free_before=%u,internal_largest_before=%u,internal_free_after=%u,internal_low=%u,only_mode=%d\n",connected,freeBefore,largestBefore,
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),uploadOnly);
#ifdef LOOKOUT_UPLOAD_DRY_RUN
    // Bench only: the connection is made and closed. Nothing is sent, not even the request line.
    if(connected){request.wipe();esp_tls_conn_destroy(tls);lastTry.stage=5;return -1;}
#endif
    if(connected) {
        int socket=-1;
        if(esp_tls_get_conn_sockfd(tls,&socket)==ESP_OK && socket>=0) {
            const timeval wait{30,0};
            setsockopt(socket,SOL_SOCKET,SO_SNDTIMEO,&wait,sizeof wait);setsockopt(socket,SOL_SOCKET,SO_RCVTIMEO,&wait,sizeof wait);
        }
        bool sent=writeAll(tls,request.head,request.headBytes);
        request.wipe();
        sent=sent && writeAll(tls,request.before,request.beforeBytes) &&
             (packed?writePacked(tls,*packed,way):writeFile(tls,name,0,headEnd,way) && writeFile(tls,name,begin,end,way)) &&
             writeAll(tls,request.after,request.afterBytes);
        if(sent)show([](View& v){v.phase=View::Waiting;});
        lastTry.stage=sent?4:3;
        if(sent) {
            // The answer: a service may take a while over a long file before it says anything.
            size_t got=0;const uint32_t began=millis();
            while(got<answerBytes-1 && millis()-began<180000) {
                const ssize_t n=esp_tls_conn_read(tls,answer+got,answerBytes-1-got);
                if(n>0){got+=static_cast<size_t>(n);continue;}
                if(n==ESP_TLS_ERR_SSL_WANT_READ || n==ESP_TLS_ERR_SSL_WANT_WRITE){vTaskDelay(pdMS_TO_TICKS(20));continue;}
                if(n<0 && errno==EAGAIN && !got)continue;       // Nothing yet: the socket's own wait ran out.
                break;
            }
            answer[got]=0;lastTry.answered=static_cast<unsigned>(got);lastTry.answerMs=millis()-began;
            if(!strncmp(answer,"HTTP/1.",7) && got>12){status=atoi(answer+9);lastTry.stage=0;}
            if(const char* text=strstr(answer,"\r\n\r\n"))std::snprintf(body,bodyRoom,"%s",text+4);
        }
    }
    else lastTry.stage=2;
    if(lastTry.stage) {
        esp_tls_error_handle_t errors=nullptr;
        if(esp_tls_get_error_handle(tls,&errors)==ESP_OK && errors)lastTry.error=esp_tls_get_and_clear_last_error(errors,&lastTry.code,&lastTry.flags);
    }
    request.wipe();
    esp_tls_conn_destroy(tls);
    return status;
}

static uint32_t completedPass() {
    portENTER_CRITICAL(&wifiPassGuard);const uint32_t pass=wifiCompletedPass;portEXIT_CRITICAL(&wifiPassGuard);
    return pass;
}
// Every TLS allocation outside: the arrangement that took least internal memory on the bare
// board (13-16 KB at the peak, against 22-30 KB with only the large pieces outside).
static void* tlsRoom(size_t n,size_t size) {return heap_caps_calloc_prefer(n,size,2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
// What the TLS library is given the rest of the time, as the framework sets it: internal memory only.
static void* tlsInternal(size_t n,size_t size) {return heap_caps_calloc(n,size,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
static uint32_t heldAt=0,heldMs=0;
// Why the radio last lost or did not get the network, by the driver's number (201: no such network in reach; 15, 202 and
// 204: the password). A number and no name.
static std::atomic<unsigned> joinReason{0};
static bool join(const up::Keys& keys) {
    heldAt=millis();
    static bool listening=false;
    if(!listening){listening=true;WiFi.onEvent([](arduino_event_id_t,arduino_event_info_t info) {
        const unsigned why=info.wifi_sta_disconnected.reason;
        if(why!=8 && why!=36)joinReason.store(why);         // Those two: the framework itself letting go to try again.
    },ARDUINO_EVENT_WIFI_STA_DISCONNECTED);}
    joinReason.store(0);
    mbedtls_platform_set_calloc_free(tlsRoom,free);
    // The scan stops between passes: wait for the pass it is in.
    const uint32_t pass=completedPass(),began=millis();
    if(!uploadOnly) {
        c5::WifiScan::pause(true);
        while(completedPass()==pass && millis()-began<5000)vTaskDelay(pdMS_TO_TICKS(100));   // The join stops a pass still running after that.
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    char password[sizeof keys.wifiPassword];std::memcpy(password,keys.wifiPassword,sizeof password);
    card(Op::Join,keys.wifiName,0,password,strlen(password));
    {volatile char* wipe=password;for(size_t i=0;i<sizeof password;++i)wipe[i]=0;}
    const uint32_t asked=millis();
    while(WiFi.status()!=WL_CONNECTED && millis()-asked<25000 && !cancelled.load())vTaskDelay(pdMS_TO_TICKS(100));
    const bool joined=WiFi.status()==WL_CONNECTED;
    Serial.printf("UPLOAD,joined=%d,reason=%u,scan_held_ms=%lu,join_ms=%lu,signal=%d,internal_free=%u\n",joined,joined?0u:joinReason.load(),static_cast<unsigned long>(asked-began),
                  static_cast<unsigned long>(millis()-asked),joined?static_cast<int>(WiFi.RSSI()):0,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    return joined;
}
static void leave() {
    card(Op::Leave);
    const wifi_ps_type_t after=powerSaveJoined;
    if(!uploadOnly)c5::WifiScan::pause(false);
    heldMs=millis()-heldAt;
    Serial.printf("UPLOAD,radio_back=1,scan_and_nodes_held_ms=%lu,power_save_before=%d,power_save_after_join=%d,nodes_on=%d\n",static_cast<unsigned long>(heldMs),static_cast<int>(powerSaveBefore),static_cast<int>(after),nodes::on?1:0);
    mbedtls_platform_set_calloc_free(tlsInternal,free);
}

// Over when cancelled, off the network, or a recording has begun: the radio is wanted.
static bool over() {return cancelled.load() || WiFi.status()!=WL_CONNECTED || matchlog::recording.load();}
// The recording as findCuts() reads it.
struct CardFile {
    const char* name;
    int read(uint32_t at,uint8_t* out,size_t room) {return ::uploads::card(Op::Read,name,at,out,room);}
    bool stopped() {return over();}
    uint32_t card() {return cardsGone.load();}
    void alive() {movedAt.store(millis());}
};
// One recording to one service. Returns the worst verdict of its parts.
static up::Verdict sendOne(up::Service service,const up::Keys& keys,const Found& file,unsigned& sentParts) {
    char name[40],marksFile[40];
    recordingName(name,sizeof name,file.number);up::marksName(marksFile,sizeof marksFile,name);
    // Whole rows only: a last row cut short by power-off is left out.
    CardFile from{name};
    const up::Cuts::State bodies=up::findCuts(*cuts,from,file.number,file.size,io,ioBytes);const bool goes=cuts->goesTo(service);
    if(!goes && (bodies==up::Cuts::CannotCut || bodies==up::Cuts::OnlyWhole))Serial.printf("UPLOAD,service=%u,file=%u,cannot_cut=1\n",static_cast<unsigned>(service),file.number);
    if(!goes)return up::Verdict::Later;
    const unsigned count=cuts->count;const uint32_t headerBytes=cuts->headerBytes;
    bool known=false;const up::Marks marks=marksOf(file.number,file.size,&known);
    if(!known)return up::Verdict::Later;
    up::Way way(cuts->rows());up::Verdict worst=up::Verdict::Sent;
    for(unsigned part=1;part<=count;++part) {
        if(marks.partSent(service,file.size,part,count))continue;
        if(over() || !cuts->of(file.number,file.size,cardsGone.load()))return up::Verdict::Later;   // Or another card since, perhaps.
        const up::Cutter::Part rows=cuts->part[part-1];const uint32_t sendBytes=cuts->bodyBytes(part);
        char sendAs[48];up::bodyName(sendAs,sizeof sendAs,file.number%lookout::folders::firstFolderId,part,count);
        up::Verdict verdict=up::Verdict::Again;int status=0;unsigned tries=0;
        const uint32_t began=millis();
        // WiGLE is the far one (about 56 KB/s against 220) and says it takes a zip. The others do not say so.
        Packed packed;const bool asZip=service==up::Service::Wigle && pack(name,headerBytes,rows.begin,rows.end,packed,way);
        if(cancelled.load())return up::Verdict::Later;
        while(verdict==up::Verdict::Again) {
            // Made in its place there, not on this stack and then copied.
            up::Request& request=*new(&secrets->request) up::Request(service==up::Service::Wardrift?up::wardriftRequest(keys,sendAs,sendBytes):
                                service==up::Service::WdgWars?up::wdgwarsRequest(keys,sendAs,sendBytes):
                                asZip?up::wigleRequest(keys,sendAs,packed.is.packedBytes,&packed.is):up::wigleRequest(keys,sendAs,sendBytes));
            if(!request.ok())return up::Verdict::Later;
            way.step(rows,asZip?up::Way::SendingPacked:up::Way::Sending,asZip?packed.is.packedBytes:sendBytes);phase(View::Moving,way);
            status=exchange(request,name,headerBytes,rows.begin,rows.end,asZip?&packed:nullptr,way,body,bodyBytes);
            verdict=up::judge(service,status,body);
            ++tries;
            if(verdict!=up::Verdict::Again)break;
            const uint32_t wait=up::waitMs(tries);
            if(!wait || cancelled.load() || WiFi.status()!=WL_CONNECTED){verdict=up::Verdict::Later;break;}
            vTaskDelay(pdMS_TO_TICKS(wait));
        }
        bool marked=false;
        if(verdict==up::Verdict::Sent || verdict==up::Verdict::Refused) {
            char line[64];
            const size_t n=up::markLine(line,sizeof line,service,file.size,part,count,verdict==up::Verdict::Sent?up::Outcome::Sent:up::Outcome::Refused,status);
            marked=n && card(Op::Mark,marksFile,0,line,n)==1;
            if(verdict==up::Verdict::Sent)++sentParts;
        }
        Serial.printf("UPLOAD,service=%u,file=%u,part=%u,of=%u,bytes=%lu,http=%d,verdict=%u,tries=%u,marked=%d,duplicate=%d,took_ms=%lu,stack_left=%u,stage=%u,tls_error=0x%x,tls_code=-0x%x,cert_flags=0x%x,answer_bytes=%u,psram_free=%u,connect_ms=%lu,card_ms=%lu,send_ms=%lu,answer_ms=%lu,packed=%lu,pack_ms=%lu\n",
                      static_cast<unsigned>(service),file.number,part,count,static_cast<unsigned long>(sendBytes),status,static_cast<unsigned>(verdict),tries,marked,
                      up::jsonFlag(body,"duplicate"),static_cast<unsigned long>(millis()-began),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)),
                      lastTry.stage,static_cast<unsigned>(lastTry.error),static_cast<unsigned>(-lastTry.code),static_cast<unsigned>(lastTry.flags),lastTry.answered,static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
                      static_cast<unsigned long>(lastTry.connectMs),static_cast<unsigned long>(lastTry.cardMs),static_cast<unsigned long>(lastTry.sendMs),static_cast<unsigned long>(lastTry.answerMs),
                      static_cast<unsigned long>(asZip?packed.is.packedBytes:0),static_cast<unsigned long>(packed.tookMs));
        movedAt.store(millis());
        if(verdict!=up::Verdict::Sent){worst=verdict;break;}
    }
    return worst;
}

// How many of the recordings asked for some service with a key is still owed. `any`: one of them is on the card.
static unsigned owed(const up::Keys& keys,bool& any) {
    unsigned due=0;const uint32_t header=static_cast<uint32_t>(strlen(matchlog::recHeader));
    for(size_t i=0;i<foundCount;++i)if(chosen(found[i])) {
        any=true;const up::Marks marks=marksOf(found[i].number,found[i].size);
        for(const up::Service service:order)if(up::due(service,keys,{found[i].size,false,header},marks)==up::Due::Yes){++due;break;}
    }
    return due;
}

static void run(bool send) {
    // Not on this task's stack: a crash writes every stack to flash, and a password would stay there after the card is out.
    // External memory is not written. The same goes for the request each one is put into.
    if(!secrets) {
        void* room=heap_caps_malloc(sizeof(Secrets),MALLOC_CAP_SPIRAM);
        if(room)secrets=new(room) Secrets;
    }
    if(!secrets){Serial.println("UPLOAD,no_memory_for_keys=1");show([](View& v){v.state=View::Idle;});return;}
    up::Keys& keys=secrets->keys;View::Ended ended=View::Never;
    unsigned sentFiles=0,left=0;
    if(send)cuts->forget();                              // A recording may be another by now.
    if(send)show([](View& v){v.state=View::Starting;v.job=v.jobs=0;v.to=View::services;v.percent=0;for(auto& s:v.service)s.stopped=false;});
    const bool haveKeys=loadKeys(keys,ended);
    unsigned due=haveKeys?count(keys):0;
    bool foundChosen=false;
    if(send && haveKeys && named()) {
        due=owed(keys,foundChosen);
        if(tickedCount)Serial.printf("UPLOAD,drives=%u,due=%u\n",static_cast<unsigned>(tickedCount),due);
        else Serial.printf("UPLOAD,one_file=%lu,due=%u\n",static_cast<unsigned long>(onlyFile-1),due);
    }
    if(!haveKeys)show([](View& v){v.network=false;for(auto& s:v.service)s=View::Service{};for(size_t s=0;s<up::serviceCount;++s)v.service[s].described=up::described[s];});
    if(send && haveKeys) {
        if(named() && !foundChosen)ended=View::DriveUnavailable;
        else if(!keys.network())ended=View::NoNetworkName;
        else if(due) {
            show([&](View& v){v.state=View::Joining;v.jobs=static_cast<uint16_t>(due);});
            if(!join(keys))ended=View::NotJoined;
            else {
                show([](View& v){v.state=View::Sending;});
                unsigned job=0;bool stopped[up::serviceCount]{},tried[up::serviceCount]{};
                const uint32_t header=static_cast<uint32_t>(strlen(matchlog::recHeader));
                // A drive at a time, to every service it is owed to, so one counted as sent is done with.
                for(size_t i=0;i<foundCount && !over();++i) {
                    if(!chosen(found[i]))continue;
                    bool begun=false,whole=true;
                    for(const up::Service service:order) {
                        const size_t s=static_cast<size_t>(service);
                        if(!takesPart(service,named(),!tried[s]))continue;
                        bool known=false;const up::Marks marks=marksOf(found[i].number,found[i].size,&known);
                        if(up::due(service,keys,{found[i].size,false,header},marks)!=up::Due::Yes)continue;
                        if(!known){whole=false;Serial.printf("UPLOAD,service=%u,file=%u,marks_unread=1\n",static_cast<unsigned>(s),found[i].number);continue;}      // It may have had it.
                        if(!begun){begun=true;++job;show([&](View& v){v.job=static_cast<uint16_t>(job);v.percent=0;});}
                        if(stopped[s] || over()){whole=false;continue;}
                        tried[s]=true;show([&](View& v){v.to=static_cast<uint8_t>(s);v.phase=View::Moving;v.percent=0;});
                        unsigned parts=0;
                        const up::Verdict verdict=sendOne(service,keys,found[i],parts);
                        if(verdict!=up::Verdict::Sent)whole=false;
                        else show([&](View& v){++v.service[s].ran;});
                        if(verdict==up::Verdict::StopService){stopped[s]=true;show([&](View& v){v.service[s].stopped=true;});}
                    }
                    if(begun && whole)++sentFiles;
                }
                show([](View& v){v.to=View::services;});
                card(Op::Close);
                ended=View::Done;
            }
            show([](View& v){v.state=View::Finishing;});
            leave();
        } else ended=View::Done;
        left=count(keys,false);
        if(named())left=owed(keys,foundChosen);          // Of what was asked for, not of the whole card.
    }
    keys.wipe();
    Serial.printf("UPLOAD,run=%d,ended=%u,sent=%u,left=%u,recordings=%u,internal_free=%u,stack_left=%u\n",send,static_cast<unsigned>(ended),sentFiles,left,
                  static_cast<unsigned>(foundCount),static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    if(send){last.ended=static_cast<uint8_t>(ended);last.sent=static_cast<uint16_t>(sentFiles);last.asked=static_cast<uint16_t>(due);last.set=lastSet;}
    show([&](View& v){
        v.state=View::Idle;
        if(send || !haveKeys)v.ended=ended;                 // A count that went well leaves the last run's word standing.
        if(send){v.sentNow=static_cast<uint16_t>(sentFiles);v.askedNow=static_cast<uint16_t>(due);}
    });
}
static std::atomic<bool> sendWanted{false};
static void task(void*) {
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        run(sendWanted.load());
        running.store(false);
    }
}
static bool start(bool send) {
    if(!send && matchlog::recording.load())return false;   // Counting reads the card: not while a recording is being written.
    if(running.exchange(true))return false;
    if(!answered){answered=xSemaphoreCreateBinary();viewLock=xSemaphoreCreateMutex();}
    if(!found)found=static_cast<Found*>(heap_caps_malloc(mostFound*sizeof(Found),MALLOC_CAP_SPIRAM));
    if(!io)io=static_cast<uint8_t*>(heap_caps_malloc(ioBytes+answerBytes+bodyBytes+sizeof(up::Cuts),MALLOC_CAP_SPIRAM));
    if(io){answer=reinterpret_cast<char*>(io)+ioBytes;body=answer+answerBytes;body[0]=0;if(!cuts)cuts=new(body+bodyBytes) up::Cuts;}
    for(size_t s=0;s<up::serviceCount;++s)shared.service[s].described=up::described[s];
    static TaskHandle_t handle=nullptr;static StaticTask_t control;static constexpr uint32_t stackBytes=16384;
    if(!handle && answered && viewLock && found && io) {
        if(auto* stack=static_cast<StackType_t*>(heap_caps_malloc(stackBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)))
            handle=xTaskCreateStatic(task,"upload",stackBytes,nullptr,1,stack,&control);
    }
    if(!handle) {
        if(viewLock)show([](View& v){v.state=View::Idle;v.ended=View::NoMemory;});
        running.store(false);
        return true;                                      // Asked and answered: not asked again.
    }
    sendWanted.store(send);
    xTaskNotifyGive(handle);
    return true;
}
// In the UI loop: pass on what the page asks for, and tell it how things stand.
static void restartSoon(const char* why) {
    Serial.printf("UPLOAD,restart=%s\n",why);
    ::selfupdate::leaving();
    delay(300);
    ESP.restart();
}
static void step() {
    auto& files=theScreen().files();
    static uint32_t asked=0,shown=0,cancelAsked=0,countAsked=0;
    if(uploadOnly) {
        // Started to send: open the page, make the one run, show how it went, go back to Lookout.
        static uint8_t stage=0;static uint32_t at=0;
        if(stage==0 && millis()>4000){theScreen().showUploads();cancelled.store(false);start(true);stage=1;}
        else if(stage==1 && !running.load()){stage=2;at=millis();}
        else if(stage==2 && millis()-at>=4000)restartSoon("back_to_lookout");
        if(files.wantsCancel()!=cancelAsked){cancelAsked=files.wantsCancel();cancelled.store(true);Serial.println("UPLOAD,cancel=1");}
        if(millis()-movedAt.load()>900000)restartSoon("too_long");     // Never stuck here: a quarter of an hour at most on a tenth of one body, its packing or the reading through.
    } else {
        // Back from a run: say how it went, on the page, once.
        static bool told=false;
        if(!told && millis()>3000) {
            told=true;
            if(last.set==lastSet) {
                last.set=0;
                if(!viewLock)viewLock=xSemaphoreCreateMutex();
                if(viewLock)show([](View& v){v.ended=static_cast<View::Ended>(last.ended);v.sentNow=last.sent;v.askedNow=last.asked;});
                theScreen().showUploads();
            }
        }
        bool wanted=files.wantsUpload()!=asked;
#ifdef LOOKOUT_UPLOAD_AUTOSTART
        // Bench only: one SEND by itself, half a minute after the first start since power came on.
        if(autoDone!=markSet && millis()>30000){autoDone=markSet;wanted=true;Serial.println("UPLOAD,autostart=1");}
        else
#endif
        if(wanted)asked=files.wantsUpload();
        if(wanted) {
            if(!viewLock)viewLock=xSemaphoreCreateMutex();
            if(matchlog::recording.load() || matchlog::recClosing.load() || matchlog::trackClosing.load()) {
                if(viewLock)show([](View& v){v.state=View::Idle;v.ended=View::Recording;});
            } else if(files.uploadFromDrive() && !matchlog::driveUploadAvailable()) {
                if(viewLock)show([](View& v){v.state=View::Idle;v.ended=View::DriveUnavailable;});
            } else {
                char marks[40];const char* one=files.uploadFile();
                bootFile=one[0] && up::marksName(marks,sizeof marks,one)?static_cast<uint32_t>(atoi(one+17))+1:0;
                bootFileBytes=bootFile && files.uploadFromDrive()?matchlog::savedDriveBytes:0;
                bootDriveCount=static_cast<uint32_t>(files.uploadDriveCount());
                for(size_t i=0;i<bootDriveCount;++i)bootDrives[i]=static_cast<uint16_t>(lookout::folders::firstFolderId+files.uploadDrives()[i]);
                bootMark=markSet;restartSoon(bootFile?"to_send_one":bootDriveCount?"to_send_drives":"to_send");
            }
        } else if(files.wantsCount()!=countAsked && theScreen().child()==lookout::LookoutApp::Files &&
                  files.page()==lookout::FilesApp::Upload) {
            // A count of what is due, each time the page asks. Not while recording, or while one is going on: then it waits.
            const uint32_t count=files.wantsCount();
            if(start(false))countAsked=count;
        }
    }
    const uint32_t now=revision.load();
    if(viewLock && now!=shown) {
        shown=now;
        xSemaphoreTake(viewLock,portMAX_DELAY);const View copy=shared;xSemaphoreGive(viewLock);
        theScreen().filesUploads(copy);
    }
}
}
