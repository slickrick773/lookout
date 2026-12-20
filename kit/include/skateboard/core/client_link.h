#pragma once
#include "skateboard/core/device_kinds.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
// Which Wi-Fi device is on which network, read from the header of one data
// frame. A data frame going to an access point or coming from one names both
// ends: that is an exchange on the network, which a probe request is not.
// Only the first 16 bytes are read; nothing of what the frame carries is.
//
// Not a link: a frame between two access points (both direction bits), one
// with neither bit (no access point in it), one sent to a group address (it
// names no one device), and anything that is not a data frame.
namespace skateboard::core {
struct ClientLink {
    uint8_t station[6]{},network[6]{};
    bool fromStation=false;      // The device itself sent it: the frame's signal is the device's.
};
inline bool clientLink(const uint8_t* frame,std::size_t length,ClientLink& out) {
    if(!frame || length<16)return false;
    if((frame[0]&0x0C)!=0x08)return false;                       // Type 2: data.
    const bool toNetwork=frame[1]&0x01,fromNetwork=frame[1]&0x02;
    if(toNetwork==fromNetwork)return false;
    const uint8_t* station=toNetwork?frame+10:frame+4;           // Address 2 sent it; address 1 receives it.
    const uint8_t* network=toNetwork?frame+4:frame+10;
    if((station[0]&0x01) || (network[0]&0x01))return false;
    std::memcpy(out.station,station,6);std::memcpy(out.network,network,6);
    out.fromStation=toNetwork;
    return true;
}
// The network's address as a row's name: twelve capitals, which is what the name has room for.
inline void clientNetworkName(char out[13],const uint8_t network[6]) {
    static constexpr char digits[]="0123456789ABCDEF";
    for(int i=0;i<6;++i){out[2*i]=digits[network[i]>>4];out[2*i+1]=digits[network[i]&15];}
    out[12]=0;
}
inline bool clientNetworkOf(const char* name,uint8_t network[6]) {
    if(!name || std::strlen(name)!=12)return false;
    for(int i=0;i<12;++i) {
        const char c=name[i];const int v=c>='0' && c<='9'?c-'0':c>='A' && c<='F'?c-'A'+10:-1;
        if(v<0)return false;
        network[i/2]=static_cast<uint8_t>(i%2?network[i/2]|v:v<<4);
    }
    return true;
}
// Wi-Fi devices heard exchanging data with a network: the same row and table as a probing
// device. The row's name is the network's address (clientNetworkName), and follows the device
// when it moves to another network; `service` is the channel it was heard on. A device with
// a maker's address is tried against the watchlist's address entries; nothing else of it is.
struct ClientKind : DeviceKind {
    static uint16_t match(const Watchlist& list,const Row& r) {return r.random?0:list.match(r.address);}
    static void write(Row& r,const Sighting& h) {
        if(h.name && *h.name)std::snprintf(r.name,sizeof r.name,"%s",h.name);
        r.random=h.randomAddress;
        if(h.service)r.service=h.service;
    }
};
using ClientTracker=TableTracker<ClientKind>;
}
