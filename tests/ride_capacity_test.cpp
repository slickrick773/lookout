// A made-up city ride of the first ride's kind, held against the row table and the phone feed
// at their product sizes (src/ride_capacity.h), and against the sizes that ride outran.
#include "phone_network_feed.h"
#include "ride_capacity.h"
#include "skateboard/core/record_gate.h"
#include "skateboard/core/storage_owner.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
using skateboard::core::RecordGate;

static void address(uint8_t out[6],uint32_t id) {
    out[0]=0x02;out[1]=0;out[2]=static_cast<uint8_t>(id>>24);out[3]=static_cast<uint8_t>(id>>16);out[4]=static_cast<uint8_t>(id>>8);out[5]=static_cast<uint8_t>(id);
}
// Each thing is heard three times from the same place while it is in range: 200 things in
// range at a time, ten leaving and ten arriving each pass. Rows written, and places given up.
struct Ride {uint32_t rows,replaced;};
static Ride ride(std::size_t slots,uint32_t things) {
    std::vector<RecordGate::Entry> room(slots);
    RecordGate gate(room.data(),room.size());
    uint32_t rows=0;
    for(uint32_t first=0;first<things;first+=10)
        for(int again=0;again<3;++again)
            for(uint32_t id=first;id<first+200 && id<things;++id) {
                uint8_t a[6];address(a,id);
                rows+=gate.worth(a,-60,10.0,20.0);
            }
    return {rows,gate.replaced()};
}

// A card that refuses everything between two moments, as on a write error until the file is
// open again, and takes everything otherwise.
struct Card final : skateboard::core::LogSink {
    uint32_t now=0,downFrom=0,downUntil=0;std::size_t written=0;
    bool down() const {return now>=downFrom && now<downUntil;}
    bool write(const uint8_t*,std::size_t count) override {if(down())return false;written+=count;return true;}
    bool sync() override {return !down();}
    bool restart() override {return !down();}
};
// Rows of 115 bytes at `rowsPerSecond` for a minute, the card out for `outageMs` in the middle,
// the card task serving the queue every 50 ms. Rows refused for lack of room.
static uint32_t refusedThrough(std::size_t queueBytes,unsigned rowsPerSecond,uint32_t outageMs) {
    std::vector<uint8_t> room(queueBytes);Card card;card.downFrom=20000;card.downUntil=20000+outageMs;
    skateboard::core::StorageOwner owner(room.data(),room.size(),card);
    char row[115];std::memset(row,'x',sizeof row);row[114]='\n';
    uint32_t sent=0;
    for(uint32_t ms=0;ms<60000;ms+=50) {
        card.now=ms;
        for(;sent<static_cast<uint64_t>(ms)*rowsPerSecond/1000;++sent)owner.append(row,sizeof row);
        owner.service(ms);
    }
    return owner.droppedRecords();
}

int main() {
    // The recording's queue through a card error. The drives averaged 27 rows a second; at
    // three times that, a seven-second recovery overran the old 64 KB and does not touch the
    // new queue, which also rides out a thirty-second outage at the drives' own rate.
    assert(refusedThrough(64*1024,82,7100)>0);
    assert(refusedThrough(lookout::recordingQueueBytes,82,7100)==0);
    assert(refusedThrough(lookout::recordingQueueBytes,27,30000)==0);
    assert((lookout::recordingQueueBytes&(lookout::recordingQueueBytes-1))==0);       // The queue rounds down to a power of two: say what is meant.

    // The table: the first ride met 8,441 things in 12.8 minutes. Twice that is one row each
    // and no place given up; the old 4,096 gave places up and wrote rows too many.
    constexpr uint32_t met=8441;
    const Ride before=ride(4096,met),now=ride(lookout::recordGateSlots,met),twice=ride(lookout::recordGateSlots,2*met);
    assert(before.replaced>0 && before.rows>met);
    assert(now.replaced==0 && now.rows==met);
    assert(twice.replaced==0 && twice.rows==2*met);
    // Past its size it still never writes a row too few: every thing gets at least its first row.
    const Ride over=ride(lookout::recordGateSlots,4*static_cast<uint32_t>(lookout::recordGateSlots));
    assert(over.rows>=4*lookout::recordGateSlots && over.replaced>0);

    // The feed: 1,500 different networks between two rounds of the phone was more than the
    // old 512 could hold; now none is turned away, and the phone's next round gets them all.
    using Ap=skateboard::core::ghostlink::Ap;
    auto heard=[](uint32_t id,uint32_t at) {Ap ap{};address(ap.mac,id);ap.channel=6;ap.at=at;return ap;};
    {
        auto old=std::make_unique<lookout::PhoneNetworkFeed<512>>();
        for(uint32_t id=0;id<1500;++id)old->observe(heard(id,1000));
        assert(old->overflow()==1500-512);
    }
    auto feed=std::make_unique<lookout::PhoneNetworkFeed<lookout::phoneFeedCapacity>>();
    for(uint32_t id=0;id<1500;++id)feed->observe(heard(id,1000));
    for(uint32_t id=0;id<1500;++id)feed->observe(heard(id,1500));       // Heard again: the same places, not more.
    assert(feed->overflow()==0 && feed->pending()==1500 && feed->stale()==0);
    uint32_t cursor=0,taken=0;Ap ap;
    while(feed->next(cursor,ap,2000)==1)++taken;
    assert(taken==1500 && feed->stale()==0);
    // Past its size it turns away and counts, as before.
    for(uint32_t id=0;id<lookout::phoneFeedCapacity+7;++id)feed->observe(heard(id,3000));
    assert(feed->overflow()==7 && feed->pending()==lookout::phoneFeedCapacity);
    // A network the phone has not taken within a minute is dropped and counted, whether it
    // was still waiting or already in the round being read.
    cursor=0;assert(feed->next(cursor,ap,3100)==1);                         // The round begins: one taken.
    feed->observe(heard(900000,3200));                                      // One more waits behind it.
    assert(feed->next(cursor,ap,3000+60000)==-1);                           // A minute on: the rest of the round is stale.
    assert(feed->stale()==lookout::phoneFeedCapacity-1);
    feed->beginPass(3200+60000);
    assert(feed->pending()==0 && feed->stale()==lookout::phoneFeedCapacity);
    std::printf("ride capacity: %u things, table of 4096 gave up %u places and wrote %u rows too many; table of %u gave up none at %u or %u\n",
                met,before.replaced,before.rows-met,static_cast<unsigned>(lookout::recordGateSlots),met,2*met);
}
