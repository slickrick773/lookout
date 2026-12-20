#pragma once
// The gyro, for the direction in FIND (src/direction.h). A task of its own reads it every 20 ms
// while FIND shows something, because the screen's loop can be away for 200 ms at a time and a
// turn must not fall between two looks. It sleeps, and the gyro is off, the rest of the time.
// Its stack is in external memory: the radios need the internal kind.
//
// Serial: TURN once a second while it runs. Degrees only.
#include <board/ws_c5_35/ws_c5_35_imu.h>
#include <freertos/idf_additions.h>
#include <Preferences.h>
#include "direction.h"
#include "turn.h"
#include "radar_hop.h"

namespace turning {
static std::atomic<bool> wanted{false};
static TaskHandle_t handle=nullptr;
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
struct Faced {float degrees;uint32_t ms;bool wifiHasRadio,turns;};   // The last: Bluetooth could not listen at that moment.
static Faced ring[32];static uint32_t head=0,tail=0;       // About 0.6 s of them.
static uint32_t reads=0,failed=0,gaps=0;static float drift=0;static bool rested=false;
// The gyro's drift as last measured at a rest, kept from one FIND to the next and across a restart
// (seen on a handheld, 2026-12-17: in the hand the first rest came after 115 s, and once not in a minute,
// the needle creeping half a degree a second meanwhile). Degrees a second on each of its axes.
static std::array<float,3> known{};static bool haveKnown=false,knownFresh=false;static std::array<float,3> stored{};
static lookout::radarhop::Moving moving;                   // Is the holder turning: for RADAR's quick listening (radar_hop_run.h).
static bool sane(const std::array<float,3>& r) {for(float v:r)if(!(std::fabs(v)<6.0f))return false;return true;}

static void task(void*) {
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        if(!wanted.load() || !WsC5_35::Imu::begin())continue;
        static lookout::Turn turn;turn.reset();unsigned measured=0;
        {std::array<float,3> from{};bool have=false;portENTER_CRITICAL(&guard);from=known;have=haveKnown;portEXIT_CRITICAL(&guard);if(have)turn.seed(from);}
        TickType_t next=xTaskGetTickCount();
        while(wanted.load()) {
            WsC5_35::Imu::Sample s{};
            if(WsC5_35::Imu::read(s)) {
                const uint32_t now=millis();
                turn.add({s.ax,s.ay,s.az,s.gx,s.gy,s.gz},now);
                portENTER_CRITICAL(&guard);
                ++reads;drift=turn.drift();rested=turn.rested();gaps=turn.gaps();
                if(turn.measured()!=measured){measured=turn.measured();if(sane(turn.rest())){known=turn.rest();haveKnown=knownFresh=true;}}
                if(head-tail>=32)++tail;                    // The screen was away longer: the oldest goes.
                ring[head%32]={turn.angle(),now,c5::RadioTurns::on && c5::RadioTurns::shared().bleShouldStop(),c5::RadioTurns::on};++head;
                portEXIT_CRITICAL(&guard);
            } else {portENTER_CRITICAL(&guard);++failed;portEXIT_CRITICAL(&guard);}
            vTaskDelayUntil(&next,pdMS_TO_TICKS(20));
        }
        WsC5_35::Imu::end();
    }
}
static void begin() {
    const bool there=WsC5_35::Imu::begin();
    if(there)WsC5_35::Imu::end();
    {Preferences store;std::array<float,3> from{};
     if(store.begin("turn",true)){if(store.getBytes("rest",from.data(),sizeof from)==sizeof from && sane(from)){known=stored=from;haveKnown=true;}store.end();}}
    const bool made=there && xTaskCreateWithCaps(task,"turn",4096,nullptr,2,&handle,MALLOC_CAP_SPIRAM)==pdPASS;
    Serial.printf("TURN,gyro=%d,task=%d,drift_known=%d\n",there,made,haveKnown);
    theScreen().turnThere(made);
}
// From the screen's loop, before the readings of the same moment are handed over.
static void step() {
    if(!handle)return;
    const bool want=theScreen().wantsTurn();
    if(want!=wanted.load()){portENTER_CRITICAL(&guard);head=tail=0;portEXIT_CRITICAL(&guard);wanted.store(want);moving.reset();if(want)xTaskNotifyGive(handle);}
    if(!want)return;
    // The radio is shared by turns: a Bluetooth target can be heard only in Bluetooth's turn, a Wi-Fi one only in Wi-Fi's.
    uint8_t unused[6];const bool bluetooth=theScreen().huntTarget(unused);
    for(;;) {
        Faced f{};bool got=false;
        portENTER_CRITICAL(&guard);if(tail!=head){f=ring[tail%32];++tail;got=true;}portEXIT_CRITICAL(&guard);
        if(!got)break;
        moving.faced(f.degrees,f.ms);
        theScreen().turned(f.degrees,f.ms,bluetooth?!f.wifiHasRadio:!f.turns || f.wifiHasRadio);
    }
    // A newly measured drift is saved when it differs enough to matter, so the flash is written seldom.
    {std::array<float,3> now{};bool fresh=false;portENTER_CRITICAL(&guard);fresh=knownFresh;knownFresh=false;now=known;portEXIT_CRITICAL(&guard);
     if(fresh && (std::fabs(now[0]-stored[0])>0.15f || std::fabs(now[1]-stored[1])>0.15f || std::fabs(now[2]-stored[2])>0.15f)) {
         Preferences store;if(store.begin("turn",false)){if(store.putBytes("rest",now.data(),sizeof now)==sizeof now)stored=now;store.end();}
         Serial.printf("TURN,drift_saved=1\n");
     }}
    static uint32_t told=0;
    if(millis()-told>=1000) {
        told=millis();const auto& way=theScreen().direction().result();
        Serial.printf("TURN,reads=%lu,failed=%lu,gaps=%lu,rested=%d,drift_x100=%d,facing=%d,known=%d,toward=%d,within=%d,swing_db=%d,covered=%d\n",
            static_cast<unsigned long>(reads),static_cast<unsigned long>(failed),static_cast<unsigned long>(gaps),rested,static_cast<int>(drift*100),
            static_cast<int>(theScreen().facing()),way.known,way.toward,way.within,way.swingDb,way.covered);
        // Every fifth second, what each of the 24 sectors holds (0: nothing of late), for reading a turn at the desk.
        static uint8_t fifth=0;
        if(++fifth>=5) {
            fifth=0;const auto& d=theScreen().direction();char line[160];int used=0;
            for(std::size_t i=0;i<lookout::Direction::sectors;++i)used+=std::snprintf(line+used,sizeof line-used,"%s%d",i?" ":"",static_cast<int>(std::lround(d.level(i,millis()))));
            Serial.printf("SECTORS,readings=%lu,silences=%lu,bluetooth=%d,levels=%s\n",static_cast<unsigned long>(d.readings()),static_cast<unsigned long>(d.silences()),bluetooth,line);
        }
    }
}
}
