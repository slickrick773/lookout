#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace lookout {
// How many radio nodes one handheld takes at a time. There are 37 channels to share out and a
// node needs at least one, so this is a table's size near that, not a number anyone is meant
// to reach.
constexpr std::size_t mostNodes=32;
// How long since a node was heard. The radio's task writes `at` while a page's loop holds a clock it read a moment
// before: a word that came in between is none old, and not as old as the clock goes round.
constexpr uint32_t sinceHeard(uint32_t now,uint32_t at) {return at-now-1u<60000u?0u:now-at;}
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
    bool askedBluetooth=false,appliedBluetooth=false,askedClassic=false;   // askedClassic: and to inquire for Classic devices.
    bool detailed=false;                    // It sends details: all below and the applied dwell, mode and sum are real.
    uint16_t held=0,heldMost=0;             // Networks waiting in the node, and how many it can hold.
    uint32_t dropped=0;                     // Networks it let go because that queue was full.
    uint32_t delivered=0,retries=0;         // Frames this handheld acknowledged; sends asked again.
    uint32_t notDelivered=0;                // Frames given up on.
    // How warm its chip is, in whole degrees Celsius by the chip's own sensor, if its firmware says (the
    // link's Chip frame: node build 21 on). A node that has not said shows that it has not.
    bool chipSaid=false;int8_t chipCelsius=0;
    // A handheld heard saying where it is, on a board that manages (manager_page.h): it is on its own plan
    // and says none of the above, only this. The NODES page gives it a row of its own kind.
    bool handheld=false,handFix=false,handRecording=false;uint8_t handSatellites=0,handNodes=0;
    bool handSaid=false;uint8_t handVersion[3]{};                       // It has said how it is itself (the link's Handheld frame), and its firmware's number. Its sweeps, retries and time up are the fields a node's are in.
    uint32_t handNetworks=0,handBluetooth=0;uint16_t handAlerts=0;

    // Whether it speaks with this board's key (pairing.h). Unsaid on a board that has none.
    enum class Pair : uint8_t {Unsaid,Paired,Open};
    Pair pair=Pair::Unsaid;

    // Whether it has gone quiet, come back or come new, how often it has gone, and how long its last silence was
    // (node_comings.h). None of it on a board that does not follow that.
    enum class Coming : uint8_t {None,New,Back,Gone};
    Coming coming=Coming::None;uint16_t timesGone=0;uint32_t silentMs=0;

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
    // How warm the chip is. In the table the figure alone, under a heading that gives the unit, and a dash for
    // a node that has not said; on the node's own page with the unit, or UNKNOWN.
    // Shown in Fahrenheit, by the owner's word (2026-12-24). A node says whole degrees Celsius over the link,
    // which is not changed: the figure is turned here, to the nearest whole degree.
    static constexpr int fahrenheit(int celsius) {return (celsius*9+(celsius<0?-2:2))/5+32;}
    void chipCell(char* out,std::size_t room) const {if(chipSaid)std::snprintf(out,room,"%d",fahrenheit(chipCelsius));else std::snprintf(out,room,"-");}
    void chipFact(char* out,std::size_t room) const {if(chipSaid)std::snprintf(out,room,"%d F",fahrenheit(chipCelsius));else std::snprintf(out,room,"UNKNOWN");}
    // A word and a count in few characters: whole up to 999, then thousands, then millions.
    static void count(char* out,std::size_t room,const char* word,uint32_t n) {
        if(n<1000)std::snprintf(out,room,"%s %lu",word,static_cast<unsigned long>(n));
        else if(n<1000000)std::snprintf(out,room,"%s %luK",word,static_cast<unsigned long>(n/1000));
        else std::snprintf(out,room,"%s %luM",word,static_cast<unsigned long>(n/1000000>99?99:n/1000000));   // 99M and over reads 99M.
    }
};
}
