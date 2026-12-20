#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace lookout {
// How many radio nodes one handheld takes at a time. There are 37 channels to share out and a
// node needs at least one, so this is a table's size near that, not a number anyone is meant
// to reach.
constexpr std::size_t mostNodes=32;
// One radio node as the NODES page shows it: what the handheld asked of it against what the
// node says it is doing, how old its last word is, how full its queue is and what it has let
// go, and how its deliveries have gone. Everything here is what the node reported or what the
// handheld itself sent and timed; a node whose firmware does not report the details shows
// that it does not, never a guess. Plain numbers: no radio, no clock of its own.
struct NodeDiagnostics {
    uint8_t id[3]{};                        // The last three bytes of its address.
    uint32_t ageMs=0;                       // Since its last Hello reached this handheld.
    uint16_t build=0;
    uint32_t uptimeSeconds=0,sweeps=0;uint16_t restarts=0;int8_t signal=0;
    // The plan this handheld last sent it, and the plan it reports working to.
    uint8_t askedChannels=0;uint16_t askedDwellMs=0,askedSum=0;bool askedActive=false;
    uint8_t appliedChannels=0;uint16_t appliedDwellMs=0,appliedSum=0;bool appliedActive=false;
    // Asked to listen for Bluetooth and not Wi-Fi (node_roles.h), and saying that it does: such a
    // node reports no channels. Its queue is then Bluetooth devices waiting to be handed over.
    bool askedBluetooth=false,appliedBluetooth=false;
    bool detailed=false;                    // It sends details: all below and the applied dwell, mode and sum are real.
    uint16_t held=0,heldMost=0;             // Networks waiting in the node, and how many it can hold.
    uint32_t dropped=0;                     // Networks it let go because that queue was full.
    uint32_t delivered=0,retries=0;         // Frames this handheld acknowledged; sends asked again.
    uint32_t notDelivered=0;                // Frames given up on.

    enum class Plan : uint8_t {Unknown,Applied,Pending};
    enum class Level : uint8_t {Good,Watch,Bad,Unknown};
    // Whether it is doing what was asked. Without details only the channel count can be compared.
    Plan plan() const {
        if(askedBluetooth)return !appliedBluetooth?Plan::Pending:!detailed?Plan::Unknown:appliedActive==askedActive?Plan::Applied:Plan::Pending;
        if(!askedChannels)return Plan::Unknown;
        if(appliedBluetooth)return Plan::Pending;
        if(appliedChannels!=askedChannels)return Plan::Pending;
        if(!detailed)return Plan::Unknown;
        return appliedDwellMs==askedDwellMs && appliedActive==askedActive && appliedSum==askedSum?Plan::Applied:Plan::Pending;
    }
    // A node reports about every two and a half seconds and counts as gone after fifteen.
    static constexpr uint32_t freshMs=6000,goneMs=15000;
    Level freshness() const {return ageMs<freshMs?Level::Good:ageMs<goneMs?Level::Watch:Level::Bad;}
    Level queue() const {return !detailed?Level::Unknown:dropped?Level::Bad:held*4>=heldMost*3 && heldMost?Level::Watch:Level::Good;}
    Level delivery() const {return notDelivered?Level::Watch:Level::Good;}

    // The page's four lines for a node, each a label and a value of at most 23 characters.
    void nameLine(char* label,char* value,std::size_t room) const {
        std::snprintf(label,room,"NODE %02X:%02X:%02X",id[0],id[1],id[2]);
        if(ageMs<120000)std::snprintf(value,room,"%lu S AGO",static_cast<unsigned long>(ageMs/1000));
        else std::snprintf(value,room,"%lu MIN AGO",static_cast<unsigned long>(ageMs/60000));
    }
    // A value is at most nine characters, which is what the page draws at full size in portrait.
    void planLine(char* label,char* value,std::size_t room) const {
        if(appliedBluetooth)std::snprintf(label,room,"BLUETOOTH%s",detailed && !appliedActive?" QUIET":"");
        else if(detailed)std::snprintf(label,room,"%u CH %u MS%s",unsigned(appliedChannels),unsigned(appliedDwellMs),appliedActive?"":" QUIET");
        else std::snprintf(label,room,"%u CH",unsigned(appliedChannels));
        const Plan state=plan();
        if(state==Plan::Applied)std::snprintf(value,room,"AS ASKED");
        else if(state==Plan::Pending && askedBluetooth && !appliedBluetooth)std::snprintf(value,room,"ASKED BT");
        else if(state==Plan::Pending && appliedChannels!=askedChannels)std::snprintf(value,room,"ASKED %u",unsigned(askedChannels));
        else if(state==Plan::Pending)std::snprintf(value,room,"NOT YET");
        else if(detailed)std::snprintf(value,room,"NOT ASKED");
        else std::snprintf(value,room,"BUILD %u",unsigned(build>999?999:build));
    }
    void queueLine(char* label,char* value,std::size_t room) const {
        if(detailed) {
            std::snprintf(label,room,"QUEUE %u/%u",unsigned(held>999?999:held),unsigned(heldMost>999?999:heldMost));
            count(value,room,"DROP",dropped);
        } else {std::snprintf(label,room,"QUEUE");std::snprintf(value,room,"UNKNOWN");}
    }
    void deliveryLine(char* label,char* value,std::size_t room) const {
        count(label,room,"GAVE UP",notDelivered);
        if(detailed)count(value,room,"RETRY",retries);
        else std::snprintf(value,room,"UNKNOWN");
    }
    // A word and a count in few characters: whole up to 999, then thousands, then millions.
    static void count(char* out,std::size_t room,const char* word,uint32_t n) {
        if(n<1000)std::snprintf(out,room,"%s %lu",word,static_cast<unsigned long>(n));
        else if(n<1000000)std::snprintf(out,room,"%s %luK",word,static_cast<unsigned long>(n/1000));
        else std::snprintf(out,room,"%s %luM",word,static_cast<unsigned long>(n/1000000>99?99:n/1000000));   // 99M and over reads 99M.
    }
};
}
