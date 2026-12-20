#pragma once
#include <cstddef>

// How much a ride may meet before the recording and the phone feed start giving things up.
// The first ride (2026-11-26, 12.8 minutes in a city) met 8,441 things and outran both: the
// row table held 4,096, and the phone feed's 512 waiting networks were full 555 times.
// Both live in external memory. tests/ride_capacity_test.cpp holds them to a ride of that kind.
namespace lookout {
// Things the recording remembers the last row of (16 bytes each: 512 KB). Past this an old
// one gives up its place and gets a row too many when next heard, never a row too few.
constexpr std::size_t recordGateSlots=32768;
// Networks waiting for the phone's next round, and as many again in the round being read
// (about 60 bytes each: 240 KB for the two). A network waits at most a minute: one the phone
// has not taken by then is dropped and counted as stale.
constexpr std::size_t phoneFeedCapacity=2048;
// Bluetooth devices waiting for the phone (about 50 bytes each, and 64 KB to remember what
// it has had: 90 KB of external memory). A drive brings about ten new ones a second and the
// link gives them a line in four; one unheard for a minute is dropped and counted as stale.
constexpr std::size_t phoneDeviceFeedCapacity=512;
// The recording's queue between the scanners and the card (external memory). Rows wait here
// while the card is busy, and through a card error until the file is open again. Two drives on
// 2026-11-27 met that error fifteen times; each recovered in 1.3 to 7.1 seconds, and twice the
// 64 KB queue of the time ran out of room first (130 and 274 rows refused). At those drives'
// three kilobytes or so a second this holds over two minutes.
constexpr std::size_t recordingQueueBytes=512*1024;
}
