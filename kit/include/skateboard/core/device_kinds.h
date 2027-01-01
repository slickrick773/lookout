#pragma once
#include "skateboard/core/table_tracker.h"
// The BLE devices table kept from what the radio heard: the same tracker as
// the networks', over device rows. A device that advertises under a random
// address carries no maker in it, so only the watchlist's BLE entries (maker
// number, name) are tried against it.
namespace skateboard::core {
// The longest name a Bluetooth advertisement of 31 bytes can carry. A pass and what is carried
// between boards keep a name whole; the table's row keeps the start of it.
inline constexpr std::size_t bleNameMost=29;
// No class of device was given: a class is twenty-four bits.
inline constexpr uint32_t noDeviceClass=0xFFFFFFFF;
struct DeviceKind {
    using Row=DeviceRow;
    static constexpr std::size_t capacity=deviceCapacity;
    struct Sighting {
        uint8_t address[6];
        const char* name;                        // Null or empty: the device advertises no name.
        bool randomAddress;
        uint16_t company;                        // The maker number in its advertisement, or noCompany.
        int8_t signal;                           // dBm.
        uint16_t service=0,makerData=0xFFFF;     // As DeviceRow; zero and 0xFFFF for none. With no maker number,
                                                 // what the data for `service` begins with (core/ble_heard.h).
        // Other 16-bit services it advertised, zero for none. The row has room for one service;
        // these are tried against the watchlist too, and the one that matches takes the row's place.
        static constexpr std::size_t moreServicesMost=7;
        uint16_t moreServices[moreServicesMost]={};
        bool shortenedName=false; // AD 0x08 must not replace an already known name.
        bool connectable=false;   // It advertised that it takes connections, in this pass, to a radio that says so.
        bool classic=false,lowEnergy=true;       // Which Bluetooth it was heard by, as DeviceRow (core/classic_heard.h).
        uint32_t deviceClass=noDeviceClass;      // What a Classic device says it is, or noDeviceClass. Not kept in the row.
        bool classicOnly() const {return classic && !lowEnergy;}
    };
    static bool classicOnly(const Row& r) {return r.classic && !r.lowEnergy;}
    static uint8_t* address(Row& r) {return r.address;}
    static const uint8_t* address(const Row& r) {return r.address;}
    static const uint8_t* address(const Sighting& s) {return s.address;}
    // A public address is tried by its maker first; then, public or random, the maker number
    // and name the device has advertised so far. A name that arrives later is tried then.
    // One heard by Bluetooth Classic is tried the same way: its address is always its own.
    // The holder's own list may name any address, a random one too: he read it somewhere.
    static uint16_t match(const Watchlist& list,const Row& r) {
        if(list.own && list.own->address(r.address))return list.ownNumber();
        const uint16_t address=r.random?0:list.match(r.address);
        const uint16_t advertised=list.matchBle(r.company,r.name,r.service,r.makerData);
        return list.stronger(advertised,address)?advertised:address;
    }
    // Other services can supply stronger evidence than the row's primary service. The
    // one that matches becomes the row's service, so the row shows why it is marked.
    static uint16_t match(const Watchlist& list,Row& r,const Sighting& h) {
        uint16_t best=match(list,static_cast<const Row&>(r));uint16_t selected=r.service;
        for(const uint16_t service:h.moreServices) {
            if(!service)continue;
            // With no maker number the row's two bytes belong to its own service's data, not to this one.
            const uint16_t candidate=list.matchBle(r.company,r.name,service,r.company!=noCompany?r.makerData:uint16_t(0xFFFF));
            if(list.stronger(candidate,best)){best=candidate;selected=service;}
        }
        r.service=selected;
        // The holder's own list goes by the name as it came, which the row holds the start of alone. A shortened one
        // answers to "begins with" and no more.
        if(list.own && list.own->name(OwnEntry::Ble,h.name,{bleNameMost,h.shortenedName}))return list.ownNumber();
        return best;
    }
    static void start(Row& r) {r.company=noCompany;r.makerData=0xFFFF;}
    static void write(Row& r,const Sighting& h) {
        if(h.name && *h.name && (!h.shortenedName || !r.name[0]))std::snprintf(r.name,sizeof r.name,"%s",h.name);
        r.random=h.randomAddress;
        if(h.classic)r.classic=1;
        if(h.lowEnergy)r.lowEnergy=1;
        if(h.company!=noCompany){r.company=h.company;r.makerData=h.makerData;}   // Not every advertisement carries it; keep the last seen.
        else if(r.company==noCompany && h.service)r.makerData=h.makerData;       // No maker ever: the bytes go with the service written below.
        if(h.service)r.service=h.service;
    }
};
using DeviceTracker=TableTracker<DeviceKind>;

// Wi-Fi devices heard asking for a network (probe requests): the same row and table as a BLE
// device, with the asked-for network as its name. One with a maker's address is tried
// against the address entries; any is tried against the network-name entries. This is how
// equipment that joins networks and never is one, a body camera say, gets heard.
struct ProbeKind : DeviceKind {
    // Of the name asked for no more than twelve bytes are known, underscores for those that cannot be printed
    // (heard_devices.h): one that long is on the holder's own list if an entry begins with it.
    static uint16_t match(const Watchlist& list,const Row& r) {
        if(list.own && (list.own->address(r.address) || list.own->name(OwnEntry::Wifi,r.name,{sizeof r.name-1,false,true})))return list.ownNumber();
        if(!r.random)if(const uint16_t which=list.match(r.address))return which;
        return list.matchName(r.name);
    }
};
using ProbeTracker=TableTracker<ProbeKind>;
}
