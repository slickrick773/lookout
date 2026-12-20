#pragma once
// SCAN PACE, a setting: how the Wi-Fi scan shares its time between the channels, named for how the
// holder is moving. 1, 6 and 11 are the busy channels. ("Dwell", in names here and on the serial
// line, is the stay on one channel.) With NODES on the nodes do the scanning and this board stays
// on one channel, so the page says so; it counts again when the nodes leave channels uncovered.
//
//   PARKED    each visit to 1, 6 and 11 stays as long as a pass of about 13 s allows, up to 1 s;
//             set again after every pass. On a bench (2026-12-13, eight runs) it caught channel 6
//             16 of 80 times against WALKING's 5, with a pass of 12.8 s against 11.1 s.
//   WALKING   every channel the same stay, a pass of about 11 s. What a new board starts with.
//   BIKING    between the two either side: 1, 6 and 11 every pass with a longer stay, half of the
//             other channels in turn, a pass of about 7.5 s. Desk only: not measured on a board.
//   DRIVING   a short pass, for passing networks: 1, 6 and 11 every pass with a longer stay, and
//             a third of the other channels in turn (Skateboard's WifiScan::turns), so each is
//             still visited every third pass. The stay is set after every pass for a pass of about
//             5 s, up to 500 ms. On a bench (2026-12-14) it caught channel 6 24 of 80 times against
//             WALKING's 14, and channel 9 14 of 80 against 9, with a pass of 4.9 s.
#include <cstdint>
namespace lookout::wifidwell {
enum Choice : uint8_t {Parked=0,Walking=1,Biking=2,Driving=3,Count=4};
// For WifiScan::hotDwell (0 most is none) and WifiScan::turns (1: every channel every pass).
struct Scan {uint16_t mostMs;uint32_t budgetMs;uint8_t parts=1;};
constexpr Scan scanFor(uint8_t choice) {
    switch(choice%Count) {
    case Parked: return {1000,13000};
    case Biking: return {500,7500,2};
    case Driving: return {500,5000,3};
    default: return {0,0};
    }
}
inline constexpr const char* labels[Count]={"PARKED","WALKING","BIKING","DRIVING"};
inline constexpr const char* hints[Count]={"LONGEST LISTEN","EVEN, ALL CHANNELS","QUICKER LAPS","QUICKEST LAPS"};
inline constexpr const char* words[Count]={"busy_longer","normal","biking","driving"};
constexpr const char* label(uint8_t choice) {return labels[choice%Count];}
constexpr const char* hint(uint8_t choice,bool nodes) {return nodes?"NODES DO THE SCANNING":hints[choice%Count];}
constexpr const char* word(uint8_t choice) {return words[choice%Count];}
// Settings layout 7, as WI-FI DWELL: normal, busy longer, 250 ms, 500 ms, driving. Layout 8, on one
// board for a day as SCAN STYLE: even, busy first, on the move.
constexpr uint8_t fromLayout7(uint8_t old) {return old==4?Driving:old>=1 && old<=3?Parked:Walking;}
constexpr uint8_t fromLayout8(uint8_t old) {return old==2?Driving:old==1?Parked:Walking;}
}
