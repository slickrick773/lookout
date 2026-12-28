// A board asking a handheld to record or stop (src/manager_drive.h).
#include "manager_drive.h"
#include <cassert>
#include <cstdio>
using lookout::manager::DriveAsker;
using lookout::manager::DriveHeard;
namespace link=skateboard::core::nodelink;
int main() {
    {   // A tap: said at once, again every quarter second, until the handheld says it records.
        DriveAsker a(100);
        auto s=a.step(false,true,false,0);assert(!s.say && !s.follow);
        s=a.step(true,true,false,1000);assert(s.say && s.ask.want==link::DriveRecord && s.ask.asking==101 && a.pending() && a.pendingRecord());
        s=a.step(true,true,false,1100);assert(!s.say && !s.follow);
        s=a.step(true,true,false,1250);assert(s.say && s.ask.asking==101);
        s=a.step(true,true,true,1300);assert(!s.say && s.follow && s.recording && !a.pending());
        s=a.step(true,true,true,2000);assert(!s.say && !s.follow && a.said==2 && a.askings()==1);
        // STOP here: a new asking, done when the handheld's word is that it does not record.
        s=a.step(false,true,true,3000);assert(s.say && s.ask.want==link::DriveStop && s.ask.asking==102 && !a.pendingRecord());
        s=a.step(false,true,false,3100);assert(s.follow && !s.recording && !a.pending());
    }
    {   // No answer: given up, and the page put back to what the handheld is doing.
        DriveAsker a;
        auto s=a.step(true,true,false,0);assert(s.say);
        s=a.step(true,true,false,7999);assert(s.say && a.pending());
        s=a.step(true,true,false,8000);assert(!s.say && s.follow && !s.recording && !a.pending() && a.givenUp()==1);
        s=a.step(false,true,false,8100);assert(!s.say && !s.follow);
    }
    {   // The handheld's own button: followed, with nothing said.
        DriveAsker a;
        auto s=a.step(false,true,true,0);assert(!s.say && s.follow && s.recording);
        s=a.step(true,true,true,100);assert(!s.say && !s.follow && a.askings()==0);
        s=a.step(true,true,false,200);assert(!s.say && s.follow && !s.recording);
        // A handheld gone quiet is not one that records, and nothing is said to no one.
        s=a.step(false,true,true,300);assert(s.follow && s.recording);
        s=a.step(true,false,true,400);assert(s.follow && !s.recording);
        s=a.step(true,false,false,500);assert(!s.say);                       // The tap still makes an asking,
        s=a.step(true,true,false,900);assert(s.say);                         // said once someone is there to hear it.
    }
    {   // The handheld: one asking acted on once, and a want it does not know left alone.
        DriveHeard h;bool record=false;
        link::DriveAsk ask;ask.want=link::DriveRecord;ask.asking=7;
        assert(h.take(ask,record) && record && !h.take(ask,record));
        ask.want=link::DriveStop;assert(!h.take(ask,record));               // The same asking, whatever it says now.
        ask.asking=8;assert(h.take(ask,record) && !record);
        ask.want=9;ask.asking=9;assert(!h.take(ask,record));
        ask.want=link::DriveRecord;assert(h.take(ask,record) && record);
    }
    std::puts("manager drive: pass");
}
