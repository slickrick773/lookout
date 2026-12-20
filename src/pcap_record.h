#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace lookout::pcap {
// A capture file Wireshark opens as it stands: the classic pcap format, little-endian, each
// frame behind a short radiotap header that carries its channel and signal. The frame's own
// four check bytes are left off. A frame longer than `snap` is cut, and the record says how
// long it was. Pure: bytes in, bytes out.
constexpr uint32_t magic=0xA1B2C3D4u;
constexpr uint32_t linkRadiotap=127;
constexpr std::size_t fileHeaderBytes=24,recordHeaderBytes=16,radiotapBytes=16;
constexpr uint16_t snapDefault=256;
inline void put16(uint8_t* p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
inline void put32(uint8_t* p,uint32_t v){for(int i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));}
inline void fileHeader(uint8_t out[fileHeaderBytes],uint16_t snap=snapDefault) {
    put32(out,magic);put16(out+4,2);put16(out+6,4);put32(out+8,0);put32(out+12,0);
    put32(out+16,uint32_t(snap)+radiotapBytes);put32(out+20,linkRadiotap);
}
// The channel's centre frequency in MHz, or 0 for a number that is no Wi-Fi channel.
inline uint16_t frequency(uint8_t channel) {
    if(channel>=1 && channel<=13)return uint16_t(2407+5*channel);
    if(channel==14)return 2484;
    if(channel>=32 && channel<=177)return uint16_t(5000+5*channel);
    return 0;
}
// Bytes one record takes for a frame of `length` bytes (check bytes included), cut at `snap`.
inline std::size_t recordBytes(std::size_t length,uint16_t snap=snapDefault) {
    const std::size_t body=length>4?length-4:0;
    return recordHeaderBytes+radiotapBytes+(body<snap?body:snap);
}
// One frame as the radio handed it over: `length` includes its four check bytes. `micros` is
// the frame's time: since 1970 when the board's clock has been set from GPS, else since the
// capture began. Returns the bytes written, or 0 if `room` is too small.
// The 1970 time of a moment on the board's own timer: `wallUs` and `timerUs` read together
// once, and `beganUs` when the capture began. A clock never set (before 2023) leaves the
// timer's count from that start instead.
constexpr int64_t datedAfterUs=1672531200LL*1000000;              // 2023-01-01.
inline int64_t timeOffset(int64_t wallUs,int64_t timerUs,int64_t beganUs) {
    return wallUs>=datedAfterUs?wallUs-timerUs:-beganUs;
}
// Whether a running capture should read the board's clock again: while it has no real time
// yet, and whenever the clock has been set since it last read it (`setsNow` against
// `setsAtStamp`, the board's count of clock settings). A clock that came up wrong and was
// put right must not leave the rest of the capture wrong.
inline bool wantsStamp(bool dated,uint32_t setsNow,uint32_t setsAtStamp) {
    return !dated || setsNow!=setsAtStamp;
}
// The node link's own traffic: an ESP-NOW frame (a vendor action frame with Espressif's
// number) sent to `own`, the handheld. Other ESP-NOW frames, a stranger's, are kept.
inline bool ourLink(const uint8_t* frame,std::size_t length,const uint8_t own[6]) {
    if(!frame || !own || length<28)return false;
    if(frame[0]!=0xD0)return false;                              // Management, action.
    if(std::memcmp(frame+4,own,6))return false;                  // Receiver: this handheld.
    return frame[24]==127 && frame[25]==0x18 && frame[26]==0xFE && frame[27]==0x34;
}
inline std::size_t record(uint8_t* out,std::size_t room,uint64_t micros,const uint8_t* frame,std::size_t length,
                          uint8_t channel,int8_t signal,uint16_t snap=snapDefault) {
    const std::size_t body=length>4?length-4:0,kept=body<snap?body:snap,total=recordHeaderBytes+radiotapBytes+kept;
    if(!out || room<total || (kept && !frame))return 0;
    put32(out,uint32_t(micros/1000000));put32(out+4,uint32_t(micros%1000000));
    put32(out+8,uint32_t(radiotapBytes+kept));put32(out+12,uint32_t(radiotapBytes+body));
    uint8_t* r=out+recordHeaderBytes;
    // Radiotap: version, pad, length, then the fields named: flags (bit 1), channel (bit 3),
    // signal in dBm (bit 5), each where its alignment puts it.
    r[0]=0;r[1]=0;put16(r+2,uint16_t(radiotapBytes));put32(r+4,(1u<<1)|(1u<<3)|(1u<<5));
    r[8]=0;r[9]=0;                                               // Flags: none (no check bytes); one byte to align.
    const uint16_t mhz=frequency(channel);
    put16(r+10,mhz);put16(r+12,uint16_t(mhz>=5000?0x0100:0x0080)); // 5 GHz or 2.4 GHz.
    r[14]=uint8_t(signal);r[15]=0;
    if(kept)std::memcpy(r+radiotapBytes,frame,kept);
    return total;
}
}
