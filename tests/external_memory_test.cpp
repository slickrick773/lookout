// The 3.5" handheld's external memory at its fullest, piece by piece: a map and a camera file on the card, MAPPED ALPR on, the
// holder's own list, the earlier drives' file at its most, the phone, a node of a manager, UPLOADS opened, and recordings made. All of it
// must leave the map, the readers told on the way, the earlier drives and a saved drive what their rules ask for (src/external_memory.h).
//
// That all fits is not enough, so the orders in which it is taken and given back are tried as well, by the heap's own rule (board_heap.h).
//
// The source is read too: every line that takes external memory must be one of the pieces here, once for each piece it takes. A new piece
// fails until it has a row, and a row whose line has gone fails until it is taken out. Any other way to ask for memory that is not a page's
// own (malloc, new, a vector) fails too, as what is large of that goes outside by itself. Not read: the kit's own headers (kit/include)
// and the libraries. Nothing here has been measured but what `measured` says.
#include "arduino_names.h"
#include "board_heap.h"
#include "external_memory.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include "device_tracker.h"
#include "phone_network_feed.h"
#include "phone_device_feed.h"
#include "ride_capacity.h"
#include "drone_relay.h"
#include "drone_facts.h"
#include "tag_places.h"
#include "drive_summary.h"
#include "driven_way.h"
#include "channel_activity.h"
#include "air_alerts.h"
#include "own_watch.h"
#include "met_before.h"
#include "hand_over.h"
#include "node_comings.h"
#include "node_lend.h"
#include "pairing_app.h"
#include "told_alerts.h"
#include "radar.h"
#include "radar_hop.h"
#include "spectrum_app.h"
#include "client_record.h"
#include "frame_ring.h"
#include "pcap_join.h"
#include "upload_plan.h"
#include "skateboard/core/beacon_frame.h"
#include "skateboard/core/node_link.h"
#include "skateboard/core/record_gate.h"
#include "skateboard/core/storage_owner.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <regex>
#include <string>
#include <vector>
using namespace lookout;
namespace mem=lookout::memory;
namespace {
// Kept: from its first use until a restart. Map: the map's room, the same, but let go for makers' names that need more than they have.
// Recorded: from the first recording on. Saved: while a saved drive is read, and only where there is no map's room to read it in. Moment:
// taken and given back in one pass. Not: never beside the others, `what` says why.
enum When : uint8_t {Kept,Map,Recorded,Saved,Moment,Not};
struct Piece {const char* file;const char* site;When when;std::size_t bytes,times;const char* what;};
// The desk's pointers are twice as wide as the board's. Where a kind holds many the difference is taken off, by the sizes of both
// builds; the rest, some 3 KB in all, is left in.
constexpr std::size_t appWider=42832,feedWider=32796,passWider=4096,twinWider=3072,radarWider=2048,pairedWider=1908;
using Gate=skateboard::core::RecordGate;
constexpr std::size_t distinct=sizeof(drives::Distinct)+drives::Distinct::slots*sizeof(uint32_t),distinctTold=sizeof(drives::Distinct)+1024*sizeof(uint32_t);
constexpr std::size_t owner=sizeof(StorageOwner),ring=64*1024;
constexpr std::size_t savedDrive=distinct+sizeof(drives::Reader)+sizeof(drives::Route)+16384;
#define MAIN "firmware/ws_c5_35/src/main.cpp"
#define RUN "firmware/ws_c5_35/src/"
#define PLATFORM "kit/platform/esp32-c5/"
const Piece pieces[]={
    // The makers' names, the map and what is told of a drive.
    {MAIN,"heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT))))return false",Kept,mem::makersNames,1,"makers' names"},
    {RUN "map_run.h","heap_caps_aligned_alloc(alignof(Room),sizeof(Room)",Map,mem::mapRoom,1,"the map's picture and its readers"},
    {RUN "map_run.h","sizeof(Kept),MALLOC_CAP_SPIRAM",Kept,mem::mapKept,1,"what the card's maps are"},
    {RUN "map_run.h","sizeof(lookout::drives::DrivenWay),MALLOC_CAP_SPIRAM",Kept,sizeof(drives::DrivenWay),1,"DRIVE's way"},
    {RUN "map_run.h","heap_caps_calloc(1,sizeof(FIL),MALLOC_CAP_SPIRAM)",Kept,mem::fatFile,1,"the map's file"},
    {RUN "map_run.h","heap_caps_malloc(sizeof(Reading),MALLOC_CAP_SPIRAM)",Moment,mem::mapReading,1,"the card's maps being looked at"},
    {RUN "map_run.h","sizeof(AheadRoom),MALLOC_CAP_SPIRAM",Kept,mem::readersAhead,1,"MAPPED ALPR"},
    {RUN "met_before_run.h","sizeof(Held),MALLOC_CAP_SPIRAM",Kept,mem::earlierHeld,1,"earlier drives"},
    {RUN "met_before_run.h","heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM)",Kept,mem::earlierTable,1,"earlier drives, their file"},
    {RUN "own_watch_run.h","sizeof(own::OwnWatch),MALLOC_CAP_SPIRAM",Kept,sizeof(ownwatch::OwnWatch),1,"the holder's own list"},
    // A recording's tables, and what reads a saved drive.
    {MAIN,"heap_caps_malloc(gateSlots*sizeof(Entry),MALLOC_CAP_SPIRAM)",Recorded,recordGateSlots*sizeof(Gate::Entry),1,"each thing's last row"},
    {MAIN,"recThings=distinctSet(",Recorded,distinct,1,"things of the drive"},
    {MAIN,"recTold=distinctSet(",Recorded,distinctTold,1,"things told on the drive"},
    {MAIN,"auto* at=static_cast<uint8_t*>(heap_caps_malloc(sizeof(lookout::drives::Distinct)+slots",Not,0,0,"counted where distinctSet is called"},
    {MAIN,"static lookout::drives::Distinct* distinctSet(",Not,0,0,"the function itself"},
    {RUN "map_run.h","heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM)",Saved,savedDrive,1,"a saved drive, read with no map's room"},
    {MAIN,"    file=static_cast<FIL*>(heap_caps_calloc(1,sizeof(FIL),MALLOC_CAP_SPIRAM))",Kept,mem::fatFile,1,"a saved drive's file"},
    {MAIN,"handed=static_cast<lookout::drives::Route*>(",Kept,sizeof(drives::Route),1,"a saved drive's way, handed over"},
    {MAIN,"drawn=static_cast<lookout::drives::Route*>(",Kept,sizeof(drives::Route),1,"a saved drive's way, drawn"},
    // The screen and its tables.
    {MAIN,"sizeof(lookout::LookoutApp),MALLOC_CAP_SPIRAM",Kept,sizeof(LookoutApp)-appWider,1,"every page"},
    {MAIN,"sizeof(lookout::NetworkTracker),MALLOC_CAP_SPIRAM",Kept,sizeof(NetworkTracker),1,"networks"},
    {MAIN,"sizeof(lookout::ProbeTracker),MALLOC_CAP_SPIRAM",Kept,sizeof(ProbeTracker),1,"probes"},
    {MAIN,"sizeof(skateboard::core::ClientTracker),MALLOC_CAP_SPIRAM",Kept,sizeof(skateboard::core::ClientTracker),1,"clients"},
    {MAIN,"sizeof(lookout::DeviceTracker),MALLOC_CAP_SPIRAM",Kept,sizeof(DeviceTracker),1,"Bluetooth devices"},
    {MAIN,"sizeof(lookout::DroneFacts),MALLOC_CAP_SPIRAM",Kept,sizeof(DroneFacts),1,"drones"},
    {MAIN,"sizeof(lookout::TagPlaces),MALLOC_CAP_SPIRAM",Kept,sizeof(TagPlaces),1,"where trackers were heard"},
    {MAIN,"sizeof(lookout::ChannelActivity),MALLOC_CAP_SPIRAM",Kept,sizeof(ChannelActivity),1,"what each channel carries"},
    {MAIN,"heap_caps_calloc(mostWaiting,sizeof *waiting,MALLOC_CAP_SPIRAM)",Kept,mem::busyWaiting*sizeof(skateboard::core::HeardDevice),1,"nodes' devices waiting"},
    {MAIN,"heap_caps_calloc(most,sizeof(lookout::airalert::Net),MALLOC_CAP_SPIRAM)",Kept,256*sizeof(airalert::Net)-twinWider,1,"networks looked at for a twin"},
    {MAIN,"signals=static_cast<int8_t*>(heap_caps_calloc(most,1,MALLOC_CAP_SPIRAM))",Kept,256,1,"their signals"},
    {MAIN,"channels=static_cast<uint8_t*>(heap_caps_calloc(most,1,MALLOC_CAP_SPIRAM))",Kept,256,1,"their channels"},
    {MAIN,"airalert::Findings::nameCap,MALLOC_CAP_SPIRAM",Kept,airalert::Findings::logCapacity*airalert::Findings::nameCap,1,"names for the air alerts' lines"},
    {MAIN,"sizeof(lookout::airalert::TwinWatch::Room),MALLOC_CAP_SPIRAM",Kept,sizeof(airalert::TwinWatch::Room),1,"twins watched"},
    {MAIN,"heap_caps_malloc(32*sizeof(TaskStatus_t),MALLOC_CAP_SPIRAM)",Kept,mem::taskList,1,"the TASKS line"},
    {RUN "paired_page_run.h","sizeof(lookout::PairingApp),MALLOC_CAP_SPIRAM",Kept,sizeof(PairingApp)-pairedWider,1,"PAIRED BOARDS"},
    {RUN "self_update_run.h","sizeof(Page),MALLOC_CAP_SPIRAM",Kept,mem::updatePage,1,"UPDATE LOOKOUT"},
    {MAIN,"xTaskCreateWithCaps(task,\"gps\",4608,nullptr,1,&taskHandle,MALLOC_CAP_SPIRAM)",Kept,4608,1,"the GPS task's stack"},
    {RUN "turn_run.h","xTaskCreateWithCaps(task,\"turn\",4096,nullptr,2,&handle,MALLOC_CAP_SPIRAM)",Kept,4096,1,"the turn task's stack"},
    // The card's writers.
    {MAIN,"uint8_t* const ring=static_cast<uint8_t*>(heap_caps_malloc(ringBytes,",Kept,ring,1,"alert log waiting"},
    {MAIN,"heap_caps_malloc(lookout::recordingQueueBytes,MALLOC_CAP_SPIRAM)",Kept,recordingQueueBytes,1,"recording waiting"},
    {MAIN,"journalRing=static_cast<uint8_t*>(heap_caps_malloc(ringBytes,",Kept,ring,1,"journal waiting"},
    {MAIN,"coverageRing=static_cast<uint8_t*>(heap_caps_malloc(ringBytes,",Kept,ring,1,"coverage waiting"},
    {MAIN,"heap_caps_malloc(nodesRingBytes,MALLOC_CAP_SPIRAM)",Kept,16*1024,1,"nodes waiting"},
    {MAIN,"nodesOwner=make(",Kept,owner,1,"nodes' writer"},
    {MAIN,"channelsRing=static_cast<uint8_t*>(heap_caps_malloc(clientsRingBytes,",Kept,32*1024,1,"channels waiting"},
    {MAIN,"channelsOwner=make(",Kept,owner,1,"channels' writer"},
    {MAIN,"clientsRing=static_cast<uint8_t*>(heap_caps_malloc(clientsRingBytes,",Kept,32*1024,1,"clients waiting"},
    {MAIN,"heap_caps_malloc(trackRingBytes,MALLOC_CAP_SPIRAM)",Kept,16*1024,1,"track waiting"},
    {MAIN,"    owner=make(",Kept,owner,1,"alert log's writer"},
    {MAIN,"recOwner=make(",Kept,owner,1,"recording's writer"},
    {MAIN,"journalOwner=make(",Kept,owner,1,"journal's writer"},
    {MAIN,"coverageOwner=make(",Kept,owner,1,"coverage's writer"},
    {MAIN,"clientsOwner=make(",Kept,owner,1,"clients' writer"},
    {MAIN,"trackOwner=make(",Kept,owner,1,"track's writer"},
    {MAIN,"&to==static_cast<Sink*>(&recSink)?MALLOC_CAP_INTERNAL:MALLOC_CAP_SPIRAM",Not,0,0,"a bench build"},
    {MAIN,"        void* at=heap_caps_aligned_alloc(alignof(lookout::StorageOwner),sizeof(lookout::StorageOwner),MALLOC_CAP_SPIRAM)",Not,0,0,"counted where make is called"},
    {MAIN,"heap_caps_malloc(frameRingBytes,MALLOC_CAP_SPIRAM)",Kept,256*1024,1,"frames heard"},
    {MAIN,"heap_caps_malloc(captureQueueBytes,MALLOC_CAP_SPIRAM)",Kept,128*1024,1,"capture waiting"},
    {MAIN,"sizeof(lookout::FrameRing),MALLOC_CAP_SPIRAM",Kept,sizeof(FrameRing),1,"frames heard, their list"},
    {MAIN,"sizeof(lookout::pcap::JoinedSink),MALLOC_CAP_SPIRAM",Kept,sizeof(pcap::JoinedSink),1,"capture's file"},
    {MAIN,"ownerRoom=heap_caps_aligned_alloc(",Kept,owner,1,"capture's writer"},
    {MAIN,"void* a=heap_caps_aligned_alloc(alignof(lookout::ClientMarks)",Kept,sizeof(ClientMarks),1,"clients written"},
    {MAIN,"void* b=heap_caps_aligned_alloc(alignof(lookout::ClientMarks)",Kept,sizeof(ClientMarks),1,"probers written"},
    {MAIN,"bufferSet=file.setBufferSize(fileBufferBytes)",Kept,mem::fileBuffer,mem::openFiles,"the nine writers' open files"},
    {MAIN,"if(loading)loading.setBufferSize(",Moment,mem::fileBuffer,1,"the makers' names being read"},
    {MAIN,"        if(file)file.setBufferSize(",Moment,mem::fileBuffer,1,"a saved file being looked at"},
    {RUN "card_put_run.h","heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM)",Kept,mem::cardPut,1,"files through the cable"},
    {RUN "card_holds_run.h","heap_caps_malloc(room,MALLOC_CAP_SPIRAM)",Moment,1024,1,"what the card holds"},
    {RUN "card_holds_run.h","file.setBufferSize(",Not,0,0,"one at a time, and never beside a saved file looked at, which is as large"},
    {RUN "card_holds_run.h","image.setBufferSize(",Not,0,0,"the same"},
    // The radios, the phone and the nodes.
    {PLATFORM "wifi_scan.h","s.heard=static_cast",Kept,2*mem::networksAPass*sizeof(skateboard::core::NetworkTracker::Sighting)-passWider,1,"networks of a pass"},
    {PLATFORM "wifi_scan.h","s.records=static_cast",Kept,mem::networksAPass*mem::driverRecord,1,"the driver's records"},
    {PLATFORM "wifi_scan.h","s.probes=static_cast",Kept,mem::probersAPass*sizeof(ProbeTracker::Sighting),1,"probers of a pass"},
    {PLATFORM "wifi_scan.h","s.asked=static_cast",Kept,mem::probersAPass*13,1,"names they asked for"},
    {PLATFORM "wifi_scan.h","s.others=static_cast",Kept,mem::devicesFromNodes*sizeof(skateboard::core::HeardDevice),1,"devices from nodes"},
    {PLATFORM "wifi_scan.h","s.activity=static_cast",Kept,64*sizeof(skateboard::core::ChannelCount),1,"channels from nodes"},
    {PLATFORM "wifi_scan.h","sizeof(core::ChannelTally),MALLOC_CAP_SPIRAM",Kept,sizeof(skateboard::core::ChannelTally),1,"what the channels carry"},
    {PLATFORM "wifi_scan.h","sizeof(core::BeaconNetwork),MALLOC_CAP_SPIRAM",Kept,mem::beaconsAPass*sizeof(skateboard::core::BeaconNetwork),1,"beacons of a pass"},
    {PLATFORM "wifi_scan.h","heap_caps_calloc(beaconSlots,sizeof(uint16_t),MALLOC_CAP_SPIRAM)",Kept,1024*2,1,"their index"},
    {PLATFORM "wifi_scan.h","s.beaconNames=static_cast",Kept,mem::beaconsAPass*33,1,"their names"},
    {PLATFORM "wifi_scan.h","s.links=static_cast",Kept,mem::clientsAPass*sizeof(skateboard::core::ClientTracker::Sighting),1,"clients of a pass"},
    {PLATFORM "wifi_scan.h","s.linkNames=static_cast",Kept,mem::clientsAPass*13,1,"names they asked for"},
    {PLATFORM "wifi_scan.h","s.early=static_cast",Kept,mem::networksAPass*sizeof(skateboard::core::NetworkTracker::EarlyResult),1,"networks before a pass is over"},
    {PLATFORM "ble_scan.h","s.heard=static_cast",Kept,mem::bluetoothAPass*sizeof(DeviceTracker::Sighting),1,"Bluetooth of a pass"},
    {PLATFORM "ble_scan.h","s.names=static_cast",Kept,mem::bluetoothAPass*(skateboard::core::bleNameMost+1),1,"their names"},
    {PLATFORM "ble_scan.h","s.fromData=static_cast",Kept,mem::bluetoothAPass,1,"whose maker is from its data"},
    {PLATFORM "ble_scan.h","s.others=static_cast",Kept,mem::bluetoothAPass*sizeof(skateboard::core::BleHeard),1,"Bluetooth from nodes"},
    {PLATFORM "ble_scan.h","s.classics=static_cast",Kept,64*sizeof(skateboard::core::ClassicHeard),1,"Classic from nodes"},
    {PLATFORM "ble_bridge.h","heap_caps_malloc(sizeof(Session),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)",Kept,6512,1,"the phone's connection"},
    {MAIN,"heap_caps_malloc(sizeof(Feed),MALLOC_CAP_SPIRAM)",Kept,sizeof(PhoneNetworkFeed<phoneFeedCapacity>)-feedWider,1,"networks waiting for the phone"},
    {MAIN,"heap_caps_malloc(sizeof(DeviceFeed),MALLOC_CAP_SPIRAM)",Kept,sizeof(PhoneDeviceFeed<phoneDeviceFeedCapacity>),1,"Bluetooth waiting for the phone"},
    {MAIN,"static void begin() {if(!waiting)waiting=static_cast<Heard*>(heap_caps_calloc(most,sizeof *waiting,",Kept,mem::bluetoothFromNodes,1,"nodes' Bluetooth waiting"},
    {MAIN,"heap_caps_malloc(sizeof(Classics),MALLOC_CAP_SPIRAM)",Kept,mem::classicsFromNodes,1,"nodes' Classic waiting"},
    {MAIN,"heap_caps_calloc(1,sizeof(Node[mostNodes]),MALLOC_CAP_SPIRAM)",Kept,mem::nodeTable,1,"the nodes"},
    {MAIN,"heap_caps_calloc(most,sizeof *held,MALLOC_CAP_SPIRAM)",Kept,mem::nodesHeld,1,"nodes' networks"},
    {MAIN,"heap_caps_calloc(most,sizeof *frozen,MALLOC_CAP_SPIRAM)",Kept,mem::nodesFrozen,1,"nodes' networks being taken"},
    {MAIN,"sizeof(lookout::NodeComings),MALLOC_CAP_SPIRAM",Kept,sizeof(NodeComings),1,"nodes come and gone"},
    {MAIN,"sizeof(lookout::DroneRelay),MALLOC_CAP_SPIRAM",Kept,sizeof(DroneRelay),1,"drones to hand on"},
    {MAIN,"sizeof(lookout::told::Teller),MALLOC_CAP_SPIRAM",Kept,sizeof(told::Teller),1,"alerts to hand on"},
    {MAIN,"sizeof(lookout::told::Heard),MALLOC_CAP_SPIRAM",Kept,sizeof(told::Heard),1,"a manager's alerts"},
    {MAIN,"sizeof(lookout::handover::Waiting),MALLOC_CAP_SPIRAM",Kept,sizeof(handover::Waiting),1,"Bluetooth to hand on"},
    {MAIN,"heap_caps_malloc(link::maxFrame,MALLOC_CAP_SPIRAM)",Kept,skateboard::core::nodelink::maxFrame,1,"a frame to a manager"},
    {RUN "lent_run.h","sizeof(lookout::lend::Sitter),MALLOC_CAP_SPIRAM",Kept,sizeof(lend::Sitter),1,"lent to a manager"},
    {"src/pairing_run.h","heap_caps_malloc(size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)",Kept,1688,1,"the paired boards' counts"},
    {RUN "spectrum_live.h","sizeof(Work),MALLOC_CAP_SPIRAM",Kept,mem::spectrumWork,1,"SPECTRUM's work"},
    {RUN "spectrum_live.h","sizeof(lookout::SpectrumRoom),MALLOC_CAP_SPIRAM",Kept,sizeof(SpectrumRoom),1,"SPECTRUM's page"},
    {RUN "radar_run.h","heap_caps_calloc(ringSize,sizeof(Heard),MALLOC_CAP_SPIRAM)",Kept,mem::radarRing,1,"RADAR's readings"},
    {RUN "radar_run.h","sizeof(lookout::Radar),MALLOC_CAP_SPIRAM",Kept,sizeof(Radar)-radarWider,1,"RADAR's page"},
    {RUN "radar_hop_run.h","sizeof(rh::Channels),MALLOC_CAP_SPIRAM",Kept,sizeof(radarhop::Channels),1,"RADAR's channels"},
    {RUN "radar_hop_run.h","xTaskCreateWithCaps(task,\"radarhop\",4096,nullptr,1,&handle,MALLOC_CAP_SPIRAM)",Kept,4096,1,"RADAR's task's stack"},
    // UPLOADS, once it has counted what is to be sent.
    {RUN "upload_run.h","heap_caps_malloc(mostFound*sizeof(Found),MALLOC_CAP_SPIRAM)",Kept,mem::uploadFound,1,"recordings to send"},
    {RUN "upload_run.h","heap_caps_malloc(ioBytes+answerBytes+bodyBytes+sizeof(up::Cuts),MALLOC_CAP_SPIRAM)",Kept,mem::uploadIo,1,"UPLOADS's reading"},
    {RUN "upload_run.h","heap_caps_malloc(stackBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)",Kept,mem::uploadStack,1,"UPLOADS's task's stack"},
    {RUN "upload_run.h","heap_caps_malloc(sizeof(Secrets),MALLOC_CAP_SPIRAM)",Kept,mem::uploadSecrets,1,"the services' keys while sending"},
    {RUN "upload_keys.h","heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM)",Moment,2*upload::keysFileLongest+sizeof(upload::Keys),1,"the services' keys being read"},
    {RUN "upload_keys.h","sizeof(up::KeyEdits),MALLOC_CAP_SPIRAM",Moment,sizeof(upload::KeyEdits),1,"the services' keys being typed"},
    // Not beside any of it.
    {RUN "upload_run.h","heap_caps_malloc(sizeof(tdefl_compressor),MALLOC_CAP_SPIRAM)",Not,0,0,"a start that only sends"},
    {RUN "upload_run.h","packed.data=static_cast",Not,0,0,"a start that only sends"},
    {RUN "upload_run.h","static void* tlsRoom(",Not,0,0,"a start that only sends or updates"},
    {RUN "self_update_run.h","heap_caps_calloc(1,sizeof(Work),MALLOC_CAP_SPIRAM)",Not,0,0,"a start that only updates this board"},
    {RUN "node_update_run.h","heap_caps_malloc(pack::headBytes,MALLOC_CAP_SPIRAM)",Not,0,0,"a start that only updates nodes"},
    {RUN "node_update_run.h","io=static_cast<uint8_t*>(heap_caps_malloc(ioBytes,",Not,0,0,"a start that only updates nodes"},
    {RUN "node_update_run.h","heap_caps_malloc(stackBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)",Not,0,0,"a start that only updates nodes"},
    {PLATFORM "node_update.h","malloc(pieceBytes)",Not,0,0,"a node's, not this board's"},
    {RUN "charge_mode.h","sizeof(lookout::ChargeApp),MALLOC_CAP_SPIRAM",Not,0,0,"a start that only charges"},
    {MAIN,"heap_caps_calloc(lookout::BleHearing::room,",Not,0,0,"a bench build"},
    {RUN "bench_dump.h","heap_caps_calloc(slots,sizeof(Seen),MALLOC_CAP_SPIRAM)",Not,0,0,"a bench build"},
    {RUN "bench_low_mark.h","if(caps&MALLOC_CAP_SPIRAM)",Not,0,0,"a bench build"},
    {RUN "bench_low_mark.h","heap_caps_malloc(stackBytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)",Not,0,0,"a bench build"},
};
// What the libraries take, which no line of ours shows. Reckoned from a handheld with v0.8.0, a card with maps, the makers'
// names held and it a node of a manager: 8,388,608 bytes less the 2,195,252 its MAP line said were free, less every piece above that
// v0.8.0 had taken by then. Some of the nine files' buffers were open and are in it as well as in their row.
constexpr std::size_t measured=75248;

// A block as the heap has it: the checks at both its ends and its own length beside it.
constexpr std::size_t block(std::size_t bytes) {return BoardHeap::size(bytes)+4;}
std::size_t sum(When when) {std::size_t n=0;for(const auto& p:pieces)if(p.when==when)n+=p.times*block(p.bytes);return n;}

// Every line of the handheld's source that takes external memory is a piece above, and every piece is one line.
void everyPieceCounted() {
    namespace fs=std::filesystem;
    std::vector<unsigned> met(std::size(pieces));unsigned wrong=0;
    const std::regex asked("heap_caps_(get|check|print|register)_[a-z_]*\\([^()]*\\)");
    const std::regex takes("MALLOC_CAP_SPIRAM|MALLOC_CAP_DEFAULT|=make\\(|distinctSet\\(|\\.setBufferSize\\(|\\bps_[a-z]*alloc\\(|EXT_RAM_|"
                           "(^|[^_A-Za-z0-9])(malloc|calloc|realloc|strdup)\\(|\\bnew +[A-Za-z_]|std::(vector|string|deque|list|map|set|function|make_unique|make_shared)\\b|\\bString\\b");
    const std::regex one("heap_caps_[a-z_]*alloc\\(|xTaskCreate[A-Za-z]*WithCaps\\(|=make\\(|distinctSet\\(|\\.setBufferSize\\(");
    std::vector<std::string> files;
    for(const char* dir:{"firmware/ws_c5_35/src","kit/platform/esp32-c5","src"})
        for(const auto& at:fs::recursive_directory_iterator(dir))if(const auto e=at.path().extension();e==".h" || e==".cpp" || e==".c")files.push_back(at.path().generic_string());
    assert(files.size()>200);
    for(const auto& name:files) {
        std::ifstream in(name);std::string line;unsigned number=0;
        while(std::getline(in,line)) {
            ++number;
            if(const auto words=line.find("//");words!=std::string::npos)line.resize(words);
            if(!std::regex_search(std::regex_replace(line,asked,""),takes))continue;
            unsigned rows=0;const std::string whole=line+"\n";
            const auto many=std::max<std::ptrdiff_t>(1,std::distance(std::sregex_iterator(line.begin(),line.end(),one),std::sregex_iterator{}));
            for(std::size_t i=0;i<std::size(pieces);++i)if(name==pieces[i].file && whole.find(pieces[i].site)!=std::string::npos){++rows;++met[i];}
            if(rows!=many){++wrong;std::printf("  %s:%u takes %d and is in %u rows of external_memory_test: give each piece one, with its bytes\n",name.c_str(),number,static_cast<int>(many),rows);}
        }
    }
    for(std::size_t i=0;i<std::size(pieces);++i)if(!met[i] || (met[i]>1 && pieces[i].when!=Not)){++wrong;std::printf("  \"%s\" is on %u lines of %s: its row must find one\n",pieces[i].what,met[i],pieces[i].file);}
    assert(!wrong);
}
std::string read(const char* name) {std::ifstream in(name);assert(in);return {std::istreambuf_iterator<char>(in),{}};}
// The one line that begins with `from`, or what is between it and `to`.
std::string part(const std::string& text,const char* from,const char* to) {
    const auto at=text.find(from);assert(at!=std::string::npos);const auto end=text.find(to,at);assert(end!=std::string::npos);
    return text.substr(at,end-at);
}
// The rules are the ones reckoned with here.
void rulesAsReckoned() {
    const auto map=read(RUN "map_run.h"),before=read(RUN "met_before_run.h"),main=read(MAIN);
    const auto has=[](const std::string& in,const char* what){if(in.find(what)!=std::string::npos)return true;std::printf("  not there: %s\n",what);return false;};
    assert(has(map,"leaveFree=lookout::memory::leaveFree;") && has(map,"free>=sizeof(Room)+leaveFree+recordingOwed()?"));
    assert(has(map,"owed=(roomHeld() || !k.packs[inUse].count()?0:sizeof(Room))+leaveFree+recordingOwed();") && has(map,"free>=sizeof(AheadRoom)+owed?"));
    assert(has(before,"owed=(maprun::roomHeld()?0:sizeof(maprun::Room))+maprun::leaveFree+maprun::recordingOwed();"));
    assert(has(main,"leaveFree=lookout::memory::makersLeave;") && has(main,"heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<size+leaveFree"));
    const auto saved=part(main,"namespace drivefacts {\nusing Facts","\nstatic void task(void*)");
    assert(has(map,"wants=bytes+leaveFree+recordingOwed();") && has(saved,"::maprun::forDrive(sizeof(Pieces))"));
    // One that is refused says so on its page, and a saved drive's figures stay.
    assert(has(map,"theScreen().mappedReadersNoRoom(!at);") && has(map,"refusedSaid=mapRefused=!at;") && has(map,"screen.driveMapNoRoom(mapRefused);") && has(saved,"tell(to,Facts::NoMemory,0,&known);"));
    // And the numbers written where they are used, which no other check would see change.
    for(const char* number:{"constexpr size_t ringBytes=64*1024;","constexpr size_t nodesRingBytes=16*1024;","constexpr size_t clientsRingBytes=32*1024;","constexpr size_t trackRingBytes=16*1024;",
                            "constexpr size_t frameRingBytes=256*1024,captureQueueBytes=128*1024;","for(gateSlots=lookout::recordGateSlots;","recThings=distinctSet(lookout::drives::Distinct::slots);",
                            "recTold=distinctSet(1024);","    static constexpr size_t most=256;"})assert(has(main,number));
    assert(has(saved,"pieceBytes=16384;") && has(read(RUN "upload_run.h"),"static constexpr uint32_t stackBytes=16384;") && has(read(RUN "card_holds_run.h"),"room=1024"));
    // What is large is given back in these places and no other: the map's room for names that need more, a saved drive's own memory, and
    // the names for a file that does not fit where they are.
    const auto times=[](const std::string& in,const char* what) {int n=0;for(auto at=in.find(what);at!=std::string::npos;at=in.find(what,at+1))++n;return n;};
    assert(times(map,"heap_caps_free(roomAt)")==1 && times(map,"heap_caps_free(")==3 && !times(saved,"heap_caps_free("));       // The third: the card's maps looked at.
    const auto names=part(main,"\nnamespace vendorLookup {\nstatic QueueHandle_t","\nstatic void service() {");
    assert(times(names,"heap_caps_free(")==1 && has(names,"if(size<=room)return true;\n    if(held)heap_caps_free(held);") && has(names,"::maprun::toHeap();"));
}

// The orders. The rules above say what fits, the heap whether it has a hole for it: what a rule lets be asked for must then be had, in
// whatever order the pieces come.
const Piece& named(const char* what) {for(const auto& p:pieces)if(!std::strcmp(p.what,what))return p;std::printf("  no row: %s\n",what);assert(false);return pieces[0];}
struct Order {
    BoardHeap heap{mem::total};
    std::size_t names=BoardHeap::none,map=BoardHeap::none,ahead=BoardHeap::none,earlier=BoardHeap::none,files[mem::openFiles];
    bool recorded=false,uploads=false;
    static std::size_t of(const char* what) {return named(what).bytes;}
    std::size_t must(std::size_t bytes) {const auto at=heap.take(bytes);assert(at!=BoardHeap::none);return at;}
    // What a start takes, as the table has it, and then the card's: the names, what its maps are, DRIVE's way.
    Order() {
        static const char* const later[]={"makers' names","what the card's maps are","DRIVE's way","MAPPED ALPR","earlier drives, their file","recordings to send","UPLOADS's reading","UPLOADS's task's stack","the nine writers' open files"};
        for(const auto& p:pieces) {
            bool now=p.when==Kept;for(const char* what:later)now=now && std::strcmp(p.what,what);
            if(now)must(p.bytes);
        }
        for(std::size_t left=measured;left>=4152;left-=4152)must(4136);     // The libraries', in pieces as large as an open file.
        for(auto& f:files)f=BoardHeap::none;
        for(int i=0;i<4;++i)file(i);
        const auto loading=must(mem::fileBuffer);names=must(mem::makersNames);heap.give(loading);
        const auto looking=must(mem::mapReading);must(mem::mapKept);must(of("DRIVE's way"));heap.give(looking);
    }
    std::size_t owed() const {return recorded?0:recordGateSlots*sizeof(Gate::Entry)+distinct+distinctTold;}
    std::size_t mapOwed() const {return map==BoardHeap::none?mem::mapRoom:0;}
    // By its rule: true when it was let ask. Then the heap must have it, unless `had` is there to be told.
    bool ask(std::size_t& at,std::size_t bytes,std::size_t beside,bool* had=nullptr) {
        if(heap.free()<bytes+beside+mem::leaveFree+owed())return false;
        at=heap.take(bytes);if(had)*had=at!=BoardHeap::none;else assert(at!=BoardHeap::none);
        return true;
    }
    void askMap() {if(map==BoardHeap::none){const bool let=ask(map,mem::mapRoom,0);assert(let);}}
    void askAhead() {if(ahead==BoardHeap::none){const bool let=ask(ahead,mem::readersAhead,mapOwed());assert(let);}}
    void askEarlier(std::size_t bytes) {                      // Grows, and is made anew after a card has been out.
        if(earlier!=BoardHeap::none)heap.give(earlier);
        earlier=BoardHeap::none;const bool let=ask(earlier,bytes,mapOwed());assert(let);
    }
    void file(int i) {if(files[i]==BoardHeap::none)files[i]=must(mem::fileBuffer);else{heap.give(files[i]);files[i]=BoardHeap::none;}}
    void record() {if(!recorded){recorded=true;must(recordGateSlots*sizeof(Gate::Entry));must(distinct);must(distinctTold);}}
    void openUploads() {if(!uploads){uploads=true;must(mem::uploadFound);must(mem::uploadIo);must(mem::uploadStack);must(mem::uploadSecrets);}}
};
void orders() {
    // Ten thousand steps of all that comes and goes, in orders by chance: each piece is let ask by its rule, and had.
    std::size_t least=mem::total;
    for(unsigned seed=0;seed<200;++seed) {
        std::mt19937 chance(seed);Order o;
        for(int step=0;step<50;++step) {
            switch(chance()%7) {
            case 0: o.askMap();break;
            case 1: o.askAhead();break;
            case 2: o.askEarlier(mem::earlierTable>>chance()%3);break;
            case 3: o.record();break;
            case 4: o.openUploads();break;
            default: o.file(static_cast<int>(chance()%mem::openFiles));break;
            }
        }
        o.askMap();o.askAhead();o.askEarlier(mem::earlierTable);o.record();o.openUploads();
        for(int i=0;i<static_cast<int>(mem::openFiles);++i)if(o.files[i]==BoardHeap::none)o.file(i);
        least=std::min(least,o.heap.free());
    }
    std::printf("  in 200 orders each piece was let ask and had; %zu left at the least\n",least);
    // Why the map's room is lent and not given back: a map, a recording, a saved drive, UPLOADS opened, another saved drive. Given back for
    // each of the two, it is let ask and there is no hole for it.
    const auto given=[](Order& o) {
        o.heap.give(o.map);const auto drive=o.must(savedDrive);o.heap.give(drive);
        bool had=false;const bool let=o.ask(o.map,mem::mapRoom,0,&had);assert(let);return had;
    };
    Order o;o.askMap();o.askAhead();o.askEarlier(752);o.record();
    const bool first=given(o);assert(first);
    o.openUploads();
    const bool second=given(o);assert(!second);
    // And why the makers' names stay where they are: given back, they are not had again, by their own rule let ask or not.
    Order n;n.askMap();n.askAhead();n.askEarlier(mem::earlierTable);n.record();
    n.heap.give(n.names);n.heap.give(n.map);
    assert(n.heap.free()>=mem::makersNames+mem::makersLeave);
    const auto again=n.heap.take(mem::makersNames);assert(again==BoardHeap::none);
}
}
int main() {
    everyPieceCounted();
    rulesAsReckoned();
    orders();
    const std::size_t kept=sum(Kept)+measured,map=sum(Map),recorded=sum(Recorded),saved=sum(Saved),moment=sum(Moment);
    const std::size_t full=kept+map+recorded+moment;
    std::printf("external memory: %zu bytes in %zu pieces, %zu of them the libraries'; %zu left with the map, %zu to spare; %zu left while a saved drive is read with no map, %zu to spare\n",
                full,std::size(pieces),measured,mem::total-full,mem::total-full-mem::leaveFree,mem::total-(full-map+saved),mem::total-(full-map+saved)-mem::leaveFree);
    // The map, the readers on the way and the earlier drives, in whatever order they come and recorded before or not: what one of them asks for
    // is itself, the map's room if it has none yet, the recording's tables if there are none yet, and `leaveFree`. So all are had when all fit.
    assert(full+mem::leaveFree<=mem::total);
    // A saved drive fits in the map's room, and with no map there is as much for it: after a recording, and before one, whose tables are
    // then asked to be left as well.
    assert(savedDrive+16<=mem::mapRoom && full-map+saved+mem::leaveFree<=mem::total);
    // The makers' names of a card put in later that need more than the last ones: the map's room is let go for them too.
    assert(full-map+mem::makersLeave<=mem::total);
    // What a first recording asks for is had from one hole of what is left.
    assert(BoardHeap::lookedFor(recordGateSlots*sizeof(Gate::Entry))<=mem::leaveFree && BoardHeap::lookedFor(distinct)<=mem::leaveFree);
    std::puts("external memory test passed");
}
