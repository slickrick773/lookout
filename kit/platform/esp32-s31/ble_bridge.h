#pragma once
// Platform, ESP32-S31 under ESP-IDF: a wardriving bridge to a phone over Bluetooth LE. The board shows up
// in the phone application as a node and streams the networks the product has already been handed. The
// protocol is Core's (core/ghostlink.h); this is the radio half: the service, advertising, the link's
// timing, and notifications paced to what the link takes.
//
// The ESP32-C5's bridge (platform/esp32-c5/ble_bridge.h), which was proven against the application on that
// chip, brought here on December 24, 2026: both chips run the same Bluetooth host, so everything from the
// first request to the last notification is that file's, line for line (tests/ble_bridge_same_test.py
// holds the two together). What differs is the framework under it: the clock, and who starts the host.
// On this chip the listener (ble_listen.h) starts the one host there is; this hands its services over
// beforehand through BleListen::beforeHost, and from then on only switches its advertising on and off.
// The host must be built with the peripheral and broadcaster roles (CONFIG_BT_NIMBLE_ROLE_PERIPHERAL,
// CONFIG_BT_NIMBLE_ROLE_BROADCASTER) and legacy advertising (CONFIG_BT_NIMBLE_EXT_ADV off).
//
//   BleBridge::configure("Lookout","Lookout_S31_43C",provider);
//   BleListen::beforeHost(BleBridge::hostHook);        // before BleListen::begin()
//   ... BleBridge::enable(true); and BleBridge::tick(now) every pass of the loop.
//
// The product supplies the networks through `provider`, one at a call, and owns the cursor.
// A product that hears Bluetooth too may hand over its devices (BleBridge::bluetooth): they
// go out as the contract's Bluetooth lines, among the networks.
//
// Built for this chip and on no board yet: nothing here has met a phone.
#include "skateboard/core/ghostlink.h"
#include "skateboard/core/biscuit.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <string_view>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>
#include <host/ble_hs_mbuf.h>
#include <host/ble_uuid.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
namespace skateboard::platform::esp32s31 {
struct BleBridgeStats {
    bool enabled=false,connected=false,streaming=false;
    uint16_t queued=0;
    uint32_t sent=0,rxDrops=0,txRetries=0,connections=0,disconnects=0;
    uint32_t txHeld=0;                  // Passes left for the next because memory was under the reserve.
    uint32_t sentBt=0;                  // Bluetooth devices among the lines; `sent` counts networks.
    uint32_t runs=0;                    // Scans Biscuit has begun. Each begins with nothing sent, as a new connection does.
    bool bluetoothOnly=false;           // The phone asked for Bluetooth in place of networks.
    // Each device goes again while it is heard, once a window (ghostlink's BT_WINDOW_MS): with Bluetooth
    // alone, and always to Biscuit, which does not keep what comes in the first moments of a scan.
    bool bluetoothAgain=false;
    bool classicAsked=false;            // Bluetooth Classic devices are wanted: WarDriveGo asks for them, Biscuit takes them unasked. Only then may the provider give one.
    uint32_t sentClassic=0;             // Of sentBt, those heard by Bluetooth Classic alone.
    char command[24]{};                 // The last command Biscuit gave, its name alone: what follows one can be a password.
    bool refused=false;                 // And whether it was one this bridge has no answer for.
    int32_t lastDisconnectReason=0;
    uint16_t interval=0,mtu=0;          // The link as the phone settled it: the interval in units of 1.25 ms.
    int8_t signal=0;                    // How loud the phone is here, in dBm, read every five seconds; nought while not known.
};
class BleBridge {
public:
    // The next network for the cursor: 1 and `ap` filled, 0 to pass over one, -1 past the end.
    using ApProvider=int(*)(uint32_t& cursor,core::ghostlink::Ap& ap,uint32_t now);
    // `product` begins the advertised name ("Lookout-A1B2C3"); `board` is what the phone shows
    // for the board. Both are kept by pointer.
    static void configure(const char* product,const char* board,ApProvider provider) {
        State& s=state();s.product=product;s.board=board;s.provider=provider;
    }
    // The next Bluetooth device waiting for the phone: 1 and `bt` filled, 0 when none waits.
    using BtProvider=int(*)(core::ghostlink::Bt& bt,uint32_t now);
    // For a product that hears Bluetooth as well, before the host starts. Its devices go to the
    // phone among the networks: one line in `oneIn` while networks are flowing, and any line
    // the networks leave free. The board then says it has Bluetooth, and the phone may switch
    // it (`bt on`) to Bluetooth only: no networks go until `bt off` or the next connection.
    // Biscuit says it at each start: everything, networks alone or Bluetooth alone.
    static void bluetooth(BtProvider provider,uint8_t oneIn=4) {
        State& s=state();s.btProvider=provider;s.btOneIn=oneIn<1?1:oneIn;
    }
    // For BleListen::beforeHost. Makes the services known and names the device. The host's own two
    // services come first: nothing else here has made them.
    static void hostHook() {
        State& s=state();
        void* room=heap_caps_malloc(sizeof(Session),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if(!room)room=heap_caps_malloc(sizeof(Session),MALLOC_CAP_DEFAULT);
        if(!room)return;
        ble_svc_gap_init();
        ble_svc_gatt_init();
        s.session=new(room) Session{};
        uint8_t mac[6]{};
        if(esp_read_mac(mac,ESP_MAC_BT)!=ESP_OK)return;
        core::ghostlink::formatDeviceName(s.name,sizeof s.name,s.product,mac);
        core::ghostlink::formatDeviceName(s.biscuitName,sizeof s.biscuitName,"Biscuit",mac);
        if(ble_gatts_count_cfg(services())!=0 || ble_gatts_add_svcs(services())!=0)return;
        if(ble_svc_gap_device_name_set(s.name)!=0)return;
        ble_att_set_preferred_mtu(247);
        s.registered=true;
    }
    static bool available() {return state().registered;}
    enum class App { WarDriveGo, Biscuit };
    // Every pass, for a product that may have a radio that hears Bluetooth Classic working for it: whether it has
    // one now. WarDriveGo is told when it connects, and when that changes, and may then ask for its devices.
    static void classic(bool heard) {state().classicHeard=heard;}

    // These requests and tick() run on the product loop. A mode switch
    // closes the old link before making the new service discoverable.
    static void setApp(App app) {state().requestedApp=app;}
    static void enable(bool on) {state().requestedOn=on;}
    static bool enabled() {return state().selected.load();}
    static const char* name() {return state().name[0]?state().name:"";}
    // How fast lines go to the phone: one notification every `everyMs`, and when a pass of
    // the loop comes late, up to `atOnce` of them in that pass. 50 and 1 unless a product
    // has measured that its phone takes more.
    static void pace(uint16_t everyMs,uint8_t atOnce) {
        State& s=state();s.paceMs=everyMs;s.atOnce=atOnce<1?1:atOnce>6?6:atOnce;
    }
    // Internal memory the phone's lines leave alone: under this many bytes fit for the radios,
    // a pass sends nothing and the line waits. Nought, the default, never waits.
    static void reserve(uint32_t bytes) {state().reserveBytes=bytes;}
    static BleBridgeStats stats() {
        State& s=state();BleBridgeStats r;
        r.enabled=s.selected.load();r.connected=s.connection!=noConnection;r.streaming=s.streaming.load();
        r.connections=s.connections.load();r.disconnects=s.disconnects.load();r.lastDisconnectReason=s.lastReason.load();
        r.interval=s.interval.load();r.mtu=s.mtu.load();r.signal=r.connected?s.signal.load():int8_t(0);
        if(s.session) {
            r.queued=static_cast<uint16_t>(s.session->out.count);r.sent=s.session->sent;r.sentBt=s.session->sentBt;r.bluetoothOnly=s.session->btMode;r.runs=s.session->runs;
            r.classicAsked=s.activeApp.load()==App::Biscuit || s.session->coproc;r.sentClassic=s.session->sentClassic;
            r.bluetoothAgain=s.session->btMode || s.activeApp.load()==App::Biscuit;
            std::memcpy(r.command,s.session->asked,sizeof r.command);r.refused=s.session->refused;r.txRetries=s.session->notifyFails;r.txHeld=s.session->held;
            portENTER_CRITICAL(&s.rxGuard);r.rxDrops=s.session->rxDrops;portEXIT_CRITICAL(&s.rxGuard);
        }
        return r;
    }
    // Every pass of the product's loop. `now` in milliseconds since the board started, as esp_timer counts them.
    static void tick(uint32_t now) {
        using namespace core::ghostlink;
        State& s=state();Session* st=s.session;
        if(!st || !s.registered || !ble_hs_synced() || !applySelection(now))return;
        const bool biscuit=s.activeApp.load()==App::Biscuit;
        if(st->seenEpoch!=s.epoch.load()){clearSession(now);st->seenEpoch=s.epoch.load();}
        if(s.connection==noConnection) {
            if(uint32_t(now-st->advertisedAt)>=4000){st->advertisedAt=now;if(!ble_gap_adv_active())advertise();}
            return;
        }
        // The phone may begin with a link that gives up after 0.72 s. A safer timing is asked
        // for a moment after connecting, not at once, where it collided with the phone's own
        // first request; up to three times, a second apart.
        if(st->timingAt && int32_t(now-st->timingAt)>=0 && st->timingTries<3) {
            st->timingAt=0;++st->timingTries;
            ble_gap_upd_params want{};
            want.itvl_min=24;want.itvl_max=40;want.latency=0;want.supervision_timeout=500;
            if(ble_gap_update_params(s.connection.load(),&want)!=0 && st->timingTries<3)st->timingAt=now+1000;
        }
        // The phone's signal: one question to the controller every five seconds. 127 is its word for not known.
        if(uint32_t(now-st->signalAt)>=5000) {
            st->signalAt=now;int8_t heard=0;
            s.signal=ble_gap_conn_rssi(s.connection.load(),&heard)==0 && heard!=127?heard:int8_t(0);
        }
        if(!s.subscribed.load())return;
        if(!st->greeted){greet();s.streaming=!biscuit;st->roundAt=now;}
        if(biscuit && !st->timeSynced && uint32_t(now-st->timeRequestedAt)>=5000 && st->out.free()) {
            st->out.put("TIME:REQUEST:\n");
            st->timeRequestedAt=now;
        }
        {   // One command a pass, even while notifications are held back.
            Received rx{};bool have=false;
            portENTER_CRITICAL(&s.rxGuard);
            if(st->rxCount){rx=st->rx[st->rxHead];st->rxHead=(st->rxHead+1)%4;--st->rxCount;have=true;}
            portEXIT_CRITICAL(&s.rxGuard);
            if(have && rx.epoch==st->seenEpoch)command(rx,now);
        }
        if(!biscuit && st->classicTold!=s.classicHeard && st->out.free()>=6){capsNow();if(st->coproc)coprocNow(now);}
        if(!biscuit && st->coproc && s.streaming.load() && uint32_t(now-st->coprocAt)>=COPROC_MS && st->out.free())coprocNow(now);
        for(unsigned filled=0;filled<s.atOnce.load();++filled) {
            if(!(s.streaming.load() && s.provider && apReady(now,st->connectedAt,st->out.free())))break;
            if(st->btMode){if(!bluetoothLine(now))break;continue;}
            if(st->btToo && btTurn(st->sinceBt,s.btOneIn) && bluetoothLine(now))continue;
            if(restartRound(st->roundDone,now,st->roundAt)){st->roundDone=false;st->cursor=0;st->roundAt=now;}
            Ap ap;
            const int result=st->roundDone?0:s.provider(st->cursor,ap,now);
            if(result<0 && !st->roundDone) {
                st->roundDone=true;
                if(!biscuit) {
                    char line[160];
                    std::snprintf(line,sizeof line,"WD:STATUS aps=%lu scans=%lu connects=%lu disconnects=%lu last_reason=%ld\n",
                                  static_cast<unsigned long>(st->sweepAps),static_cast<unsigned long>(++st->sweeps),static_cast<unsigned long>(s.connections.load()),
                                  static_cast<unsigned long>(s.disconnects.load()),static_cast<long>(s.lastReason.load()));
                    st->out.put(line,st->reply);
                }
                st->sweepAps=0;
            } else if(result>0 && (biscuit?core::biscuit::allows(st->band,ap.channel):st->channels.allows(ap.channel))) {
                st->roundDone=false;
                const auto size=biscuit?core::biscuit::apLine(st->scratch,sizeof st->scratch,ap):
                                        apLine(st->scratch,sizeof st->scratch,ap);
                if(size){st->out.put(st->scratch,st->reply);++st->sent;++st->sweepAps;++st->sinceBt;}
            }
            if(result<=0 && (!st->btToo || !bluetoothLine(now)))break;   // A line the networks left free.
        }
        if(!biscuit && st->btMode && s.streaming.load() && uint32_t(now-st->btWindowAt)>=BT_WINDOW_MS && st->out.free()) {
            // The bridge lets go of none itself: what a product drops while it waits is the product's count.
            if(btStatusLine(st->scratch,sizeof st->scratch,st->windowBt,++st->btWindows,0))st->out.put(st->scratch,st->reply);
            st->windowBt=0;st->btWindowAt=now;
        }
        transmit(now);
    }

private:
    static constexpr uint16_t noConnection=0xffff;
    // The clock the Bluetooth host's task reads when a link changes: the same one the product's loop hands tick().
    static uint32_t millis() {return static_cast<uint32_t>(esp_timer_get_time()/1000);}
    struct Received {unsigned epoch;uint16_t length;uint8_t data[244];};
    struct Session {
        core::ghostlink::Outbox out;core::ghostlink::Command command;char scratch[core::ghostlink::MAX_LINE]{};
        Received rx[4]{};unsigned rxHead=0,rxCount=0;uint32_t rxDrops=0;
        unsigned seenEpoch=0;bool greeted=false,roundDone=false,timeSynced=false;
        uint32_t timeRequestedAt=0;
        core::biscuit::Band band=core::biscuit::Band::Both;
        core::ghostlink::ChannelFilter channels;
        uint32_t reply=1,cursor=0,sent=0,sweepAps=0,sweeps=0,sentBt=0,sinceBt=0;
        bool btMode=false,btToo=true;         // Bluetooth alone; devices among the networks.
        char asked[24]{};bool refused=false;
        bool coproc=false,classicTold=false;  // The phone asked for Classic; whether it was last told there is a radio for it.
        uint32_t sentClassic=0,windowClassic=0,coprocAt=0;
        uint32_t runs=0,windowBt=0,btWindows=0,btWindowAt=0;
        uint32_t connectedAt=0,lastSend=0,roundAt=0,advertisedAt=0,signalAt=0,notifyFails=0,held=0;
        volatile uint32_t timingAt=0;volatile uint8_t timingTries=0;
    };
    struct State {
        const char* product="Board";const char* board="Board";ApProvider provider=nullptr;
        BtProvider btProvider=nullptr;uint8_t btOneIn=4;
        bool classicHeard=false;              // Written and read in the product loop.
        Session* session=nullptr;bool registered=false;char name[24]{},biscuitName[24]{};
        App requestedApp=App::WarDriveGo;
        bool requestedOn=false,visibilityReady=false;
        uint32_t selectionAt=0;
        std::atomic<App> activeApp{App::WarDriveGo};
        std::atomic<uint16_t> connection{noConnection},mtu{23},interval{0},paceMs{50};
        std::atomic<uint8_t> atOnce{1};std::atomic<int8_t> signal{0};
        std::atomic<uint32_t> reserveBytes{0};
        std::atomic<unsigned> epoch{0};
        std::atomic<bool> subscribed{false},streaming{false},selected{false};
        std::atomic<uint32_t> connections{0},disconnects{0};std::atomic<int32_t> lastReason{0};
        portMUX_TYPE rxGuard=portMUX_INITIALIZER_UNLOCKED;
        uint16_t sendHandle=0,biscuitSendHandle=0;
    };
    static State& state() {static State s;return s;}
    static uint16_t sendHandle(const State& s) {
        return s.activeApp.load()==App::Biscuit?s.biscuitSendHandle:s.sendHandle;
    }
    static bool applySelection(uint32_t now) {
        State& s=state();
        if(s.visibilityReady && s.selected.load()==s.requestedOn &&
           (!s.requestedOn || s.activeApp.load()==s.requestedApp))return s.requestedOn;
        if(s.visibilityReady) {
            s.selected=false;
            s.streaming=false;
            s.visibilityReady=false;
            s.selectionAt=now-250;
        }
        if(uint32_t(now-s.selectionAt)<250)return false;
        s.selectionAt=now;
        if(ble_gap_adv_active()) {
            ble_gap_adv_stop();
            if(ble_gap_adv_active())return false;
        }
        if(s.connection!=noConnection) {
            ble_gap_terminate(s.connection.load(),BLE_ERR_REM_USER_CONN_TERM);
            return false;
        }
        uint16_t wd=0,bis=0,info=0;
        if(ble_gatts_find_svc(&serviceUuid()->u,&wd)!=0 ||
           ble_gatts_find_svc(&biscuitServiceUuid().u,&bis)!=0 ||
           ble_gatts_find_svc(&infoUuid().u,&info)!=0)return false;
        const bool biscuit=s.requestedApp==App::Biscuit;
        // Hide all bridge services first. Do not advertise after a partial error.
        if(ble_gatts_svc_set_visibility(wd,0)!=0 ||
           ble_gatts_svc_set_visibility(bis,0)!=0 ||
           ble_gatts_svc_set_visibility(info,0)!=0)return false;
        if(s.requestedOn && (ble_gatts_svc_set_visibility(biscuit?bis:wd,1)!=0 ||
           (biscuit && ble_gatts_svc_set_visibility(info,1)!=0)))return false;
        if(s.requestedOn && ble_svc_gap_device_name_set(biscuit?"Biscuit":s.name)!=0)return false;
        // Visibility changes on the same BLE identity invalidate cached
        // service discovery. Let NimBLE mark the bridge handle range as
        // changed before reconnecting, including for subscribed bonded peers.
        ble_svc_gatt_changed(std::min({wd,bis,info}),0xffff);
        s.activeApp=s.requestedApp;
        clearSession(now);
        resetReceived();
        s.session->seenEpoch=s.epoch.load();
        s.session->advertisedAt=now-4000;
        s.visibilityReady=true;
        s.selected=s.requestedOn;
        return s.requestedOn;
    }
    static const ble_uuid128_t& biscuitServiceUuid() {
        static const ble_uuid128_t id=BLE_UUID128_INIT(0x4b,0x91,0x31,0xc3,0xc9,0xc5,0xcc,0x8f,0x9e,0x45,0xb5,0x1f,0x01,0xc2,0xaf,0x4f);
        return id;
    }
    static const ble_uuid128_t& biscuitCommandUuid() {
        static const ble_uuid128_t id=BLE_UUID128_INIT(0xa8,0x26,0x1b,0x36,0x07,0xea,0xf5,0xb7,0x88,0x46,0xe1,0x36,0x3e,0x48,0xb5,0xbe);
        return id;
    }
    static const ble_uuid128_t& biscuitReplyUuid() {
        static const ble_uuid128_t id=BLE_UUID128_INIT(0xa9,0x26,0x1b,0x36,0x07,0xea,0xf5,0xb7,0x88,0x46,0xe1,0x36,0x3e,0x48,0xb5,0xbe);
        return id;
    }
    static const ble_uuid128_t& biscuitStatusUuid() {
        static const ble_uuid128_t id=BLE_UUID128_INIT(0xaa,0x26,0x1b,0x36,0x07,0xea,0xf5,0xb7,0x88,0x46,0xe1,0x36,0x3e,0x48,0xb5,0xbe);
        return id;
    }
    static const ble_uuid16_t& infoUuid() {
        static const ble_uuid16_t id=BLE_UUID16_INIT(0x180a);
        return id;
    }
    static int readBiscuit(uint16_t handle,uint16_t,ble_gatt_access_ctxt* context,void* arg) {
        State& s=state();
        if(!s.selected.load() || s.activeApp.load()!=App::Biscuit ||
           s.connection!=handle || context->op!=BLE_GATT_ACCESS_OP_READ_CHR)
            return BLE_ATT_ERR_READ_NOT_PERMITTED;
        const char* value=static_cast<const char*>(arg);
        if(!value)value=s.streaming.load()?"{\"status\":2,\"battery\":-1}":"{\"status\":1,\"battery\":-1}";
        return os_mbuf_append(context->om,value,strlen(value))==0?0:BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    // The service and its three characteristics, as the application looks for them.
    static const ble_gatt_svc_def* services() {
        static const ble_uuid128_t service=BLE_UUID128_INIT(0x76,0x53,0x65,0x67,0x64,0x69,0x72,0x42,0x50,0x53,0x45,0x74,0x73,0x6F,0x68,0x47);
        static const ble_uuid128_t receive=BLE_UUID128_INIT(0x52,0x58,0x67,0x64,0x69,0x72,0x42,0x50,0x53,0x45,0x74,0x73,0x6F,0x68,0x47,0x01);
        static const ble_uuid128_t send=BLE_UUID128_INIT(0x54,0x58,0x67,0x64,0x69,0x72,0x42,0x50,0x53,0x45,0x74,0x73,0x6F,0x68,0x47,0x02);
        static const ble_uuid128_t control=BLE_UUID128_INIT(0x43,0x54,0x52,0x4C,0x69,0x72,0x42,0x50,0x53,0x45,0x74,0x73,0x6F,0x68,0x47,0x03);
        static ble_gatt_chr_def characteristics[4]{};
        static ble_gatt_chr_def biscuit[4]{},info[4]{};
        static ble_gatt_svc_def list[4]{};
        static const ble_uuid16_t model=BLE_UUID16_INIT(0x2a24);
        static const ble_uuid16_t maker=BLE_UUID16_INIT(0x2a29);
        static const ble_uuid16_t firmware=BLE_UUID16_INIT(0x2a26);
        static char biscuitModel[]="Biscuit DIY";
        static char compatibilityVersion[]="99.99.99";
        static bool biscuitInput=true;
        static bool made=false;
        if(!made) {
            made=true;
            characteristics[0].uuid=&receive.u;characteristics[0].access_cb=written;characteristics[0].flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP;
            characteristics[1].uuid=&send.u;characteristics[1].access_cb=[](uint16_t,uint16_t,ble_gatt_access_ctxt*,void*){return 0;};
            characteristics[1].flags=BLE_GATT_CHR_F_NOTIFY;characteristics[1].val_handle=&state().sendHandle;
            characteristics[2].uuid=&control.u;characteristics[2].access_cb=written;characteristics[2].flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP;
            list[0].type=BLE_GATT_SVC_TYPE_PRIMARY;list[0].uuid=&service.u;list[0].characteristics=characteristics;
            serviceUuid()=&service;
            biscuit[0].uuid=&biscuitCommandUuid().u;biscuit[0].access_cb=written;
            biscuit[0].arg=&biscuitInput;biscuit[0].flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP;
            biscuit[1].uuid=&biscuitReplyUuid().u;biscuit[1].access_cb=characteristics[1].access_cb;
            biscuit[1].flags=BLE_GATT_CHR_F_NOTIFY;biscuit[1].val_handle=&state().biscuitSendHandle;
            biscuit[2].uuid=&biscuitStatusUuid().u;biscuit[2].access_cb=readBiscuit;biscuit[2].flags=BLE_GATT_CHR_F_READ;
            list[1].type=BLE_GATT_SVC_TYPE_PRIMARY;list[1].uuid=&biscuitServiceUuid().u;list[1].characteristics=biscuit;
            info[0].uuid=&model.u;info[0].arg=biscuitModel;
            info[1].uuid=&maker.u;info[1].arg=const_cast<char*>(state().product);
            info[2].uuid=&firmware.u;info[2].arg=compatibilityVersion;
            for(size_t i=0;i<3;++i){info[i].access_cb=readBiscuit;info[i].flags=BLE_GATT_CHR_F_READ;}
            list[2].type=BLE_GATT_SVC_TYPE_PRIMARY;list[2].uuid=&infoUuid().u;list[2].characteristics=info;
        }
        return list;
    }
    static const ble_uuid128_t*& serviceUuid() {static const ble_uuid128_t* u=nullptr;return u;}
    static void clearSession(uint32_t now) {
        State& s=state();Session* st=s.session;
        st->out.clear();st->command.reset();st->greeted=false;st->timeSynced=false;
        st->timeRequestedAt=now;st->band=core::biscuit::Band::Both;
        st->reply=1;st->cursor=0;st->sent=0;st->sentBt=0;st->sinceBt=0;st->sweepAps=0;st->sweeps=0;
        st->btMode=false;st->btToo=true;st->windowBt=0;st->btWindows=0;st->btWindowAt=now;    // Every connection begins on networks.
        st->coproc=false;st->classicTold=s.classicHeard;st->sentClassic=0;st->windowClassic=0;st->coprocAt=now;    // And without Classic, until it asks.
        st->channels=core::ghostlink::ChannelFilter{};st->roundDone=false;st->connectedAt=now;
        s.streaming=false;
    }
    static void resetReceived() {State& s=state();if(s.session){portENTER_CRITICAL(&s.rxGuard);s.session->rxHead=s.session->rxCount=0;portEXIT_CRITICAL(&s.rxGuard);}}
    static int written(uint16_t handle,uint16_t,ble_gatt_access_ctxt* context,void* arg) {
        State& s=state();Session* st=s.session;
        if(!st || !s.selected.load() || s.connection!=handle ||
           (arg!=nullptr)!=(s.activeApp.load()==App::Biscuit) || context->op!=BLE_GATT_ACCESS_OP_WRITE_CHR)
            return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
        const size_t length=OS_MBUF_PKTLEN(context->om);
        portENTER_CRITICAL(&s.rxGuard);
        if(length && length<=sizeof(Received::data) && st->rxCount<4) {
            Received& rx=st->rx[(st->rxHead+st->rxCount)%4];
            rx.epoch=s.epoch.load();rx.length=static_cast<uint16_t>(length);
            os_mbuf_copydata(context->om,0,static_cast<int>(length),rx.data);
            ++st->rxCount;
        } else ++st->rxDrops;
        portEXIT_CRITICAL(&s.rxGuard);
        return 0;
    }
    static void noteInterval(uint16_t handle) {
        ble_gap_conn_desc link{};
        if(ble_gap_conn_find(handle,&link)==0)state().interval=link.conn_itvl;
    }
    static int event(ble_gap_event* e,void*) {
        State& s=state();
        switch(e->type) {
        case BLE_GAP_EVENT_CONNECT:
            if(e->connect.status!=0)break;
            if(!s.selected.load() || s.connection!=noConnection){ble_gap_terminate(e->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM);break;}
            s.connection=e->connect.conn_handle;s.mtu=23;s.subscribed=false;s.signal=0;
            noteInterval(e->connect.conn_handle);
            resetReceived();++s.epoch;++s.connections;
            if(s.session){s.session->timingAt=millis()+100;s.session->timingTries=0;}
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            if(s.connection!=e->disconnect.conn.conn_handle)break;
            ++s.disconnects;s.lastReason=e->disconnect.reason;
            s.connection=noConnection;s.subscribed=false;s.streaming=false;
            resetReceived();++s.epoch;
            break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            if(s.connection==e->subscribe.conn_handle && e->subscribe.attr_handle==sendHandle(s)){s.subscribed=e->subscribe.cur_notify;resetReceived();++s.epoch;}
            break;
        case BLE_GAP_EVENT_MTU:
            if(s.connection==e->mtu.conn_handle)s.mtu=e->mtu.value;
            break;
        case BLE_GAP_EVENT_CONN_UPDATE:
            if(s.connection==e->conn_update.conn_handle)noteInterval(e->conn_update.conn_handle);
            if(s.session && e->conn_update.status!=0 && s.session->timingTries<3)s.session->timingAt=millis()+1000;
            break;
        default: break;
        }
        return 0;
    }
    static void advertise() {
        State& s=state();
        if(!s.selected.load() || !s.registered || !ble_hs_synced() || ble_gap_adv_active() || !serviceUuid())return;
        ble_hs_adv_fields fields{};
        fields.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
        const bool biscuit=s.activeApp.load()==App::Biscuit;
        fields.uuids128=const_cast<ble_uuid128_t*>(biscuit?&biscuitServiceUuid():serviceUuid());fields.num_uuids128=1;fields.uuids128_is_complete=1;
        if(ble_gap_adv_set_fields(&fields)!=0)return;
        // The name goes in the scan response: beside the 128-bit service it does not fit in
        // the advertisement itself. Without it a phone shows whatever it remembers for the address.
        ble_hs_adv_fields answer{};
        const char* advertisedName=biscuit?s.biscuitName:s.name;
        answer.name=reinterpret_cast<const uint8_t*>(advertisedName);answer.name_len=uint8_t(strlen(advertisedName));answer.name_is_complete=1;
        if(ble_gap_adv_rsp_set_fields(&answer)!=0)return;
        uint8_t own=0;
        if(ble_hs_id_infer_auto(0,&own)!=0)return;
        ble_gap_adv_params how{};
        how.conn_mode=BLE_GAP_CONN_MODE_UND;how.disc_mode=BLE_GAP_DISC_MODE_GEN;
        ble_gap_adv_start(own,nullptr,BLE_HS_FOREVER,&how,event,nullptr);
    }
    // One waiting Bluetooth device into the queue, if the product has one.
    static bool bluetoothLine(uint32_t now) {
        State& s=state();Session* st=s.session;
        if(!s.btProvider)return false;
        core::ghostlink::Bt bt;
        if(s.btProvider(bt,now)<=0)return false;
        st->sinceBt=0;
        const size_t size=s.activeApp.load()==App::Biscuit?core::biscuit::btLine(st->scratch,sizeof st->scratch,bt):
                                                           core::ghostlink::btLine(st->scratch,sizeof st->scratch,bt);
        if(size && st->out.put(st->scratch,st->reply)){++st->sentBt;++st->windowBt;if(bt.classic){++st->sentClassic;++st->windowClassic;}}
        return true;
    }
    // The mode, and that a stream of it has begun.
    static void modeLines() {
        using namespace core::ghostlink;
        Session* st=state().session;
        st->out.put(modeLine(st->btMode),st->reply);
        st->out.put(beginLine(st->btMode),st->reply);
        if(!st->btMode)st->out.put("WD:PLAN chans=auto\n",st->reply);
    }
    static void setMode(bool bluetooth,uint32_t now) {
        Session* st=state().session;
        st->btMode=bluetooth;st->windowBt=0;st->btWindows=0;st->btWindowAt=now;st->sinceBt=0;
    }
    static void greet() {
        State& s=state();Session* st=s.session;
        if(s.activeApp.load()==App::Biscuit) {
            st->out.put("TIME:REQUEST:\n");
            st->out.put("STATUS:1:Ready\n");
            st->timeRequestedAt=millis();
            st->greeted=true;
            return;
        }
        capsNow();
        modeLines();
        st->greeted=true;
    }
    // What this board can do, as it is now.
    static void capsNow() {
        State& s=state();Session* st=s.session;
        char caps[176];
        st->classicTold=s.classicHeard;
        if(core::ghostlink::capsLine(caps,sizeof caps,s.board,s.btProvider!=nullptr,s.btProvider && s.classicHeard)){std::snprintf(st->scratch,sizeof st->scratch,"%s chans=auto\n",caps);st->out.put(st->scratch,st->reply);}
    }
    static void coprocNow(uint32_t now) {
        State& s=state();Session* st=s.session;
        if(core::ghostlink::coprocLine(st->scratch,sizeof st->scratch,s.classicHeard,st->windowClassic,st->sentClassic))st->out.put(st->scratch,st->reply);
        st->windowClassic=0;st->coprocAt=now;
    }
    static void command(const Received& rx,uint32_t now) {
        using namespace core::ghostlink;
        State& s=state();Session* st=s.session;
        if(s.activeApp.load()==App::Biscuit) {
            biscuitCommand(rx,now);
            return;
        }
        const int result=st->command.accept(rx.data,rx.length,now);
        if(result==0)return;
        if(result<0){st->out.put("Malformed command",st->reply,5,1);return;}
        st->reply=st->command.id;
        const Parsed parsed=parse(st->command.text);
        const bool canBluetooth=s.btProvider!=nullptr;
        // What changes the stream lets go of lines not yet begun, before anything is queued for it.
        if(parsed.action==STOP || (parsed.action==START && (parsed.mode!=BT || canBluetooth)) ||
           (parsed.action==BLUETOOTH && parsed.mode!=KEEP && canBluetooth))discardUnsent(st->out);
        if(st->command.framed)st->out.put("",st->reply,2);          // The acknowledgement a framed command is owed.
        if(parsed.action==START && parsed.mode==BT && !canBluetooth) {
            st->out.put("Unsupported command",st->reply,5,1);
        } else if(parsed.action==START) {
            if(parsed.mode!=KEEP)setMode(parsed.mode==BT,now);
            s.streaming=true;st->channels=parsed.channels;st->cursor=0;st->sent=0;st->sentBt=0;st->sinceBt=0;st->sweepAps=0;st->sweeps=0;
            st->roundDone=false;st->roundAt=now;
            greet();
        } else if(parsed.action==BLUETOOTH && canBluetooth) {
            // The switch, or with no word after it the mode as it is. A switch starts the stream, as the contract's boards do.
            if(parsed.mode==KEEP)st->out.put(modeLine(st->btMode),st->reply);
            else {
                setMode(parsed.mode==BT,now);
                s.streaming=true;st->cursor=0;st->roundDone=false;st->roundAt=now;
                modeLines();
            }
        } else if(parsed.action==COPROC && canBluetooth && (s.classicHeard || st->coproc)) {
            st->coproc=true;coprocNow(now);
        } else if(parsed.action==STOP) {
            s.streaming=false;
            st->out.put("WD:END reason=stop\n",st->reply);
            st->out.put("",st->reply,4);
        } else if(parsed.action==IDENTITY) {
            // The phone saying who it is: acknowledged above, nothing more to do.
        } else st->out.put("Unsupported command",st->reply,5,1);
    }
    static void biscuitCommand(const Received& rx,uint32_t now) {
        using namespace core::biscuit;
        State& s=state();Session* st=s.session;
        auto cmd=parse(std::string_view(reinterpret_cast<const char*>(rx.data),rx.length));
        if(cmd.action==core::biscuit::Action::Start && !cmd.networks && !s.btProvider)cmd.action=core::biscuit::Action::Unsupported;
        if(cmd.name[0]){std::memcpy(st->asked,cmd.name,sizeof st->asked);st->refused=cmd.action==core::biscuit::Action::Unsupported;}
        switch(cmd.action) {
        case core::biscuit::Action::TimeSync:
            // Phone owns location and wall-clock time. Lookout's timestamps
            // stay monotonic; this reply ends the discovery handshake.
            st->timeSynced=true;
            return;
        case core::biscuit::Action::Start:
            core::ghostlink::discardUnsent(st->out);
            // The app may say the same start again: only one after a stop, or another kind, is a new scan.
            if(!s.streaming.load() || st->btMode==cmd.networks || st->btToo!=cmd.bluetooth)++st->runs;
            setMode(!cmd.networks,now);st->btToo=cmd.bluetooth;
            st->band=cmd.band;st->cursor=0;st->sent=0;st->sentBt=0;
            st->roundDone=false;st->roundAt=now;s.streaming=true;
            std::snprintf(st->scratch,sizeof st->scratch,"RSP:%s:OK\nSTATUS:2:Scan started: %s\n",cmd.name,cmd.name);
            break;
        case core::biscuit::Action::Stop:
            core::ghostlink::discardUnsent(st->out);
            s.streaming=false;
            std::snprintf(st->scratch,sizeof st->scratch,"RSP:stopscan:OK\nSTATUS:1:Ready\n");
            break;
        case core::biscuit::Action::Unsupported:
            std::snprintf(st->scratch,sizeof st->scratch,"RSP:%s:ERROR:unsupported\n",cmd.name);
            break;
        case core::biscuit::Action::Invalid:
            std::snprintf(st->scratch,sizeof st->scratch,"RSP:command:ERROR:malformed\n");
            break;
        }
        st->out.put(st->scratch);
    }
    static void transmit(uint32_t now) {
        using namespace core::ghostlink;
        State& s=state();Session* st=s.session;
        if(!s.subscribed.load() || s.connection==noConnection || st->seenEpoch!=s.epoch.load())return;
        // One notification every 50 ms unless pace() says otherwise: faster than the link
        // takes them and the controller lets lines fall silently (50 accepted by the host,
        // about 8 received, as measured in the bridge this came from). A pass that comes
        // late may send what it fell behind by, never more than `atOnce` in one pass.
        const uint32_t every=s.paceMs.load(),behind=uint32_t(now-st->lastSend);
        const unsigned most=s.atOnce.load();
        if(behind<every)return;
        // The radios' own buffers come first: what waits here is kept, and tries again a pace on.
        if(waitsForMemory(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA),s.reserveBytes.load())){st->lastSend=now;++st->held;return;}
        unsigned went=0;
        for(;went<most && (!every || behind>=every*(went+1));++went) {
            Line* line=st->out.front();
            if(!line)break;
            uint8_t bytes[244];size_t used=0;
            size_t length;
            if(s.activeApp.load()==App::Biscuit)
                used=length=core::biscuit::chunk(*line,s.mtu.load(),bytes,sizeof bytes);
            else length=packet(*line,s.mtu.load(),bytes,sizeof bytes,used);
            if(!length)break;
            os_mbuf* buffer=ble_hs_mbuf_from_flat(bytes,static_cast<uint16_t>(length));
            const int refused=buffer?ble_gatts_notify_custom(s.connection.load(),sendHandle(s),buffer):BLE_HS_ENOMEM;
            if(refused){st->lastSend=now;++st->notifyFails;return;}    // The same bytes are kept: never move on from what was not taken.
            line->offset+=static_cast<uint16_t>(used);
            if(line->offset==line->len)st->out.pop();
        }
        if(went){const uint32_t left=behind-every*went,keep=every*(most-1);st->lastSend=now-(left<keep?left:keep);}
    }
};
} // namespace skateboard::platform::esp32s31
