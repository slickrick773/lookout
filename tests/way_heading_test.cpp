// What stands at the board's place on the map: going or standing, and which way (src/way_heading.h).
#include "arduino_names.h"
#include "way_heading.h"
#include <cassert>
#include <cstdio>
using lookout::WayHeading;
int main() {
    WayHeading h;h.step(50000);assert(h.way()==-1);             // Nothing said yet.
    h.said(1000,true,0.3,true,90);h.step(1000);assert(h.way()==-1);
    h.said(2000,true,1.1,true,90);assert(h.way()==-1);           // Not yet at a walk.
    h.said(3000,true,13,false,0);assert(h.way()==-1);            // Going, and no word of which way.
    h.said(4000,true,13,true,90);assert(h.way()==8);
    for(int w=0;w<32;++w){WayHeading one;one.said(1,true,9,true,w*11.25);assert(one.way()==w);}
    {WayHeading one;one.said(1,true,9,true,359.9);assert(one.way()==0);one.said(2,true,9,true,7);assert(one.way()==0);one.said(3,true,9,true,353);assert(one.way()==0);
     one.said(4,true,9,true,351);assert(one.way()==31);one.said(5,true,9,true,360);assert(one.way()==31);one.said(6,true,9,true,-1);assert(one.way()==31);}
    // On the line between two ways it does not flicker.
    int turns=0,was=h.way();for(int i=0;i<200;++i){h.said(5000+i,true,13,true,95.6+(i%2?1.5:-1.5));turns+=h.way()!=was;was=h.way();}
    assert(turns<=1);
    // Slowing down it keeps its way, whatever a receiver nearly standing says; three seconds still, and it stands.
    h.said(10000,true,13,true,90);const int way=h.way();
    h.said(11000,true,0.9,true,270);h.step(11000);assert(h.way()==way);
    h.said(12000,true,0.2,true,200);h.said(13000,true,0.1,false,0);h.step(14900);assert(h.way()==way);
    h.step(15000);assert(h.way()==-1);
    // A creep in between begins the three seconds again; pulling away, the arrow is back at once.
    h.said(20000,true,5,true,180);assert(h.way()==16);h.said(21000,true,0.2,true,180);h.said(23000,true,0.8,true,180);h.said(23500,true,0.2,true,180);
    h.step(26400);assert(h.way()==16);h.step(26500);assert(h.way()==-1);h.said(27000,true,2,true,0);assert(h.way()==0);
    // Ten seconds without a word: not known to be going. A place with no speed said is no word.
    for(uint32_t t=28000;t<37000;t+=1000){h.said(t,false,0,false,0);h.step(t);assert(h.way()==0);}
    h.step(37000);assert(h.way()==-1);
    {WayHeading one;one.said(0xFFFFFF00u,true,9,true,45);one.step(0x100);assert(one.way()==4);one.step(0x100+10000);assert(one.way()==-1);}   // The clock wraps.
    {WayHeading far(30000);far.said(1000,true,9,true,90);far.step(30999);assert(far.way()==8);far.step(31000);assert(far.way()==-1);}
    // Another board: nothing of the last one's way is left, and its own begins with its own word.
    {WayHeading one;one.said(1000,true,9,true,90);one.forget();assert(one.way()==-1);one.said(1100,true,0.9,true,90);one.step(1100);assert(one.way()==-1);one.said(1200,true,9,true,180);assert(one.way()==16);}
    std::printf("way heading: an arrow from a walk on, a dot once still for three seconds or silent for ten, and no flicker between\n");
}
