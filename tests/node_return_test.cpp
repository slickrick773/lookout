#include "../firmware/xiao_c5_node/src/bench_return.h"
#include <cassert>
using namespace benchreturn;
int main() {
    Capture live;
    assert(live.startLive(5,100) && live.record.state==Running);
    live.visit(6);
    assert(!live.startLive(6,200) && !live.freeze(6));
    assert(live.freeze(5) && live.record.visits[0]==1);
    Capture saved{live.record};
    assert(!saved.boot(0) && saved.record.state==Frozen);

    Capture c;assert(!c.boot(10) && !c.arm(0) && c.arm(9));
    uint8_t target[]={2,0,0,0x41,0,0};
    c.returned(6,target);assert(!c.record.masks[0]);
    Capture battery{c.record};const uint32_t start=UINT32_MAX-500;
    assert(battery.boot(start) && !battery.arm(10));
    battery.visit(6);battery.visit(9);battery.visit(1);
    for(unsigned i=0;i<20;++i) {
        target[5]=i;
        battery.returned(6,target);battery.returned(6,target);
        battery.returned(9,target);
    }
    assert(battery.record.masks[0]==0xfffff && !battery.record.masks[1]);
    target[3]=0x42;battery.returned(9,target);
    target[5]=20;battery.returned(9,target);
    target[5]=0;target[4]=1;battery.returned(9,target);
    assert(battery.record.masks[1]==(1u<<19));
    Capture interrupted{battery.record};assert(interrupted.boot(1) && interrupted.record.state==Interrupted);
    assert(!battery.finish(start+durationMs-1) && battery.finish(start+durationMs));
    target[4]=0;battery.returned(9,target);battery.visit(6);
    Capture usb{battery.record};assert(!usb.boot(1) && usb.record.state==Frozen);
    assert(usb.record.run==9 && usb.record.visits[0]==1 && usb.record.visits[1]==1);
    assert(usb.record.masks[1]==(1u<<19) && !usb.arm(9) && usb.arm(10));
    assert(!usb.record.masks[0] && !usb.record.visits[0]);
}
