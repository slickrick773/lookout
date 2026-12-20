// Four writers asking every second share one mount attempt, spaced further apart after each failure.
#include "mount_backoff.h"
#include <cassert>
using lookout::MountBackoff;
int main(){
    MountBackoff gate;
    assert(gate.due(0) && gate.wait()==0);
    // A card that stays out for a minute: every writer asks each 250 ms, an attempt takes 300 ms.
    unsigned attempts=0;uint32_t last=0,widest=0;
    for(uint32_t now=0;now<60000;now+=250){
        if(!gate.due(now))continue;
        if(attempts)widest=now-last>widest?now-last:widest;
        ++attempts;last=now;
        now+=300;gate.failed(now);                 // The attempt blocks its task, then fails.
    }
    assert(attempts>=12 && attempts<=15);          // Against 60 at one a second.
    assert(gate.wait()==MountBackoff::ceiling && widest<=MountBackoff::ceiling+300+250);
    // The waits double from one second to the ceiling.
    MountBackoff steps;const uint32_t expected[]={1000,2000,4000,5000,5000};
    for(uint32_t wait:expected){steps.failed(0);assert(steps.wait()==wait && !steps.due(wait-1) && steps.due(wait));}
    // A mount clears it: the next loss starts again from one second.
    steps.mounted();assert(steps.due(1) && steps.wait()==0);
    steps.failed(10);assert(steps.wait()==MountBackoff::first);
    // The short question: not before the first try, then before five tries in six. A card out
    // for a minute costs three whole attempts where it cost thirteen.
    {
        MountBackoff out;unsigned whole=0,asked=0;
        assert(!out.askFirst());
        for(uint32_t now=0;now<60000;now+=250){
            if(!out.due(now))continue;
            if(out.askFirst()){++asked;now+=5;}else{++whole;now+=1000;}
            out.failed(now);
        }
        assert(whole==3 && asked>=10);
        out.mounted();assert(!out.askFirst());     // Mounted and lost again: the whole attempt first.
        const uint8_t empty[8]={0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff},low[8]={},card[8]={0xff,0x01,0xff,0xff,0xff,0xff,0xff,0xff};
        assert(!MountBackoff::answered(empty,8) && !MountBackoff::answered(low,8) && MountBackoff::answered(card,8));
        // The pattern question: a card echoes 0x1AA after its "idle"; an old card says illegal
        // command; a quiet line, a line held low, noise that only looks idle, and an echo of
        // the wrong pattern are all no card.
        const uint8_t echo[10]={0xff,0x01,0x00,0x00,0x01,0xAA,0xff,0xff,0xff,0xff},old[10]={0xff,0xff,0x05,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
        const uint8_t noise[10]={0xff,0x01,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff},wrong[10]={0x01,0x00,0x00,0x01,0x55,0xff,0xff,0xff,0xff,0xff};
        const uint8_t quiet[10]={0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff},held[10]={},late[10]={0xff,0xff,0xff,0xff,0xff,0xff,0xff,0x01,0x00,0x00};
        assert(MountBackoff::echoed(echo,10) && MountBackoff::echoed(old,10));
        assert(!MountBackoff::echoed(noise,10) && !MountBackoff::echoed(wrong,10) && !MountBackoff::echoed(quiet,10) && !MountBackoff::echoed(held,10) && !MountBackoff::echoed(late,10));
    }
    // The millisecond clock wrapping does not strand a retry.
    MountBackoff wrap;wrap.failed(0xfffffe00u);assert(!wrap.due(0xffffff00u) && wrap.due(0x00000200u));
}
