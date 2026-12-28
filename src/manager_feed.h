#pragma once
// What nodes hand over, into the lists Lookout's pages show. The handheld does this inside its scans: a
// node's networks wait and join the next Wi-Fi pass, its Bluetooth devices the next Bluetooth pass. A board
// with no scan of its own makes the passes here, one every `passMs`, of what was handed over since the last.
// A pass is made whether or not anything was handed over, so that what a list holds grows old. How many
// passes had word of Wi-Fi being scanned since the pass before, and how many of Bluetooth, is counted apart
// (wifiPasses, blePasses): that, not the clock, is what says whether either is being listened for at all.
// A node sends no frame from a sweep that heard nothing, so its own count of sweeps finished, from its
// Hellos, is word of a scan too (sweeps()); so is this board's own radio listening (listening()).
// Networks under one address are joined as the handheld joins them (Skateboard's network_evidence.h), and
// Bluetooth devices by Skateboard's own merge (ble_heard.h), so a row is what it would be on a handheld.
// A node's Wi-Fi clients and probes (its Devices frames) go into two more lists, if the board has them,
// joined by address as the handheld's own scan joins what other radios heard.
// One caller: frames and passes in the same task. The pages read the trackers' stores from any task.
#include "device_tracker.h"
#include "network_tracker.h"
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/client_link.h"
#include "skateboard/core/heard_devices.h"
#include "skateboard/core/network_evidence.h"
#include "skateboard/core/node_link.h"
#include <cstring>
namespace lookout::manager {
class Feed {
public:
    static constexpr std::size_t networksMost=512,devicesMost=256,probesMost=256,clientsMost=256;
    static constexpr uint32_t passMs=2000;
    struct Counts {
        uint32_t reports=0,bluetooth=0,bad=0;                 // Frames taken, and frames that did not read.
        uint32_t own=0;                                       // Devices this board's own radio handed in, one for each report.
        uint32_t networks=0,networksAgain=0,networksNoRoom=0; // Networks in them: new to this pass, under an address already waiting, turned away.
        uint32_t devices=0,devicesAgain=0,devicesNoRoom=0;
        uint32_t classicFrames=0,classic=0,classicNoRoom=0;                   // Frames of Bluetooth Classic devices taken, and the devices in them.
        uint32_t deviceFrames=0;                              // Frames of clients and probes taken.
        uint32_t probes=0,probesAgain=0,probesNoRoom=0,clients=0,clientsAgain=0,clientsNoRoom=0;
        uint32_t passes=0,notPublished=0;                     // Passes made; passes a tracker did not take.
        // Passes with word of a scan since the pass before. Of Wi-Fi: a node's Report or Devices frame, or a
        // node on Wi-Fi saying it finished a sweep. Of Bluetooth: a node's frame, a node on Bluetooth saying
        // its scan finished a pass, a device of this board's own radio, or that radio listening.
        uint32_t wifiPasses=0,blePasses=0;
    };
    Feed(NetworkTracker& wifi,DeviceTracker& ble):wifi_(wifi),ble_(ble) {}
    // The lists of probing devices and of clients, either or neither. Without one, what nodes say of it is let go.
    void wifiDevices(ProbeTracker* probers,skateboard::core::ClientTracker* clients) {probers_=probers;clients_=clients;}
    // Each pass's networks, as the list is about to take them, to whatever else reads a pass whole.
    using BeforePass=void(*)(const NetworkTracker::Sighting* networks,std::size_t count,uint32_t nowMs);
    void beforePass(BeforePass call) {before_=call;}
    // And its Bluetooth devices, this board's own and the nodes' joined, the same way.
    using BeforeDevices=void(*)(const DeviceTracker::Sighting* devices,std::size_t count,uint32_t nowMs);
    void beforeDevices(BeforeDevices call) {beforeDevices_=call;}
    // Each Bluetooth Classic device a node hands over, as it comes: to whoever weighs it (air_alerts.h). They are in
    // no list and no pass.
    using EachClassic=void(*)(const skateboard::core::ClassicHeard& one);
    void eachClassic(EachClassic call) {classic_=call;}
    // What one frame came to, for whoever counts by node (manager_logs.h), as the handheld counts a node's:
    // `counted` for a Report or a Bluetooth frame that read; the networks or devices in it; of a Report's
    // networks the ones new to the pass, the ones under an address already waiting and the ones turned away;
    // and each network's channel.
    struct Taken {
        static constexpr std::size_t channelsMost=16;          // A frame holds fourteen networks at most.
        bool counted=false;uint8_t node[3]{};
        uint16_t rows=0,rowsNew=0,rowsRepeat=0,rowsNoRoom=0;
        uint8_t channels[channelsMost]{};uint8_t channelCount=0;
    };
    // One frame a node handed over. False if it was neither a Report nor a Bluetooth frame of this network.
    bool take(const uint8_t* frame,std::size_t length,uint8_t network,Taken* taken=nullptr) {
        namespace link=skateboard::core::nodelink;
        link::Header h;
        if(taken)*taken=Taken{};
        if(!link::read(frame,length,network,h))return false;
        if(taken)std::memcpy(taken->node,h.node,3);
        if(h.kind==link::Report) {
            link::ReportReader reader;
            if(!reader.begin(frame,length)){++counts_.bad;return true;}
            ++counts_.reports;
            if(taken)taken->counted=true;
            link::Network one;
            while(reader.next(one)) {
                if(taken){++taken->rows;if(taken->channelCount<Taken::channelsMost)taken->channels[taken->channelCount++]=one.channel;}
                std::size_t at=0;
                while(at<held_ && std::memcmp(networks_[at].bssid,one.bssid,6))++at;
                if(at==held_ && held_==networksMost){++counts_.networksNoRoom;if(taken)++taken->rowsNoRoom;continue;}
                if(at<held_){skateboard::core::mergePendingNodeEvidence(one,networks_[at]);++counts_.networksAgain;if(taken)++taken->rowsRepeat;}
                else {++held_;++counts_.networks;if(taken)++taken->rowsNew;}
                networks_[at]=one;
            }
            return true;
        }
        if(h.kind==link::Bluetooth) {
            link::BluetoothReader reader;
            if(!reader.begin(frame,length)){++counts_.bad;return true;}
            ++counts_.bluetooth;
            if(taken)taken->counted=true;
            skateboard::core::BleHeard one;
            while(reader.next(one)){merge(one);if(taken)++taken->rows;}
            return true;
        }
        if(h.kind==link::Classic) {
            link::ClassicReader reader;
            if(!reader.begin(frame,length)){++counts_.bad;return true;}
            ++counts_.classicFrames;
            if(taken)taken->counted=true;
            skateboard::core::ClassicHeard one;
            while(reader.next(one)) {
                ++counts_.classic;if(taken)++taken->rows;if(classic_)classic_(one);
                // Into the pass its low energy neighbours are in: one list, each row marked with what it was heard by.
                if(skateboard::core::mergeClassic(devices_,names_,fromData_,kept_,devicesMost,one)==skateboard::core::BleMerge::NoRoom)++counts_.classicNoRoom;
            }
            if(reader.bad())++counts_.bad;
            return true;
        }
        if(h.kind==link::Devices) {
            link::DevicesReader reader;
            if(!reader.begin(frame,length)){++counts_.bad;return true;}
            ++counts_.deviceFrames;
            skateboard::core::HeardDevice one;
            while(reader.next(one))device(one);
            if(reader.bad())++counts_.bad;
            return true;
        }
        return false;
    }
    // Before a pass that is due: how many sweeps the nodes on Wi-Fi have said they finished, and how many
    // passes of their scan the nodes on Bluetooth, since a start (manager_deal.h counts both from Hellos).
    void sweeps(uint32_t wifi,uint32_t bluetooth) {wifiSwept_=wifi;bleSwept_=bluetooth;}
    // Whether this board's own radio is listening for Bluetooth now.
    void listening(bool on) {listening_=on;}
    bool due(uint32_t nowMs) const {return !began_ || nowMs-lastMs_>=passMs;}
    // Whether this board holds a node now. Its Wi-Fi is the nodes' alone: with none held (NODES off, standing
    // off, its nodes dealt by another board) there is no Wi-Fi scan to have failed, and that is told as none.
    // A node newly held has the minute to say something only if none was held for longer than the minute: one
    // that comes and goes faster than that would otherwise never be told as failed.
    void holding(bool nodes,uint32_t nowMs) {
        if(nodes && !holding_ && (!everHeld_ || nowMs-noneMs_>startTimeoutMs))heldMs_=nowMs;
        if(!nodes && holding_)noneMs_=nowMs;
        if(nodes)everHeld_=true;
        holding_=nodes;
    }
    // What STATUS is told of the two scans (LookoutApp::Power's words of them). The handheld's rule for
    // a scan that never begins: one with no pass a minute after a start is told as failed, until a pass
    // comes. The minute is the handheld's figure, not measured here. Wi-Fi's minute is counted from when a
    // node was first held, or held again after more than a minute with none, not from the start; holding
    // none it is not failed, and wifiNone says so.
    static constexpr uint32_t startTimeoutMs=60000;
    struct Scans {uint32_t wifiPasses=0,blePasses=0;bool wifiFailed=false,bleFailed=false,wifiNone=false;};
    Scans scans(uint32_t nowMs) const {
        const bool late=began_ && nowMs-beganMs_>startTimeoutMs;
        return {counts_.wifiPasses,counts_.blePasses,holding_ && nowMs-heldMs_>startTimeoutMs && !counts_.wifiPasses,late && !counts_.blePasses,!holding_};
    }
    // One device this board's own radio heard, into the same pass: a device a node heard too is one row.
    void heard(const skateboard::core::BleHeard& one) {++counts_.own;merge(one);}
    // The clock. True when a pass was made: both lists have then been given what waited, and nothing waits.
    bool step(uint32_t nowMs) {
        if(began_ && nowMs-lastMs_<passMs)return false;
        if(!began_)beganMs_=nowMs;
        began_=true;lastMs_=nowMs;
        for(std::size_t i=0;i<held_;++i) {
            const auto& f=networks_[i];auto& s=sightings_[i];
            std::memcpy(s.bssid,f.bssid,6);s.name=f.name;s.channel=f.channel;s.widthMhz=f.widthMhz;s.security=f.security;s.signal=f.signal;
            s.flags=f.flags;s.cipher=f.cipher;s.modes=f.modes;s.country[0]=f.country[0];s.country[1]=f.country[1];
        }
        bands_=skateboard::core::networkBandCounts(sightings_,held_);
        if(before_)before_(sightings_,held_,nowMs);
        if(beforeDevices_)beforeDevices_(devices_,kept_,nowMs);
        const bool wifi=wifi_.pass(sightings_,held_,nowMs),ble=ble_.pass(devices_,kept_,nowMs);
        const bool probes=!probers_ || probers_->pass(probes_,probing_,nowMs),clients=!clients_ || clients_->pass(links_,linked_,nowMs);
        if(!wifi || !ble || !probes || !clients)++counts_.notPublished;
        held_=0;kept_=0;probing_=0;linked_=0;++counts_.passes;
        // Each of these only ever grows, so their sum has moved if any of them has.
        if(const uint32_t in=counts_.reports+counts_.deviceFrames+wifiSwept_;in!=wifiIn_){wifiIn_=in;++counts_.wifiPasses;}
        if(const uint32_t in=counts_.bluetooth+counts_.own+bleSwept_;in!=bleIn_ || listening_){bleIn_=in;++counts_.blePasses;}
        return true;
    }
    const Counts& counts() const {return counts_;}
    std::size_t waiting() const {return held_+kept_+probing_+linked_;}
    // The last pass's networks on 2.4 GHz and above it, as the handheld's coverage row has them.
    skateboard::core::NetworkBandCounts passBands() const {return bands_;}
private:
    void merge(const skateboard::core::BleHeard& one) {
        const auto how=skateboard::core::mergeBle(devices_,names_,fromData_,kept_,devicesMost,one);
        ++(how==skateboard::core::BleMerge::Added?counts_.devices:how==skateboard::core::BleMerge::Joined?counts_.devicesAgain:counts_.devicesNoRoom);
    }
    // A client or a probing device a node heard. One already waiting takes the later word for its network or
    // the name it asked for, and the later reading.
    void device(const skateboard::core::HeardDevice& d) {
        if(d.probe) {
            if(!probers_)return;
            std::size_t at=0;
            while(at<probing_ && std::memcmp(probes_[at].address,d.address,6))++at;
            if(at==probing_) {
                if(probing_>=probesMost){++counts_.probesNoRoom;return;}
                auto& one=probes_[at];one=DeviceKind::Sighting{};
                std::memcpy(one.address,d.address,6);asked_[at][0]=0;one.name=asked_[at];one.randomAddress=d.address[0]&0x02;
                one.company=skateboard::core::noCompany;one.makerData=0xFFFF;
                ++probing_;++counts_.probes;
            } else ++counts_.probesAgain;
            probes_[at].signal=d.signal;
            if(d.asked[0])std::memcpy(asked_[at],d.asked,sizeof d.asked);
        } else {
            if(!clients_)return;
            std::size_t at=0;
            while(at<linked_ && std::memcmp(links_[at].address,d.address,6))++at;
            if(at==linked_) {
                if(linked_>=clientsMost){++counts_.clientsNoRoom;return;}
                auto& one=links_[at];one=DeviceKind::Sighting{};
                std::memcpy(one.address,d.address,6);one.name=linkNames_[at];one.randomAddress=d.address[0]&0x02;
                one.company=skateboard::core::noCompany;one.makerData=0xFFFF;
                ++linked_;++counts_.clients;
            } else ++counts_.clientsAgain;
            links_[at].signal=d.signal;links_[at].service=d.channel;
            skateboard::core::clientNetworkName(linkNames_[at],d.network);
        }
    }
    NetworkTracker& wifi_;DeviceTracker& ble_;ProbeTracker* probers_=nullptr;skateboard::core::ClientTracker* clients_=nullptr;
    DeviceKind::Sighting probes_[probesMost];char asked_[probesMost][13];std::size_t probing_=0;
    DeviceKind::Sighting links_[clientsMost];char linkNames_[clientsMost][13];std::size_t linked_=0;
    skateboard::core::nodelink::Network networks_[networksMost];NetworkTracker::Sighting sightings_[networksMost];std::size_t held_=0;
    DeviceKind::Sighting devices_[devicesMost];char names_[devicesMost][skateboard::core::bleNameMost+1];bool fromData_[devicesMost];std::size_t kept_=0;
    Counts counts_;uint32_t lastMs_=0,beganMs_=0,heldMs_=0,noneMs_=0,wifiIn_=0,bleIn_=0,wifiSwept_=0,bleSwept_=0;bool began_=false,listening_=false,holding_=false,everHeld_=false;BeforePass before_=nullptr;BeforeDevices beforeDevices_=nullptr;EachClassic classic_=nullptr;
    skateboard::core::NetworkBandCounts bands_;
};
}
