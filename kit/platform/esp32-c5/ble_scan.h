#pragma once
// Platform, ESP32-C5 under the Arduino framework: BLE advertisers, handed to
// Core's device tracker once per pass. One Bluetooth controller, so one scan:
// the class is all static. It owns no pins and knows no board.
//
// The Bluetooth host is asked directly (ble_gap_disc), not through the
// framework's scan class: that keeps an object and several strings in internal
// memory for every device until the pass ends, some 15 to 20 KB in a busy room.
// Here each report is read where it lies (name, maker number and the two bytes
// after it, up to eight 16-bit services) and nothing is allocated. Each report passes
// through an admission gate; at the end of a pass the scan task shuts it and
// waits, for a bounded time, until no report is being read before it hands the
// pass on. If one still is, the gate is quarantined and the pass is not used.
//
// Active (`active`) means each advertiser is asked for its scan response, where
// most names are; nothing is connected to. Passive is receive only.
#include "callback_timing.h"
#include "skateboard/core/remote_id.h"
#include "skateboard/core/admission.h"
#include "skateboard/core/device_kinds.h"
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/classic_heard.h"
#include "skateboard/core/ble_signal.h"
#include <Arduino.h>
#include <atomic>
#include "ble_host.h"
#include <esp_heap_caps.h>
#include <host/ble_gap.h>
#include <host/ble_hs.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include "radio_turns.h"
#include "radio_guest.h"
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
#ifndef SKATEBOARD_PLATFORM_BLE_MOST
#define SKATEBOARD_PLATFORM_BLE_MOST 128        // A bench may shrink it to force the overflow path.
#endif
namespace skateboard::platform::esp32c5 {
struct BleScanConfig {
    bool active=true;
    uint16_t seconds=3;          // One pass.
    uint16_t interval=256,window=128;   // In 0.625 ms: listen 80 ms in every 160. The Wi-Fi scan shares the one radio.
    bool everyReport=false;      // Hand over every advertisement, not one for each device: for measuring how much is heard.
};
struct BlePassReport {
    uint32_t pass=0;
    uint16_t kept=0,random=0,named=0;
    uint32_t over=0;
    bool published=false;
    bool active=false,everyReport=false;uint16_t interval=0,window=0; // Effective settings for this pass.
    uint32_t reportsAdmitted=0,reportsTurnedAway=0;      // Through the gate this pass, and turned away while it was shut.
    bool quarantined=false;                              // A report was still being read when the wait ran out: the pass was not used.
    uint16_t fromOthers=0,sharedWithOthers=0;            // Of the kept: devices only another radio heard, and devices both heard.
    core::PassCounts counts{};
    CallbackTiming reports{};
    uint32_t stackLeft=0;
};
class BleScan {
public:
    static constexpr size_t most=SKATEBOARD_PLATFORM_BLE_MOST;   // Advertisers kept from one pass; any more are counted and let go.
    using BeforePublish=void(*)(void* context,core::DeviceTracker::Sighting* heard,size_t kept,uint32_t passesDone);
    using AfterPass=void(*)(void* context,const BlePassReport& report);

    static void begin(core::DeviceTracker& devices,const BleScanConfig& config,BeforePublish before=nullptr,AfterPass after=nullptr,void* context=nullptr) {
        State& s=state();
        s.devices=&devices;s.config=config;s.before=before;s.after=after;s.context=context;s.ready=true;
    }
    // Start the scan task, which starts the Bluetooth host and makes its buffers (in external
    // memory). About 2 KB of the stack has been seen in use.
    static bool start(uint32_t stackBytes=4096,UBaseType_t priority=2) {
        State& s=state();
        if(!s.ready)return false;
        // One task, never two: whoever changes the state to Starting is the one that makes it. Read and
        // written apart, two callers at once both got through.
        Health now=s.health.load(std::memory_order_acquire);
        do if(now!=Health::NotStarted && now!=Health::NoMemory && now!=Health::NoHost)return false;
        while(!s.health.compare_exchange_weak(now,Health::Starting,std::memory_order_acq_rel));
        if(xTaskCreate(run,"blescan",stackBytes,nullptr,priority,nullptr)==pdPASS)return true;
        s.health.store(now,std::memory_order_release);return false;
    }
    // Change how the scan listens. The pass in hand is ended there and handed on short, and the next
    // starts as asked: a scan told to listen only stops asking at once, not seconds later.
    //
    // Only a driver-accepted scan acknowledges the request number.
    // A paused or unavailable scanner is reported separately.
    static uint32_t configure(const BleScanConfig& config) {
        State& s=state();
        portENTER_CRITICAL(&s.nextLock);s.next=config;const uint32_t number=++s.nextNumber;portEXIT_CRITICAL(&s.nextLock);
        s.changed.store(true,std::memory_order_release);
        return number;
    }
    // Give this the number returned by configure(). True once the host has accepted a
    // scan with those settings or newer ones. A paused scan, a refused start or an older
    // pass that happened to listen the same way cannot answer for the new request.
    static bool takenUp(uint32_t number) {
        const State& s=state();
        return s.tookNumber.load(std::memory_order_acquire)>=number;
    }
    static bool held() {return state().paused.load() && !state().onAir.load();}
    static bool asksNow() {return state().asksNow.load(std::memory_order_acquire);}
    static uint32_t stopsRefused() {return state().stopsRefused.load(std::memory_order_relaxed);}
    // How the scan's own start went. Starting until the host is up and the buffers are made; NoMemory
    // when they could not be made in ten tries a second apart, NoHost when the Bluetooth host would not
    // start or was not ready in twenty seconds: the task has then ended, holding nothing it cannot use
    // again, and start() may be called again.
    enum class Health : uint8_t {NotStarted,Starting,WaitingForHost,Running,NoMemory,NoHost};
    static Health health() {return state().health.load(std::memory_order_acquire);}
    // Something else that wants the one Bluetooth host this scan starts: a service for a phone
    // to connect to, say. A service has to be made known before the host starts, never after,
    // so it is handed over here, before start(): the hook runs once, in the scan's task, when
    // the host has been set up and not yet started. With a hook the host is brought up directly
    // and not through the framework's class, which leaves no room for one.
    static void observeReports(void(*hook)(const ble_gap_disc_desc&)) {state().observer=hook;}
    // What other radios heard (a radio node that listens for Bluetooth alone, say), taken into
    // each pass before it is handed on: `source` fills up to `space` and says how many. It is
    // called in the scan's task once a pass, when nothing else is writing the pass.
    using More=size_t(*)(void* context,core::BleHeard* room,size_t space);
    static void more(More source) {state().more.store(source,std::memory_order_release);}
    static constexpr size_t mostFromOthers=most;
    // The same for Bluetooth Classic, which this chip cannot hear and a node with another radio can: into the
    // same pass, each row marked with what it was heard by (core/classic_heard.h).
    using MoreClassic=size_t(*)(void* context,core::ClassicHeard* room,size_t space);
    static void moreClassic(MoreClassic source) {state().moreClassic.store(source,std::memory_order_release);}
    static constexpr size_t mostClassic=64;
    // Inside the before-publish hook: whether entry `index`'s own service is one it advertises
    // data for, which is what another board needs to be told to keep the same one.
    static bool ownServiceFromData(size_t index) {const State& s=state();return s.fromData && index<most && s.fromData[index];}
    // Stop listening, or carry on: taken up when the pass in hand ends. The host stays up.
    static void pause(bool yes) {state().paused.store(yes,std::memory_order_release);}
    static void beforeHost(void(*hook)()) {state().hostHook=hook;}
    // Follow one device: its signal at every advertisement it sends, not once a pass, for
    // finding it by walking. The controller's own filter of repeats comes off from the next
    // pass, so every advertisement is handed over; the table still gets one row a device.
    // Following overrides duplicate filtering at each pass without changing the
    // requested scan configuration. Reconfiguring cannot silently cancel it.
    static void follow(const uint8_t address[6]) {
        State& s=state();
        portENTER_CRITICAL(&s.followLock);
        if(!s.following || memcmp(s.followed,address,6)) {
            memcpy(s.followed,address,6);
            s.followSignal=0;s.followHeard=0;s.followLast=0;
            s.following=true;
        }
        portEXIT_CRITICAL(&s.followLock);
    }
    static void unfollow() {
        State& s=state();
        portENTER_CRITICAL(&s.followLock);
        s.following=false;
        portEXIT_CRITICAL(&s.followLock);
    }
    // The followed device's signal, smoothed over its last few advertisements, how many have
    // been heard since it was followed, and how long ago the last one was. False until one is.
    static bool followed(int8_t& dbm,uint32_t& heard,uint32_t& agoMs) {
        State& s=state();
        portENTER_CRITICAL(&s.followLock);
        heard=s.followHeard.load(std::memory_order_relaxed);
        if(!s.following || !heard){portEXIT_CRITICAL(&s.followLock);return false;}
        dbm=static_cast<int8_t>(s.followSignal.load(std::memory_order_relaxed)/8);
        agoMs=millis()-s.followAt.load(std::memory_order_relaxed);
        portEXIT_CRITICAL(&s.followLock);
        return true;
    }
    // Its last advertisement's own strength, with no smoothing: what a reading tied to a moment
    // needs. The smoothed figure is three advertisements late, most of a second for a device heard
    // four times a second. Read it after followed() has said true.
    static int8_t followedLast() {return static_cast<int8_t>(state().followLast.load(std::memory_order_relaxed));}
    static uint32_t passes() {return state().passesDone.load(std::memory_order_acquire);}
    static uint32_t quarantines() {return state().quarantines.load(std::memory_order_acquire);}

private:
    struct State {
        core::DeviceTracker* devices=nullptr;BleScanConfig config{},next{};
        // `next` is written by another task: copied under this lock, and `changed` says there is one to take.
        portMUX_TYPE nextLock=portMUX_INITIALIZER_UNLOCKED;std::atomic<bool> changed{false},asksNow{false};
        // The number of the newest telling (under nextLock), of the one the task holds, and of the last one
        // the host took a start with; and whether a pass the host took is still on the air.
        uint32_t nextNumber=0,heldNumber=0;std::atomic<uint32_t> tookNumber{0},stopsRefused{0};std::atomic<bool> onAir{false};
        std::atomic<Health> health{Health::NotStarted};
        void(*hostHook)()=nullptr;
        void(*observer)(const ble_gap_disc_desc&)=nullptr;
        std::atomic<More> more{nullptr};core::BleHeard* others=nullptr;
        std::atomic<MoreClassic> moreClassic{nullptr};core::ClassicHeard* classics=nullptr;
        std::atomic<bool> paused{false};
        // The followed device. The signal is kept eight times over, so the smoothing has room.
        portMUX_TYPE followLock=portMUX_INITIALIZER_UNLOCKED;
        std::atomic<bool> following{false};uint8_t followed[6]{};
        std::atomic<int32_t> followSignal{0},followLast{0};std::atomic<uint32_t> followHeard{0},followAt{0};
        BeforePublish before=nullptr;AfterPass after=nullptr;void* context=nullptr;
        core::DeviceTracker::Sighting* heard=nullptr;char (*names)[core::bleNameMost+1]=nullptr;
        bool* fromData=nullptr;                                  // The service kept is one the device advertises data for.
        volatile size_t kept=0;volatile uint32_t over=0,asked=0;std::atomic<uint32_t> passesDone{0},quarantines{0};
        core::Admission gate;                                    // Around the reading of a report.
        SemaphoreHandle_t finished=nullptr;bool ready=false;
        CallbackClock clock;
    };
    static State& state() {static State s;return s;}
    // Called by the Bluetooth host for each advertisement and scan response.
    static int report(struct ble_gap_event* event,void*) {
#ifdef SKATEBOARD_PLATFORM_CALLBACK_TIMING
        const int64_t began=esp_timer_get_time();
        const int result=one(event);
        state().clock.add(static_cast<uint32_t>(esp_timer_get_time()-began));
        return result;
#else
        return one(event);
#endif
    }
    // Another service the device advertised, kept beside the row's one while there is room.
    static void also(core::DeviceTracker::Sighting& h,uint16_t service) {core::bleAlso(h,service);}
    // UUIDs in AD fields are little-endian. Normalize only an exact Bluetooth
    // base UUID with a 16-bit assignment; arbitrary vendor UUIDs stay unknown.
    static uint16_t baseService(const uint8_t* uuid) {
        static constexpr uint8_t base[12]={0xfb,0x34,0x9b,0x5f,0x80,0x00,0x00,0x80,0x00,0x10,0x00,0x00};
        if(memcmp(uuid,base,sizeof base) || uuid[14] || uuid[15])return 0;
        return static_cast<uint16_t>(uuid[12]|uuid[13]<<8);
    }
    static void service(core::DeviceTracker::Sighting& h,bool& fromData,uint16_t uuid,bool data) {core::bleService(h,fromData,uuid,data);}
    static int one(struct ble_gap_event* event) {
        State& s=state();
        if(event->type==BLE_GAP_EVENT_DISC_COMPLETE){xSemaphoreGive(s.finished);return 0;}
        if(event->type!=BLE_GAP_EVENT_DISC)return 0;
        const core::Admission::Ticket inside(s.gate);
        if(!inside)return 0;
        const auto& d=event->disc;
        if(s.observer)s.observer(d);
        uint8_t address[6];
        for(int i=0;i<6;++i)address[i]=d.addr.val[5-i];          // The host has it last byte first; the maker's bytes go first here.
        portENTER_CRITICAL(&s.followLock);
        if(s.following.load(std::memory_order_acquire) && !memcmp(s.followed,address,6) && core::bleSignalAvailable(d.rssi)) {
            // A quarter of each new reading and three quarters of what went before: steady
            // enough to read, quick enough to follow a walk.
            const uint32_t heard=s.followHeard.load(std::memory_order_relaxed);
            const int32_t before=s.followSignal.load(std::memory_order_relaxed),now=static_cast<int32_t>(d.rssi)*8;
            s.followSignal.store(heard?(before*3+now)/4:now,std::memory_order_relaxed);s.followLast.store(d.rssi,std::memory_order_relaxed);
            s.followAt.store(millis(),std::memory_order_relaxed);s.followHeard.store(heard+1,std::memory_order_relaxed);
        }
        portEXIT_CRITICAL(&s.followLock);
        size_t at=0;const size_t count=s.kept;
        while(at<count && memcmp(s.heard[at].address,address,6))++at;   // A scan response follows its advertisement: the same entry.
        if(at==count) {
            s.asked=s.asked+1;
            if(count>=most){s.over=s.over+1;return 0;}
            auto& fresh=s.heard[at];
            memcpy(fresh.address,address,6);s.names[at][0]=0;fresh.name=s.names[at];
            fresh.shortenedName=false;fresh.connectable=false;
            fresh.randomAddress=d.addr.type==BLE_ADDR_RANDOM || d.addr.type==BLE_ADDR_RANDOM_ID;
            fresh.company=core::noCompany;fresh.makerData=0xFFFF;fresh.service=0;s.fromData[at]=false;
            for(uint16_t& other:fresh.moreServices)other=0;
        }
        auto& h=s.heard[at];
        // Keep a real reading if a later scan response has no RSSI. A row
        // heard only with unavailable RSSI carries the explicit GAP sentinel.
        if(at==count || core::bleSignalAvailable(d.rssi))h.signal=d.rssi;
        // An advertisement that takes connections says so by its kind; a scan response says nothing either way.
        if(d.event_type==BLE_HCI_ADV_RPT_EVTYPE_ADV_IND || d.event_type==BLE_HCI_ADV_RPT_EVTYPE_DIR_IND)h.connectable=true;
        // The report is a run of fields: a length, a type, then the field.
        for(size_t i=0;i+1<d.length_data;) {
            const uint8_t length=d.data[i];
            if(!length || i+1+length>d.length_data)break;
            const uint8_t type=d.data[i+1];const uint8_t* field=d.data+i+2;const size_t size=length-1;
            if((type==0x09 || (type==0x08 && !s.names[at][0])) && size) {                // The name, whole or cut short.
                size_t n=0;for(;n<size && n<sizeof s.names[at]-1;++n)s.names[at][n]=static_cast<char>(field[n]);
                s.names[at][n]=0;h.shortenedName=type==0x08;
            } else if(type==0xFF && size>=2) {                                            // The maker's number, then its own data.
                h.company=static_cast<uint16_t>(field[0]|field[1]<<8);
                h.makerData=core::bleMakerData(h.company,field+2,size-2);
            } else if(type==0x16 && size>=2) {                                            // Data for a 16-bit service.
                const uint16_t uuid=static_cast<uint16_t>(field[0]|field[1]<<8);
                service(h,s.fromData[at],uuid,true);
                if(size>=3)core::bleServiceData(h,uuid,field[2]);                        // What the data begins with.
                if(uuid==0xFFFA)core::remoteIdFromService(h.address,field+2,size-2);      // A drone's own broadcast.
            } else if((type==0x02 || type==0x03) && size>=2 && size%2==0) {              // A list of 16-bit services.
                for(size_t n=0;n<size;n+=2)
                    service(h,s.fromData[at],static_cast<uint16_t>(field[n]|field[n+1]<<8),false);
            } else if((type==0x06 || type==0x07) && size>=16 && size%16==0) {            // A list of 128-bit services.
                for(size_t n=0;n<size;n+=16)service(h,s.fromData[at],baseService(field+n),false);
            } else if(type==0x21 && size>=16) {                                         // Data for a 128-bit service.
                service(h,s.fromData[at],baseService(field),true);
            }
            i+=1+length;
        }
        if(at==count)s.kept=count+1;
        return 0;
    }
    // One pass with radio turns: stop whenever the Wi-Fi scan asks, start again when it is done,
    // until the pass's seconds have gone by. False if the host would not start at all.
    static bool listenInTurns(State& s,uint8_t& own,const ble_gap_disc_params& how) {
        RadioTurns& turns=RadioTurns::shared();
        if(ble_hs_id_infer_auto(0,&own))return false;
        const uint32_t began=millis(),length=s.config.seconds*1000u;
        bool startedOnce=false;
        for(;;) {
            const uint32_t gone=millis()-began;
            if(gone+5>=length)break;                             // Too little left to be worth a start.
            if(s.changed.load(std::memory_order_acquire))break;                  // Told to listen another way: this pass ends here.
            if(!turns.bleMayListen()){vTaskDelay(1);continue;}
            xSemaphoreTake(s.finished,0);                        // A completion left from a stop is not this start's.
            if(ble_gap_disc(own,static_cast<int32_t>(length-gone),&how,report,nullptr)) {
                turns.bleStopped();
                if(!startedOnce)return false;
                vTaskDelay(1);continue;
            }
            startedOnce=true;took(s,how);
            bool done=false;
            for(;;) {
                if(xSemaphoreTake(s.finished,1)==pdTRUE){done=true;break;}
                if(turns.bleShouldStop() || s.changed.load(std::memory_order_acquire) || millis()-began>length+2000){endPass(s);break;}
            }
            s.onAir.store(false,std::memory_order_release);
            turns.bleStopped();
            if(done)break;
        }
        return true;
    }
    // The host has taken a start: what it was told, and the number of that telling, are now what is on the air.
    static void took(State& s,const ble_gap_disc_params& how) {
        s.onAir.store(true,std::memory_order_release);
        s.asksNow.store(!how.passive,std::memory_order_release);
        s.tookNumber.store(s.heldNumber,std::memory_order_release);
    }
    // End the pass in hand. A host that will not is asked again, for up to a second, and counted: the pass
    // then ends by its own time, and until it has, nothing says the scan has stopped.
    static void endPass(State& s) {
        if(!ble_gap_disc_cancel() || !ble_gap_disc_active())return;
        s.stopsRefused.fetch_add(1,std::memory_order_relaxed);
        for(unsigned tries=0;tries<50 && ble_gap_disc_active();++tries) {
            vTaskDelay(pdMS_TO_TICKS(20));
            if(!ble_gap_disc_cancel())return;
        }
        for(uint32_t from=millis();ble_gap_disc_active() && millis()-from<s.config.seconds*1000u+2000u;)vTaskDelay(pdMS_TO_TICKS(20));
    }
    // The task is over for want of a host: start() may make another.
    [[noreturn]] static void noHost(State& s) {
        s.health.store(Health::NoHost,std::memory_order_release);
        vTaskDelete(nullptr);
        for(;;)vTaskDelay(portMAX_DELAY);
    }
    static void run(void*) {
        State& s=state();
        // The pass's buffers, in external memory. Made again if they could not be, a second apart; after ten
        // tries the task gives back what it has, says so (health()) and ends. It used to wait here for ever.
        for(unsigned tries=0;;++tries) {
            if(!s.heard)s.heard=static_cast<core::DeviceTracker::Sighting*>(heap_caps_calloc(most,sizeof *s.heard,MALLOC_CAP_SPIRAM));
            if(!s.names)s.names=static_cast<char(*)[core::bleNameMost+1]>(heap_caps_calloc(most,sizeof *s.names,MALLOC_CAP_SPIRAM));
            if(!s.fromData)s.fromData=static_cast<bool*>(heap_caps_calloc(most,sizeof *s.fromData,MALLOC_CAP_SPIRAM));
            if(!s.finished)s.finished=xSemaphoreCreateBinary();
            if(s.heard && s.names && s.fromData && s.finished)break;
            if(tries>=9) {
                heap_caps_free(s.heard);heap_caps_free(s.names);heap_caps_free(s.fromData);
                s.heard=nullptr;s.names=nullptr;s.fromData=nullptr;
                if(s.finished){vSemaphoreDelete(s.finished);s.finished=nullptr;}
                s.health.store(Health::NoMemory,std::memory_order_release);
                vTaskDelete(nullptr);
            }
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        if(!s.others)s.others=static_cast<core::BleHeard*>(heap_caps_calloc(mostFromOthers,sizeof *s.others,MALLOC_CAP_SPIRAM));   // Null: nothing is taken from others.
        s.health.store(Health::WaitingForHost,std::memory_order_release);
        if(!beginBleHost(s.hostHook))noHost(s);
        s.health.store(Health::Running,std::memory_order_release);
        using Gate=core::Admission;
        for(;;) {
            // A gate left quarantined stays shut until the report inside it has finished.
            if(s.gate.state()==Gate::State::Quarantined && !s.gate.recover()){vTaskDelay(pdMS_TO_TICKS(200));continue;}
            if(s.paused.load(std::memory_order_acquire)){vTaskDelay(pdMS_TO_TICKS(200));continue;}
            if(s.changed.exchange(false,std::memory_order_acq_rel)){portENTER_CRITICAL(&s.nextLock);s.config=s.next;s.heldNumber=s.nextNumber;portEXIT_CRITICAL(&s.nextLock);}
            s.kept=0;s.over=0;s.asked=0;
            s.gate.open();
            uint8_t own=0;
            struct ble_gap_disc_params how{};
            how.itvl=s.config.interval;how.window=s.config.window;
            how.passive=!s.config.active;how.filter_duplicates=!(s.config.everyReport || s.following.load(std::memory_order_acquire));
            xSemaphoreTake(s.finished,0);
            // In turns: with the Wi-Fi scan if the build says so, and with a guest on the radio
            // while one is open. Otherwise one unbroken pass, which says it is listening so that a
            // guest that opens meanwhile waits for it.
            RadioTurns& turns=RadioTurns::shared();
            if(RadioTurns::on || RadioGuest::shared().isOpen() || !turns.bleMayListen()) {
                // Listen in the gaps the other leaves, until the pass's time is up.
                if(!listenInTurns(s,own,how)) {
                    s.gate.drain(20,[]{vTaskDelay(1);});
                    vTaskDelay(pdMS_TO_TICKS(1000));continue;
                }
            } else {
            // Told another way since this pass was made ready: it is not started the old way.
            if(s.changed.load(std::memory_order_acquire)){turns.bleStopped();s.gate.drain(20,[]{vTaskDelay(1);});continue;}
            if(ble_hs_id_infer_auto(0,&own) || ble_gap_disc(own,s.config.seconds*1000,&how,report,nullptr)) {
                turns.bleStopped();
                s.gate.drain(20,[]{vTaskDelay(1);});
                vTaskDelay(pdMS_TO_TICKS(1000));continue;        // The host would not start a scan: wait, then ask again.
            }
            took(s,how);
            // The pass ends by itself, or early when a guest opens: it is then handed on short.
            const uint32_t began=millis(),most=s.config.seconds*1000u+2000u;
            for(;;) {
                if(xSemaphoreTake(s.finished,pdMS_TO_TICKS(20))==pdTRUE)break;
                if(turns.bleShouldStop() || RadioGuest::shared().isOpen() || s.changed.load(std::memory_order_acquire) || millis()-began>most){endPass(s);break;}
            }
            s.onAir.store(false,std::memory_order_release);
            turns.bleStopped();
            }
            BlePassReport r{};r.active=!how.passive;r.everyReport=!how.filter_duplicates;
            r.interval=how.itvl;r.window=how.window;
            // Shut the gate and wait until no report is being read; only then is the pass whole.
            if(s.gate.drain(20,[]{vTaskDelay(1);})!=Gate::Drained::Quiet) {
                s.quarantines.fetch_add(1,std::memory_order_acq_rel);
                r.quarantined=true;r.pass=s.passesDone.fetch_add(1,std::memory_order_acq_rel)+1;r.reportsTurnedAway=s.gate.take().turnedAway;
                if(s.after)s.after(s.context,r);
                continue;
            }
            {const auto counts=s.gate.take();r.reportsAdmitted=counts.admitted;r.reportsTurnedAway=counts.turnedAway;}
            size_t kept=s.kept;
            // What other radios heard, into the same pass, while nothing else writes it.
            if(const auto source=s.more.load(std::memory_order_acquire);source && s.others) {
                const size_t extra=source(s.context,s.others,mostFromOthers);
                for(size_t i=0;i<extra && i<mostFromOthers;++i) {
                    const core::BleMerge how=core::mergeBle(s.heard,s.names,s.fromData,kept,most,s.others[i]);
                    if(how==core::BleMerge::Joined){++r.sharedWithOthers;continue;}
                    s.asked=s.asked+1;
                    if(how==core::BleMerge::Added)++r.fromOthers;else s.over=s.over+1;
                }
                s.kept=kept;
            }
            if(const auto source=s.moreClassic.load(std::memory_order_acquire);source) {
                if(!s.classics)s.classics=static_cast<core::ClassicHeard*>(heap_caps_calloc(mostClassic,sizeof *s.classics,MALLOC_CAP_SPIRAM));   // Only for a board that takes them.
                const size_t extra=s.classics?source(s.context,s.classics,mostClassic):0;
                for(size_t i=0;i<extra && i<mostClassic;++i) {
                    const core::BleMerge how=core::mergeClassic(s.heard,s.names,s.fromData,kept,most,s.classics[i]);
                    if(how==core::BleMerge::Joined){++r.sharedWithOthers;continue;}
                    s.asked=s.asked+1;
                    if(how==core::BleMerge::Added)++r.fromOthers;else s.over=s.over+1;
                }
                s.kept=kept;
            }
            for(size_t i=0;i<kept;++i){r.random+=s.heard[i].randomAddress;r.named+=s.heard[i].name[0]!=0;}
            if(s.before)s.before(s.context,s.heard,kept,s.passesDone.load(std::memory_order_acquire));
            core::PassCounts source{};
            source.heard=s.asked;source.kept=static_cast<uint32_t>(kept);source.over=s.over;
            r.kept=static_cast<uint16_t>(kept);r.over=s.over;
            r.published=s.devices->pass(s.heard,kept,millis(),&source);
            if(r.published)r.counts=s.devices->lastPass();
            r.reports=s.clock.take();
            r.pass=s.passesDone.fetch_add(1,std::memory_order_acq_rel)+1;
            r.stackLeft=static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
            if(s.after)s.after(s.context,r);
            vTaskDelay(pdMS_TO_TICKS(200));
        }
    }
};
}
