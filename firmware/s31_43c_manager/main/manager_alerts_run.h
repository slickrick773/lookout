// Alerts on the 4.3" board as the handheld has them. What is decided is src/manager_alerts.h, tested at the
// desk; this is the board behind it: the chip's store, the radio's hook, the lists' trackers and the counts
// for the cable. Included by manager.cpp before its pages, which call it, and whose clock (millis) it uses.
//
//   begin()      a thing on an alert entry heard after two minutes unheard is told again, on all three lists;
//                a tag on the list is counted in the places the handheld followed says it is in, and told
//                early once it has come along; an alert's page is given what a drone says of itself.
//   frame()      in the radio's task, for every management frame on the meeting channel: a drone's own
//                broadcast is read.
//   mineLoad()   THIS IS MINE as it was kept, before the first paint.
//   mineStep()   every turn of the loop: kept again when one is added or taken off.
//   newNotice()  every turn of the loop: true when a notice came, for the lamp to light a dimmed screen.
//
// WHERE IT DIFFERS FROM THE HANDHELD. The board has no GPS: a tag's places are the followed handheld's, up
// to ten seconds old, and with no handheld heard, or one with no fix, a tag is told by the clock alone. A
// drone's own words come only from this board's Wi-Fi radio, which sits on the meeting channel: Skateboard's
// Bluetooth listener for this chip keeps the service's number and drops its message, and a node hands over
// no more than that a network broadcasts one.
//
// The list is kept under the handheld's own name for it ("mine", beside "settings"). It is this board's own:
// a handheld's list is not read and not written.
//
// The cable gets counts only: never an address, a name or a place.
#pragma once
#include "manager_alerts.h"
#include "device_tracker.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <nvs.h>
#include <atomic>
#include <cstdio>
#include <new>

namespace alertrun {
namespace rules=lookout::manager::alerts;
static lookout::TagPlaces* places=nullptr;static lookout::DroneFacts* drones=nullptr;
static const lookout::manager::Heard* followed=nullptr;
static rules::MineKeep mineKeep;static rules::NoticeWake notices;
static std::atomic<uint32_t> droneFrames{0};               // The radio's task counts; the loop's reads.
static uint32_t tagsAsked=0,tagsAlong=0;
static const lookout::NetworkTracker* wifiList=nullptr;static const lookout::DeviceTracker* bleList=nullptr;static const lookout::ProbeTracker* askingList=nullptr;

// In the loop's task, inside a pass: a tag on the list heard before its minutes are up.
static bool cameAlong(void*,const lookout::recon::DeviceRow& row) {
    if(!places || !followed)return false;
    ++tagsAsked;
    if(!rules::cameAlong(*places,*followed,row.address,millis()))return false;
    ++tagsAlong;return true;
}
template<class T> static T* make() {
    void* room=heap_caps_aligned_alloc(16,sizeof(T),MALLOC_CAP_SPIRAM);
    return room?new(room) T:nullptr;
}
// Once, before the pages are made and before the first pass. `probers` may be null. Without the memory for a
// tag's places or a drone's words there is none of that, and the rest goes on.
static void begin(lookout::LookoutFeeds& feeds,lookout::NetworkTracker& wifi,lookout::DeviceTracker& ble,lookout::ProbeTracker* probers,
                  const lookout::manager::Heard& hand) {
    wifi.alertAgainAfter(rules::againMinutes);ble.alertAgainAfter(rules::againMinutes);
    if(probers)probers->alertAgainAfter(rules::againMinutes);
    wifiList=&wifi;bleList=&ble;askingList=probers;followed=&hand;
    if((places=make<lookout::TagPlaces>())){feeds.tagPlaces=places;ble.onStaying(cameAlong,nullptr);}
    if((drones=make<lookout::DroneFacts>())) {
        feeds.drones=drones;
        // Whoever reads a drone's broadcast on this board hands it here: this board's Wi-Fi today (frame, below).
        skateboard::core::remoteIdHeard()=[](const uint8_t address[6],const uint8_t* messages,std::size_t size){drones->heard(address,messages,size);};
    }
}
// In the radio's task: quick, nothing waited for, nothing printed. True for a drone's broadcast, which the list is
// then given (manager_solo_run.h).
static bool frame(const uint8_t* bytes,std::size_t length) {
    const bool drone=rules::droneFrame(bytes,length);
    if(drone)droneFrames.fetch_add(1,std::memory_order_relaxed);
    return drone;
}

// The chip's store, as the handheld reads its own: nothing kept, a record of the wrong size, or a store that
// did not answer, which is never written over.
static rules::MineKeep::Kept mineRead() {
    using Record=rules::MineKeep::Record;
    rules::MineKeep::Kept kept;kept.bytes=0;nvs_handle_t handle;
    esp_err_t status=nvs_open("lookout",NVS_READONLY,&handle);
    if(status==ESP_OK){std::size_t size=sizeof kept.data;status=nvs_get_blob(handle,"mine",&kept.data,&size);nvs_close(handle);if(status==ESP_OK)kept.bytes=size;}
    kept.state=status==ESP_ERR_NVS_NOT_FOUND?Record::Nothing:status==ESP_ERR_NVS_INVALID_LENGTH?Record::Damaged:status!=ESP_OK?Record::Unreadable:
               kept.bytes?Record::Loaded:Record::Damaged;
    return kept;
}
static bool mineWrite(const lookout::MineList::Saved& saved) {
    nvs_handle_t handle;
    if(nvs_open("lookout",NVS_READWRITE,&handle)!=ESP_OK)return false;
    const bool ok=nvs_set_blob(handle,"mine",&saved,sizeof saved)==ESP_OK && nvs_commit(handle)==ESP_OK;
    nvs_close(handle);
    return ok;
}
// After the store is up (the settings' load brings it up), before the first paint.
static void mineLoad(lookout::MineList& list) {
    mineKeep.load(list,mineRead());
    std::printf("S31MINE,loaded=%d,state=%u,count=%u\n",mineKeep.loaded(),static_cast<unsigned>(mineKeep.state()),static_cast<unsigned>(list.count()));
}
static void mineStep(lookout::MineList& list,uint32_t now) {
    const int64_t began=esp_timer_get_time();
    if(!mineKeep.step(list,now,mineRead,mineWrite))return;
    std::printf("S31MINE,saved=%d,count=%u,write_us=%lld,writes=%lu,refused=%lu,dropped=%lu\n",mineKeep.saved(list),static_cast<unsigned>(list.count()),
                (long long)(esp_timer_get_time()-began),(unsigned long)mineKeep.writes(),(unsigned long)mineKeep.refused(),(unsigned long)mineKeep.dropped());
}
// Given the pages' count of notices posted.
static bool newNotice(uint32_t posted) {return notices.step(posted);}
// With the board's other lines. `raised`: alerts and warnings the three lists raised, a thing told again
// counted each time; `place`: whether a tag heard now would be given a place.
static void line(const lookout::LookoutApp& app) {
    uint32_t raised=0;
    if(wifiList)raised+=wifiList->alerted()+wifiList->warned();
    if(bleList)raised+=bleList->alerted()+bleList->warned();
    if(askingList)raised+=askingList->alerted()+askingList->warned();
    std::printf("S31ALERTS,again_min=%u,raised=%lu,told=%lu,warned=%lu,notices=%lu,notice_wakes=%lu,mine=%u,mine_state=%u,tags_asked=%lu,tags_along=%lu,place=%d,"
                "drone_frames=%lu,drone_read=%lu,drone_missed=%lu\n",static_cast<unsigned>(rules::againMinutes),(unsigned long)raised,(unsigned long)app.alertsTold(),
                (unsigned long)app.warnsTold(),(unsigned long)app.notices().posted(),(unsigned long)notices.wakes(),static_cast<unsigned>(app.alerts().mine().count()),
                static_cast<unsigned>(mineKeep.state()),(unsigned long)tagsAsked,(unsigned long)tagsAlong,followed && rules::placeOf(*followed,millis()).fix,
                (unsigned long)droneFrames.load(std::memory_order_relaxed),(unsigned long)(drones?drones->count():0),(unsigned long)(drones?drones->missed():0));
}
} // namespace alertrun
