#pragma once
// SCAN PLAN, a setting: how the Wi-Fi scan shares its time between the channels. ("Dwell", in names here and
// on the serial line, is the stay on one channel; until 2026-12-23 the setting was SCAN PACE and its choices
// were named for how the holder moved.) With NODES on the nodes do the scanning and this board stays on one
// channel, so the page says so; it counts again when the nodes leave channels uncovered. The plan is the
// nodes' as well: what each choice means for the round they are dealt is node_scan_plan.h.
//
// The channels are in four groups, and beside the Bluetooth scan a scan call costs about the same whatever
// its channel or its stay (0.295 s, from the passes of 2026-12-22), so a plan is how often each group is
// called on:
//   busy 2.4 GHz    1, 6 and 11
//   busy 5 GHz      36 to 48 and 149 to 161, which held about three quarters of the 5 GHz networks on a drive
//   other 5 GHz     52 to 144, and 165
//   other 2.4 GHz   2 to 5, 7 to 10, 12 and 13
//
//   BALANCE   busy 2.4 GHz and busy 5 GHz every pass, other 5 GHz one pass in two, other 2.4 GHz one in four:
//             22 calls and about 6.5 s a pass. What a new board starts with. On drives (2026-12-22, two
//             handhelds of one build side by side, the plans changed over between legs) it heard about 18 %
//             more networks than EVEN over two legs and about 11 % more than a plan with 1, 6 and 11 one pass
//             in two over two more; fewer on the channels it calls on less often, more in all.
//   EVEN      every channel every pass, 38 calls and about 11 s. For one place, where no channel is to be
//             favoured.
//   LINGER    every channel every pass, and each visit to 1, 6 and 11 stays as long as a pass of about 13 s
//             allows, up to 1 s; set again after every pass. On a bench (2026-12-13, eight runs) it caught
//             channel 6 16 of 80 times against EVEN's 5. Was PARKED.
//   CUSTOM    the holder's own: each group every pass or one pass in two, three or four, and the stay on 1, 6
//             and 11 ordinary or 500 ms. On a board at a desk only: no ride on any setting of it.
//
// BIKING and DRIVING are gone. DRIVING (1, 6 and 11 every pass with a longer stay, a third of the rest in
// turn) heard fewer networks than BALANCE on every leg of those drives, on a third handheld with another
// antenna, though more of them on 1, 6 and 11; BIKING was never measured on a board. A board saved on either
// has BALANCE.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#if __has_include("esp32-c5/wifi_scan_order.h")
#include "esp32-c5/wifi_scan_order.h"
#else
#include "../kit/platform/esp32-c5/wifi_scan_order.h"
#endif
namespace lookout::wifidwell {
namespace order=skateboard::platform::esp32c5::scanorder;
// The saved setting is the place, 0 to 3.
enum Choice : uint8_t {Linger=0,Even=1,Balance=2,Custom=3,Count=4};
enum Group : uint8_t {Busy24=0,Busy5=1,Other5=2,Other24=3,Groups=4};
constexpr Group groupOf(uint8_t channel) {
    return order::isHot(channel)?Busy24:channel<=14?Other24:(channel>=36 && channel<=48) || (channel>=149 && channel<=161)?Busy5:Other5;
}
// CUSTOM as saved, in one byte: two bits a group, busy 2.4 GHz lowest, 0 to 3 for every pass to one in four.
// Every byte is a plan, so a damaged one is still a scan that visits every channel. A new board's is BALANCE's.
inline constexpr uint8_t customMost=4;
constexpr uint8_t customEvery(uint8_t saved,uint8_t group) {return static_cast<uint8_t>(1+((saved>>(2*(group%Groups)))&3));}
constexpr uint8_t customWith(uint8_t saved,uint8_t group,uint8_t every) {
    const uint8_t shift=static_cast<uint8_t>(2*(group%Groups));
    return static_cast<uint8_t>((saved&~(3u<<shift))|(((every<1?1:every>customMost?customMost:every)-1u)<<shift));
}
constexpr uint8_t customNext(uint8_t saved,uint8_t group) {return customWith(saved,group,static_cast<uint8_t>(customEvery(saved,group)%customMost+1));}
inline constexpr uint8_t customDefault=customWith(customWith(customWith(customWith(0,Busy24,1),Busy5,1),Other5,2),Other24,4);
// The longer stay on 1, 6 and 11 that CUSTOM can ask for.
inline constexpr uint16_t customLongMs=500;
// What to give the scan: WifiScan::scanPlan with a plan, WifiScan::scanPace without (0 most is no longer stay,
// parts 1 is every channel every pass).
struct Scan {uint16_t mostMs;uint32_t budgetMs;uint8_t parts=1;bool planned=false;uint8_t every[Groups]={1,1,1,1};};
constexpr Scan scanFor(uint8_t choice,uint8_t custom=customDefault,bool longStay=false) {
    switch(choice%Count) {
    case Linger: return {1000,13000};
    case Balance: return {0,0,1,true,{1,1,2,4}};
    case Custom: return {static_cast<uint16_t>(longStay?customLongMs:0),0,1,true,
                         {customEvery(custom,Busy24),customEvery(custom,Busy5),customEvery(custom,Other5),customEvery(custom,Other24)}};
    default: return {0,0};
    }
}
constexpr order::Plan plan(const Scan& s) {
    order::Plan out{};out.on=s.planned;
    for(std::size_t i=0;i<order::sweepCount;++i)out.every[i]=s.every[groupOf(order::sweep[i])];
    return out;
}
// What a plan costs, for the page. Calls a pass in twelfths (twelve is every pass, six one in two), then the
// pass: a call 295 ms as measured, a visit with CUSTOM's longer stay 700 ms more (three passes at a desk,
// 2026-12-23: 0.93 to 1.10 s a visit to 1, 6 or 11 where an ordinary call took 0.29 s, a pass of 21 and 22
// calls 8.1 to 8.9 s), LINGER's pass its own 13 s.
inline constexpr uint32_t callMs=295,longCallExtraMs=700;
constexpr uint16_t callTwelfths(const Scan& s) {
    uint16_t n=0;
    for(const uint8_t channel:order::sweep)n=static_cast<uint16_t>(n+12/s.every[groupOf(channel)]);
    return n;
}
constexpr uint32_t passMs(const Scan& s) {
    if(s.budgetMs)return s.budgetMs;
    const uint32_t busy=static_cast<uint32_t>(order::hotCount)*12/s.every[Busy24];
    return (callTwelfths(s)*callMs+(s.mostMs?busy*longCallExtraMs:0))/12;
}
// "ABOUT 22 CH, 6.5 S": channels called on in a pass, to the nearest, and the pass to a tenth of a second.
inline void cost(char* out,std::size_t room,const Scan& s) {
    const unsigned tenths=static_cast<unsigned>((passMs(s)+50)/100);
    std::snprintf(out,room,"ABOUT %u CH, %u.%u S",static_cast<unsigned>((callTwelfths(s)+6)/12),tenths/10,tenths%10);
}
inline constexpr const char* heading="SCAN PLAN";
inline constexpr const char* labels[Count]={"LINGER","EVEN","BALANCE","CUSTOM"};
inline constexpr const char* hints[Count]={"LONG STAY ON 1 6 11","EVEN, ALL CHANNELS","BUSY CHANNELS FIRST","YOUR OWN"};
// On the serial line and in the coverage file. LINGER's and EVEN's are the words they have always had there.
inline constexpr const char* words[Count]={"busy_longer","normal","balanced","custom"};
constexpr const char* label(uint8_t choice) {return labels[choice%Count];}
constexpr const char* hint(uint8_t choice,bool nodes) {return nodes?"NODES DO THE SCANNING":hints[choice%Count];}
// The row on the NODES page of SETTINGS while the nodes are on: the plan shapes their round (node_scan_plan.h).
inline constexpr const char* nodesHint="THE NODES' ROUND TOO";
constexpr const char* word(uint8_t choice) {return words[choice%Count];}
// CUSTOM's rows on the page.
inline constexpr const char* groupLabels[Groups]={"1 6 11","BUSY 5G","OTHER 5G","OTHER 2.4G"};
inline constexpr const char* groupHints[Groups]={"THE BUSY 2.4G CHANNELS","36-48 AND 149-161","52-144 AND 165","2-5 7-10 12 13"};
inline constexpr const char* everyLabels[customMost]={"EVERY PASS","1 IN 2","1 IN 3","1 IN 4"};
constexpr const char* everyLabel(uint8_t every) {return everyLabels[(every<1?1:every>customMost?customMost:every)-1];}
inline constexpr const char* stayLabel="1 6 11 STAY";
// Settings layout 7, as WI-FI DWELL: normal, busy longer, 250 ms, 500 ms, driving. Layout 8, on one board for
// a day as SCAN STYLE: even, busy first, on the move. Layouts 9 to 12, as SCAN PACE: parked, walking, biking,
// driving.
constexpr uint8_t fromLayout7(uint8_t old) {return old==4?Balance:old>=1 && old<=3?Linger:Even;}
constexpr uint8_t fromLayout8(uint8_t old) {return old==2?Balance:old==1?Linger:Even;}
constexpr uint8_t fromLayout12(uint8_t old) {return old>=2?Balance:old==1?Even:Linger;}
static_assert(callTwelfths(scanFor(Even))==38*12 && callTwelfths(scanFor(Balance))==22*12 && customDefault==0xD0);
}
