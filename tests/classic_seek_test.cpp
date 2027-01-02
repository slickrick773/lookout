#include <cassert>
#include <cstdio>
#include "../src/classic_seek.h"
using namespace lookout::classicseek;
int main() {
    const uint8_t node[3]={1,2,3},his[6]={2,0,0,0,0,9},other[6]={2,0,0,0,0,8},none[6]{};uint8_t frame[link::maxFrame];
    link::Plan plan;plan.bluetooth=plan.inquire=true;
    // Said only to a node that inquires, and only while something is being found.
    assert(!word(frame,sizeof frame,0,node,plan,false,his,false) && !word(frame,sizeof frame,0,node,plan,true,none,false));
    plan.inquire=false;assert(!word(frame,sizeof frame,0,node,plan,true,his,false));plan.inquire=true;
    const std::size_t n=word(frame,sizeof frame,0,node,plan,true,his,false);link::LendAsk a;assert(n && link::readLend(frame,n,a));
    assert(!word(frame,sizeof frame,0,node,plan,true,his,true));      // Never to a node that has not used the key.
    Seek s;uint32_t at=0xFFFFF000u;                       // Over the turn of the clock.
    assert(!s.on(at) && !s.enough(5199) && s.enough(5200));
    s.asked(a,at);assert(s.on(at+19999));s.begins();
    s.answered(other);assert(!s.enough(5199) && s.enough(5200));      // Another's answer ends nothing.
    s.answered(his);assert(!s.enough(1199) && s.enough(1200) && s.answers()==1);
    s.asked(a,at+15000);assert(s.enough(1200) && s.on(at+34999));     // Said again: longer, and what has answered has.
    s.begins();assert(!s.enough(1200));                               // The next inquiry waits for it anew.
    assert(!s.on(at+35000));s.answered(his);assert(!s.enough(1200) && s.answers()==1);
    s.asked(a,at);a.purpose=link::LendFind;a.channel=6;s.asked(a,at);assert(s.on(at));   // Another purpose is not this one's.
    a.purpose=link::LendStop;s.asked(a,at);assert(!s.on(at));
    std::puts("classic seek: each inquiry ends with the answer waited for, or at its whole length");
}
