// Which sound a board plays now (src/manager_sound.h).
#include "manager_sound.h"
#include <cassert>
#include <cstdio>
using lookout::manager::SoundPick;
using Tone=SoundPick::Tone;
int main() {
    SoundPick::Now n;n.volume=60;n.sound=true;n.keyClick=true;
    {   // Nothing told, nothing played; the volume at the start is not a change of volume.
        SoundPick p;assert(p.step(n)==Tone::None && p.step(n)==Tone::None);
    }
    {   // An alert before a warn before a notice, each once.
        SoundPick p;p.step(n);
        auto m=n;m.alerts=1;m.warns=1;m.notices=2;assert(p.step(m)==Tone::Alert && p.step(m)==Tone::None);
        m.warns=2;m.notices=3;assert(p.step(m)==Tone::Warn && p.step(m)==Tone::None);
        m.notices=4;assert(p.step(m)==Tone::Notice && p.step(m)==Tone::None);
    }
    {   // A tap clicks when KEY CLICK is on and nothing is playing.
        SoundPick p;p.step(n);
        auto m=n;m.tapped=true;assert(p.step(m)==Tone::Click);
        m.playing=true;assert(p.step(m)==Tone::None);
        m.playing=false;m.keyClick=false;assert(p.step(m)==Tone::None);
    }
    {   // SOUND off: alerts, warns and notices are quiet, and are not played late when it comes back on.
        SoundPick p;p.step(n);
        auto m=n;m.sound=false;m.alerts=1;assert(p.step(m)==Tone::None);
        m.warns=1;assert(p.step(m)==Tone::None);m.notices=1;assert(p.step(m)==Tone::None);
        m.sound=true;assert(p.step(m)==Tone::None);
        // A new volume is still answered with a note, so it is heard as it is set.
        m.sound=false;m.volume=80;assert(p.step(m)==Tone::Notice && p.step(m)==Tone::None);
    }
    {   // VOLUME at nothing: silence, whatever is told.
        SoundPick p;p.step(n);
        auto m=n;m.volume=0;assert(p.step(m)==Tone::None);
        m.alerts=1;assert(p.step(m)==Tone::None);m.tapped=true;assert(p.step(m)==Tone::None);
    }
    {   // FIND open on something heard: a beep at once, then one each time the level's gap has gone by, and no sooner.
        SoundPick p;p.step(n);
        auto m=n;m.findLevel=0;m.nowMs=5000;
        assert(p.step(m)==Tone::Find && p.findHz()==700);
        m.nowMs=5000+1199;assert(p.step(m)==Tone::None);
        m.nowMs=5000+1200;assert(p.step(m)==Tone::Find);
        // Nearer: closer together and higher, by Skateboard's own figures.
        m.findLevel=100;m.nowMs+=119;assert(p.step(m)==Tone::None);
        m.nowMs+=1;assert(p.step(m)==Tone::Find && p.findHz()==2700);
        m.findLevel=50;m.nowMs+=skateboard::core::huntGapMs(50)-1;assert(p.step(m)==Tone::None);
        m.nowMs+=1;assert(p.step(m)==Tone::Find && p.findHz()==skateboard::core::huntHz(50) && lookout::FindBeep::lengthMs==35);
        // Not over a tone still playing; it comes when that has ended.
        m.nowMs+=5000;m.playing=true;assert(p.step(m)==Tone::None);
        m.playing=false;assert(p.step(m)==Tone::Find);
    }
    {   // An alert, a warn, a notice and a click are heard in the beep's place on their turn.
        SoundPick p;p.step(n);
        auto m=n;m.findLevel=40;m.nowMs=9000;m.alerts=1;assert(p.step(m)==Tone::Alert);
        m.nowMs+=2000;m.warns=1;assert(p.step(m)==Tone::Warn);
        m.nowMs+=2000;m.notices=1;assert(p.step(m)==Tone::Notice);
        m.nowMs+=2000;m.tapped=true;assert(p.step(m)==Tone::Click);
        m.tapped=false;assert(p.step(m)==Tone::Find);
    }
    {   // A mapped camera just ahead: a plate reader's notes or a city camera's, once each, a reader's when both came at once.
        SoundPick p;p.step(n);
        auto m=n;m.nowMs=9000;m.readers=1;assert(p.step(m)==Tone::Reader && p.step(m)==Tone::None);
        m.cities=1;assert(p.step(m)==Tone::City && p.step(m)==Tone::None);
        m.readers=2;m.cities=2;assert(p.step(m)==Tone::Reader && p.step(m)==Tone::None);
        // An alert, a warn or a notice told in the same turn goes first; it follows when that has ended, and before FIND's beep.
        m.readers=3;m.alerts=1;m.findLevel=40;assert(p.step(m)==Tone::Alert);
        m.playing=true;m.nowMs+=500;assert(p.step(m)==Tone::None);
        m.playing=false;m.nowMs+=100;assert(p.step(m)==Tone::Reader && p.step(m)==Tone::Find);
        m.findLevel=-1;m.cities=3;m.notices=1;assert(p.step(m)==Tone::Notice && p.step(m)==Tone::City);
        // Three seconds late it is of one already passed.
        m.playing=true;m.readers=4;assert(p.step(m)==Tone::None);
        m.nowMs+=2999;assert(p.step(m)==Tone::None);auto q=p;m.playing=false;assert(q.step(m)==Tone::Reader);
        m.nowMs+=1;assert(p.step(m)==Tone::None);
        // SOUND off or VOLUME at nothing: none, and none later.
        m.sound=false;m.readers=5;assert(p.step(m)==Tone::None);m.sound=true;assert(p.step(m)==Tone::None);
        m.volume=0;m.cities=4;assert(p.step(m)==Tone::None);m.volume=60;assert(p.step(m)==Tone::Notice && p.step(m)==Tone::None);
    }
    {   // Silent with FIND closed or its target lost, with SOUND off, and with VOLUME at nothing.
        SoundPick p;p.step(n);
        auto m=n;m.nowMs=20000;m.findLevel=-1;
        for(int i=0;i<20;++i){m.nowMs+=1500;assert(p.step(m)==Tone::None);}
        m.findLevel=80;m.sound=false;
        for(int i=0;i<20;++i){m.nowMs+=1500;assert(p.step(m)==Tone::None);}
        m.sound=true;m.volume=0;
        for(int i=0;i<20;++i){m.nowMs+=1500;assert(p.step(m)==Tone::None);}
        m.volume=60;m.nowMs+=1500;assert(p.step(m)==Tone::Notice);          // The volume's own note first,
        m.nowMs+=1500;assert(p.step(m)==Tone::Find);                         // then the beep again.
        m.findLevel=-1;m.nowMs+=1500;assert(p.step(m)==Tone::None);          // FIND closed: quiet at once.
    }
    {   // The decision as the handheld's firmware asks it (src/find_beep.h): an alert or a warn told this turn holds the beep off.
        lookout::FindBeep f;lookout::FindBeep::Now w;w.level=10;w.volume=50;w.sound=true;w.nowMs=3000;
        w.louder=true;assert(!f.due(w));
        w.louder=false;assert(f.due(w) && !f.due(w));
        w.nowMs+=skateboard::core::huntGapMs(10);assert(f.due(w));
    }
    std::puts("manager sound: pass");
    return 0;
}
