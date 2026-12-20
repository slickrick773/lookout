#pragma once
// When the board's clock is set from the GPS.
//
// It was set once a start, from the first sentence that came with a fix. On 2026-12-12 a
// start that followed five minutes unread found sentences the receiver had stored then: the
// clock came up 310 s behind and stayed so all night, and with it the capture's frame times
// and the dates of the card's files. So the clock is set whenever the two disagree.
//
// The time the GPS gives here is its last sentence's, and that sentence may have arrived up
// to `staleSeconds` ago: a reading can be that far behind the board's clock and both be
// right. It cannot be ahead of a right clock. So ahead by more than the slack sets it, and
// behind only by more than the stale limit and the slack together.
#include <cstdint>

namespace lookout::board_clock {

constexpr int64_t slackSeconds=2;
constexpr int64_t staleSeconds=5;      // skateboard::gps::PositionTracker::staleMs.

inline bool wantsSetting(int64_t boardSeconds,int64_t gpsSeconds) {
    const int64_t ahead=gpsSeconds-boardSeconds;
    return ahead>slackSeconds || ahead<-(staleSeconds+slackSeconds);
}

} // namespace lookout::board_clock
