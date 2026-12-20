// RADAR while Lookout runs: the radio side of src/radar.h and src/radar_screen.h. Included by main.cpp
// after the run loop.
//
// Nothing here touches the radio (radar_hop_run.h does, while the holder turns). While the page is open, every Bluetooth advertisement the scan
// reports and every beacon (or answer to a probe) the Wi-Fi listener hears is noted with its
// strength, its name if it gives one, and the moment, and the run loop hands those to the page,
// which knows the way the handheld faced at that moment from the gyro (turn_run.h). With the page closed the two taps
// return at once. The scans go on as they were: alerts, the recording and the nodes are not
// disturbed, and a network is heard only while the listener is on its channel.
//
// The readings live in the board's large memory, and so does the page's own room (64 devices);
// internal memory is too short for either.
#include "radar_hop.h"
namespace radarlive {
namespace hop {static void heardOn(uint8_t channel);static void begin();static void step(bool open);static void told();}
struct Heard {uint8_t address[6];int8_t dbm;bool ble;uint8_t channel;uint32_t at;char name[21];};
static constexpr uint32_t ringSize=256;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static Heard* ring=nullptr;static uint32_t head=0,tail=0,dropped=0,taken=0;
static volatile bool open=false;
static lookout::Radar* room=nullptr;
// `name` is as it came off the air, `length` bytes and no end mark: kept only if every byte can be printed.
static void note(const uint8_t address[6],int8_t dbm,bool ble,const uint8_t* name=nullptr,std::size_t length=0,uint8_t channel=0) {
    char said[21]{};
    if(name && length) {                                  // A long name is cut to fit, not thrown away.
        length=std::min(length,sizeof said-1);
        bool plain=true;for(std::size_t i=0;i<length;++i)plain=plain && name[i]>=0x20 && name[i]<0x7F;
        if(plain)std::memcpy(said,name,length);
    }
    portENTER_CRITICAL(&guard);
    if(open && head-tail<ringSize){Heard& h=ring[head%ringSize];std::memcpy(h.address,address,6);h.dbm=dbm;h.ble=ble;h.channel=channel;h.at=millis();std::memcpy(h.name,said,sizeof said);++head;}
    else if(open)++dropped;
    portEXIT_CRITICAL(&guard);
}
// On the Bluetooth host's task, for every report of the scan.
static void bleReport(const ble_gap_disc_desc& d) {
    if(!open)return;
    uint8_t address[6];for(int i=0;i<6;++i)address[i]=d.addr.val[5-i];   // The host has it last byte first.
    // Its name, if this advertisement carries one: the whole one (type 9) or a shortened one (8). Without one,
    // its maker by the company number in its maker's data (type 0xFF), for the few the kit knows by name.
    const uint8_t* name=nullptr;std::size_t length=0;const char* maker=nullptr;
    for(std::size_t i=0;i+1<d.length_data && d.data[i];i+=d.data[i]+1u) {
        if(i+d.data[i]>=d.length_data)break;
        if(d.data[i+1]==0x09 || (d.data[i+1]==0x08 && !name)){name=d.data+i+2;length=d.data[i]-1u;}
        else if(d.data[i+1]==0xFF && d.data[i]>=3) {       // Apple's own messages say what kind they are; else the maker.
            const uint16_t company=static_cast<uint16_t>(d.data[i+2]|d.data[i+3]<<8);
            const char* kind=company==0x004C?skateboard::bleAppleMessage(skateboard::core::bleMakerData(company,d.data+i+4,d.data[i]-3u)):nullptr;
            maker=kind?kind:skateboard::bleManufacturerName(company);
        }
    }
    if(!name && maker){name=reinterpret_cast<const uint8_t*>(maker);length=std::strlen(maker);}
    note(address,static_cast<int8_t>(d.rssi),true,name,length);
}
// On the Wi-Fi task, for every frame the listener hears: only a beacon or an answer to a probe counts,
// sent by an access point at one strength.
static void wifiFrame(const wifi_promiscuous_pkt_t* packet,wifi_promiscuous_pkt_type_t type) {
    if(!open || type!=WIFI_PKT_MGMT || packet->rx_ctrl.sig_len<24)return;
    if(packet->payload[0]!=0x80 && packet->payload[0]!=0x50)return;
    // The network's name is the first thing after the fixed part, when it gives one.
    const uint8_t* body=packet->payload;const std::size_t size=packet->rx_ctrl.sig_len;
    const bool named=size>=38 && body[36]==0 && body[37]>0 && body[37]<=32 && size>=38u+body[37];
    // Heard from a channel beside its own it reads weaker, by the channel and not by the way faced: not a reading.
    const uint8_t own=lookout::radarhop::ownChannel(body,size>=4?size-4:0,static_cast<uint8_t>(packet->rx_ctrl.channel));
    if(!own)return;
    hop::heardOn(own);
    note(body+10,static_cast<int8_t>(packet->rx_ctrl.rssi),false,named?body+38:nullptr,named?body[37]:0,own);
}
static void begin() {
    void* ringRoom=heap_caps_calloc(ringSize,sizeof(Heard),MALLOC_CAP_SPIRAM);
    void* pageRoom=heap_caps_aligned_alloc(8,sizeof(lookout::Radar),MALLOC_CAP_SPIRAM);
    if(!ringRoom || !pageRoom){heap_caps_free(ringRoom);heap_caps_free(pageRoom);Serial.println("RADAR,room=0");return;}
    ring=static_cast<Heard*>(ringRoom);room=new(pageRoom) lookout::Radar;
    theScreen().radarRoom(room);
    Serial.printf("RADAR,room=1,bytes=%u\n",static_cast<unsigned>(sizeof(lookout::Radar)+ringSize*sizeof(Heard)));
    hop::begin();
}
// Every pass of the run loop, after the gyro's looks have been handed over.
static void step() {
    if(!room)return;
#ifdef LOOKOUT_RADAR_BENCH
    // Bench only: RADAR shut for a minute, open for a minute, and so on, so the scans' lines can be read both ways
    // with nobody at the board.
    {
        static int was=0;const int stage=static_cast<int>((millis()/60000)%2);
        if(stage!=was && !theRuntime().busy()) {
            was=stage;
            if(stage){theRuntime().apply(lookout::LookoutApp::OpenMenu);theRuntime().apply(lookout::LookoutApp::MenuBase+5);}
            else if(theScreen().radarOpen())theRuntime().apply(lookout::LookoutApp::BarHome);
        }
    }
#endif
    const bool want=theScreen().radarOpen();
    if(want!=open){portENTER_CRITICAL(&guard);head=tail=0;open=want;portEXIT_CRITICAL(&guard);}
    hop::step(want);
    if(!want)return;
    backlight.wake(millis());                            // It is there to be watched: the screen stays lit.
    for(;;) {
        Heard h{};bool got=false;
        portENTER_CRITICAL(&guard);if(tail!=head){h=ring[tail%ringSize];++tail;got=true;}portEXIT_CRITICAL(&guard);
        if(!got)break;
        theScreen().radarHeard(h.address,h.ble,h.dbm,h.at,h.name,h.channel);++taken;
    }
    static uint32_t told=0;
    if(millis()-told>=5000) {
        told=millis();
        static uint32_t framesTold=0,wholeTold=0;const uint32_t frames=theScreen().radarFrames(),whole=theScreen().radarWholeFrames();
        Serial.printf("RADAR,open=1,readings=%lu,dropped=%lu,devices=%u,circle=%d,placed=%u,frames_5s=%lu,whole_5s=%lu,why=%u\n",static_cast<unsigned long>(taken),static_cast<unsigned long>(dropped),
                      static_cast<unsigned>(room->count()),room->circle(),theScreen().radarView().placed,static_cast<unsigned long>(frames-framesTold),static_cast<unsigned long>(whole-wholeTold),static_cast<unsigned>(theScreen().radarWhy()));
        framesTold=frames;wholeTold=whole;
        // Why a turn placed what it did: of those on the scope, how many are placed, and how many are not for too
        // few parts of the circle heard, too little rise and fall, or too loose a fit; then the one picked.
        const auto& fit=theScreen().radarFit();
        Serial.printf("RADARFIT,known=%u,ble_known=%u,round=%u,ble_round=%u,few=%u,flat=%u,loose=%u,parts_0_3=%u,parts_4_7=%u,parts_8_13=%u,parts_14=%u,picked=%d,picked_ble=%d,picked_known=%d,picked_parts=%d,picked_swing_db=%d,picked_within=%d,picked_level=%d,picked_readings=%lu\n",
                      fit.known,fit.bleKnown,fit.round,fit.bleRound,fit.few,fit.flat,fit.loose,fit.sectors[0],fit.sectors[1],fit.sectors[2],fit.sectors[3],fit.picked,fit.pickedBle,fit.pickedKnown,fit.pickedCovered,fit.pickedSwing,fit.pickedWithin,fit.pickedLevel,static_cast<unsigned long>(fit.pickedReadings));
        hop::told();
    }
}
}
#include "radar_hop_run.h"
