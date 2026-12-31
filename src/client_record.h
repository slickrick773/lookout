#pragma once
#include "skateboard/core/client_link.h"
#include <array>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace lookout {
// The clients and probes file on the card (lookout_clients_NNN.csv): a line when a Wi-Fi
// device is first heard exchanging data with a network (kind `client`) or asking for one
// (kind `probe`), and another when the same device is next heard on a different network or
// asking for a different name. Raw addresses, by the owner's choice, as in the match log.
// A probe is not proof the device was ever on the network it asked for; a client line is an
// exchange of data frames heard on the air.
//
// `network` is the access point's address for a client and empty for a probe; `asked` is the
// name a probe asked for, in quotes, and empty for a client. `where` is "latitude,longitude"
// or "," without a fix.
struct ClientRecord {
    static constexpr char header[]="uptime_ms,kind,address,random,network,asked,signal_dbm,channel,times_seen,latitude,longitude\n";
    static std::size_t format(char* out,std::size_t room,uint32_t atMs,bool probe,const skateboard::core::DeviceRow& row,const char* where) {
        const uint8_t* a=row.address;
        char network[18]="",asked[2*sizeof row.name+3]="";
        if(probe) {                                              // Quoted; a quote in the name is doubled.
            std::size_t at=0;asked[at++]='"';
            for(const char* c=row.name;*c;++c){if(*c=='"')asked[at++]='"';asked[at++]=*c>=32 && *c<127?*c:'_';}
            asked[at++]='"';asked[at]=0;
        } else {
            uint8_t b[6];
            if(skateboard::core::clientNetworkOf(row.name,b))std::snprintf(network,sizeof network,"%02X:%02X:%02X:%02X:%02X:%02X",b[0],b[1],b[2],b[3],b[4],b[5]);
        }
        char channel[6]="";
        if(!probe && row.service)std::snprintf(channel,sizeof channel,"%u",unsigned(row.service));
        const int n=std::snprintf(out,room,"%" PRIu32 ",%s,%02X:%02X:%02X:%02X:%02X:%02X,%u,%s,%s,%d,%s,%u,%s\n",
            atMs,probe?"probe":"client",a[0],a[1],a[2],a[3],a[4],a[5],unsigned(row.random!=0),network,asked,int(row.signal),channel,unsigned(row.timesSeen),where?where:",");
        return n>0 && std::size_t(n)<room?std::size_t(n):0;
    }
};
// Which rows of one table have been written, slot for slot: a row is due when its slot holds
// a different device than last time, or the same device under a different name.
class ClientMarks {
public:
    bool due(std::size_t slot,const skateboard::core::DeviceRow& row) const {
        return slot<seen_.size() && (seen_[slot].id!=row.id || seen_[slot].name!=mark(row.name));
    }
    void wrote(std::size_t slot,const skateboard::core::DeviceRow& row) {if(slot<seen_.size())seen_[slot]={row.id,mark(row.name)};}
private:
    static uint32_t mark(const char* name) {uint32_t h=2166136261u;for(;*name;++name)h=(h^static_cast<uint8_t>(*name))*16777619u;return h;}
    struct Seen {uint32_t id=0,name=0;};
    std::array<Seen,skateboard::core::deviceCapacity> seen_{};
};
}
