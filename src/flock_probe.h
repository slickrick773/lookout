#pragma once
// A Flock camera's Wi-Fi, by how it asks for a network. Such a camera has been seen asking for any network,
// over and over, from an address in a block of the maker of its Wi-Fi module, with its request's fields in an
// order of their own. The blocks, the asking and the order are facts published by others: the list by
// OrdoOuroboros (nitekry), the order by DeFlockJoplin and nsm_barii, all in the notes of flock-you
// (colonelpanichacks, MIT). The code is ours. Their counts, stated and not published as data: 11 of 12 cameras by
// block and question with two false, none false with the order as well. Nobody has seen Lookout do it yet.
//
// None of the blocks is Flock's: Liteon's modules are in laptops too. So a block and a question only mark the
// row, and the order beside them is a medium alert.
//
// Left out of their list: Espressif (every ESP32, our own nodes too), Samsung, and Silicon Laboratories,
// whose chips are in the battery packs and speak Bluetooth.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
namespace lookout {
// What the kit keeps as the name asked for (core/heard_devices.h); src/name_watchlist.h has both. Neither
// begins with the word that a Flock network's name does.
inline constexpr char flockAsks[]="LIKE FLOCK",flockMaybe[]="MAYBE FLOCK";
// Liteon's, by the registry; in order.
inline constexpr uint32_t flockLiteon[]={0x00F48D,0x145AFC,0x14B5CD,0x24B2B9,0x3C9180,0x5800E3,0x5C93A2,0x646E69,0x700894,0x70C94E,0x744CA1,
                                         0x803049,0x940853,0x9C2F9D,0xB81EA4,0xC03532,0xD03957,0xD8F3BC,0xE00AF6,0xE4AAEA,0xE8D0FC,0xF46ADD};
// Seen on such cameras, but Universal Global Scientific's, nobody's, and a made-up one: with the order only.
inline constexpr uint32_t flockOther[]={0x083A88,0x826BF2,0xB83532,0xE04F43};
// The end of the request: the Wi-Fi Alliance's field of type 0x16, then 45, then 191, then Microsoft's of type
// 8, and nothing after it. What comes before is not compared: their own reading fills that in.
inline bool flockOrder(const uint8_t* frame,std::size_t length) {
    static constexpr uint8_t alliance[]={0x50,0x6F,0x9A,0x16,0x03,0x01,0x03},microsoft[]={0x00,0x50,0xF2,0x08,0,0,0};
    int step=0;
    for(std::size_t i=24;i<length;) {
        if(i+2>length)return false;
        const uint8_t tag=frame[i];const std::size_t size=frame[i+1];const uint8_t* field=frame+i+2;
        if(i+2+size>length)return false;
        if(tag==221 && size==sizeof alliance && !std::memcmp(field,alliance,size))step=1;
        else if(step) {
            if(step==1 && tag==45)step=2;
            else if(step==2 && tag==191)step=3;
            else if(step==3 && tag==221 && size==sizeof microsoft && !std::memcmp(field,microsoft,size))step=4;
            else return false;
        }
        i+=2+size;
    }
    return step==4;
}
// For the kit's probeKnown(): a probe request for any network, whole, without its check bytes. On the radio's task.
inline const char* flockProbe(const uint8_t* frame,std::size_t length) {
    if(length<28 || (frame[0]&0xFC)!=0x40)return nullptr;
    const uint32_t block=uint32_t(frame[10])<<16|uint32_t(frame[11])<<8|frame[12];
    const bool liteon=std::binary_search(std::begin(flockLiteon),std::end(flockLiteon),block);
    if(!liteon && !std::binary_search(std::begin(flockOther),std::end(flockOther),block))return nullptr;
    if(flockOrder(frame,length))return flockAsks;
    return liteon?flockMaybe:nullptr;
}
}
