#pragma once
// Platform, ESP32-C5: the order the Wi-Fi scan visits channels in one pass, and how a second
// visit to a channel in the same pass is folded into what the first one found. Plain C++, no
// Arduino, so the desk can run it.
//
// By default a pass visits every channel of both bands once, lowest first: the sweep.
//
// SKATEBOARD_PLATFORM_WIFI_HOT_VISITS above 1 is a build-time choice for a product that wants
// short-lived networks on the busy 2.4 GHz channels caught more often. Channels 1, 6 and 11 are
// then each visited that many times a pass, spread evenly among the others; every other
// channel is still visited once. A pass is still one pass: one publication, the same rows, a
// network heard on two visits only once.
//
// Each scan call costs about the same whatever its channel, so three more calls a pass make a
// pass three calls longer: with 2, a pass of the sweep's 38 calls becomes 41, and of 3, 44.
#include <cstddef>
#include <cstdint>
#include <cstring>
#ifndef SKATEBOARD_PLATFORM_WIFI_HOT_VISITS
#define SKATEBOARD_PLATFORM_WIFI_HOT_VISITS 1
#endif
// Longer listening on the busy channels: SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_MS above zero is the
// most each visit to 1, 6 or 11 stays (the active scan's shortest and longest stay alike, or the
// listen-only stay). With SKATEBOARD_PLATFORM_WIFI_PASS_BUDGET_MS above zero the stay starts at
// SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS and is set again after each pass so the pass comes
// to about the budget: beside Bluetooth a call lasts far longer than its stay, by an amount not
// known in advance, so the pass's own time decides. Without a budget the stay is the most.
#ifndef SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_MS
#define SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_MS 0
#endif
#ifndef SKATEBOARD_PLATFORM_WIFI_PASS_BUDGET_MS
#define SKATEBOARD_PLATFORM_WIFI_PASS_BUDGET_MS 0
#endif
#ifndef SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS
#define SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS 120
#endif
namespace skateboard::platform::esp32c5::scanorder {
// Every channel the chip may have, one scan each.
inline constexpr uint8_t sweep[]={1,2,3,4,5,6,7,8,9,10,11,12,13,36,40,44,48,52,56,60,64,100,104,108,112,116,120,124,128,132,136,140,144,
                                  149,153,157,161,165};
inline constexpr size_t sweepCount=sizeof sweep;
// The busy 2.4 GHz channels: the three that do not overlap.
inline constexpr uint8_t hot[]={1,6,11};
inline constexpr size_t hotCount=sizeof hot;

constexpr bool isHot(uint8_t channel) {
    for(const uint8_t h:hot)if(h==channel)return true;
    return false;
}
template<size_t Visits> struct Order {
    static_assert(Visits>=1,"each channel is visited at least once a pass");
    static constexpr size_t capacity=sweepCount+hotCount*(Visits-1);
    uint8_t channel[capacity]{};
    size_t count=0;
};
// The order for `Visits` visits to each busy channel. With one it is the sweep itself. With
// more, the busy channels' visits (1, 6, 11, 1, 6, 11, ...) are placed evenly among the other
// channels, which keep their sweep order.
template<size_t Visits> constexpr Order<Visits> make() {
    Order<Visits> out{};
    if constexpr(Visits==1) {
        for(const uint8_t c:sweep)out.channel[out.count++]=c;
    } else {
        constexpr size_t others=sweepCount-hotCount,visits=hotCount*Visits;
        size_t next=0;                                            // Into the sweep, skipping the busy ones.
        size_t placed=0;                                          // Other channels placed so far.
        for(size_t v=0;v<visits;++v) {
            const size_t upto=((v+1)*others*2+visits)/(2*visits); // Rounded: (v+1) * others / visits.
            while(placed<upto) {
                while(isHot(sweep[next]))++next;
                out.channel[out.count++]=sweep[next++];++placed;
            }
            out.channel[out.count++]=hot[v%hotCount];
        }
    }
    return out;
}
inline constexpr size_t hotVisits=SKATEBOARD_PLATFORM_WIFI_HOT_VISITS;
inline constexpr auto chosen=make<hotVisits>();
inline constexpr bool revisits=hotVisits>1;

inline constexpr uint16_t hotDwellMost=SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_MS;
inline constexpr bool hotDwell=hotDwellMost>0;
inline constexpr uint32_t passBudgetMs=SKATEBOARD_PLATFORM_WIFI_PASS_BUDGET_MS;
inline constexpr uint16_t hotDwellLeast=60;                     // The ordinary active stay: never below it.
// A long stay while a guest borrows the radio between scans (radio_guest.h): taken in equal pieces
// of at most this, so the guest is never kept waiting longer. The channel is listened to as long in all.
inline constexpr uint16_t guestPieceMs=125;
constexpr unsigned stayPieces(uint16_t stay,bool guest) {return guest && stay>guestPieceMs?(stay+guestPieceMs-1u)/guestPieceMs:1u;}
constexpr uint16_t pieceStay(uint16_t stay,unsigned pieces) {return static_cast<uint16_t>(stay/(pieces?pieces:1u));}
static_assert(stayPieces(500,false)==1 && stayPieces(500,true)==4 && pieceStay(500,4)==125 && stayPieces(125,true)==1 &&
              stayPieces(1000,true)==8 && stayPieces(130,true)==2 && pieceStay(130,2)==65 && pieceStay(60,stayPieces(60,true))==60);
inline constexpr uint16_t hotDwellStart=!hotDwell?0:passBudgetMs==0?hotDwellMost:
    SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS<hotDwellLeast?hotDwellLeast:
    SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS>hotDwellMost?hotDwellMost:SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS;

// The first stay when a budget sets it: the build's starting stay, within 60 ms and `most`.
constexpr uint16_t startingDwell(uint16_t most) {
    constexpr uint16_t start=SKATEBOARD_PLATFORM_WIFI_HOT_DWELL_START_MS;
    return start<hotDwellLeast?(most<hotDwellLeast?most:hotDwellLeast):start>most?most:start;
}

// The busy channels' stay for the next pass. `passMs` is the pass just ended, `hotMs` the time its
// calls on busy channels took. The rest of the pass is taken to stay as it was; the busy calls'
// time is scaled to fill what is left of the budget, and the stay moved half way to that,
// between `least` and `most`. Wall time per call grows with the stay by an unknown rate, so it
// settles over a few passes rather than in one.
constexpr uint16_t nextHotDwell(uint16_t dwell,uint32_t passMs,uint32_t hotMs,uint32_t budgetMs,uint16_t least,uint16_t most) {
    if(!budgetMs || !hotMs)return dwell;
    const uint32_t others=passMs>hotMs?passMs-hotMs:0;
    const uint32_t room=budgetMs>others?budgetMs-others:0;
    const uint64_t wanted=static_cast<uint64_t>(dwell)*room/hotMs;
    int64_t next=static_cast<int64_t>(dwell)+(static_cast<int64_t>(wanted)-static_cast<int64_t>(dwell))/2;
    if(next<least)next=least;
    if(next>most)next=most;
    return static_cast<uint16_t>(next);
}

// Turns, for a short pass while driving: with `parts` above 1 a pass visits 1, 6 and 11 and only
// one part of the other channels, a different part each pass, so every channel is still visited
// once in `parts` passes. The other channels are dealt into parts in sweep order (the first to
// part 0, the next to part 1, ...), so each part has some of both bands. Pass `pass` takes part
// `pass % parts`. One part, or none: every channel, every pass.
inline constexpr uint8_t mostParts=8;
constexpr size_t otherIndex(uint8_t channel) {              // Its place among the channels that are not busy; sweepCount if none.
    size_t at=0;
    for(const uint8_t c:sweep) {
        if(isHot(c))continue;
        if(c==channel)return at;
        ++at;
    }
    return sweepCount;
}
constexpr bool visitsInTurn(uint8_t channel,uint32_t pass,uint8_t parts) {
    if(parts<=1 || isHot(channel))return true;
    const size_t at=otherIndex(channel);
    return at==sweepCount || at%parts==pass%parts;           // A channel not in the sweep is not held back.
}
// A plan, for a product that weights the channels itself: how often each channel of the sweep is
// visited. `every[i]` is for sweep[i]: 1 for every pass, n for once in n passes (up to mostParts);
// 0 is taken as 1. Channels with the same figure are spread over its passes in sweep order (the
// first in pass 0, the next in pass 1, ...), so each pass has its share of them. Nothing here
// changes a stay: 1, 6 and 11 still take the longer one when there is one.
struct Plan {
    uint8_t every[sweepCount]{};
    bool on=false;
};
constexpr uint8_t planEvery(const Plan& plan,size_t index) {
    const uint8_t n=plan.every[index];
    return n<1?1:n>mostParts?mostParts:n;
}
constexpr size_t sweepIndex(uint8_t channel) {             // Its place in the sweep; sweepCount if none.
    for(size_t i=0;i<sweepCount;++i)if(sweep[i]==channel)return i;
    return sweepCount;
}
constexpr bool visitsInPlan(const Plan& plan,uint8_t channel,uint32_t pass) {
    const size_t at=sweepIndex(channel);
    if(at==sweepCount)return true;                            // A channel not in the sweep is not held back.
    const uint8_t n=planEvery(plan,at);
    if(n==1)return true;
    size_t rank=0;                                            // Its place among the channels with the same figure.
    for(size_t i=0;i<at;++i)if(planEvery(plan,i)==n)++rank;
    return rank%n==pass%n;
}
// Which turn a pass takes of a plan or of the parts. A pass kept to one channel takes none: counted, a board that makes
// five of them between two sweeps would come to the same turn at every sweep, and never visit the channels of the others.
constexpr uint32_t turnOf(uint32_t& turns,bool oneChannel) {return oneChannel?turns:turns++;}
// How many calls pass `pass` of a plan makes, and the passes after which a plan comes round again.
constexpr size_t callsInPlan(const Plan& plan,uint32_t pass) {
    size_t calls=0;
    for(const uint8_t c:sweep)if(visitsInPlan(plan,c,pass))++calls;
    return calls;
}
constexpr uint32_t planRound(const Plan& plan) {
    uint32_t round=1;
    for(size_t i=0;i<sweepCount;++i) {
        const uint32_t n=planEvery(plan,i);
        uint32_t a=round,b=n;
        while(b){const uint32_t t=a%b;a=b;b=t;}
        round=round/a*n;
    }
    return round;
}
// How many calls pass `pass` makes in turns of `parts`, of an order of `count` channels.
template<size_t N> constexpr size_t callsInTurn(const uint8_t (&channels)[N],size_t count,uint32_t pass,uint8_t parts) {
    size_t calls=0;
    for(size_t i=0;i<count && i<N;++i)if(visitsInTurn(channels[i],pass,parts))++calls;
    return calls;
}

// Rows `before` to `before+got` came from this visit. One whose address is already among the
// first `before` (an earlier visit in this pass) is folded into that row: the stronger signal is
// kept and nothing else changes. The rest close up behind `before`, and `moved(to,from)` is
// called after each row moves, for what the row points into. Returns how many were new.
template<class Row,class Moved> size_t foldRepeats(Row* rows,size_t before,size_t got,Moved moved) {
    size_t at=before;
    for(size_t i=before;i<before+got;++i) {
        size_t j=0;
        while(j<before && std::memcmp(rows[j].bssid,rows[i].bssid,6))++j;
        if(j<before) {
            if(rows[i].signal>rows[j].signal)rows[j].signal=rows[i].signal;
            continue;
        }
        if(at!=i){rows[at]=rows[i];moved(at,i);}
        ++at;
    }
    return at-before;
}
}
