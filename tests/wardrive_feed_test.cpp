#include "phone_network_feed.h"
#include "node_coverage_fallback.h"
#include <cassert>
#include <cstdio>
#include <memory>

using Feed=lookout::PhoneNetworkFeed<64>;
static Feed::Ap sighting(unsigned id,uint32_t at) {
    Feed::Ap ap{};
    ap.mac[0]=2;ap.mac[5]=id;ap.channel=6;ap.at=at;
    return ap;
}
int main() {
    auto owned=std::make_unique<Feed>();Feed& feed=*owned;
    uint32_t cursor=0;Feed::Ap ap;
    for(unsigned i=0;i<50;++i)feed.observe(sighting(i,1000));
    for(unsigned i=0;i<10;++i) {
        assert(feed.next(cursor,ap,1050)==1 && ap.mac[5]==i);
    }
    feed.beginPass(1100);
    for(unsigned i=50;i<55;++i)feed.observe(sighting(i,1100));
    feed.beginPass(1200); // Empty scan while the phone is reading.
    auto update=sighting(54,1300);update.channel=9;feed.observe(update);
    for(unsigned i=10;i<50;++i)assert(feed.next(cursor,ap,1350)==1 && ap.mac[5]==i);
    assert(feed.next(cursor,ap,1350)==-1);
    cursor=0;
    for(unsigned i=50;i<55;++i)assert(feed.next(cursor,ap,1350)==1 && ap.mac[5]==i);
    assert(ap.channel==9 && feed.next(cursor,ap,1350)==-1);
    feed.forgetSent();                                          // A new phone: all of it is new to it.
    for(unsigned i=0;i<65;++i)feed.observe(sighting(i,0xffffff00));
    assert(feed.overflow()==1 && feed.pending()==64);
    cursor=0;assert(feed.next(cursor,ap,10)==1);
    cursor=0;assert(feed.next(cursor,ap,20)==1 && ap.mac[5]==0); // Reconnect.
    assert(feed.next(cursor,ap,60000)==-1); // Stale observations age out across wrap.
    feed.observe(sighting(1,12));feed.beginPass(60012);assert(feed.pending()==0);

    {   // New first: in a round of repeats, a network the phone has not had goes ahead of them.
        auto f=std::make_unique<Feed>();uint32_t c=0;Feed::Ap a;
        for(unsigned i=0;i<20;++i)f->observe(sighting(i,1000));
        for(unsigned i=0;i<20;++i)assert(f->next(c,a,1000)==1);
        assert(f->next(c,a,1000)==-1 && f->givenNew()==20);
        for(unsigned i=0;i<20;++i)f->observe(sighting(i,2000));      // The same twenty again, and three new among them.
        for(unsigned i=100;i<103;++i)f->observe(sighting(i,2000));
        c=0;for(unsigned i=100;i<103;++i){assert(f->next(c,a,2000)==1 && a.mac[5]==i);}   // The round's new ones lead it.
        assert(f->next(c,a,2000)==1 && a.mac[5]==0);                // Then repeats,
        f->observe(sighting(200,2100));                              // until a new one waits in the next batch:
        assert(f->next(c,a,2100)==1 && a.mac[5]==200);               // it is handed over at once,
        assert(f->next(c,a,2100)==1 && a.mac[5]==1);                 // and the repeats go on.
        while(f->next(c,a,2100)==1){}
        c=0;assert(f->next(c,a,2200)==1 && a.mac[5]==200);           // In its own round it is now a repeat.
        assert(f->givenNew()==24);
        f->forgetSent();f->observe(sighting(5,2300));c=0;while(f->next(c,a,2300)==1){}
        assert(f->givenNew()==25);
    }
    {   // Full of repeats: a network the phone has not had takes the place of one it has.
        auto f=std::make_unique<Feed>();uint32_t c=0;Feed::Ap a;
        for(unsigned i=0;i<64;++i)f->observe(sighting(i,1000));
        for(unsigned i=0;i<64;++i)assert(f->next(c,a,1000)==1);
        assert(f->next(c,a,1000)==-1 && f->givenNew()==64);
        for(unsigned i=0;i<64;++i)f->observe(sighting(i,2000));      // All sixty-four again: the waiting batch is full.
        f->observe(sighting(3,2100));                                // One already waiting is only brought up to date.
        assert(f->overflow()==0 && f->pending()==64);
        f->observe(sighting(100,2100));                              // A new one takes a repeat's place,
        assert(f->overflow()==1 && f->replaced()==1 && f->overflowNew()==0 && f->pending()==64);
        f->observe(sighting(0,2100));                                // and the repeat that gave it up is turned away.
        assert(f->overflow()==2 && f->replaced()==1 && f->overflowNew()==0);
        c=0;assert(f->next(c,a,2100)==1 && a.mac[5]==100);           // The new one leads its round.
        assert(f->givenNew()==65);
    }
    {   // Full of new ones: a new one is turned away, until the phone has been handed one of them.
        auto f=std::make_unique<Feed>();uint32_t c=0;Feed::Ap a;
        for(unsigned i=0;i<10;++i)f->observe(sighting(i,1000));
        for(unsigned i=0;i<10;++i)assert(f->next(c,a,1000)==1);
        assert(f->next(c,a,1000)==-1);
        for(unsigned i=0;i<10;++i)f->observe(sighting(i,2000));
        c=0;assert(f->next(c,a,2000)==1 && a.mac[5]==0);             // A round of ten repeats has begun.
        for(unsigned i=100;i<164;++i)f->observe(sighting(i,2100));   // Sixty-four new ones fill the waiting batch.
        f->observe(sighting(200,2100));
        assert(f->overflow()==1 && f->overflowNew()==1 && f->replaced()==0);
        assert(f->next(c,a,2100)==1 && a.mac[5]==100);               // The round hands over a waiting new one,
        f->observe(sighting(200,2100));                              // whose place the next new one may now take,
        assert(f->overflow()==2 && f->overflowNew()==1 && f->replaced()==1 && f->pending()==64);
        assert(f->next(c,a,2100)==1 && a.mac[5]==200);               // and it is handed over in this round, not the next.
        assert(f->next(c,a,2100)==1 && a.mac[5]==101);
    }
    {   // A drive with dense stretches: twelve new networks a second, forty a second for a minute
        // and a half and again for two minutes, each heard at two passes in three for fifteen
        // seconds; the phone takes thirty-two a second. The waiting batch fills in the dense
        // stretches, and with a repeat giving up its place nearly every network still reaches
        // the phone (94.8 % when every sighting that found it full was turned away).
        using Big=lookout::PhoneNetworkFeed<2048>;
        auto f=std::make_unique<Big>();uint32_t c=0;Big::Ap a;
        constexpr unsigned base=12,dense=40,heardFor=15,rate=32,seconds=660;
        static uint32_t born[seconds*dense];
        uint32_t made=0,roundDoneAt=0;bool waiting=false;
        for(uint32_t t=1;t<=seconds;++t) {
            const uint32_t now=t*1000;
            const bool busy=(t>=120 && t<210)||(t>=400 && t<520);
            for(unsigned k=0;k<(busy?dense:base);++k)born[made++]=t;
            if(t%3!=0) {
                f->beginPass(now);
                for(uint32_t id=0;id<made;++id) {
                    if(t-born[id]>=heardFor)continue;
                    Big::Ap s{};s.mac[0]=2;s.mac[3]=uint8_t(id>>16);s.mac[4]=uint8_t(id>>8);s.mac[5]=uint8_t(id);s.channel=6;s.at=now;f->observe(s);
                }
            }
            for(unsigned k=0;k<rate;++k) {
                const uint32_t at=now+k*1000/rate;
                if(waiting){if(at-roundDoneAt<5000)continue;waiting=false;c=0;}
                if(f->next(c,a,at)<0){waiting=true;roundDoneAt=at;}
            }
        }
        std::printf("feed dense drive: %u of %u networks reached the phone, %u found the batch full, %u took a repeat's place, %u new turned away\n",
                    f->givenNew(),made,f->overflow(),f->replaced(),f->overflowNew());
        assert(f->overflow()>0 && f->replaced()>0 && f->givenNew()>=made*99/100);
    }
    {   // A drive: thirteen new networks a second, each heard for twenty seconds, and a phone that
        // takes twenty a second and waits five seconds between rounds. Nearly every network reaches it.
        using Big=lookout::PhoneNetworkFeed<2048>;
        auto f=std::make_unique<Big>();uint32_t c=0;Big::Ap a;
        constexpr unsigned perSecond=13,heardFor=20,seconds=600;
        uint32_t roundDoneAt=0;bool waiting=false;
        for(uint32_t t=1;t<=seconds;++t) {
            const uint32_t now=t*1000;
            f->beginPass(now);
            const uint32_t from=t>heardFor?(t-heardFor)*perSecond:0;
            for(uint32_t id=from;id<t*perSecond;++id){Big::Ap s{};s.mac[0]=2;s.mac[3]=uint8_t(id>>16);s.mac[4]=uint8_t(id>>8);s.mac[5]=uint8_t(id);s.channel=6;s.at=now;f->observe(s);}
            for(unsigned k=0;k<20;++k) {
                const uint32_t at=now+k*50;
                if(waiting){if(at-roundDoneAt<5000)continue;waiting=false;c=0;}
                if(f->next(c,a,at)<0){waiting=true;roundDoneAt=at;}
            }
        }
        const uint32_t made=seconds*perSecond;
        std::printf("feed drive: %u of %u networks reached the phone, %u lines\n",f->givenNew(),made,f->given());
        assert(f->givenNew()>=made*95/100);
    }

    lookout::NodeCoverageFallback coverage;
    constexpr uint32_t boot=0xfffffff0;
    coverage.start(boot);
    assert(!coverage.afterPass(boot+14999,false));
    assert(coverage.afterPass(boot+15000,false));
    assert(!coverage.afterPass(boot+25000,false)); // Local pass finished; allow nodes to rejoin.
    assert(!coverage.afterPass(boot+29999,false));
    assert(coverage.afterPass(boot+30000,false));
    assert(!coverage.afterPass(boot+40000,true));
    assert(!coverage.afterPass(boot+54999,true)); // Fresh off-channel report extends the meeting.
    assert(coverage.afterPass(boot+69999,false));
}
