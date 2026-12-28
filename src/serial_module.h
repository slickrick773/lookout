#pragma once
// Whether a Bluetooth Classic device wears the name a serial module leaves its factory with. Plain C++, so the desk
// can run it. A medium, by the owner's ruling (2026-12-28): such a module is a hobby part as often as anything else,
// and of the 64 card skimmers in the Bluetana study (USENIX Security 2019) 36 still had their module's own name.
//
// The names, each where it was read: HC-05 and HC-06 and RNBT- with four figures, that study; RN42- with four figures
// and the older FireFly- with four, Roving Networks' sheets (the end of the address); linvor, the older HC-06's, and
// JDY-31-SPP, the sheets and guides for those modules. Whole and to the letter: "FireFly" is a word, and a name
// somebody gave is not the factory's.
//
// Modules of Bluetooth 2.0, the HC-06 among them, answer an inquiry without a name: theirs is known because the node
// asks each device that did not say (classic_names.h). None has been heard by Lookout.
#include "skateboard/core/classic_heard.h"
#include <cstdint>
#include <cstring>
namespace lookout::serialmodule {
inline constexpr const char* word="BT SERIAL";
inline constexpr uint8_t level=1;
inline bool factoryName(const char* name) {
    for(const char* whole:{"HC-05","HC-06","linvor","JDY-31-SPP"})if(!std::strcmp(name,whole))return true;
    for(const char* begins:{"RNBT-","RN42-","FireFly-"}) {
        const std::size_t n=std::strlen(begins);
        if(std::strncmp(name,begins,n))continue;
        std::size_t figures=0;
        for(const char* c=name+n;*c;++c,++figures)if(!((*c>='0' && *c<='9') || (*c>='A' && *c<='F') || (*c>='a' && *c<='f')))return false;
        return figures==4;
    }
    return false;
}
inline bool named(const skateboard::core::ClassicHeard& d) {return !d.shortenedName && factoryName(d.name);}
}
