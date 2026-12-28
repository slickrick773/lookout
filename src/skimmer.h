#pragma once
// Whether a Bluetooth Classic device that answered an inquiry looks like the radio in a card skimmer. Plain C++,
// so the desk can run it.
//
// What is published (Bluetana, "Please Pay Inside", USENIX Security 2019; the study's counts, none of them
// Lookout's own): all 64 skimmers its inspectors found answered with the class "uncategorized", which is what a
// cheap serial module says when nobody has set it. Their addresses began 00:06:66 (Roving Networks, 45 of them),
// 98:D3:31 or 98:D3:35 (one each), or like a date, 20:YY:MM, which no registry gave out (the rest). About a third
// of them kept the module's own name, and as many had none.
//
// So: uncategorized, and one of those addresses. A name decides nothing. It is not proof. The same modules are in
// speed signs, weather sensors, scales and car code readers, and the study's own mark was wrong in one inspection
// in seventeen. One that does not answer inquiries is not heard at all. None has been seen by Lookout.
#include "skateboard/core/classic_heard.h"
#include <cstdint>
#include <cstring>
namespace lookout::skimmer {
inline constexpr const char* word="SKIMMER?";                  // Twelve letters are all a row has, and the mark is meant.
inline constexpr uint8_t level=2;                              // A high, by the owner's ruling (2026-12-28). The "?" stays: it may be one.
// 20:YY:MM, two decimal digits in each: from 2010 to 2029, and a month there is.
inline bool dated(const uint8_t a[6]) {
    const auto digits=[](uint8_t b){return (b>>4)<=9 && (b&15)<=9;};
    return a[0]==0x20 && a[1]>=0x10 && a[1]<=0x29 && digits(a[1]) && a[2]>=0x01 && a[2]<=0x12 && digits(a[2]);
}
inline bool moduleAddress(const uint8_t a[6]) {
    static constexpr uint8_t made[][3]={{0x00,0x06,0x66},{0x98,0xD3,0x31},{0x98,0xD3,0x35}};
    for(const auto& m:made)if(!std::memcmp(a,m,3))return true;
    return dated(a);
}
inline bool suspect(const skateboard::core::ClassicHeard& d) {return d.uncategorized() && moduleAddress(d.address);}
}
