// Who has a managing board's one radio (src/own_radio.h), and FIND's ear on it. A made-up product here
// moves a made-up radio as it is told, a pass a millisecond; nothing was heard and no board was asked.
#include "own_radio.h"
#include <cassert>
#include <cstdio>

using namespace lookout::ownradio;
namespace {
constexpr uint8_t meeting=1;
// The product's side: it goes where it is told, unless the radio will not go there.
struct Bench {
    explicit Bench(Limits limits={},uint32_t from=0):a(meeting,limits),now(from) {}
    Arbiter a;uint8_t where=meeting;uint32_t now;uint8_t forbidden=0;bool stuck=false;
    Want pass(const Ask& ask,uint32_t ms=1) {
        now+=ms;
        const Want w=a.step(ask,now,where);
        if(w.use==Use::Turn)where=0;                          // The guest has it.
        else if(where!=w.channel) {
            if(w.use==Use::Hold && w.channel==forbidden)a.refused(now);
            else if(w.use==Use::Meeting && stuck)a.notBack();
            else where=w.channel;
        }
        return w;
    }
    void run(const Ask& ask,uint32_t ms) {for(uint32_t i=0;i<ms;++i)pass(ask);}
};
void frameFrom(uint8_t* f,uint8_t control,const uint8_t from[6]) {
    std::memset(f,0,36);f[0]=control;std::memset(f+4,0xFF,6);std::memcpy(f+10,from,6);
}
}

int main() {
    // Nothing asked: the meeting channel, and nothing counted.
    {
        Bench b;b.run({},5000);
        const Counts& c=b.a.counts();
        assert(b.where==meeting && !b.a.away() && !c.turns && !c.holds && !c.awayMs && !c.longestMs);
    }
    // FIND holds a channel for as long as it is asked, and the time away is counted.
    {
        Bench b;Ask find;find.hold=6;
        b.run({},100);
        assert(b.pass(find).use==Use::Hold && b.where==6);
        b.run(find,2999);
        assert(b.where==6 && b.a.away() && b.a.use()==Use::Hold);
        b.run({},10);
        const Counts& c=b.a.counts();
        assert(b.where==meeting && !b.a.away() && c.holds==1 && c.turns==0 && c.awayMs==3000 && c.longestMs==3000);
        // Another target, another hold; one already held moves without coming back.
        find.hold=11;b.run(find,500);find.hold=3;b.run(find,500);b.run({},10);
        assert(c.holds==2 && c.awayMs==4000 && c.longestMs==3000 && b.where==meeting);
    }
    // What is on the meeting channel is found from there, and one whose channel is not known keeps the radio home.
    {
        Bench b;Ask find;find.hold=meeting;
        b.run(find,1000);assert(b.where==meeting && !b.a.counts().holds && !b.a.counts().awayMs);
        find.hold=0;b.run(find,1000);assert(b.where==meeting && !b.a.counts().holds);
    }
    // A radio with 2.4 GHz alone is never sent to 5 GHz: counted once for each asking. One with both goes.
    {
        Bench b;Ask find;find.hold=36;
        assert(!b.a.reaches(36) && b.a.reaches(13) && b.a.reaches(14) && !b.a.reaches(0));
        b.run(find,3000);
        assert(b.where==meeting && b.a.counts().beyond==1 && !b.a.counts().holds && !b.a.counts().awayMs);
        b.run({},10);find.hold=149;b.run(find,100);assert(b.a.counts().beyond==2);
        Limits both;both.highest=0;Bench c(both);
        find.hold=36;c.run(find,100);assert(c.where==36 && c.a.reaches(165) && c.a.counts().holds==1);
    }
    // A channel the radio will not go to: said, and not tried again for a while.
    {
        Bench b;b.forbidden=13;Ask find;find.hold=13;
        b.run(find,500);
        assert(b.where==meeting && b.a.counts().notReached==1 && !b.a.counts().holds && !b.a.counts().awayMs);
        b.run(find,1000);assert(b.a.counts().notReached==2);
        b.forbidden=0;b.run(find,1000);assert(b.where==13 && b.a.counts().holds==1);
    }
    // A sweep's turns: each no longer than its time, each followed by a rest twice as long, no less than the least.
    {
        Bench b;Ask sweep;sweep.turns=true;
        uint32_t longest=0,stretch=0,shortestRest=~0u,rest=0;bool was=false;
        for(uint32_t i=0;i<10000;++i) {
            b.pass(sweep);
            const bool away=b.where!=meeting;
            if(away){++stretch;if(!was && rest && i>100)shortestRest=std::min(shortestRest,rest);rest=0;}
            else {if(was)longest=std::max(longest,stretch);stretch=0;++rest;}
            was=away;
        }
        const Counts& c=b.a.counts();
        assert(longest>=40 && longest<=42 && shortestRest>=2*40 && shortestRest<=2*42+2);
        assert(c.turns>=75 && c.turns<=85 && c.holds==0);    // About 41 ms away in every 125.
        assert(c.awayMs>=c.turns*40-41 && c.awayMs<=c.turns*42 && c.longestMs<=42);
        b.run({},100);assert(b.where==meeting);
        // A short turn's rest is the least, not twice nothing.
        Limits brief;brief.turnMs=10;Bench s(brief);
        uint32_t turns=0;for(uint32_t i=0;i<1000;++i){s.pass(sweep);turns=s.a.counts().turns;}
        assert(turns>=12 && turns<=15);                      // 11 away and 60 at rest.
    }
    // A guest that keeps the radio past its time is told to give it back, and the time goes on being counted.
    {
        Bench b;Ask sweep;sweep.turns=true;
        Want w=b.pass(sweep);assert(w.use==Use::Turn);
        for(int i=0;i<200;++i){b.now+=1;w=b.a.step(sweep,b.now,0);}       // Still tuned elsewhere.
        assert(w.use==Use::Meeting && b.a.counts().awayMs>=199 && b.a.counts().turns==1);
        b.where=meeting;b.pass(sweep);assert(b.a.counts().longestMs>=200);
        // And its rest is the longest there is, not twice whatever it took.
        uint32_t waited=0;while(b.pass(sweep).use!=Use::Turn)++waited;
        assert(waited>=390 && waited<=410);
    }
    // FIND comes before a sweep, and takes the radio from one in the middle of a turn.
    {
        Bench b;Ask both;both.turns=true;
        assert(b.pass(both).use==Use::Turn && b.where==0);
        both.hold=6;
        assert(b.pass(both).use==Use::Hold && b.where==6);
        b.run(both,1000);assert(b.where==6 && b.a.counts().turns==1 && b.a.counts().holds==0);   // It never came home between them.
        both.hold=0;b.pass(both);assert(b.where==meeting);
        uint32_t waited=0;while(b.pass(both).use!=Use::Turn)++waited;
        assert(waited>=990 && waited<=1010);                 // The longest rest, after so long away.
    }
    // The board's own scan: a channel for as long as a beacon takes, then home for twice that; the channel given
    // is kept to its end; a sweep and FIND come before it; nothing asked, or kept, and it is home at once.
    {
        Bench b;Ask scan;scan.listen=6;
        assert(b.pass(scan).use==Use::Listen && b.where==6);
        scan.listen=7;uint32_t out=1;while(b.pass(scan).use==Use::Listen){assert(b.where==6);++out;}
        assert(out>=109 && out<=111 && b.where==meeting);
        uint32_t rest=0;while(b.pass(scan).use!=Use::Listen)++rest;
        assert(rest>=215 && rest<=225 && b.where==7);
        scan.listen=0;b.pass(scan);assert(b.where==meeting && b.a.counts().listens==2);   // Cut short, and home at once.
        b.run({},10);
        assert(!b.a.counts().turns && !b.a.counts().holds);
        b.run({},1000);scan.listen=3;b.pass(scan);assert(b.where==3);
        Ask both=scan;both.turns=true;assert(b.pass(both).use==Use::Meeting && b.where==meeting);
        while(b.pass(both).use!=Use::Turn){}
        b.run({},1000);b.pass(scan);assert(b.where==3);
        Ask find=scan;find.hold=11;assert(b.pass(find).use==Use::Hold && b.where==11);
        b.run({},1100);b.pass(scan);assert(b.where==3);
        Ask kept=scan;kept.kept=true;assert(b.pass(kept).use==Use::Meeting && b.where==meeting);
        // Its own channel, or one the radio has not got, is never left for.
        b.run({},1000);for(uint8_t c:{meeting,uint8_t(36)}){Ask no;no.listen=c;b.run(no,500);assert(b.where==meeting);}
        const uint32_t before=b.a.counts().notReached;b.pass(scan);b.a.refused(b.now);assert(b.a.counts().notReached==before+1);
    }
    // Kept: nothing is given, what was held comes back, and it is given again after.
    {
        Bench b;Ask find;find.hold=6;
        b.run(find,100);assert(b.where==6);
        find.kept=true;b.run(find,500);
        assert(b.where==meeting && b.a.counts().setAside==1 && b.a.counts().holds==1);
        Ask sweep;sweep.turns=true;sweep.kept=true;b.run(sweep,500);
        assert(b.where==meeting && b.a.counts().turns==0 && b.a.counts().setAside==1);       // One spell of being kept, counted once.
        find.kept=false;b.run(find,100);assert(b.where==6 && b.a.counts().holds==2);
        Ask nothing;nothing.kept=true;b.run(nothing,10);b.run(nothing,1000);assert(b.a.counts().setAside==1);   // Nothing asked: nothing set aside.
    }
    // A radio that will not come back is counted at each try, and the time away goes on.
    {
        Bench b;Ask find;find.hold=6;
        b.run(find,100);b.stuck=true;b.run({},50);
        assert(b.where==6 && b.a.counts().notBack==50 && b.a.away());
        b.stuck=false;b.run({},10);assert(b.where==meeting && b.a.counts().awayMs>=149 && b.a.counts().awayMs<=151);
    }
    // The clock going round changes nothing.
    {
        Bench b({},0xFFFFFF00u);Ask find;find.hold=6;
        b.run(find,1000);b.run({},10);
        assert(b.a.counts().awayMs==1000 && b.a.counts().holds==1);
        Ask sweep;sweep.turns=true;b.run(sweep,2000);
        assert(b.a.counts().turns>=8 && b.a.counts().turns<=14);    // After the longest rest.
    }

    // FIND's ear: only what the target sent, each with its strength and when.
    {
        Tap tap;uint8_t f[36];Tap::Heard h{};
        const uint8_t target[6]={0x02,0x00,0x5E,0x00,0x00,0x01},other[6]={0x02,0x00,0x5E,0x00,0x00,0x02};
        frameFrom(f,0x80,target);
        assert(!tap.on() && !tap.frame(f,36,-50,10) && !tap.next(h));          // Nothing is being found.
        tap.follow(target);
        assert(tap.on() && tap.frame(f,36,-50,10) && tap.next(h) && h.dbm==-50 && h.at==10 && h.steady && !tap.next(h));
        frameFrom(f,0x50,target);assert(tap.frame(f,36,-51,20) && tap.next(h) && h.steady);       // An answer to a probe.
        frameFrom(f,0x40,target);assert(tap.frame(f,36,-60,30) && tap.next(h) && !h.steady);      // Its own asking: not at one strength.
        frameFrom(f,0x88,target);assert(tap.frame(f,36,-61,40) && tap.next(h) && !h.steady && h.dbm==-61);   // Data.
        frameFrom(f,0xD4,target);assert(!tap.frame(f,36,-40,50));                                 // A control frame.
        frameFrom(f,0x80,other);assert(!tap.frame(f,36,-40,60) && !tap.next(h));
        frameFrom(f,0x80,target);assert(!tap.frame(f,23,-40,70) && !tap.frame(nullptr,36,-40,70)); // Too short to say who sent it.
        assert(tap.frames()==4 && !tap.dropped());
        // More than the ring holds before the page comes for them: the oldest are kept, the rest counted.
        for(uint32_t i=0;i<Tap::room+6;++i)assert(tap.frame(f,36,int8_t(-70),100+i));
        assert(tap.dropped()==6 && tap.frames()==4+Tap::room);
        std::size_t got=0;uint32_t first=0;while(tap.next(h)){if(!got)first=h.at;++got;}
        assert(got==Tap::room && first==100);
        // The same target again keeps what is waiting; another empties it.
        assert(tap.frame(f,36,-70,900));tap.follow(target);assert(tap.next(h) && h.at==900);
        assert(tap.frame(f,36,-70,901));tap.follow(other);assert(!tap.next(h));
        frameFrom(f,0x80,other);assert(tap.frame(f,36,-45,902));
        assert(tap.stop() && !tap.stop() && !tap.frame(f,36,-45,903));
    }
    std::puts("own radio: the meeting channel, a hold, a sweep's turns and rests, kept, refusals, counts and FIND's ear hold");
}
