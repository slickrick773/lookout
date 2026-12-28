#pragma once
// SCAN PLAN for the nodes: the plan chosen on the page (wifi_dwell.h) shapes the round a manager deals, on a
// handheld and on a board that only manages alike. All of it is design intent: no plan but BALANCE has been
// dealt to a node on a ride.
//
// What an Assign can say (skateboard/core/node_link.h) is all there is to work with: up to 64 channels in the
// order to visit them, a channel as often as it is listed; one stay for all of them; and whether to ask. A node
// goes round its list for as long as it is live, and scans the meeting channel, 1, at every visit to its
// manager, at the same stay. So a plan for a fleet is how often each channel is in the lists, and a longer stay
// is a node's whole plan, never one channel's.
//
//   BALANCE   the round the nodes have been dealt since 2026-12-05 (node_rotation.h), to the letter: the busy
//             ten six times a round, 52 to 64 and 165 three, 2 to 5 and 7 to 10 twice, 12, 13 and 100 to 144
//             once. It is finer than the handheld's own BALANCE, which knows four groups; both put the busy
//             channels first. A fleet whose plan was never touched is dealt what it was.
//   EVEN      every channel as often as every other: three sweeps up the list, so that a channel rests on
//             three nodes when there are three.
//   LINGER    EVEN's round, and of the Wi-Fi nodes about one in five (`lingerers`) is given 6 and 11 alone at a
//             stay of 1 s, so its visit to 1 is 1 s too. On a handheld's own radio LINGER spends about a fifth
//             of a pass on those three; here it is a fifth of the nodes.
//   CUSTOM    each of the four groups as often as its row says, every pass to one in four: a channel called
//             on every pass is in every sweep, one called on one pass in four in a quarter of them. LONGER
//             gives the same one node in five 6 and 11 at 500 ms.
//
// Whatever the plan: channel 1 is scanned at every visit and is in no round; which nodes listen for Bluetooth
// is node_roles.h; a node with no 5 GHz shares the round's 2.4 GHz visits with the others like it, and never
// lingers; no channel is left out. A round too long for the nodes there are (each takes 64 channels) is dealt
// coarser, the groups in the same order of how often, down to every channel once.
#include "node_rotation.h"
#include "wifi_dwell.h"
#include "skateboard/core/node_link.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
namespace lookout::nodeplan {
namespace link=skateboard::core::nodelink;
namespace dwell=lookout::wifidwell;
// The plan as the page has it. A new board's is BALANCE.
struct Chosen {uint8_t choice=dwell::Balance,custom=dwell::customDefault;bool longStay=false;};
// In sixteen bits, for a task that sets it and another that reads it.
constexpr uint16_t packed(const Chosen& c) {return static_cast<uint16_t>((c.choice%dwell::Count)|(c.longStay?4u:0u)|(static_cast<unsigned>(c.custom)<<8));}
constexpr Chosen unpacked(uint16_t p) {return {static_cast<uint8_t>(p&3),static_cast<uint8_t>(p>>8),(p&4)!=0};}
// The longer stay, 0 for none: LINGER's and CUSTOM's own, as the handheld's scan is given them.
constexpr uint16_t longStayMs(const Chosen& c) {return dwell::scanFor(c.choice,c.custom,c.longStay).mostMs;}
// The two a lingering node is given: the busy 2.4 GHz channels but the meeting one, which it visits anyway.
inline constexpr uint8_t lingered[]={6,11};
// How many of `wide` Wi-Fi nodes with 5 GHz linger: none alone, one of two to seven, then one in five to the
// nearest (two of eight to twelve, three of thirteen to seventeen).
constexpr std::size_t lingerers(const Chosen& c,std::size_t wide) {return !longStayMs(c) || wide<2?0:wide<8?1:(wide+2)/5;}

// A round that is not BALANCE's: `times` visits a round to every channel of a group, in `sweeps` sweeps. A
// channel with as many visits as there are sweeps is in each; one with fewer is in that many, spread.
inline constexpr std::size_t mostSweeps=12;
struct Round {uint8_t times[dwell::Groups]{1,1,1,1};uint8_t sweeps=1;};
constexpr Round reduced(Round r) {
    unsigned g=0;
    for(const uint8_t t:r.times){unsigned a=t,b=g;while(b){const unsigned x=a%b;a=b;b=x;}g=a;}
    r.sweeps=0;
    for(uint8_t& t:r.times){t=static_cast<uint8_t>(t/g);if(t>r.sweeps)r.sweeps=t;}
    return r;
}
// As the plan asks, exactly. EVEN and LINGER: every group alike.
constexpr Round exact(const Chosen& c) {
    Round r{};
    if(c.choice%dwell::Count==dwell::Custom)for(uint8_t g=0;g<dwell::Groups;++g)r.times[g]=static_cast<uint8_t>(12/dwell::customEvery(c.custom,g));
    return reduced(r);
}
// What to try, in turn, until one fits: first with three sweeps or more, then as asked, then coarser. The
// last is every channel once, which fits one node.
inline constexpr unsigned candidates=7;
constexpr Round candidate(const Round& asked,unsigned step) {
    Round r=asked;
    if(!step) {
        const unsigned more=asked.sweeps==1?3:asked.sweeps==2?2:1;
        for(uint8_t& t:r.times)t=static_cast<uint8_t>(t*more);
        r.sweeps=static_cast<uint8_t>(asked.sweeps*more);
        return r;
    }
    constexpr unsigned by[candidates-1]={1,2,3,4,6,12};
    const unsigned d=by[step<candidates?step-1:candidates-2];
    for(uint8_t& t:r.times){const unsigned v=(t+d/2)/d;t=static_cast<uint8_t>(v?v:1);}
    return reduced(r);
}
// Every visit of the round, in order, with the place it goes to among `total` nodes and its sweep. Each sweep
// begins with the channels that are in every sweep, so such a channel is as far from the sweep's start each
// time; the deal goes on from node to node, and at a new sweep steps on by one or two if it would begin where
// one of the last two did. So a channel in every sweep rests on three nodes whenever there are three.
// `wide`: the nodes have 5 GHz; without it only the 2.4 GHz visits are dealt.
template<class Emit> constexpr void walk(const Round& r,bool wide,std::size_t total,Emit&& emit) {
    if(!total)return;
    std::size_t next=0,before[2]={total,total};
    for(uint8_t s=0;s<r.sweeps;++s) {
        for(unsigned tries=0;tries<2 && ((total>=2 && next%total==before[0]) || (total>=3 && next%total==before[1]));++tries)++next;
        before[1]=before[0];before[0]=next%total;
        for(unsigned part=0;part<2;++part) {
            uint8_t seen[dwell::Groups]{};
            for(const uint8_t channel:NodeRotation::plain) {
                if(!wide && channel>14)continue;
                const uint8_t group=dwell::groupOf(channel);
                const unsigned k=seen[group]++,t=r.times[group];
                const bool always=t>=r.sweeps;
                if(always!=(part==0) || (!always && ((s+k)*t)%r.sweeps>=t))continue;
                emit(channel,next++%total,s);
            }
        }
    }
}
// Whether no node of `total` would be given more than `room`: by the most a sweep can give one.
constexpr bool fits(const Round& r,bool wide,std::size_t total,std::size_t room) {
    std::size_t length[mostSweeps]{};
    walk(r,wide,1,[&](uint8_t,std::size_t,uint8_t s){if(s<mostSweeps)++length[s];});
    std::size_t most=0;
    for(const std::size_t n:length)most+=(n+total-1)/total;
    return r.sweeps<=mostSweeps && most<=room;
}
constexpr Round fitted(const Round& asked,bool wide,std::size_t total,std::size_t room) {
    Round r{};
    for(unsigned step=0;step<candidates;++step){r=candidate(asked,step);if(fits(r,wide,total,room))break;}
    return r;
}
// The channels for the node at `place` among `total` that sweep, in the order to visit them. Returns how many
// were written; nothing for no nodes or a place that is not one of them.
inline std::size_t share(const Chosen& chosen,bool wide,std::size_t place,std::size_t total,uint8_t* out,std::size_t room) {
    if(!total || place>=total)return 0;
    if(chosen.choice%dwell::Count==dwell::Balance)return wide?NodeRotation::share(place,total,out,room):NodeRotation::shareLow(place,total,out,room);
    std::size_t n=0;
    walk(fitted(exact(chosen),wide,total,room),wide,total,[&](uint8_t channel,std::size_t node,uint8_t){if(node==place && n<room)out[n++]=channel;});
    // More nodes than the round has visits (only nodes with no 5 GHz can be so many): one channel of the list
    // each, since a node refuses an Assign that names none and would carry on as it was.
    if(!n && room) {
        std::size_t band=0;
        for(const uint8_t channel:NodeRotation::plain)band+=wide || channel<=14;
        std::size_t at=place%band;
        for(const uint8_t channel:NodeRotation::plain)if((wide || channel<=14) && !at--){out[n++]=channel;break;}
    }
    return n;
}
// The channels and the stay for one Wi-Fi node: at `place` among the `total` live ones of its kind (`wide`: with
// 5 GHz), lowest place first. `stayMs` is the ordinary stay. The last places linger. The rest of the plan,
// whether it asks and the Bluetooth role, is the caller's.
inline void deal(const Chosen& chosen,bool wide,std::size_t place,std::size_t total,uint16_t stayMs,link::Plan& plan) {
    const std::size_t stay=wide?lingerers(chosen,total):0;
    plan.dwellMs=stayMs;plan.count=0;
    if(place>=total)return;
    if(place>=total-stay) {
        for(const uint8_t channel:lingered)plan.channels[plan.count++]=channel;
        if(longStayMs(chosen)>stayMs)plan.dwellMs=longStayMs(chosen);
        return;
    }
    plan.count=static_cast<uint8_t>(share(chosen,wide,place,total-stay,plan.channels,link::Plan::most));
}
// One word for the serial line: the plan's own, and CUSTOM's with how often each group and whether the stay is
// longer ("custom_1_1_2_4_long").
inline void word(char* out,std::size_t room,const Chosen& c) {
    if(c.choice%dwell::Count!=dwell::Custom){std::snprintf(out,room,"%s",dwell::word(c.choice));return;}
    std::snprintf(out,room,"custom_%u_%u_%u_%u%s",static_cast<unsigned>(dwell::customEvery(c.custom,0)),static_cast<unsigned>(dwell::customEvery(c.custom,1)),
                  static_cast<unsigned>(dwell::customEvery(c.custom,2)),static_cast<unsigned>(dwell::customEvery(c.custom,3)),c.longStay?"_long":"");
}
inline constexpr std::size_t wordRoom=24;
static_assert(exact({dwell::Even}).sweeps==1 && candidate(exact({dwell::Even}),0).sweeps==3 && exact({dwell::Custom}).sweeps==4);
}
