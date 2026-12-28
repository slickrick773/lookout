// The four diagnostic files on the 4.3" board's card, the loop's half (src/manager_logs.h): the handheld's
// scan journal, coverage, nodes and channels files, in its folders and under its names, so that
// tools/ride_report.py reads this board's card as it reads a handheld's. Included by manager.cpp after the
// pages and the phone link. After each pass of the feed the loop makes that pass's lines and puts them in
// queues in external memory; the card's task writes them (manager_logs_card_run.h).
//
// What a board's columns mean where they are not the handheld's is at the head of src/manager_logs.h.
// The port says counts only.
#pragma once
#include <esp_heap_caps.h>
#include <esp_random.h>

namespace logs {
using lookout::manager::Logs;
static uint32_t passSeen=0;
// Once the pages are up. Without the memory there are no such files, and everything else goes on.
static void start() {
    uint8_t* rings=static_cast<uint8_t*>(heap_caps_malloc(Logs::ringBytes,MALLOC_CAP_SPIRAM));
    Logs* made=rings?pages::make<Logs>(rec::cardRoot,rings,esp_random()%60000u+1):nullptr;
    if(pages::feed)passSeen=pages::feed->counts().passes;
    files.store(made,std::memory_order_release);
    std::printf("S31LOGS,start,room=%d,bytes=%u\n",made!=nullptr,static_cast<unsigned>(sizeof(Logs)+Logs::ringBytes));
}
// Every turn of the loop, after the pages' own: a pass made since the last has its lines made now.
static void step(uint32_t now) {
    Logs* all=files.load(std::memory_order_relaxed);
    if(!all || !pages::feed || !deal)return;
    const uint32_t passes=pages::feed->counts().passes;
    if(passes==passSeen)return;
    passSeen=passes;
    Logs::Board b;
    const uint32_t knew=said.load(std::memory_order_relaxed);
    b.now=now;b.nodesOn=knew&1u;b.handHeard=knew&2u;b.fix=knew&4u;b.dated=knew&8u;b.satellites=knew>>8;
    portENTER_CRITICAL(&rec::guard);const uint32_t notWritten=rec::shown.notWritten;portEXIT_CRITICAL(&rec::guard);
    b.recording=rec::isOpen.load();b.recordingErrors=rec::writeFailed.load();b.recordingDropped=notWritten+rec::queueDropped.load()+rec::ownDropped.load();
    b.internalFree=static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));b.internalLow=static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    b.psramFree=static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));b.psramLow=static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
#ifdef S31_BURST
    b.spectrumOpen=burstrun::pageOpen;                     // The bursts' SPECTRUM page is showing, as the handheld's column says of its own.
#endif
#ifdef S31_BLE
    lookout::manager::PhoneFed fed;
    if(phone::lines){fed=phone::lines->fed();b.link=&phone::linkNow;b.fed=&fed;}
#endif
    all->pass(*pages::feed,*pages::wifi,*pages::ble,pages::probers,pages::clients,*deal,b,
              [](bool hold){if(hold)portENTER_CRITICAL(&dealGuard);else portEXIT_CRITICAL(&dealGuard);});
}
// Every five seconds. Each file's number (-1 when none is open), and counts. frames_dropped: the nodes' frames
// the card's task had no room for in its queue, S31REC's own figure, here to be read beside the files'.
// record_stack_left: the least that task's stack has had, in bytes.
static void line() {
    Logs* all=files.load(std::memory_order_relaxed);
    if(!all){std::printf("S31LOGS,there=0\n");return;}
    const Logs::Counts c=all->counts();
    std::printf("S31LOGS,there=1,journal=%d,coverage=%d,nodes=%d,channels=%d,files=%lu,bytes=%lu,waiting=%lu,dropped=%lu,errors=%lu,restarts=%lu,"
                "windows=%lu,closed=%lu,pass_records=%lu,journal_refused=%lu,rows=%lu,node_lines=%lu,channel_lines=%lu,round_nodes=%lu,round_channels=%lu,"
                "frames_dropped=%lu,record_stack_left=%lu\n",
                c.file[Logs::Journal],c.file[Logs::Coverage],c.file[Logs::Nodes],c.file[Logs::Channels],(unsigned long)c.files,
                (unsigned long)(c.bytes[0]+c.bytes[1]+c.bytes[2]+c.bytes[3]),(unsigned long)c.waiting,(unsigned long)c.dropped,(unsigned long)c.errors,(unsigned long)c.restarts,
                (unsigned long)c.windowsOpened,(unsigned long)c.windowsClosed,(unsigned long)c.passRecords,(unsigned long)c.journalRefused,(unsigned long)c.coverageRows,
                (unsigned long)c.nodeLines,(unsigned long)c.channelLines,(unsigned long)c.roundNodes,(unsigned long)c.roundChannels,
                (unsigned long)rec::queueDropped.load(),(unsigned long)stackLeft.load());
}
}
