// SCAN PLAN on the move from a followed handheld's word (src/manager_pace.h), on the desk: a recorded drive at
// a car's speed is given BALANCE whatever is set and the setting again two minutes after the last fast
// stretch; a walk, a drive not recorded, BALANCE and CUSTOM are left alone; a word that is old, has no fix or
// was looked at before is no new place; a handheld heard late and unevenly is still timed rightly. A made-up
// handheld near 0,0; nothing heard, no board asked.
#include "manager_pace.h"
#include <cassert>
#include <cstdio>
namespace nodelink=skateboard::core::nodelink;
namespace dwell=lookout::wifidwell;
using lookout::manager::Pace;
namespace {
constexpr double metresADegree=111319.0;                    // Along the equator, near enough at half a degree north.
// A handheld going east at `mps`, and this board looking once a second at the last word it heard.
struct Ride {
    Pace pace;double east=0.5;uint32_t now=100000;uint8_t chosen=dwell::Linger;bool recording=true;
    // One second on. The word looked at was heard `sinceMs` ago and was `ageTenths` old when said: it says
    // where the handheld was that long before now.
    Pace::Now second(double mps,uint32_t sinceMs=200,uint8_t ageTenths=3,uint8_t marks=nodelink::HasFix) {
        now+=1000;east+=mps/metresADegree;
        nodelink::PositionNow said;said.marks=marks;
        const double behind=mps*(sinceMs+ageTenths*100u)/1000.0/metresADegree;
        said.latitudeE7=nodelink::degreesE7(0.5);said.longitudeE7=nodelink::degreesE7(east-behind);said.ageTenths=ageTenths;
        return pace.step(chosen,true,sinceMs,said,recording,now);
    }
    Pace::Now silent() {now+=1000;nodelink::PositionNow none;return pace.step(chosen,false,0,none,recording,now);}
};
}
int main() {
    {   // A car's speed on a recorded drive with LINGER set: BALANCE after two stretches of five seconds, said as the drive's doing.
        Ride r;Pace::Now got;
        for(int s=0;s<10;++s){got=r.second(15);assert(got.pace==dwell::Linger && !got.automatic);}
        got=r.second(15);
        assert(got.pace==dwell::Balance && got.automatic && r.pace.fast(r.now));
        // Stopped at a light: BALANCE is held. Two minutes after the last fast stretch the setting is back.
        for(int s=0;s<110;++s){got=r.second(0);assert(got.pace==dwell::Balance && got.automatic);}
        for(int s=0;s<20;++s)got=r.second(0);
        assert(got.pace==dwell::Linger && !got.automatic && !r.pace.fast(r.now));
        // Off again: BALANCE again.
        for(int s=0;s<12;++s)got=r.second(20);
        assert(got.pace==dwell::Balance && got.automatic);
        // The recording ends: the setting at once, whatever the speed.
        r.recording=false;got=r.second(20);
        assert(got.pace==dwell::Linger && !got.automatic);
    }
    {   // EVEN is given BALANCE the same way; BALANCE is that already and CUSTOM is left as chosen, neither said as the drive's doing.
        for(const uint8_t chosen:{dwell::Even,dwell::Balance,dwell::Custom}) {
            Ride r;r.chosen=chosen;Pace::Now got;
            for(int s=0;s<20;++s)got=r.second(25);
            assert(r.pace.fast(r.now));
            if(chosen==dwell::Even)assert(got.pace==dwell::Balance && got.automatic);
            else assert(got.pace==chosen && !got.automatic);
        }
    }
    {   // A walk and a run are not a drive; nor is one place a long way from the last.
        Ride r;Pace::Now got;
        for(int s=0;s<60;++s){got=r.second(1.5);assert(got.pace==dwell::Linger);}
        for(int s=0;s<60;++s){got=r.second(5.0);assert(got.pace==dwell::Linger);}
        r.east+=0.05;                                             // Five and a half kilometres in a second.
        for(int s=0;s<12;++s){got=r.second(0);assert(got.pace==dwell::Linger && !got.automatic);}
        assert(!r.pace.fast(r.now));
    }
    {   // What is no new place: a word with no fix, one three seconds old or more, however it came to be so,
        // and the same word looked at again.
        Ride r;
        for(int s=0;s<30;++s)r.second(20,200,3,0);
        assert(r.pace.places()==0 && !r.pace.fast(r.now));
        for(int s=0;s<30;++s)r.second(20,2800,2);
        for(int s=0;s<30;++s)r.second(20,200,28);
        for(int s=0;s<30;++s)r.second(20,200,255);
        assert(r.pace.places()==0 && !r.pace.fast(r.now));
        // The handheld spoke once and went quiet: its word grows older at each look and is one place.
        nodelink::PositionNow once;once.marks=nodelink::HasFix;once.latitudeE7=nodelink::degreesE7(0.5);once.longitudeE7=nodelink::degreesE7(0.5);once.ageTenths=2;
        for(uint32_t since=100;since<2800;since+=1000){r.now+=1000;r.pace.step(dwell::Linger,true,since,once,true,r.now);}
        assert(r.pace.places()==1);
        // A word heard since that says a place fixed before that one (a receiver that has given nothing new, its
        // place growing old): not taken, for a place is never timed backwards. One fixed since is.
        once.ageTenths=2;r.now+=1000;r.pace.step(dwell::Linger,true,100,once,true,r.now);
        assert(r.pace.places()==2);
        once.ageTenths=25;r.now+=1000;r.pace.step(dwell::Linger,true,200,once,true,r.now);
        assert(r.pace.places()==2);
        once.ageTenths=2;r.now+=1000;r.pace.step(dwell::Linger,true,200,once,true,r.now);
        assert(r.pace.places()==3);
    }
    {   // Heard late and unevenly: words up to a second old at the look, said of places up to a second and a
        // half old, at a speed a little over a run's and at one a little under. Timed by when each was fixed,
        // the first is a drive and the second never is.
        Ride fast,slow;Pace::Now a,b;
        for(int s=0;s<120;++s) {
            const uint32_t since=static_cast<uint32_t>((s*370)%1000);const uint8_t age=static_cast<uint8_t>((s*7)%15);
            a=fast.second(7.0,since,age);b=slow.second(5.5,since,age);
            assert(b.pace==dwell::Linger && !b.automatic);
        }
        assert(a.pace==dwell::Balance && a.automatic && !slow.pace.fast(slow.now));
    }
    {   // The handheld is lost for a minute on a drive and comes back a long way on: BALANCE is held meanwhile
        // (the drive goes on, and two minutes have not gone by), and the way between is not taken for a speed.
        Ride r;Pace::Now got;
        for(int s=0;s<15;++s)got=r.second(20);
        assert(got.pace==dwell::Balance);
        const uint32_t before=r.pace.places();
        for(int s=0;s<60;++s){got=r.silent();assert(got.pace==dwell::Balance && got.automatic);}
        assert(r.pace.places()==before);
        r.east+=60*20/metresADegree;
        got=r.second(0);got=r.second(0);
        assert(got.pace==dwell::Balance);                        // Still inside the two minutes.
        for(int s=0;s<125;++s)got=r.second(0);
        assert(got.pace==dwell::Linger && !got.automatic);       // And standing since: the setting.
    }
    {   // This board's clock near its start, and across its wrap: a place said older than the clock is long
        // is still timed, and the two minutes are still two minutes.
        for(const uint32_t from:{uint32_t(0),uint32_t(0xFFFFB000u)}) {
            Ride r;r.now=from;Pace::Now got;
            for(int s=0;s<12;++s)got=r.second(15,900,15);
            assert(got.pace==dwell::Balance && got.automatic);
            for(int s=0;s<130;++s)got=r.second(0);
            assert(got.pace==dwell::Linger);
        }
    }
    std::puts("manager pace: pass");
}
