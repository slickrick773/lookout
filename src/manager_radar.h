#pragma once
// RADAR on a board with many ears (src/radar.h, src/radar_screen.h). A handheld gives RADAR every reading of
// its one radio, and a mark lies nearer the middle the louder that radio hears it. A board that manages nodes
// has a radio in every node, each where it sits, and its own beside them: their readings of one thing differ
// by where each radio is, not by anything the thing did, and a mark given all of them would wander between
// them.
//
// So a mark lies by one radio at a time: the radio that hears the thing loudest. Every reading is told to
// RADAR, at that radio's last level. A reading of that radio's own moves the level, up or down. Another
// radio's takes the thing over when it is louder than that level, or when the radio that had it has not
// heard it for `holdMs`; a quieter radio's reading only says the thing is still there, and gives its name if
// it has one. How near the middle a mark is therefore says how near the thing is to the nearest radio that
// hears it, whichever that is: not how near it is to this board, and not where it is.
//
// Readings come three ways: a node's Report (networks) and Bluetooth frames, as the node link carries them;
// what the board's own Bluetooth scan reports; and a beacon or an answer to a probe the board's own Wi-Fi
// hears on the one channel it is on. Nothing here is kept between two openings of the page, nothing is
// written anywhere, and nothing is printed. Pure: no clock, no radio. One caller.
#include "radar_hop.h"
#include "skateboard/ble_identity.h"
#include "skateboard/core/ble_heard.h"
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace lookout::manager {
class RadarEars {
public:
    static constexpr std::size_t most=1024;                   // Things followed at once; one more is told as it comes.
    static constexpr uint32_t holdMs=30000;                   // The loudest radio silent this long: any radio takes the thing over.
    static constexpr uint32_t goneMs=120000;                  // Unheard by its radio this long: its place is free (RADAR lets go then too).
    struct Counts {
        uint32_t reports=0,bluetooth=0,bad=0;                 // Nodes' frames taken, and frames that did not read.
        uint32_t networks=0,devices=0;                        // Readings in them.
        uint32_t ownBluetooth=0,ownWifi=0;                    // Readings of this board's own radio.
        uint32_t told=0;                                      // Readings told to RADAR: every one that could be a reading.
        uint32_t quieter=0;                                   // Of those, told at a louder radio's level, not their own.
        uint32_t tookOver=0;                                  // Times a thing passed from one radio to another.
        uint32_t noRoom=0;                                    // Readings of a thing there was no place for, told as they came.
    };
    // Where the readings go: the page's radarHeard, with whatever the product hands on.
    using Tell=void(*)(void* context,const uint8_t address[6],bool ble,int8_t dbm,uint32_t ms,const char* name,uint8_t channel);
    void to(Tell tell,void* context=nullptr) {tell_=tell;context_=context;}
    // The page was opened or shut: nothing is remembered from before. The counts go on.
    void clear() {for(std::size_t i=0;i<high_;++i)things_[i]=Thing{};high_=0;}
    // One frame a node handed over. False if it is neither a Report nor a Bluetooth frame of this network.
    bool take(const uint8_t* frame,std::size_t length,uint8_t network,uint32_t ms) {
        namespace link=skateboard::core::nodelink;
        link::Header h;
        if(!link::read(frame,length,network,h))return false;
        const Radio by{{h.node[0],h.node[1],h.node[2]},false};
        if(h.kind==link::Report) {
            link::ReportReader reader;
            if(!reader.begin(frame,length)){++counts_.bad;return true;}
            ++counts_.reports;
            link::Network one;
            while(reader.next(one)){++counts_.networks;reading(by,one.bssid,false,one.signal,ms,one.name,one.channel);}
            if(reader.bad())++counts_.bad;
            return true;
        }
        if(h.kind==link::Bluetooth) {
            link::BluetoothReader reader;
            if(!reader.begin(frame,length)){++counts_.bad;return true;}
            ++counts_.bluetooth;
            skateboard::core::BleHeard one;
            while(reader.next(one)){++counts_.devices;reading(by,one.address,true,one.signal,ms,called(one),0);}
            if(reader.bad())++counts_.bad;
            return true;
        }
        return false;
    }
    // One device this board's own Bluetooth scan reported.
    void heard(const skateboard::core::BleHeard& one,uint32_t ms) {++counts_.ownBluetooth;reading(own(),one.address,true,one.signal,ms,called(one),0);}
    // One network this board's own Wi-Fi heard, as beacon() read it.
    struct Beacon {uint8_t address[6]{};int8_t dbm=0;uint8_t channel=0;char name[33]{};};
    void heard(const Beacon& one,uint32_t ms) {++counts_.ownWifi;reading(own(),one.address,false,one.dbm,ms,one.name,one.channel);}
    // A management frame the board's own radio heard on `radio`, without its four check bytes: read into `out`
    // if it is a beacon or an answer to a probe sent on that channel. One heard from the channel beside its own
    // reads weaker by the channel and not by the place (radar_hop.h), and is not a reading. Any task: it touches
    // nothing of this object.
    static bool beacon(const uint8_t* frame,std::size_t length,int8_t dbm,uint8_t radio,Beacon& out) {
        if(!frame || length<36 || (frame[0]!=0x80 && frame[0]!=0x50))return false;
        const uint8_t channel=radarhop::ownChannel(frame,length,radio);
        if(!channel)return false;
        out=Beacon{};std::memcpy(out.address,frame+10,6);out.dbm=dbm;out.channel=channel;
        // The network's name is the first thing after the fixed part, when it gives one.
        if(length>=38 && frame[36]==0 && frame[37]>0 && frame[37]<=32 && length>=38u+frame[37])std::memcpy(out.name,frame+38,frame[37]);
        return true;
    }
    const Counts& counts() const {return counts_;}
    // How many things are followed now, and how many of them lie by this board's own radio.
    std::size_t followed(uint32_t ms) const {std::size_t n=0;for(std::size_t i=0;i<high_;++i)n+=live(things_[i],ms);return n;}
    std::size_t byOwn(uint32_t ms) const {std::size_t n=0;for(std::size_t i=0;i<high_;++i)n+=live(things_[i],ms) && things_[i].by.own;return n;}
private:
    struct Radio {uint8_t node[3]{};bool own=false;};          // A node by the last three bytes of its address, or this board.
    struct Thing {uint8_t address[6]{};Radio by{};bool used=false;int8_t level=0;uint32_t at=0;};
    static Radio own() {Radio r;r.own=true;return r;}
    static bool same(const Radio& a,const Radio& b) {return a.own==b.own && (a.own || !std::memcmp(a.node,b.node,3));}
    static bool live(const Thing& t,uint32_t ms) {return t.used && ms-t.at<goneMs;}
    // What RADAR calls a Bluetooth device, as the handheld's does: its own name, else which of Apple's messages
    // it sends, else its maker where the kit knows it by name. Null: none of them.
    static const char* called(const skateboard::core::BleHeard& d) {
        if(d.name[0])return d.name;
        if(d.company==0x004C)if(const char* kind=skateboard::bleAppleMessage(d.makerData))return kind;
        return skateboard::bleManufacturerName(d.company);
    }
    void reading(const Radio& by,const uint8_t address[6],bool ble,int8_t dbm,uint32_t ms,const char* name,uint8_t channel) {
        if(dbm>=0 || dbm<-120)return;                          // Not a level: RADAR would not take it either.
        // A name is kept only if every byte of it can be printed, and cut to what RADAR keeps.
        char said[21]{};
        if(name) {
            std::size_t n=0;bool plain=true;
            for(;n<sizeof said-1 && name[n];++n)plain=plain && name[n]>=0x20 && name[n]<0x7F;
            if(plain)std::memcpy(said,name,n);
        }
        int8_t level=dbm;
        Thing* t=nullptr;Thing* room=nullptr;
        for(std::size_t i=0;i<high_ && !t;++i) {
            if(live(things_[i],ms)){if(!std::memcmp(things_[i].address,address,6))t=&things_[i];}
            else if(!room)room=&things_[i];
        }
        if(!t) {
            if(!room && high_<most)room=&things_[high_++];
            if(room){*room=Thing{};std::memcpy(room->address,address,6);room->by=by;room->used=true;room->level=dbm;room->at=ms;}
            else ++counts_.noRoom;
        } else if(same(t->by,by)){t->level=dbm;t->at=ms;}
        else if(dbm>t->level || ms-t->at>=holdMs){t->by=by;t->level=dbm;t->at=ms;++counts_.tookOver;}
        else {level=t->level;++counts_.quieter;}
        ++counts_.told;
        if(tell_)tell_(context_,address,ble,level,ms,said[0]?said:nullptr,channel);
    }
    Thing things_[most];std::size_t high_=0;                   // Places in use lie under high_.
    Counts counts_;Tell tell_=nullptr;void* context_=nullptr;
};
}
