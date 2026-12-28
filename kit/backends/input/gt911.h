#pragma once
#include "skateboard/core.h"
#include "input/contact_tracker.h"
#include <cstddef>
namespace skateboard::input {
// Goodix GT911 touch chip, read by polling over I2C. No chip headers here: the
// board supplies the bus, anything with
//     bool read(uint16_t reg, uint8_t* out, std::size_t length);
//     bool write(uint16_t reg, uint8_t value);
// Registers are sixteen bits, high byte first on the wire (the bus's business).
//
// One contact, as the kit's pointer has: the finger that began the gesture is
// followed by the chip's own track number. When it lifts while others are still
// down that is a release, and nothing more is a contact until every finger is
// up, so a resting second finger never becomes a tap somewhere else.
// Coordinates are the chip's own; the board maps and bounds them. Single caller.
class Gt911 {
public:
    static constexpr uint16_t idAt=0x8140,sizeAt=0x8048,statusAt=0x814E,pointsAt=0x814F;
    static constexpr uint8_t fresh=0x80,countMask=0x0F;
    static constexpr unsigned mostPoints=5,pointBytes=8;
    struct Identity { char id[4]; uint16_t width,height; };   // "911" and the size the chip is set for.
    struct Sample { ContactStatus status=ContactStatus::Unavailable; uint16_t x=0,y=0; uint8_t points=0; };

    template<class Bus> static bool identify(Bus& bus,Identity& out) {
        uint8_t id[4]{},size[4]{};
        if(!bus.read(idAt,id,4) || !bus.read(sizeAt,size,4))return false;
        for(unsigned i=0;i<3;++i)out.id[i]=(id[i]>='0'&&id[i]<='9')?static_cast<char>(id[i]):'?';
        out.id[3]=0;
        out.width=static_cast<uint16_t>(size[0]|size[1]<<8);out.height=static_cast<uint16_t>(size[2]|size[3]<<8);
        return true;
    }
    // One poll. Unavailable: the chip has nothing new. A fault anywhere is an
    // Error, which the tracker turns into a cancelled gesture.
    template<class Bus> Sample read(Bus& bus) {
        Sample sample;
        uint8_t status=0;
        if(!bus.read(statusAt,&status,1)){sample.status=ContactStatus::Error;return sample;}
        if(!(status&fresh))return sample;
        const unsigned points=status&countMask;
        uint8_t data[mostPoints*pointBytes]{};
        const bool whole=points<=mostPoints && (points==0 || bus.read(pointsAt,data,points*pointBytes));
        // The chip holds its report until told it was taken.
        if(!bus.write(statusAt,0) || !whole){sample.status=ContactStatus::Error;return sample;}
        sample.points=static_cast<uint8_t>(points);
        if(points==0){following_=waiting_=false;sample.status=ContactStatus::Released;return sample;}
        if(waiting_)return sample;
        const uint8_t* point=data;
        if(following_) {
            point=nullptr;
            for(unsigned i=0;i<points;++i)if(data[i*pointBytes]==track_)point=data+i*pointBytes;
            if(!point){following_=false;waiting_=true;sample.status=ContactStatus::Released;return sample;}
        } else {following_=true;track_=data[0];}
        sample.x=static_cast<uint16_t>(point[1]|point[2]<<8);sample.y=static_cast<uint16_t>(point[3]|point[4]<<8);
        sample.status=ContactStatus::Contact;
        return sample;
    }
private:
    bool following_=false,waiting_=false;
    uint8_t track_=0;
};
}
