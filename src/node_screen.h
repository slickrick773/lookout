#pragma once
#include <cstddef>
#include <cstdint>

namespace lookout {
// The small screen on a node that has one (the LilyGO T-Dongle C5: an ST7735, 160 by 80 as it
// is held sideways). It shows the boot picture and nothing else. What the panel is told at
// start is here as a list, so a desk test can read it; the firmware only clocks it out.
//
// The panel's glass is 80 by 160 inside a controller that addresses 132 by 162, so the picture
// sits 1 in from one edge and 26 from the other; its colours are inverted and it takes blue
// first. Command numbers are the ST7735 data sheet's.
struct NodeScreen {
    static constexpr int width=160,height=80,offsetX=1,offsetY=26;
    struct Step {uint8_t command;uint8_t count;uint8_t data[4];uint16_t waitMs;};
    static constexpr Step start[]={
        {0x01,0,{},150},                 // Software reset.
        {0x11,0,{},120},                 // Out of sleep.
        {0x3A,1,{0x05},0},               // Sixteen bits a pixel.
        {0x36,1,{0x68},0},               // Sideways, columns from the far edge, blue first: upright as it is held.
        {0x21,0,{},0},                   // Inverted colours, as this glass needs.
        {0x13,0,{},10},                  // Normal display.
        {0x29,0,{},20},                  // Display on.
    };
    // The eight bytes that follow the column command (0x2A) and the row command (0x2B) to
    // address the whole picture: first and last, high byte first.
    static void window(uint8_t columns[4],uint8_t rows[4]) {
        const int x0=offsetX,x1=offsetX+width-1,y0=offsetY,y1=offsetY+height-1;
        columns[0]=static_cast<uint8_t>(x0>>8);columns[1]=static_cast<uint8_t>(x0);columns[2]=static_cast<uint8_t>(x1>>8);columns[3]=static_cast<uint8_t>(x1);
        rows[0]=static_cast<uint8_t>(y0>>8);rows[1]=static_cast<uint8_t>(y0);rows[2]=static_cast<uint8_t>(y1>>8);rows[3]=static_cast<uint8_t>(y1);
    }
    static constexpr std::size_t pictureBytes=std::size_t(width)*height*2;
};
}
