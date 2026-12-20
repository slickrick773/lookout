// Channel activity: frames a second from counts and listening time, fading and going stale.
#include "channel_activity.h"
#include <cassert>
#include <cstdio>
int main() {
    using lookout::ChannelActivity;using skateboard::core::ChannelCount;
    static ChannelActivity a;
    assert(!a.at(6,0).known && !a.at(0,0).known && !a.at(200,0).known);
    a.add({6,22,-60,110},1000);                                  // 22 frames in 110 ms: 200 a second.
    auto b=a.at(6,1000);assert(b.known && b.framesPerSecond==200 && b.strongest==-60);
    a.add({6,0,-128,110},3000);                                  // A quiet visit: the rate halves, the strongest stays.
    b=a.at(6,3000);assert(b.framesPerSecond==100 && b.strongest==-60);
    a.add({6,5,-40,0},3000);                                     // No listening time: not a count.
    a.add({0,5,-40,100},3000);a.add({200,5,-40,100},3000);       // No such channels.
    assert(a.at(6,3000).framesPerSecond==100);
    // A second radio on the same channel adds its own count and its own time.
    a.add({6,44,-50,220},4000);b=a.at(6,4000);assert(b.framesPerSecond==150 && b.strongest==-50);
    // The window turns after ten seconds: old counts fade by half each turn, and the strongest
    // of the window before is still shown for one more.
    a.add({6,0,-128,110},11500);b=a.at(6,11500);
    assert(b.known && b.framesPerSecond==(33u*1000+165/2)/(220+110) && b.strongest==-50);   // (66/2 frames) over (440/2 + 110 ms).
    a.add({6,0,-128,110},22000);b=a.at(6,22000);assert(b.strongest==-128);                 // Two turns on: nobody strong lately.
    // Half a minute with no report: nothing is known, and the next report starts afresh.
    assert(a.at(6,22000+ChannelActivity::staleMs).known && !a.at(6,22001+ChannelActivity::staleMs).known);
    a.add({6,11,-70,110},60000);b=a.at(6,60000);assert(b.known && b.framesPerSecond==100 && b.strongest==-70);
    // Another channel is another count; a very busy one stops at the top.
    assert(!a.at(11,60000).known);
    a.add({149,65535,-30,1},60000);assert(a.at(149,60000).framesPerSecond==0xFFFF);
    a.counted();a.counted();assert(a.reports()==2);
    std::printf("channel activity: frames a second, fading by half, stale after half a minute\n");
}
