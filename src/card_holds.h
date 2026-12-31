#pragma once
// What the card holds that no flasher wrote, and the live nodes' builds beside it.
//
// A handheld reads three kinds of file from its card's top folder: a signed image for each
// kind of radio node, with its description (node_update_plan.h, docs/NODE_UPDATES.md), and
// the makers' names (vendor_index.h, docs/VENDOR_NAMES.md). tools/card_pack.py puts them
// there. This says of each what the file says of itself, so that ABOUT can show what the card
// holds, and NODE UPDATE the nodes' builds beside the card's before START is tapped.
//
// It is what is read without reading a file through: a description's own words and whether
// its image is the size it names, and the names file's first eight bytes against its size.
// Whether an image is the one described, byte for byte, and whose signature it carries is
// found when an update is started, as before; nothing here says an image is good.
//
// No card and no radio in it: the product reads the files and hands over what it read.
#include "node_update_plan.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::cardholds {
constexpr std::size_t boards=nodeupdate::boardCount;
enum class File : uint8_t {
    Unknown,         // Not looked at yet.
    None,            // Not on the card.
    BadFile,         // There, and it does not read as what it should be.
    NotTheSame,      // A description whose image is not beside it, or is another size.
    There,
};
struct Names {
    File state=File::Unknown;uint32_t prefixes=0;
    bool operator==(const Names& o) const {return state==o.state && prefixes==o.prefixes;}
};
struct Image {
    File state=File::Unknown;uint16_t build=0;
    bool operator==(const Image& o) const {return state==o.state && build==o.build;}
};
struct Holds {
    bool looked=false;               // The product has looked: false and the pages are as they were without this.
    bool card=false;                 // A card is in and mounted.
    Names names;Image image[boards];
    // What a node's own build is set beside: the later of the two C5 boards' images there, and the ESP32-S31-Zero's
    // by itself, as its builds are numbered apart (nodeupdate::firstS31Build). 0 where there is none.
    uint16_t newest() const {
        uint16_t most=0;
        for(std::size_t b=0;b<boards;++b)if(b+1!=nodeupdate::boardS31 && image[b].state==File::There && image[b].build>most)most=image[b].build;
        return most;
    }
    uint16_t s31() const {const Image& i=image[nodeupdate::boardS31-1];return i.state==File::There?i.build:0;}
    bool operator==(const Holds& o) const {
        for(std::size_t b=0;b<boards;++b)if(!(image[b]==o.image[b]))return false;
        return looked==o.looked && card==o.card && names==o.names;
    }
};

// The names file by its first eight bytes and its size: the four letters, how many prefixes,
// and a file exactly as long as that many are (46 bytes each, as vendor::lookup has it).
inline Names readNames(const uint8_t* head,std::size_t got,uint64_t fileBytes) {
    Names n;n.state=File::BadFile;
    if(!head || got<8 || std::memcmp(head,"LOV1",4))return n;
    uint32_t count=0;
    for(unsigned i=0;i<4;++i)count|=static_cast<uint32_t>(head[4+i])<<(8*i);
    if(!count || fileBytes!=8+static_cast<uint64_t>(count)*46 || fileBytes>UINT32_MAX)return n;
    n.state=File::There;n.prefixes=count;
    return n;
}
// A node image by its description, as nodeupdate::parseDescription reads it, and by whether
// the image beside it is the size the description says.
inline Image readImage(uint8_t board,const char* text,std::size_t length,bool imageThere,uint64_t imageBytes) {
    Image i;i.state=File::BadFile;
    nodeupdate::Image described;
    if(!text || !nodeupdate::parseDescription(text,length,described) || described.board!=board)return i;
    i.build=described.build;
    i.state=imageThere && imageBytes==described.size?File::There:File::NotTheSame;
    return i;
}

// --- The pages' words. Each fits `room` or is cut to it; 20 is enough for all of them.
inline const char* word(File state) {
    switch(state) {
    case File::Unknown: return "CHECKING";
    case File::None: return "NONE";
    case File::BadFile: return "BAD FILE";
    case File::NotTheSame: return "NOT THE SAME";
    default: return "";
    }
}
inline void namesText(char* out,std::size_t room,const Holds& h) {
    if(!h.card)std::snprintf(out,room,"NO CARD");
    else if(h.names.state==File::There)std::snprintf(out,room,"%lu PREFIXES",static_cast<unsigned long>(h.names.prefixes));
    else std::snprintf(out,room,"%s",word(h.names.state));
}
inline void imageText(char* out,std::size_t room,const Holds& h,std::size_t board) {
    const Image& i=h.image[board<boards?board:0];
    if(!h.card)std::snprintf(out,room,"NO CARD");
    else if(i.state==File::There)std::snprintf(out,room,"BUILD %u",static_cast<unsigned>(i.build));
    else std::snprintf(out,room,"%s",word(i.state));
}
// The S31's row is shown only when the card holds something for it, as on the update's own page.
inline bool shown(const Holds& h,std::size_t board) {
    return board+1!=nodeupdate::boardS31 || (h.card && h.image[board].state!=File::Unknown && h.image[board].state!=File::None);
}

// --- The live nodes' builds, as the handheld last heard them.
struct Fleet {
    uint8_t nodes=0,kinds=0;         // How many nodes, and how many different builds among them.
    uint16_t oldest=0,latest=0;uint8_t onOldest=0,onLatest=0;
    uint8_t c5=0,s31=0;              // How many are C5 boards, and how many ESP32-S31-Zeros, by their builds' numbers.
    uint8_t older=0,olderS31=0;      // How many are on a build before the card's image for their kind, and how many of those are Zeros.
    uint8_t needUsb=0;               // How many are from before nodes took an image by radio.
};
inline Fleet fleet(const uint16_t* builds,std::size_t count,uint16_t cardC5,uint16_t cardS31) {
    Fleet f;
    for(std::size_t i=0;i<count && f.nodes<255;++i) {
        const uint16_t b=builds[i];
        if(!f.nodes || b<f.oldest)f.oldest=b;
        if(!f.nodes || b>f.latest)f.latest=b;
        ++f.nodes;
        const bool zero=b>=nodeupdate::firstS31Build;const uint16_t card=zero?cardS31:cardC5;
        ++(zero?f.s31:f.c5);
        if(card && b<card){++f.older;if(zero)++f.olderS31;}
        if(b<nodeupdate::firstBuild)++f.needUsb;
        bool before=false;
        for(std::size_t j=0;j<i;++j)if(builds[j]==b){before=true;break;}
        if(!before)++f.kinds;
    }
    for(std::size_t i=0;i<count && i<255;++i){if(builds[i]==f.oldest)++f.onOldest;if(builds[i]==f.latest)++f.onLatest;}
    return f;
}
// "12 ON 20", "10 ON 20, 2 ON 21", and with three builds or more "12 ON 12 TO 21". A row has room for
// seventeen characters beside its label on a handheld held upright, so what is longer is said shorter.
constexpr std::size_t fleetWidth=17;
inline void fleetText(char* out,std::size_t room,const Fleet& f) {
    const unsigned n=f.nodes,a=f.oldest,b=f.latest;
    if(!n){std::snprintf(out,room,"NONE HEARD");return;}
    if(f.kinds==1){std::snprintf(out,room,"%u ON %u",n,b);return;}
    if(f.kinds==2 && static_cast<std::size_t>(std::snprintf(out,room,"%u ON %u, %u ON %u",static_cast<unsigned>(f.onOldest),a,static_cast<unsigned>(f.onLatest),b))<=fleetWidth)return;
    if(static_cast<std::size_t>(std::snprintf(out,room,"%u ON %u TO %u",n,a,b))<=fleetWidth)return;
    std::snprintf(out,room,"%u ON %u-%u",n,a,b);
}
// The line under it: the nodes against the card's images, each kind against its own. Which of the
// two C5 boards a node is, is not known until an update has begun, so their number is the later of
// those two; a node whose board has no image there is found out at START. The number is the image's
// that was compared, and left out where that was both.
inline void olderText(char* out,std::size_t room,const Fleet& f,uint16_t cardC5,uint16_t cardS31) {
    const bool c5=f.c5 && cardC5,s31=f.s31 && cardS31;
    const unsigned older=f.older,usb=f.needUsb;
    if(!cardC5 && !cardS31){std::snprintf(out,room,"NO IMAGE ON THE CARD");return;}
    if(!c5 && !s31){std::snprintf(out,room,"NO IMAGE FOR THEM ON THE CARD");return;}
    // Both kinds are older, or neither is: no one number. Otherwise the older kind's.
    const bool both=older?f.olderS31 && f.olderS31<f.older:c5 && s31;
    const unsigned card=older?(f.olderS31?cardS31:cardC5):(c5?cardC5:cardS31);
    if(!older && both)std::snprintf(out,room,"NONE OLDER THAN THE CARD'S");
    else if(!older)std::snprintf(out,room,"NONE OLDER THAN THE CARD'S %u",card);
    else if(usb && both)std::snprintf(out,room,"%u OLDER, %u NEED USB",older,usb);
    else if(usb)std::snprintf(out,room,"%u OLDER THAN %u, %u NEED USB",older,card,usb);
    else if(both)std::snprintf(out,room,"%u OLDER THAN THE CARD'S",older);
    else std::snprintf(out,room,"%u OLDER THAN THE CARD'S %u",older,card);
}
}
