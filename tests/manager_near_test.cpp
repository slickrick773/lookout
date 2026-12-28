// Whether another board is managing the nodes near this one (src/manager_near.h).
#include "manager_near.h"
#include <cassert>
#include <cstdio>
using lookout::managernear::Heard;
int main() {
    {   // Nothing heard: nobody near, however long.
        Heard h;
        assert(!h.near() && !h.step(0,0) && !h.step(0,60000) && !h.step(0,0xFFFFFFFFu) && h.times()==0);
    }
    {   // A frame: near at once, and for thirty seconds after the last one.
        Heard h;
        assert(h.step(1,1000) && h.near());
        assert(h.step(1,30999));
        assert(!h.step(1,31000) && !h.near());
        assert(!h.step(1,90000));
        assert(h.step(2,90001) && h.times()==2);          // Heard again: near again.
    }
    {   // Each new frame starts the thirty seconds again; several in one turn are one hearing.
        Heard h;
        assert(h.step(3,0) && h.step(7,20000) && h.step(7,49999) && !h.step(7,50000) && h.times()==2);
    }
    {   // The clock wraps between a frame and the next turn: an age, not a time, so nothing is cut short or held.
        Heard h;
        assert(h.step(1,0xFFFFFFFFu-9999u));
        assert(h.step(1,5000));                           // 15 s on, past the wrap.
        assert(h.step(1,19999));                          // 29.999 s.
        assert(!h.step(1,20000));                         // 30 s.
    }
    {   // Long gone, and the clock comes round to the same number 49.7 days on: still gone.
        Heard h;
        assert(h.step(1,1000) && !h.step(1,31000));
        assert(!h.step(1,1000) && !h.step(1,1001) && !h.step(1,20000));
    }
    {   // The count of frames wraps too: any change is a hearing.
        Heard h;
        assert(h.step(0xFFFFFFFFu,0) && !h.step(0xFFFFFFFFu,30000) && h.step(0,30001));
    }
    std::puts("manager near: ok");
}
