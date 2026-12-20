// BLE scan task owns both the witness and its serial command parser.
#pragma once
#include "skateboard/core/device_kinds.h"
#include <cstdint>
#include <cstring>

namespace fixtureble {
using namespace skateboard::core;
inline constexpr unsigned ids[]={1,18,21,22,24,25,26,27};
inline int slot(const uint8_t* address,bool random) {
    if(!random || address[0]!=0xc2 || address[1] || address[2] || address[3] || address[4]!=0x20)return -1;
    for(unsigned i=0;i<sizeof(ids)/sizeof(ids[0]);++i)if(address[5]==ids[i]+1)return int(i);
    return -1;
}
inline unsigned sightings(const DeviceKind::Sighting* heard,size_t count) {
    unsigned mask=0;
    for(size_t i=0;i<count;++i) {
        const int index=slot(heard[i].address,heard[i].randomAddress);
        #ifndef LOOKOUT_TRACKER_RECEIPTS
        if(index>=4)continue;
#endif
        if(index>=0)mask|=1u<<index;
    }
    return mask;
}
struct Result {
    unsigned faults=0,heard=0;
    int rule[8]={-1,-1,-1,-1,-1,-1,-1,-1}, evidence[8]={-1,-1,-1,-1,-1,-1,-1,-1};
};
inline Result classify(unsigned heard,unsigned faults,const DeviceTable* table,const Watchlist& list) {
    Result result;
    result.faults=faults;
    result.heard=heard;
    unsigned resolved=0;
    if(table)for(size_t i=0;i<table->count;++i) {
        const auto& row=table->rows[i];
        const int index=slot(row.address,row.random);
        if(index<0 || !(heard&(1u<<index)) || row.check!=uint16_t(table->revision) || row.lastSeconds)continue;
        resolved|=1u<<index;
        result.rule[index]=row.watch;
        if(row.watch)result.evidence[index]=!row.hit?0:list.tier(row.watch)==watchWarn?1:2;
    }
    if(heard!=resolved)result.faults|=8;
    return result;
}

struct Run {
    uint32_t id=0,base=0,last=0;
    unsigned faults=0;
    bool active=false;
    template<class Print> void command(const char* line,uint32_t pass,Print print) {
        // A new exclusive USB reader can explicitly discard an orphaned capture.
        // Preserve the ID high-water mark so delayed END records stay harmless.
        if(std::strcmp(line,"SYNC")==0) {
            active=false;
            print("BF1,SYNC,%lu\n",(unsigned long)id);
            return;
        }
        const bool arm=std::strncmp(line,"ARM,",4)==0;
        if(!arm && std::strncmp(line,"END,",4)!=0)return;
        uint32_t request=0;
        for(const char* p=line+4;*p;++p) {
            if(*p<'0' || *p>'9')return;
            const unsigned digit=unsigned(*p-'0');
            if(request>(UINT32_MAX-digit)/10)return;
            request=request*10+digit;
        }
        if(!request)return;
        if(arm && !active && request>id) {
            id=request;base=last=pass;faults=0;active=true;
        }
        if(request!=id)return;
        if(arm && active)print("BF1,ARM,%lu,%lu\n",(unsigned long)id,(unsigned long)base);
        if(!arm) {
            active=false;
            print("BF1,END,%lu,%lu,%lu,%u\n",(unsigned long)id,(unsigned long)base,(unsigned long)last,faults);
        }
    }
    template<class Print> void pass(uint32_t number,const Result& r,Print print) {
        if(!active)return;
        const unsigned quality=r.faults|(number==last+1?0u:16u);
        last=number;faults|=quality;
#ifdef LOOKOUT_TRACKER_RECEIPTS
        print("BF1,P,%lu,%lu,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n",
              (unsigned long)id,(unsigned long)number,quality,r.heard,r.rule[0],r.evidence[0],r.rule[1],r.evidence[1],
              r.rule[2],r.evidence[2],r.rule[3],r.evidence[3],r.rule[4],r.evidence[4],r.rule[5],r.evidence[5],
              r.rule[6],r.evidence[6],r.rule[7],r.evidence[7]);
#else
        print("BF1,P,%lu,%lu,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d\n",(unsigned long)id,
              (unsigned long)number,quality,r.heard,r.rule[0],r.evidence[0],r.rule[1],r.evidence[1],
              r.rule[2],r.evidence[2],r.rule[3],r.evidence[3]);
#endif
    }
};
}
