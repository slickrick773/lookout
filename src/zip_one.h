#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// A zip archive holding one file, as the bytes that go before and after its packed contents. The
// packing itself (raw deflate) is done elsewhere: on the board by the compressor in the chip's ROM.
// Everything is known before the first byte goes out, so the lengths stand in the opening lines.
namespace lookout::zip {
inline constexpr std::size_t openBytes=30,listBytes=46,endBytes=22;

// The checksum a zip carries, over the contents as they were before packing. Start from 0.
inline uint32_t crc32(uint32_t crc,const uint8_t* data,std::size_t n) {
    static constexpr uint32_t half[16]={0x00000000,0x1DB71064,0x3B6E20C8,0x26D930AC,0x76DC4190,0x6B6B51F4,0x4DB26158,0x5005713C,
                                        0xEDB88320,0xF00F9344,0xD6D6A3E8,0xCB61B38C,0x9B64C2B0,0x86D3D2D4,0xA00AE278,0xBDBDF21C};
    crc=~crc;
    for(std::size_t i=0;i<n;++i){crc^=data[i];crc=crc>>4^half[crc&15];crc=crc>>4^half[crc&15];}
    return ~crc;
}
struct Contents {uint32_t crc=0,rawBytes=0,packedBytes=0;};

inline uint8_t* put(uint8_t* to,uint32_t value,int bytes) {for(int i=0;i<bytes;++i)*to++=static_cast<uint8_t>(value>>(8*i));return to;}
// What both records say of the file: version, flags, method (8, deflate), time and date (none: the first
// day a zip can name), checksum, sizes, the name's length.
inline uint8_t* facts(uint8_t* to,const Contents& c,std::size_t name) {
    to=put(to,20,2);to=put(to,0,2);to=put(to,8,2);to=put(to,0,2);to=put(to,0x21,2);
    to=put(to,c.crc,4);to=put(to,c.packedBytes,4);to=put(to,c.rawBytes,4);to=put(to,static_cast<uint32_t>(name),2);
    return put(to,0,2);                                     // No extra field.
}
// Before the packed contents. Returns the bytes written, 0 if they do not fit.
inline std::size_t open(char* out,std::size_t room,const char* name,const Contents& c) {
    const std::size_t n=std::strlen(name);if(openBytes+n>room)return 0;
    uint8_t* to=put(reinterpret_cast<uint8_t*>(out),0x04034B50,4);to=facts(to,c,n);
    std::memcpy(to,name,n);return openBytes+n;
}
// After them: the archive's list of one file, and its end.
inline std::size_t close(char* out,std::size_t room,const char* name,const Contents& c) {
    const std::size_t n=std::strlen(name);if(listBytes+n+endBytes>room)return 0;
    uint8_t* to=put(reinterpret_cast<uint8_t*>(out),0x02014B50,4);to=put(to,20,2);to=facts(to,c,n);
    to=put(to,0,2);to=put(to,0,2);to=put(to,0,2);to=put(to,0,4);to=put(to,0,4);      // No comment, disk 0, no attributes, at the start.
    std::memcpy(to,name,n);to+=n;
    to=put(to,0x06054B50,4);to=put(to,0,2);to=put(to,0,2);to=put(to,1,2);to=put(to,1,2);
    to=put(to,static_cast<uint32_t>(listBytes+n),4);to=put(to,static_cast<uint32_t>(openBytes+n+c.packedBytes),4);put(to,0,2);
    return listBytes+n+endBytes;
}
}
