#pragma once
#include <cstddef>
#include <cstdint>

namespace lookout {
// A radio node's one status light, for a board that has a colour LED (the LilyGO T-Dongle C5
// has an APA102). Three states, each a steady dim colour, set once a visit:
//   blue   no handheld has answered yet, or the one it had is lost
//   green  the handheld answered the last visit
//   amber  it has a handheld, and the last visit went unanswered
// Dim, because a node rides in a car at night.
struct NodeLed {
    struct Colour {uint8_t red,green,blue;};
    static constexpr uint8_t brightness=2;                       // Of 31.
    static constexpr Colour colour(bool handheld,unsigned silentVisits) {
        return !handheld?Colour{0,0,255}:silentVisits?Colour{255,120,0}:Colour{0,255,0};
    }
    // The twelve bytes that set one APA102: a start frame of zeros, the LED's frame
    // (111 and five bits of brightness, then blue, green, red), an end frame of ones.
    static constexpr std::size_t frameBytes=12;
    static void frame(uint8_t out[frameBytes],Colour c,uint8_t level=brightness) {
        for(int i=0;i<4;++i)out[i]=0;
        out[4]=static_cast<uint8_t>(0xE0|(level>31?31:level));out[5]=c.blue;out[6]=c.green;out[7]=c.red;
        for(int i=8;i<12;++i)out[i]=0xFF;
    }
};
}
