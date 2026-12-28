#include "classic_waiting.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using Heard=skateboard::core::ClassicHeard;
static Heard one(unsigned char last,int signal,const char* name="",bool shortened=false) {
    Heard d;d.address[0]=2;d.address[5]=last;
    if(signal){d.signalKnown=true;d.signal=static_cast<signed char>(signal);}
    d.named(name,std::strlen(name),shortened);
    return d;
}
int main() {
    using Few=lookout::ClassicWaiting<3>;Few few;Heard out[3];
    assert(few.give(out,3)==0);
    // One place for one address: the stronger reading, the name and the class are kept from an earlier word.
    Heard first=one(1,-60,"MADE UP");first.classKnown=true;first.deviceClass=0x1F00;
    assert(few.take(first)==Few::Took::New && few.take(one(1,-80))==Few::Took::Repeat && few.size()==1);
    assert(few.give(out,3)==1 && out[0].signalKnown && out[0].signal==-60 && !std::strcmp(out[0].name,"MADE UP") && out[0].uncategorized());
    // Stronger later stands; a reading not known never replaces a known one; a whole name replaces a shortened one and is not lost to it.
    few.take(one(1,-80,"MADE",true));few.take(one(1,-50,"MADE UP"));few.take(one(1,0,"MADE",true));
    assert(few.give(out,3)==1 && out[0].signal==-50 && out[0].signalKnown && !std::strcmp(out[0].name,"MADE UP") && !out[0].shortenedName);
    // Full: a new address is refused, one that waits is still taken.
    for(unsigned char i=1;i<4;++i)assert(few.take(one(i,-70))==Few::Took::New);
    assert(few.take(one(9,-40))==Few::Took::NoRoom && few.take(one(2,-40))==Few::Took::Repeat);
    // What does not fit waits, in its order.
    assert(few.give(out,2)==2 && out[0].address[5]==1 && out[1].address[5]==2 && out[1].signal==-40 && few.size()==1);
    assert(few.give(out,3)==1 && out[0].address[5]==3);
    few.take(one(1,-70));few.clear();assert(few.size()==0 && few.give(out,3)==0);
    std::puts("classic waiting test passed");
}
