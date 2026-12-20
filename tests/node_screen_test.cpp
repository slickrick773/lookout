// A node's small screen: what the panel is told at start, and where the picture goes.
#include "node_screen.h"
#include <cassert>
#include <cstdio>
#include <cstring>
int main() {
    using lookout::NodeScreen;
    const auto& s=NodeScreen::start;
    const std::size_t steps=sizeof s/sizeof s[0];
    // Reset first, sleep out before anything is set, display on last; each with time to settle.
    assert(s[0].command==0x01 && s[0].waitMs>=120 && s[1].command==0x11 && s[1].waitMs>=120 && s[steps-1].command==0x29);
    bool pixels=false,turned=false,inverted=false;
    for(std::size_t i=0;i<steps;++i) {
        assert(s[i].count<=4);
        if(s[i].command==0x3A)pixels=s[i].count==1 && s[i].data[0]==0x05;
        if(s[i].command==0x36)turned=s[i].count==1 && (s[i].data[0]&0x20) && (s[i].data[0]&0x08);   // Sideways, and blue first.
        if(s[i].command==0x21)inverted=true;
    }
    assert(pixels && turned && inverted);
    uint8_t columns[4],rows[4];NodeScreen::window(columns,rows);
    const uint8_t wantColumns[4]={0,1,0,160},wantRows[4]={0,26,0,105};
    assert(!std::memcmp(columns,wantColumns,4) && !std::memcmp(rows,wantRows,4));
    assert(NodeScreen::pictureBytes==25600);
    std::printf("node screen: %u steps at start, the picture at 1,26\n",unsigned(steps));
}
