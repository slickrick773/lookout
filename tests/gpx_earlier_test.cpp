// Which earlier tracks are looked at when a new recording starts (src/gpx_track.h, closeEarlier).
#include "gpx_track.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <vector>
int main() {
    using lookout::gpx::Cut;using lookout::gpx::closeEarlier;using lookout::gpx::EarlierWalk;
    const auto walk=[](std::initializer_list<Cut> files,unsigned before,unsigned most,unsigned& looked) {
        looked=0;EarlierWalk memory;memory.thorough=false;
        return closeEarlier(before,most,32,memory,[&](unsigned back){++looked;return back<=files.size()?*(files.begin()+back-1):Cut::Absent;});
    };
    unsigned looked;
    // The usual start: the one before is whole, and nothing more is read.
    assert(walk({Cut::Whole,Cut::Closed},5,12,looked)==0 && looked==1);
    // Two cut in a row, then a whole one: both are closed, and the walk stops there.
    assert(walk({Cut::Closed,Cut::Closed,Cut::Whole,Cut::Closed},9,12,looked)==2 && looked==3);
    // A close the card refused, a number with no file and a file that is no track do not end the walk.
    assert(walk({Cut::Failed,Cut::Absent,Cut::NotTrack,Cut::Closed,Cut::Whole},9,12,looked)==1 && looked==5);
    // Never past the first recording, and never more than the most asked for.
    assert(walk({Cut::Closed,Cut::Closed,Cut::Closed},2,12,looked)==2 && looked==2);
    assert(walk({Cut::Closed,Cut::Closed,Cut::Closed,Cut::Closed},9,3,looked)==3 && looked==3);
    assert(walk({},0,12,looked)==0 && looked==0);

    // A card over several recordings. `cut` holds, oldest first, whether each track still lacks its ending;
    // `refuses` is how many more times the card refuses to close one.
    struct Card {
        std::vector<bool> cut;int refuses=0;unsigned looked=0;EarlierWalk memory;
        unsigned start() {                          // A new recording: walk the earlier ones, then add this one, whole.
            looked=0;const unsigned before=static_cast<unsigned>(cut.size());
            const unsigned closed=closeEarlier(before,12,32,memory,[&](unsigned back) {
                ++looked;const size_t at=before-back;
                if(!cut[at])return Cut::Whole;
                if(refuses>0){--refuses;return Cut::Failed;}
                cut[at]=false;return Cut::Closed;
            });
            cut.push_back(false);return closed;
        }
        bool anyCut() const {for(bool c:cut)if(c)return true;return false;}
    };
    {   // The fault: a close the card refuses, then a whole track after it. The walk after that used to end at
        // the whole one and leave the refused one open for good.
        Card c;c.cut={false,false,true};c.refuses=1;c.memory.thorough=false;
        assert(c.start()==0 && c.anyCut() && c.memory.thorough);          // Refused: remembered.
        assert(c.start()==1 && !c.anyCut() && !c.memory.thorough);        // Past the whole one, back to it: closed.
        assert(c.start()==0 && c.looked==1);                              // And the usual short walk again.
    }
    {   // The same across a restart, which forgets what was refused: the first walk after a start looks at them all.
        Card c;c.cut={true,false,false,false,false};
        assert(c.memory.thorough && c.start()==1 && c.looked==5 && !c.anyCut() && !c.memory.thorough);
    }
    {   // A card that keeps refusing is asked again at every recording, and no more once it gives way.
        Card c;c.cut={true,false};c.refuses=3;
        for(int i=0;i<3;++i)assert(c.start()==0 && c.memory.thorough && c.anyCut());
        assert(c.start()==1 && !c.memory.thorough && !c.anyCut());
    }
    {   // No further back than the thorough limit: said, not hidden. A cut track 40 back stays cut.
        Card c;c.cut.assign(40,false);c.cut[0]=true;
        assert(c.start()==0 && c.looked==32 && c.anyCut());
    }
    std::puts("gpx: every track cut before a whole one is closed when a recording starts; a close the card refused is tried again, past whole ones and after a restart");
}
