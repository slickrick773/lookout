#pragma once
// An ESP-NOW frame as it is on the air, for a radio that listens to everything on its channel. The link
// itself (node_radio.h) hands over only what was sent to everyone or to this board; a frame one board sent
// to another is heard all the same, as a management frame of the action kind, the vendor's own, Espressif's,
// of ESP-NOW's type. This finds the body in one, and who sent it to whom. Nothing here is the chip's own: it
// compiles on a desk, and the frame is the same from any chip that speaks the link.
#include <cstddef>
#include <cstdint>
namespace skateboard::platform::esp32s31 {
struct NowOverheard {
    const uint8_t* body=nullptr;size_t length=0;       // What the sender gave its radio: up to 250 bytes.
    const uint8_t* to=nullptr;const uint8_t* from=nullptr;   // Six bytes each, inside the frame.
    bool again=false;                                  // The sender's radio sending it again, unanswered the time before.
    uint16_t number=0;                                 // The radio's own number for the frame, 0 to 4095: the same when sent again.
    bool toEveryone() const {return to && (to[0]&1);}
};
// False unless `frame` is such a frame, whole. `length` is the frame's, from its first byte.
inline bool nowOverheard(const uint8_t* frame,size_t length,NowOverheard& out) {
    static constexpr size_t bodyAt=39;                 // 24 of header, the category, three of vendor, four at random, then the element's seven.
    const uint8_t* f=frame;
    if(!f || length<bodyAt+1 || f[0]!=0xD0 || f[24]!=0x7F || f[25]!=0x18 || f[26]!=0xFE || f[27]!=0x34)return false;
    if(f[32]!=0xDD || f[34]!=0x18 || f[35]!=0xFE || f[36]!=0x34 || f[37]!=0x04)return false;
    if(f[33]<=5)return false;
    const size_t body=static_cast<size_t>(f[33])-5;
    if(bodyAt+body>length)return false;
    out.body=f+bodyAt;out.length=body;out.to=f+4;out.from=f+10;
    out.again=(f[1]&0x08)!=0;out.number=static_cast<uint16_t>((f[22]|f[23]<<8)>>4);
    return true;
}
// A board's radio answering a frame sent to it alone: the acknowledgement, ten bytes and its check, which
// names only whom it is for. `to` is then those six bytes, inside the frame.
inline bool acknowledgement(const uint8_t* frame,size_t length,const uint8_t*& to) {
    if(!frame || length<10 || frame[0]!=0xD4)return false;
    to=frame+4;
    return true;
}
} // namespace skateboard::platform::esp32s31
