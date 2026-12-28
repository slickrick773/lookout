// SPECTRUM's 5 GHz rows on the 4.3" board (src/manager_row_pace.h): made-up arrivals, a millisecond at a time.
#include "manager_row_pace.h"
#include <cassert>
#include <cstdio>
using lookout::manager::RowPace;
namespace {
struct Drawn {unsigned rows=0;uint32_t longest=0,shortest=0xFFFFFFFF;unsigned most=0;};
// `each` rows every `everyMs`, unevenly by up to `off` milliseconds, for a minute; what the page did after the first ten seconds.
Drawn run(unsigned each,uint32_t everyMs,uint32_t off,uint32_t from) {
    RowPace pace;Drawn d;uint32_t taken=0,drawnAt=from,next=from+everyMs;unsigned waiting=0,visit=0;
    for(uint32_t t=0;t<60000;++t) {
        const uint32_t now=from+t;
        if(static_cast<int32_t>(now-next)>=0){waiting+=each;taken+=each;++visit;next=from+(visit+1)*everyMs+(visit*37)%(off+1);}
        if(t%5)continue;                                      // The loop's turns.
        pace.came(taken,now);
        if(waiting && now-drawnAt>=pace.gap(waiting)) {
            if(t>10000){++d.rows;const uint32_t gap=now-drawnAt;if(gap>d.longest)d.longest=gap;if(gap<d.shortest)d.shortest=gap;}
            --waiting;drawnAt=now;
        }
        if(t>10000 && waiting>d.most)d.most=waiting;
    }
    return d;
}
}
int main() {
    // A node's two at a visit: spread out, none piling up past the room for three.
    const Drawn node=run(2,920,60,1000);
    assert(node.rows>=106 && node.longest<=720 && node.shortest>=200 && node.most<=2);
    // A handheld's one at a time, unevenly: all drawn, each about when it came, and across the clock's wrap.
    for(uint32_t from:{1000u,0xFFFFFFFFu-20000u}) {
        const Drawn hand=run(1,300,80,from);
        assert(hand.rows>=164 && hand.longest<=420 && hand.shortest>=150 && hand.most<=2);
    }
    // Silent for long, and going on: the silence is not taken for the pace.
    RowPace p;for(uint32_t i=1;i<40;++i)p.came(i,i*300);
    const uint32_t before=p.gap(1);assert(before>=270 && before<=290);
    p.came(40,60000);assert(p.gap(1)==before && p.gap(2)<before);
    std::printf("row pace: a node's rows %u to %u ms apart\n",unsigned(node.shortest),unsigned(node.longest));
}
