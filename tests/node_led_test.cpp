// A node's status light: which colour for which state, and the bytes that set an APA102.
#include "node_led.h"
#include <cassert>
#include <cstdio>
#include <cstring>
int main() {
    using lookout::NodeLed;
    auto is=[](NodeLed::Colour c,uint8_t r,uint8_t g,uint8_t b){return c.red==r && c.green==g && c.blue==b;};
    assert(is(NodeLed::colour(false,0),0,0,255) && is(NodeLed::colour(false,9),0,0,255));   // No handheld: blue, whatever else.
    assert(is(NodeLed::colour(true,0),0,255,0));                                             // Answered: green.
    assert(is(NodeLed::colour(true,1),255,120,0) && is(NodeLed::colour(true,14),255,120,0)); // Unanswered: amber.
    uint8_t f[NodeLed::frameBytes];
    NodeLed::frame(f,{1,2,3});
    const uint8_t want[12]={0,0,0,0,0xE2,3,2,1,0xFF,0xFF,0xFF,0xFF};                        // Blue, green, red after the brightness.
    assert(!std::memcmp(f,want,12));
    NodeLed::frame(f,{0,0,0},200);assert(f[4]==0xFF);                                        // Brightness has five bits.
    NodeLed::frame(f,{9,9,9},0);assert(f[4]==0xE0);                                          // Off.
    std::printf("node led: three states, twelve bytes\n");
}
