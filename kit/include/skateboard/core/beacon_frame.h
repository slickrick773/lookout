#pragma once
#include "skateboard/core/network_evidence.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
// A network as its own beacon or probe response describes it, read from one management frame
// the listener heard: the same things a scan call reports of it, so a beacon heard between scan
// calls can stand in a pass's network list beside them. Plain C++ for the desk.
//
// Read: the network's address (the frame's third address), its name, its channel (the frame's
// own word where it gives one, else the channel it was heard on), its width, its security in
// the scan's words (OPEN, WPA2, WPA3, WPA, WEP), the pairwise cipher, push-button set-up, and
// the country. Nothing else of the frame is kept.
//
// Not a network: anything but a beacon or probe response, a frame too short for its fixed
// fields, an address sent to a group, or fields that run past the frame's end.
namespace skateboard::core {
struct BeaconNetwork {
    uint8_t bssid[6]{};
    char name[33]{};             // Empty: the network hides its name.
    uint8_t channel=0,widthMhz=20,security=0,cipher=0,flags=0;
    char country[2]{0,0};
    int8_t signal=-127;
};
inline bool isBeacon(const uint8_t* frame,std::size_t length) {
    if(!frame || length<2)return false;
    const uint8_t kind=frame[0]&0xFC;
    return kind==0x80 || kind==0x50;                             // Beacon; probe response.
}
namespace beacon {
inline uint8_t cipherOf(uint8_t suite) {                         // An RSN cipher suite's type, as core::ciphers.
    switch(suite) {
    case 1: case 5: return 2;                                    // WEP.
    case 2: return 3;                                            // TKIP.
    case 4: return 4;                                            // CCMP.
    case 8: case 9: return 6;                                    // GCMP.
    default: return 0;
    }
}
}
// `length` without the four-byte frame check. `heardOn` is the channel the radio was on.
inline bool beaconNetwork(const uint8_t* f,std::size_t length,uint8_t heardOn,int8_t signal,BeaconNetwork& out) {
    if(!isBeacon(f,length) || length<36)return false;
    const uint8_t* bssid=f+16;
    if(bssid[0]&0x01)return false;
    out=BeaconNetwork{};
    std::memcpy(out.bssid,bssid,6);
    out.signal=signal;out.channel=heardOn;
    const bool privacy=f[34]&0x10;                               // Capability: encrypted.
    bool rsn=false,wpa=false,wpa3=false;uint8_t ciphers=0;       // Bits: 1 TKIP, 2 CCMP, 4 GCMP, 8 WEP.
    uint8_t dsChannel=0,htChannel=0;
    for(std::size_t i=36;i+2<=length;) {
        const uint8_t tag=f[i],size=f[i+1];
        if(i+2+size>length)return false;
        const uint8_t* v=f+i+2;
        switch(tag) {
        case 0:                                                  // The name; all zeros, or none, hides it.
            if(size<=32) {
                std::size_t n=0;
                for(;n<size && v[n];++n)out.name[n]=static_cast<char>(v[n]);
                out.name[n]=0;
            }
            break;
        case 3: if(size>=1)dsChannel=v[0];break;                 // The channel, as the network says.
        case 7: if(size>=2 && v[0]>='A' && v[0]<='Z' && v[1]>='A' && v[1]<='Z'){out.country[0]=static_cast<char>(v[0]);out.country[1]=static_cast<char>(v[1]);} break;
        case 48: {                                               // RSN: WPA2 or WPA3.
            rsn=true;
            // version 2, group 4, pairwise count 2 + 4 each, key-management count 2 + 4 each.
            std::size_t at=2+4;
            if(at+2>size)break;
            const unsigned pairs=v[at]|(v[at+1]<<8);at+=2;
            for(unsigned p=0;p<pairs && at+4<=size;++p,at+=4) {
                const uint8_t c=beacon::cipherOf(v[at+3]);
                ciphers|=c==3?1:c==4?2:c==6?4:c==2?8:0;
            }
            if(at+2>size)break;
            const unsigned keys=v[at]|(v[at+1]<<8);at+=2;
            for(unsigned k=0;k<keys && at+4<=size;++k,at+=4) {
                const uint8_t akm=v[at+3];
                if(v[at]==0x00 && v[at+1]==0x0F && v[at+2]==0xAC && (akm==8 || akm==9 || akm==12 || akm==18 || akm==24 || akm==25))wpa3=true;
            }
            break;
        }
        case 61: if(size>=2) {                                   // HT operation: primary channel, and 40 MHz.
            htChannel=v[0];
            if((v[1]&0x03) && (v[1]&0x04) && out.widthMhz<40)out.widthMhz=40;
        } break;
        case 192: if(size>=1) {                                  // VHT operation: 80 or 160 MHz.
            if(v[0]==1 && out.widthMhz<80)out.widthMhz=80;
            else if(v[0]>=2)out.widthMhz=160;
        } break;
        case 221: if(size>=4 && v[0]==0x00 && v[1]==0x50 && v[2]==0xF2) {
            if(v[3]==1)wpa=true;                                 // The older WPA.
            else if(v[3]==4)out.flags|=networkWps;               // Push-button set-up.
        } break;
        default: break;
        }
        i+=2+size;
    }
    if(dsChannel)out.channel=dsChannel;
    else if(htChannel)out.channel=htChannel;
    // As the scan's words: WPA3 (also WPA2 and WPA3 together), WPA2, WPA, WEP, OPEN.
    out.security=rsn?(wpa3?2:1):wpa?3:privacy?4:0;
    out.cipher=!rsn && !wpa?(privacy?2:1):ciphers==(1|2)?5:(ciphers&4)?6:(ciphers&2)?4:(ciphers&1)?3:0;
    return true;
}
// The networks a listener has heard this pass, found by address in a few steps whatever their
// number: rows in the order heard, and an open-addressed index of `Slots` (a power of two, at
// least twice the rows) into them. For a callback that runs for every frame. Memory is the
// caller's (`rows` of `capacity`, `index` of `slots` uint16_t), so it can sit in external RAM.
class BeaconIndex {
public:
    static constexpr uint16_t empty=0xFFFF;
    void attach(BeaconNetwork* rows,size_t capacity,uint16_t* index,size_t slots) {
        rows_=rows;capacity_=capacity<empty?capacity:empty-1;index_=index;mask_=slots-1;
        clear();
    }
    bool ready() const {return rows_ && index_;}
    void clear() {count_=0;over_=0;probes_=0;if(index_)for(size_t i=0;i<=mask_;++i)index_[i]=empty;}
    // The row for `heard`'s address: an existing one (its signal raised to the stronger, its name
    // filled if it had none, and marked a drone if this one is) or a new one. Null when full; then counted over.
    BeaconNetwork* add(const BeaconNetwork& heard) {
        size_t at=hash(heard.bssid)&mask_;
        for(size_t step=0;step<=mask_;++step,at=(at+1)&mask_) {
            ++probes_;
            const uint16_t row=index_[at];
            if(row==empty) {
                if(count_>=capacity_){++over_;return nullptr;}
                rows_[count_]=heard;index_[at]=static_cast<uint16_t>(count_);
                return &rows_[count_++];
            }
            BeaconNetwork& r=rows_[row];
            if(!std::memcmp(r.bssid,heard.bssid,6)) {
                // A row that only marks a drone (heard without a network) says nothing of one: the network's own takes its place.
                if((r.flags&networkRemoteId) && !r.name[0] && !r.security && !r.cipher && (heard.name[0] || heard.security || heard.cipher)) {
                    const int8_t was=r.signal;r=heard;r.flags|=networkRemoteId;if(was>r.signal)r.signal=was;
                    return &r;
                }
                if(heard.signal>r.signal)r.signal=heard.signal;
                if(heard.name[0] && !r.name[0])std::memcpy(r.name,heard.name,sizeof r.name);
                r.flags|=heard.flags&networkRemoteId;
                return &r;
            }
        }
        ++over_;return nullptr;
    }
    size_t count() const {return count_;}
    uint32_t over() const {return over_;}
    uint32_t probes() const {return probes_;}   // Index slots looked at since cleared: the search's whole cost.
    const BeaconNetwork* rows() const {return rows_;}
private:
    // The address's last four bytes, where makers differ most, mixed.
    static uint32_t hash(const uint8_t* a) {
        uint32_t h=(uint32_t(a[2])<<24|uint32_t(a[3])<<16|uint32_t(a[4])<<8|a[5])^(uint32_t(a[0])<<8|a[1]);
        h^=h>>16;h*=0x7FEB352Du;h^=h>>15;
        return h;
    }
    BeaconNetwork* rows_=nullptr;uint16_t* index_=nullptr;
    size_t capacity_=0,mask_=0;
    volatile size_t count_=0;volatile uint32_t over_=0,probes_=0;
};

// The beacons heard in one pass, into the pass's network list beside the scan's own rows, as
// a node's networks go in (mergeReportedNetwork): one already listed keeps its row, the rest
// are added while there is room, and `source` counts them as the scan's own. `names` is the
// caller's room for each name, which must outlive the pass's hand-over to the tracker.
// Returns how many were added.
inline size_t mergeBeacons(NetworkTracker::Sighting* rows,size_t& count,size_t capacity,const BeaconNetwork* heard,size_t heardCount,
                           char (*names)[33],PassCounts& source) {
    size_t added=0;
    for(size_t b=0;b<heardCount;++b) {
        const BeaconNetwork& one=heard[b];
        std::memcpy(names[b],one.name,sizeof one.name);
        NetworkTracker::Sighting h{};
        std::memcpy(h.bssid,one.bssid,6);h.name=names[b];
        h.channel=one.channel;h.widthMhz=one.widthMhz;h.security=one.security;h.signal=one.signal;
        h.flags=one.flags;h.cipher=one.cipher;h.country[0]=one.country[0];h.country[1]=one.country[1];
        if(mergeReportedNetwork(rows,count,capacity,h,source))++added;
    }
    return added;
}
}
