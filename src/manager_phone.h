#pragma once
// The phone link on a board that manages nodes: what goes to the phone application, and the counts said of
// it. The handheld's own two waiting lines are used as they are (phone_network_feed.h, phone_device_feed.h):
// new networks first, a new one taking a repeat's place when the waiting batch is full, a Bluetooth device
// once for a connection, and in Bluetooth only each device again every window. The radio half is
// Skateboard's (platform/esp32-s31/ble_bridge.h), which asks here for the next line.
//
// The handheld takes a pass's networks and devices from its scans, in the scan's task, and locks against
// the loop that serves the phone. This board makes its passes in its one loop (manager_feed.h), which
// serves the phone too, so there is no lock. What a line holds is the handheld's: no place and no time of
// day go to the phone, which gives each line the place where the phone is when it arrives.
//
// Where it differs from the handheld: nothing waits for a phone while the bridge is switched off (the
// handheld keeps the last minute's networks whether or not it is on), so the first pass after it is
// switched on is the first the phone can have.
#include "device_tracker.h"
#include "network_tracker.h"
#include "phone_device_feed.h"
#include "phone_network_feed.h"
#include "ride_capacity.h"
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/ble_signal.h"
#include "skateboard/core/sightings.h"
#include <cstdio>
#include <cstring>
namespace lookout::manager {
// One network of a pass as the phone's line needs it. The word for how it is locked is the kit's own for
// the number the scans and the nodes give (core/sightings.h), which are the words the handheld sends.
inline skateboard::core::ghostlink::Ap phoneNetwork(const NetworkTracker::Sighting& heard,uint32_t nowMs) {
    const auto& words=skateboard::core::securities;
    skateboard::core::ghostlink::Ap a{};
    std::memcpy(a.mac,heard.bssid,6);
    std::snprintf(a.ssid,sizeof a.ssid,"%s",heard.name?heard.name:"");
    a.rssi=heard.signal;a.channel=heard.channel;a.auth=words[heard.security%words.size()];a.hidden=!a.ssid[0];a.at=nowMs;
    return a;
}
// One Bluetooth device of a pass. False for one heard without a strength (Bluetooth's 127): it waits for a
// pass that has one; and for one heard by Bluetooth Classic alone unless the application asked for those
// (`classic`): another would take it for low energy.
inline bool phoneDevice(const DeviceTracker::Sighting& heard,uint32_t nowMs,skateboard::core::ghostlink::Bt& b,bool classic=false) {
    if(!skateboard::core::bleSignalAvailable(heard.signal))return false;
    if(heard.classicOnly() && !classic)return false;
    b=skateboard::core::ghostlink::Bt{};
    std::memcpy(b.mac,heard.address,6);
    std::snprintf(b.name,sizeof b.name,"%s",heard.name?heard.name:"");
    b.random=heard.randomAddress;b.rssi=heard.signal;b.at=nowMs;b.connectable=heard.connectable;
    b.hasCompany=heard.company!=skateboard::core::noCompany;b.company=b.hasCompany?heard.company:0;
    b.classic=heard.classicOnly();if(heard.deviceClass!=skateboard::core::noDeviceClass)b.deviceClass=heard.deviceClass;
    return true;
}
// The link as the radio half says it stands: the bridge's own counts, copied by the board.
struct PhoneLink {
    bool available=false,enabled=false,connected=false,streaming=false,bluetoothOnly=false,bluetoothAgain=false,classicAsked=false;
    uint16_t queued=0,interval=0;
    uint32_t sent=0,sentBt=0,rxDrops=0,txRetries=0,txHeld=0,connections=0,disconnects=0,runs=0;
    int32_t lastDisconnectReason=0;
    int8_t signal=0;
};
// What the phone was handed and what was not, as the coverage file's row has them (coverage_record.h): totals
// since the start, and how many Bluetooth devices wait now.
struct PhoneFed {
    uint32_t over=0,overNew=0,replaced=0,stale=0,given=0,givenNew=0;
    uint32_t btGiven=0,btOver=0,btStale=0,btConnectable=0,btLongName=0;unsigned btWaiting=0;
};
// What the pages' header is told: 0 off, 1 waiting for a phone, 2 a phone connected, 3 streaming to it.
inline uint8_t phoneState(const PhoneLink& l) {return static_cast<uint8_t>(!l.enabled?0:l.streaming?3:l.connected?2:1);}

template<std::size_t Networks,std::size_t Devices,std::size_t NetworksRemembered=32768,std::size_t DevicesRemembered=16384>
class PhoneLines {
public:
    using Ap=skateboard::core::ghostlink::Ap;
    using Bt=skateboard::core::ghostlink::Bt;
    static constexpr std::size_t networksRoom=Networks;
    // Every turn of the loop, before the radio half's: how the link stands. A phone connecting, new or
    // again, has had nothing yet; nor has Biscuit when it begins another scan.
    void link(const PhoneLink& l) {
        on_=l.enabled;connected_=l.connected;classic_=l.connected && l.classicAsked;only_=l.connected && (l.bluetoothOnly || l.bluetoothAgain);
        if(l.connections!=connectsSeen_ || l.runs!=runsSeen_){connectsSeen_=l.connections;runsSeen_=l.runs;networks_.forgetSent();devices_.forgetSent();}
    }
    // A pass's networks, before the list takes them.
    void networks(const NetworkTracker::Sighting* heard,std::size_t count,uint32_t nowMs) {
        if(!on_)return;
        networks_.beginPass(nowMs);
        for(std::size_t i=0;i<count;++i)networks_.observe(phoneNetwork(heard[i],nowMs));
        ++passes_;
    }
    // A pass's Bluetooth devices, this board's own and the nodes', while a phone is connected.
    void devices(const DeviceTracker::Sighting* heard,std::size_t count,uint32_t nowMs) {
        if(!on_ || !connected_)return;
        devices_.mode(only_,nowMs);                            // In Bluetooth only, and to Biscuit, each device goes again every window.
        Bt b;
        for(std::size_t i=0;i<count;++i)if(phoneDevice(heard[i],nowMs,b,classic_))devices_.observe(b);
    }
    // For the radio half: the next network for its cursor (1 and `ap` filled, 0 to pass over one, -1 past
    // the end), and the next Bluetooth device waiting (1 and `bt` filled, 0 when none waits).
    int nextNetwork(uint32_t& cursor,Ap& ap,uint32_t nowMs) {return networks_.next(cursor,ap,nowMs);}
    int nextDevice(Bt& bt,uint32_t nowMs) {return devices_.next(bt,nowMs);}
    // Passes taken in since the start.
    uint32_t passes() const {return passes_;}
    // For the coverage file's row. The same task as the passes.
    PhoneFed fed() const {
        PhoneFed f;
        f.over=networks_.overflow();f.overNew=networks_.overflowNew();f.replaced=networks_.replaced();f.stale=networks_.stale();
        f.given=networks_.given();f.givenNew=networks_.givenNew();
        f.btGiven=devices_.given();f.btOver=devices_.overflow();f.btStale=devices_.stale();f.btConnectable=devices_.givenConnectable();
        f.btLongName=devices_.givenLongName();f.btWaiting=static_cast<unsigned>(devices_.pending());
        return f;
    }
    // The handheld's BRIDGE line under this board's word, the same counts in the same order, counts only.
    // After them, what only this board says: how long its loop spent taking in a pass, the longest since
    // the last line, in microseconds (the board hands that in: this file keeps no clock).
    std::size_t line(char* out,std::size_t cap,const PhoneLink& b,uint32_t longestPassUs=0) const {
        const int k=std::snprintf(out,cap,
            "S31BRIDGE,available=%d,connected=%d,streaming=%d,sent=%lu,queued=%u,rx_drops=%lu,tx_retries=%lu,tx_held=%lu,connects=%lu,disconnects=%lu,last_reason=%ld,"
            "networks_held=%u,feed_over=%lu,feed_over_new=%lu,feed_replaced=%lu,feed_stale=%lu,feed_given=%lu,feed_new=%lu,feed_room=%u,"
            "bt_sent=%lu,bt_held=%u,bt_over=%lu,bt_stale=%lu,bt_given=%lu,bt_conn=%lu,bt_long=%lu,bt_only=%d,bt_windows=%lu,phone_dbm=%d,interval=%u,"
            "passes=%lu,pass_us_max=%lu\n",
            b.available,b.connected,b.streaming,ul(b.sent),static_cast<unsigned>(b.queued),ul(b.rxDrops),ul(b.txRetries),ul(b.txHeld),ul(b.connections),ul(b.disconnects),
            static_cast<long>(b.lastDisconnectReason),
            static_cast<unsigned>(networks_.pending()),ul(networks_.overflow()),ul(networks_.overflowNew()),ul(networks_.replaced()),ul(networks_.stale()),
            ul(networks_.given()),ul(networks_.givenNew()),static_cast<unsigned>(Networks),
            ul(b.sentBt),static_cast<unsigned>(devices_.pending()),ul(devices_.overflow()),ul(devices_.stale()),ul(devices_.given()),ul(devices_.givenConnectable()),
            ul(devices_.givenLongName()),b.bluetoothOnly,ul(devices_.windows()),static_cast<int>(b.signal),b.connected?static_cast<unsigned>(b.interval):0u,
            ul(passes_),ul(longestPassUs));
        if(k<0 || static_cast<std::size_t>(k)>=cap){if(cap)out[0]=0;return 0;}
        return static_cast<std::size_t>(k);
    }
private:
    static unsigned long ul(uint32_t v) {return static_cast<unsigned long>(v);}
    PhoneNetworkFeed<Networks,NetworksRemembered> networks_;
    PhoneDeviceFeed<Devices,DevicesRemembered> devices_;
    bool on_=false,connected_=false,only_=false,classic_=false;
    uint32_t runsSeen_=0,connectsSeen_=0,passes_=0;
};
// As the handheld's: 2,048 networks waiting and as many in the round being read, 512 Bluetooth devices
// (ride_capacity.h). About 500 KB, for external memory.
using Phone=PhoneLines<phoneFeedCapacity,phoneDeviceFeedCapacity>;
}
