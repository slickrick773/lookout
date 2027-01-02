#pragma once
#include "skateboard/core/own_watch.h"
#include "skateboard/live_data.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
// Core: what a scanner's tables hold, and how a row is compared against a list.
// Rows for Wi-Fi networks and for devices (BLE, or Wi-Fi devices asking for
// networks), the tables and snapshot stores made of them, the rule for which
// row makes way when a table is full, and the watchlist types with their
// matching. Core knows how to compare a row against a list; the product
// supplies the list and decides what a match means. Nothing here knows a radio,
// a card, a screen or a clock.
namespace skateboard::core {
// --- The networks as a live table.
// What a scanner hands the pages: a bounded table of plain rows, published
// whole through a SnapshotStore. The scanner runs where it likes, in a task of
// its own on the board; the pages take a lease on the newest table and read
// it without locking. A product keeps this shape and fills it from its radio.
inline constexpr std::array<const char*,4> vendors{{"ALPHA","BRAVO","CORAL","DELTA"}};
inline constexpr std::array<const char*,5> securities{{"OPEN","WPA2","WPA3","WPA","WEP"}};
// A row whose maker is not known carries this in place of a vendors index.
inline constexpr uint8_t vendorUnknown=0xFF;
inline const char* vendorName(uint8_t vendor) {return vendor<vendors.size()?vendors[vendor]:"UNKNOWN";}
struct NetworkRow {
    uint32_t id;                 // The network's own, for as long as it is listed, and never given to another. Never zero.
    uint16_t check;              // The low bits of the table's revision when this row was written.
    char name[33];               // Empty: the network hides its name.
    uint8_t bssid[6];
    uint8_t vendor,security;     // Indexes into vendors and securities. Security 0 is open.
    uint8_t channel,widthMhz;
    int8_t signal,base;          // dBm now, and the level it wanders around.
    uint16_t watch;              // Zero, or which entry of the product's watchlist its address matched, counted from one.
    uint8_t flags;               // What else was heard from it: networkRemoteId.
    uint16_t firstMinutes,timesSeen,lastSeconds;
    uint16_t hit;                // Zero, or which alert this was since start, counted from one: a newer one has a higher number.
                                 // Not zero is what makes a row an alert; a corroborating match leaves it zero.    // What its beacon says about itself, where the scan reports it; zero and blank where it does not.
    uint8_t cipher=0;            // Indexes ciphers.
    uint8_t modes=0;             // The network* mode bits it offers: 11b, g, n, a, ac, ax.
    char country[2]={0,0};       // Two letters, or zeroes.
};
static_assert(sizeof(NetworkRow)==68,"network row includes the complete SSID");
// It broadcasts drone Remote ID, in its beacons or in frames of its own.
enum : uint8_t {networkRemoteId=1,networkWps=2,networkFtm=4};   // Bits of flags. networkWps: it offers push-button set-up.
                                                                  // networkFtm: it says it answers Wi-Fi ranging (FTM) requests.
enum : uint8_t {modeB=1,modeG=2,modeN=4,modeA=8,modeAc=16,modeAx=32};   // Bits of modes.
inline constexpr std::array<const char*,7> ciphers{{"-","NONE","WEP","TKIP","CCMP","TKIP+CCMP","GCMP"}};   // Zero: not reported.
// The modes as words, newest last: "N AC AX". Room for 16 characters.
inline void modesText(uint8_t modes,char* out,std::size_t room) {
    static constexpr const char* names[6]={"B","G","N","A","AC","AX"};
    std::size_t at=0;if(room)out[0]=0;
    for(int i=0;i<6;++i)if(modes&(1u<<i)) {
        for(const char* c=at?" ":"";*c && at+1<room;++c)out[at++]=*c;
        for(const char* c=names[i];*c && at+1<room;++c)out[at++]=*c;
        if(room)out[at]=0;
    }
    if(!at && room>1){out[0]='-';out[1]=0;}
}
// A product's list of makers to look out for, by the first three bytes of an address.
// A locally made-up address carries no maker, so this never matches one.
// `bits` is how much of `prefix` counts: 24 for a maker's whole block, more for a part of
// one. When two entries fit, the longer wins. An alert entry means something on its own
// and raises a notice; a corroborating one (a dual-use maker) only marks the row.
// Three degrees. An alert entry and a warn entry are both told at once and differ in how loudly
// a product tells them; a corroborating entry only marks the row.
enum : uint8_t {watchAlert=0,watchCorroborate=1,watchWarn=2};
struct WatchEntry {uint8_t prefix[5];char label[15];uint8_t bits=24,tier=watchAlert;};
// And for BLE, where most devices advertise under a random address: by the maker number in
// the advertisement, by how the advertised name begins, or both. `company` 0xFFFF: any maker.
// An empty `nameStarts`: any name. An entry with neither matches nothing.
// `service`, not zero: a 16-bit service the device advertises, or advertises data for.
// `makerData`, not 0xFFFF: the two bytes after the maker number in its advertisement, first
// byte high (for Apple, the message type and its length). Every condition given must hold.
// For a device that sends no maker number, the same two bytes say what the data it advertises
// for `service` begins with: `bleDataBegins(first byte)`. One service number can carry more
// than one kind of thing, told apart by that byte (0xFEAA: beacons, and trackers).
// `alertAfterMinutes`, not zero, is for things that matter only if they stay: the entry marks
// the row as a corroborating one does, and becomes an alert once the device has been listed
// that long and is still being heard.
constexpr uint16_t bleDataBegins(uint8_t first) {return static_cast<uint16_t>(first<<8|0xFF);}
// Apple's message of a thing away from its owner is 12 19 and then a status byte, whose bits 4 and 5
// say what kind of thing sends it. The length, 19, says nothing more once it has been checked, so the
// kind is kept in its place: 0x1280 to 0x1283. Nothing on the air or between boards is longer for it.
// A board from before this says 0x1219 for all four. The bits are as AirGuard reads them (seemoo-lab).
enum class FindMy : uint8_t {AppleDevice=0,AirTag=1,Accessory=2,AirPods=3};
constexpr uint16_t bleFindMy(FindMy kind) {return static_cast<uint16_t>(0x1280|static_cast<uint8_t>(kind));}
// The two bytes kept for a maker's data, from the data after the maker's number.
constexpr uint16_t bleMakerData(uint16_t company,const uint8_t* data,std::size_t size) {
    if(size<2)return 0xFFFF;
    if(company==0x004C && size>=3 && data[0]==0x12 && data[1]==0x19)return bleFindMy(static_cast<FindMy>(data[2]>>4&3));
    return static_cast<uint16_t>(data[0]<<8|data[1]);
}
// `nameShape`: a condition on the whole name, beside how it begins. DatedSerial is ten digits and
// nothing else, the first five a date: the last digit of the year (from 2022), the month, the day.
// EightMore is `nameStarts` and then eight letters or digits and nothing else: a short word and a serial number.
enum : uint8_t {nameAnyShape=0,nameDatedSerial=1,nameEightMore=2};
constexpr bool bleEightMore(const char* rest) {
    for(int i=0;i<8;++i)if(!((rest[i]>='0' && rest[i]<='9') || (rest[i]>='A' && rest[i]<='Z') || (rest[i]>='a' && rest[i]<='z')))return false;
    return !rest[8];
}
constexpr bool bleDatedSerial(const char* name) {
    for(int i=0;i<10;++i)if(name[i]<'0' || name[i]>'9')return false;
    const int month=(name[1]-'0')*10+name[2]-'0',day=(name[3]-'0')*10+name[4]-'0';
    return !name[10] && name[0]>='2' && month>=1 && month<=12 && day>=1 && day<=31;
}
struct BleWatchEntry {
    uint16_t company;char nameStarts[13];char label[15];uint8_t tier=watchAlert;
    uint16_t service=0,makerData=0xFFFF;uint8_t alertAfterMinutes=0,nameShape=nameAnyShape;
};
// And for a Wi-Fi network by how its name begins, capitals or not: what is left when the
// address is made up and names no maker.
// With `flag`, the entry is for a network carrying that flag (NetworkRow::flags), whatever its name.
// With `shape` nameFourDigits, the name is `nameStarts` and then four digits and nothing else.
enum : uint8_t {nameFourDigits=3};
constexpr bool nameFourMore(const char* rest) {
    for(int i=0;i<4;++i)if(rest[i]<'0' || rest[i]>'9')return false;
    return !rest[4];
}
struct NameWatchEntry {char nameStarts[13];char label[15];uint8_t tier=watchAlert;uint8_t flag=0;uint8_t shape=nameAnyShape;};
struct Watchlist {
    const WatchEntry* entries=nullptr;std::size_t count=0;
    const BleWatchEntry* ble=nullptr;std::size_t bleCount=0;
    const NameWatchEntry* names=nullptr;std::size_t nameCount=0;
    // The holder's own list (own_watch.h), or null. All of it has one number, the one after every entry above:
    // MY LIST, an alert at once. It goes before any other match, a HIGH too, since he asked for it by name.
    const OwnWatch* own=nullptr;
    uint16_t ownNumber() const {return own?static_cast<uint16_t>(count+bleCount+nameCount+1):0;}
    bool isOwn(uint16_t watch) const {return own && watch==ownNumber();}
    // What a row's `watch` holds: address entries are numbered from one, BLE entries after
    // them, network-name entries after those. Two bytes, so the three lists together may hold
    // `most` entries; an entry past that is never matched.
    static constexpr std::size_t most=65535;
    static bool begins(const uint8_t* address,const WatchEntry& e) {
        if(!e.bits || e.bits>40)return false;
        const std::size_t whole=e.bits/8,rest=e.bits%8;
        if(std::memcmp(address,e.prefix,whole))return false;
        return !rest || !((address[whole]^e.prefix[whole])&static_cast<uint8_t>(0xFF<<(8-rest)));
    }
    uint16_t match(const uint8_t* address) const {
        uint16_t best=0;
        for(std::size_t i=0;i<count && i<most;++i)
            if(begins(address,entries[i]) && (!best || entries[i].bits>entries[best-1].bits))best=static_cast<uint16_t>(i+1);
        return best;
    }
    uint8_t tier(uint16_t watch) const {
        const uint8_t none=watchCorroborate;
        if(isOwn(watch))return watchAlert;
        return !watch?none:watch<=count?entries[watch-1].tier:watch-count<=bleCount?ble[watch-count-1].tier:
               watch-count-bleCount<=nameCount?names[watch-count-bleCount-1].tier:none;
    }
    // Higher evidence may replace an earlier match; equal levels retain their
    // existing precedence (for example the most-specific address prefix).
    bool stronger(uint16_t candidate,uint16_t current) const {
        if(!candidate)return false;
        if(!current)return true;
        if(isOwn(candidate) || isOwn(current))return !isOwn(current);
        auto rank=[](uint8_t level){return level==watchAlert?3:level==watchWarn?2:1;};
        return rank(tier(candidate))>rank(tier(current));
    }
    uint16_t matchBle(uint16_t company,const char* name,uint16_t service=0,uint16_t makerData=0xFFFF) const {
        uint16_t best=0;
        for(std::size_t i=0;i<bleCount && count+i<most;++i) {
            const auto& e=ble[i];
            const bool byCompany=e.company!=0xFFFF,byName=e.nameStarts[0]!=0,byService=e.service!=0,byData=e.makerData!=0xFFFF,byShape=e.nameShape!=nameAnyShape;
            if(!byCompany && !byName && !byService && !byData && !byShape)continue;
            if(byCompany && e.company!=company)continue;
            if(byName && std::strncmp(name,e.nameStarts,std::strlen(e.nameStarts)))continue;
            if(byService && e.service!=service)continue;
            if(byData && e.makerData!=makerData)continue;
            if(byShape && !(e.nameShape==nameDatedSerial?bleDatedSerial(name):e.nameShape==nameEightMore && byName && bleEightMore(name+std::strlen(e.nameStarts))))continue;
            const uint16_t candidate=static_cast<uint16_t>(count+i+1);
            if(stronger(candidate,best))best=candidate;
        }
        return best;
    }
    // Zero, or how long a row matched by this entry must have been listed before it is an alert.
    uint8_t alertAfterMinutes(uint16_t watch) const {
        return watch>count && watch-count<=bleCount?ble[watch-count-1].alertAfterMinutes:0;
    }
    uint16_t matchName(const char* name,uint8_t flags=0) const {
        uint16_t best=0;
        for(std::size_t i=0;i<nameCount && count+bleCount+i<most;++i) {
            const char* want=names[i].nameStarts;const char* have=name;
            const uint16_t candidate=static_cast<uint16_t>(count+bleCount+i+1);
            if(names[i].flag) {
                if((flags&names[i].flag) && stronger(candidate,best))best=candidate;
                continue;
            }
            if(!*want)continue;
            auto lower=[](char c){return c>='A' && c<='Z'?static_cast<char>(c+32):c;};
            while(*want && lower(*want)==lower(*have)){++want;++have;}
            if(!*want && (names[i].shape!=nameFourDigits || nameFourMore(have)) && stronger(candidate,best))best=candidate;
        }
        return best;
    }
    const char* label(uint16_t watch) const {
        if(isOwn(watch))return OwnWatch::label;
        return !watch?"":watch<=count?entries[watch-1].label:watch-count<=bleCount?ble[watch-count-1].label:
               watch-count-bleCount<=nameCount?names[watch-count-bleCount-1].label:"";
    }
};
inline constexpr std::size_t networkCapacity=512;
using NetworkTable=skateboard::SnapshotTable<NetworkRow,networkCapacity>;
using NetworkStore=skateboard::SnapshotStore<NetworkTable>;
using NetworkPins=skateboard::PinSet<4>;
// Which row makes way when the table is full and another network turns up, or `count` for
// none. First whatever has gone unheard longest, if that is over a minute; otherwise the
// weakest, one that has raised a notice only when there is no other: raised and dropped in one
// busy pass, it was on no table the pages ever saw, and nobody was told. A pinned row is never chosen.
inline constexpr uint16_t staleSeconds=60;
template <typename Table> std::size_t rowToDrop(const Table& t,const NetworkPins& pins) {
    std::size_t stale=t.count,weak=t.count;
    for(std::size_t i=0;i<t.count;++i) {
        const auto& r=t.rows[i];
        if(pins.holds(r.id))continue;
        if(r.lastSeconds>staleSeconds && (stale==t.count || r.lastSeconds>t.rows[stale].lastSeconds))stale=i;
        if(weak==t.count || (!r.hit!=!t.rows[weak].hit?!r.hit:r.signal<t.rows[weak].signal))weak=i;
    }
    return stale!=t.count?stale:weak;
}

// --- The BLE devices as a live table, on the same plan as the networks.
inline constexpr uint16_t noCompany=0xFFFF;
struct DeviceRow {
    uint32_t id;                 // The device's own while it is listed, never given to another. Never zero.
    uint16_t check;              // The low bits of the table's revision when this row was written.
    char name[13];               // Empty: the device advertises no name.
    uint8_t address[6];
    uint8_t random:1,            // It advertises under a random address, which names no maker.
            classic:1,           // It answered a Bluetooth Classic inquiry, and
            lowEnergy:1;         // it was heard advertising on Bluetooth low energy. Both, if both.
    int8_t signal,base;          // dBm now and, from a real radio, the same again.
    uint16_t watch;              // As NetworkRow.
    uint16_t firstMinutes,timesSeen,lastSeconds;
    uint16_t hit;                // As NetworkRow.
    uint16_t company;            // The maker number in its advertisement, or noCompany.
    uint16_t service;            // A 16-bit service it advertises or advertises data for, or zero.
    uint16_t makerData;          // The two bytes after the maker number, first byte high, or 0xFFFF.
                                 // With no maker number: bleDataBegins(first byte of the data for `service`), or 0xFFFF.
};
static_assert(sizeof(DeviceRow)==44,"the row is 44 bytes");
inline constexpr std::size_t deviceCapacity=256;
using DeviceTable=skateboard::SnapshotTable<DeviceRow,deviceCapacity>;
using DeviceStore=skateboard::SnapshotStore<DeviceTable>;
using DevicePins=NetworkPins;

// Channel numbers the analyzer and the waterfall cover.
inline constexpr std::array<uint8_t,13> lowChannels{{1,2,3,4,5,6,7,8,9,10,11,12,13}};
inline constexpr std::array<uint8_t,8> highChannels{{36,40,44,48,149,153,157,161}};
}
