#include "../firmware/ws_c5_35/src/bench_delivery.h"
#include <cassert>
int main() {
    BenchDelivery d;
    uint8_t c[]={0xab,0xcd,0xef},other[]={0,0,1},id[]={2,0,0,0x41,0,0};
    assert(!d.command("R") && !d.command("S"));
    d.observe(c,6,id);assert(!d.masks[0]);
    assert(d.command("AaBcDeF"));
    d.observe(other,6,id);d.observe(c,9,id);assert(!d.masks[0] && !d.masks[1]);
    for(unsigned i=0;i<20;i++){id[5]=i;d.observe(c,6,id);d.observe(c,6,id);}
    id[3]=0x42;id[5]=19;d.observe(c,9,id);
    id[5]=20;d.observe(c,9,id);
    id[5]=2;id[4]=1;d.observe(c,9,id);id[4]=0;
    assert(!d.command("A00000z") && d.command("R"));
    assert(d.masks[0]==0xfffff && d.masks[1]==(1u<<19));
    assert(d.command("S"));d.observe(c,9,id);assert(d.masks[1]==(1u<<19));
    assert(d.command("A000001") && !d.masks[0] && !d.masks[1]);
    d.observe(c,9,id);assert(!d.masks[1]);d.observe(other,9,id);assert(d.masks[1]==4);
    BenchDelivery autoBind;
    assert(!autoBind.armSole(0,15000));
    autoBind.reported(0,c,0xfffffff0u);
    autoBind.reported(1,other,0xffffc000u);
    assert(autoBind.armSole(5,15000)); // wrap, with one stale reporter
    autoBind.observe(c,9,id);assert(autoBind.masks[1]==4);
    assert(!autoBind.armSole(6,15000));
    autoBind.reported(1,other,7);
    assert(!autoBind.armed && !autoBind.command("S") && !autoBind.command("R"));
    assert(!autoBind.armSole(8,15000)); // two fresh reporters
    assert(!autoBind.armSole(15007,15000)); // both stale
    autoBind.reported(0,other,16000);
    assert(autoBind.armSole(16001,15000) && autoBind.masks[1]==0);
    assert(autoBind.command("S") && autoBind.command("R"));
}
