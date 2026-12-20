// When the board's clock is set from the GPS. Made-up times only.
#include "board_clock.h"
#include "skateboard/core/gps/position.h"
#include <cassert>
#include <cstdio>

int main() {
    using lookout::board_clock::wantsSetting;
    static_assert(lookout::board_clock::staleSeconds*1000==skateboard::gps::PositionTracker::staleMs,"the tracker's stale limit");
    const int64_t noon=1800000000;
    // A start: the board's clock is at 1970 and the GPS has the day.
    assert(wantsSetting(20,noon));
    // Agreeing, and a second or two either way: left alone.
    assert(!wantsSetting(noon,noon) && !wantsSetting(noon,noon+2) && !wantsSetting(noon,noon-2));
    // The night of 2026-12-12: set from a sentence 310 s old, then the live ones come.
    assert(wantsSetting(noon-310,noon) && wantsSetting(noon-3,noon));
    // A sentence up to the stale limit old is behind a right clock: left alone, so the clock
    // does not step back and forward with every late read.
    assert(!wantsSetting(noon,noon-5) && !wantsSetting(noon,noon-7));
    // Behind by more than a late read explains: the board's clock is the one that is wrong.
    assert(wantsSetting(noon,noon-8) && wantsSetting(noon+3600,noon));
    std::puts("board clock: set at a start, when the GPS is ahead, and when it is behind by more than a late read");
    return 0;
}
