// Which sound a board plays now (firmware/s31_43c_manager), decided as the handheld's firmware decides it: an
// alert's three notes before a warn's two, one note for any other notice and for a change of VOLUME, a click for
// a tap. SOUND off silences all but the note that answers VOLUME; VOLUME at nothing silences everything.
// A mapped camera just ahead has its own (Reader, City), as the handheld plays them: a plate reader's before a city camera's, both after an
// alert's and what is playing, and not at all once three seconds late, when it would be of one already passed.
// FIND's beep (src/find_beep.h, the handheld's own decision) comes on a turn with no other tone: at findHz(),
// closer together and higher as the level rises, silent with SOUND off, VOLUME at nothing, or FIND closed.
#pragma once
#include "find_beep.h"
#include <cstdint>
namespace lookout::manager {
class SoundPick {
public:
    enum class Tone : uint8_t {None,Alert,Warn,Notice,Click,Find,Reader,City};
    struct Now {
        uint32_t alerts=0,warns=0,notices=0;      // Told so far, as the pages count them.
        uint32_t readers=0,cities=0;              // Notes asked for so far by the bar of a mapped camera (src/mapped_bar.h).
        uint8_t volume=0;
        bool sound=false,keyClick=false,tapped=false,playing=false;
        int findLevel=-1;                         // FIND's level, 0 to 100; under 0 with FIND closed or its target lost.
        uint32_t nowMs=0;
    };
    Tone step(const Now& n) {
        if(!begun_){begun_=true;volume_=n.volume;}
        Tone out=Tone::None;
        if(n.alerts!=alerts_){if(n.sound)out=Tone::Alert;}                 // An alert wins over anything else this turn.
        else if(n.warns!=warns_){if(n.sound)out=Tone::Warn;}
        else if(n.volume!=volume_)out=Tone::Notice;                        // So a new volume is heard as it is set.
        else if(n.notices!=notices_){if(n.sound)out=Tone::Notice;}
        else if(n.tapped && n.keyClick && !n.playing)out=Tone::Click;
        if(n.readers!=readers_ || n.cities!=cities_) {
            owed_=!n.sound || !n.volume?Tone::None:n.readers!=readers_?Tone::Reader:Tone::City;
            readers_=n.readers;cities_=n.cities;owedAt_=n.nowMs;
        }
        if(n.nowMs-owedAt_>=3000)owed_=Tone::None;
        if(out==Tone::None && owed_!=Tone::None && n.alerts==alerts_ && n.warns==warns_ && !n.playing){out=owed_;owed_=Tone::None;}
        if(out==Tone::None) {                                              // Any other tone this turn is heard in the beep's place.
            FindBeep::Now f;
            f.level=n.findLevel;f.volume=n.volume;f.sound=n.sound;f.louder=n.alerts!=alerts_ || n.warns!=warns_;f.playing=n.playing;f.nowMs=n.nowMs;
            if(find_.due(f)){out=Tone::Find;findHz_=FindBeep::hz(n.findLevel);}
        }
        alerts_=n.alerts;warns_=n.warns;notices_=n.notices;volume_=n.volume;
        return n.volume?out:Tone::None;
    }
    uint16_t findHz() const {return findHz_;}                              // The pitch of the beep step() last asked for.
private:
    uint32_t alerts_=0,warns_=0,notices_=0,readers_=0,cities_=0,owedAt_=0;
    Tone owed_=Tone::None;
    uint8_t volume_=0;
    bool begun_=false;
    FindBeep find_;uint16_t findHz_=0;
};
} // namespace lookout::manager
