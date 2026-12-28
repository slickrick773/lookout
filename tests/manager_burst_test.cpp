// The bursts of raw samples behind SPECTRUM (src/manager_burst.h), on the desk: when one is due, what the radio
// left of the marker, and which band a made-up tone is loudest in. No radio: every sample
// is made up.
#include "manager_burst.h"
#include "manager_spectrum_turn.h"
#include "own_radio.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
using namespace lookout::manager;
namespace {
uint32_t word(int re,int im) {return (static_cast<uint32_t>(re)&0x3FFu)<<10 | (static_cast<uint32_t>(im)&0x3FFu);}
}
int main() {
    {   // Ten a second: one at once, then one each tenth of a second, and none owed for time gone by.
        burst::Pace p(10);
        assert(p.periodUs()==100000);
        assert(p.due(5000) && !p.due(5001) && !p.due(104999) && p.due(105000));
        assert(p.due(1000000) && !p.due(1050000) && p.due(1100000));    // A long gap: one burst, not nine.
        p.rest();assert(p.due(1100001));                                // Switched on again: at once.
        p.rate(0);assert(p.rate()==1);p.rate(5000);assert(p.rate()==burst::rateMost && p.periodUs()==10000);
        unsigned taken=0;burst::Pace q(10);
        for(int64_t us=0;us<10000000;us+=1000)taken+=q.due(us);         // Asked every millisecond for ten seconds.
        assert(taken==100);
    }
    {   // Unfinished bursts: the third in a row is the last, and a finished one begins the count again.
        burst::Patience p;
        assert(!p.spent(true) && !p.spent(false) && !p.spent(false) && p.row()==2);
        assert(!p.spent(true) && p.row()==0);                           // One finished between: not in a row.
        assert(!p.spent(false) && !p.spent(false) && p.spent(false) && p.row()==burst::unfinishedMost);
        p.rest();assert(!p.spent(false) && !p.spent(false) && p.spent(false));   // Switched on again: three more.
    }
    {   // The marker: a whole burst, one with holes, and words written where none should be.
        std::vector<uint32_t> kept(4096,burst::marker);
        for(int i=0;i<512;++i)kept[i]=word(i%7,-(i%5));
        burst::Left left=burst::look(kept.data(),512,4096);
        assert(!left.inside && !left.outside);
        kept[100]=kept[511]=burst::marker;
        left=burst::look(kept.data(),512,4096);
        assert(left.inside==2 && !left.outside);
        kept[512]=1;kept[4095]=2;
        left=burst::look(kept.data(),512,4096,false);
        assert(left.inside==2 && left.outside==2 && kept[512]==1);      // Not mended: still there.
        left=burst::look(kept.data(),512,4096);
        assert(left.outside==2 && kept[512]==burst::marker && kept[4095]==burst::marker);
        assert(burst::look(kept.data(),512,4096).outside==0);           // Each counted once.
        assert(burst::look(kept.data(),512,100).inside==0);             // No more looked at than is kept.
        std::vector<uint32_t> none(600,burst::marker);
        assert(burst::look(none.data(),512,600).inside==512);           // Nothing written at all.
    }
    {   // The sweep's plans.
        static_assert(burst::plan(7,9).count==7 && burst::plan(13,6).count==13 && burst::plan(13,6).edgeMHz==6 && burst::plan(7,99).edgeMHz==9 && burst::plan(5,0).count==7 && burst::plan(5,0).edgeMHz==5);
    }
    {   // A burst's shape from the page's own transform: the middle 4 MHz over what lies more than 5 MHz out, narrow when more than 8 dB up.
        namespace sp=lookout::spectrum;
        auto t=std::make_unique<sp::Transform>();
        unsigned seed=5;const auto dice=[&]{seed=seed*1103515245u+12345u;return int((seed>>16)%41)-20;};
        // `tones` each side of `at` MHz from the centre, 0.3 MHz apart, each `size` tall, over noise.
        const auto made=[&](int tones,double at,double size) {
            std::vector<uint32_t> w(512);
            for(int i=0;i<512;++i) {
                double re=dice(),im=dice();
                for(int tone=-tones;tone<=tones && tones>=0;++tone){const double a=2.0*3.14159265358979*(at+tone*0.3+0.1)*i/20.0+tone;re+=size*std::cos(a);im+=size*std::sin(a);}
                w[std::size_t(i)]=word(int(std::lround(re)),int(std::lround(im)));
            }
            t->run([&](std::size_t k,int& re,int& im){burst::sample(w[k],re,im);});
            return burst::shape(*t);
        };
        // Noise alone is not narrow; a hump of tones about the centre is; the same far fainter is not.
        {const auto s=made(-1,0,0);assert(!s.narrow && std::abs(s.tenths)<40);}
        {const auto s=made(6,0,20);assert(s.narrow && s.tenths>150);}
        {const auto s=made(6,0,3);assert(!s.narrow);}
        // A network over the whole 20 MHz is not narrow, nor a thing more than 5 MHz out, which reads under 0;
        // what lies between 2 and 5 MHz out is in neither.
        {const auto s=made(32,0,6);assert(!s.narrow && std::abs(s.tenths)<40);}
        {const auto s=made(3,7,40);assert(!s.narrow && s.tenths<-100);}
        {const auto s=made(2,3.5,40);assert(!s.narrow && std::abs(s.tenths)<40);}
        // The receiver's own leak at the very centre alone is not a hump: those bins are left out, as the sweep leaves them out.
        {std::vector<uint32_t> w(512);for(int i=0;i<512;++i)w[std::size_t(i)]=word(200+dice(),-150+dice());
         t->run([&](std::size_t k,int& re,int& im){burst::sample(w[k],re,im);});assert(!burst::shape(*t).narrow);}
        // Nothing at all.
        {t->run([](std::size_t,int& re,int& im){re=im=0;});const auto s=burst::shape(*t);assert(s.tenths==0 && !s.narrow);}
    }
    {   // Where a sweep steps on a radio tuned to channels alone: every other channel, or all thirteen.
        namespace sp=lookout::spectrum;
        static_assert(burst::channelOf(2412)==1 && burst::channelOf(2437)==6 && burst::channelOf(2472)==13);
        auto w=std::make_unique<sp::Sweep>(0);
        w->plan(burst::planOdd);
        assert(w->stepCount()==7 && w->centerAt(0)==2412 && w->centerAt(1)==2422 && w->centerAt(6)==2472);
        for(std::size_t i=0;i<w->stepCount();++i)assert(burst::channelOf(w->centerAt(i))==1+2*i);
        w->plan(burst::planAll);
        assert(w->stepCount()==13 && w->stepCount()<=burst::stepsMost);
        for(std::size_t i=0;i<w->stepCount();++i)assert(burst::channelOf(w->centerAt(i))==1+i);
        // Sweeps a second and bursts a channel, kept within their limits.
        assert(burst::sweepRate(0)==1 && burst::sweepRate(2)==2 && burst::sweepRate(10)==10 && burst::sweepRate(100)==burst::sweepRateMost);
        assert(burst::sweepEach(0)==1 && burst::sweepEach(2)==2 && burst::sweepEach(9)==burst::eachMost && burst::eachUnlessSaid==4);
        // Cut short: what is still to do must fit in what is left of the turn.
        assert(burst::fits(0,40000,40000) && !burst::fits(0,40001,40000) && burst::fits(37000,3000,40000) && !burst::fits(37001,3000,40000));
        assert(!burst::fits(40000,0,40000) && !burst::fits(50000,1,40000) && burst::fits(39999,0,40000));
        // A turn of 40 ms, by the room the board leaves (1 ms a move, 1.2 ms a burst, the move back): every step of
        // the seven with four bursts and a 2 ms wait, at the 3.2 ms a step is thought to take; of the thirteen, ten,
        // and the sweep goes on in the next turn.
        const auto held=[](unsigned count,uint32_t settle,uint32_t each,uint32_t stepUs) {
            uint32_t gone=0;unsigned steps=0;
            while(steps<count && burst::fits(gone,1000+settle+each*1200+1000,40000)){gone+=stepUs;++steps;}
            return steps;
        };
        assert(held(7,2000,4,3200)==7 && held(13,2000,4,3200)==10 && held(13,0,4,1200)==13 && held(7,9999,8,11800)==2);
    }
    {   // A sample's two parts, and a tone's band: 20 MS/s over 32 bands is 625 kHz a band, the middle at band 16.
        int re,im;burst::sample(word(-512,511),re,im);assert(re==-512 && im==511);
        burst::sample(word(-1,0)|0xFFF00000u,re,im);assert(re==-1 && im==0);       // The top twelve bits are not the sample's.
        auto bands=std::make_unique<burst::Bands>();bands->begin();
        assert(bands->peak()==-1);
        const auto tone=[](double mhz) {
            std::vector<uint32_t> w(512);
            for(int i=0;i<512;++i) {
                const double a=2.0*3.14159265358979*mhz*i/20.0;
                w[i]=word(static_cast<int>(std::lround(300*std::cos(a)))+20,static_cast<int>(std::lround(300*std::sin(a)))-20);   // A steady offset too: taken off.
            }
            return w;
        };
        const struct {double mhz;int band;} cases[]={{-9.8,0},{-5.0,8},{0.4,16},{3.0,20},{9.9,31}};
        for(const auto& c:cases){bands->clear();const auto w=tone(c.mhz);bands->add(w.data(),512);assert(bands->peak()==c.band);}
        bands->clear();assert(bands->peak()==-1 && !bands->added);
        {const auto quiet=tone(-5.0);const auto loud=tone(3.0);          // The loudest over several bursts.
         std::vector<uint32_t> small(512);for(int i=0;i<512;++i){int r,m;burst::sample(quiet[i],r,m);small[i]=word(r/10,m/10);}
         bands->add(small.data(),512);bands->add(loud.data(),512);bands->add(small.data(),512);assert(bands->added==3 && bands->peak()==20);}
    }
    {   // The fine bins: 128 across the span, a tone in its own, and no hole in the middle where the mean is taken off.
        auto bands=std::make_unique<burst::Bands>();bands->begin();
        std::vector<uint32_t> w(512);
        for(int i=0;i<512;++i){const double a=2.0*3.14159265358979*3.0*i/20.0;w[i]=word(int(std::lround(300*std::cos(a))),int(std::lround(300*std::sin(a))));}
        bands->add(w.data(),512);
        int best=0;for(int i=1;i<128;++i)if(bands->fine[i]>bands->fine[best])best=i;
        assert(best==64+int(3.0/0.15625));                                       // 3 MHz over the middle, 156.25 kHz a bin.
        unsigned seed=7;const auto dice=[&]{seed=seed*1103515245u+12345u;return int((seed>>16)%201)-100;};
        float sum[128]{};
        for(int n=0;n<200;++n){for(auto& x:w)x=word(dice()+30,dice()-30);bands->clear();bands->add(w.data(),512);for(int i=0;i<128;++i)sum[i]+=bands->fine[i];}
        float mean=0;for(const float v:sum)mean+=v/128;
        for(int i=0;i<128;++i)assert(sum[i]>mean*0.7f && sum[i]<mean*1.4f);       // Noise with an offset: flat, the middle too.
    }
    // THE SWEEP AND THE ARBITER (burst::Guest, burst::Share, against the board's real arbiter, driven as the
    // firmware's loop drives them: the arbiter's step, then SPECTRUM's, then the sweep's).
    namespace own=lookout::ownradio;namespace energy=lookout::manager::energy;
    struct Loop {
        own::Arbiter arbiter{1};burst::Guest guest;burst::Share share;energy::Taker taker;
        bool readingBusy=false,readingGuest=false,readingUp=false,sweeping=false,handed=false;
        uint32_t readingUntil=0,sweepUntil=0,now=0,readings=0,sweeps=0,both=0;
        // One pass. `wantReadings`, `wantSweep`: what each guest wants. `taskDoes`: the sweep's task makes a sweep
        // of a turn it is handed; without, it finds nothing to do and says so.
        void pass(uint32_t ms,bool wantReadings,bool wantSweep,bool taskDoes=true,uint32_t sweepMs=2,uint32_t readingMs=36) {
            now+=ms;
            // The tasks, between passes.
            bool over=false,unused=false;
            if(handed){handed=false;if(taskDoes){sweeping=true;sweepUntil=now-ms+sweepMs;}else unused=true;}
            if(sweeping && now>=sweepUntil){sweeping=false;over=true;++sweeps;}
            if(readingBusy && now>=readingUntil)readingBusy=false;
            // ownradio::step.
            guest.unused(unused);
            own::Ask ask;const bool asks=guest.asks();ask.turns=asks || wantReadings;
            const bool away=readingGuest || guest.busy();
            both+=readingGuest && guest.busy();
            const own::Want want=arbiter.step(ask,now,away?0:1);
            bool turn=want.use==own::Use::Turn;
            const bool mine=share.second(turn,wantReadings);
            if(mine)turn=false;
            // SPECTRUM's.
            if(!readingBusy)readingGuest=false;
            if(taker.step(true,wantReadings,turn,readingBusy,readingUp)==energy::Taker::Do::Pass){readingBusy=readingGuest=readingUp=true;readingUntil=now+readingMs;++readings;}
            // The sweep's.
            const bool may=!wantReadings && !readingGuest;
            if(guest.step(wantSweep,mine,may,over))handed=true;
        }
    };
    {   // Nothing wanted: nothing asked, nothing counted.
        Loop l;for(int i=0;i<5000;++i)l.pass(2,false,false);
        const auto& c=l.arbiter.counts();
        assert(!c.turns && !c.holds && !c.awayMs && !l.guest.counts().taken && !l.guest.counts().lapsed && !l.guest.busy());
    }
    {   // The sweep alone, wanted at every pass: as many turns as sweeps, each a few ms, a rest of 60 ms between.
        for(const uint32_t loopMs:{1u,3u,10u,25u}) {
            Loop l;for(uint32_t t=0;t<20000;t+=loopMs)l.pass(loopMs,false,true);
            const auto& c=l.arbiter.counts();
            assert(l.sweeps>100 && l.guest.counts().taken>=l.sweeps && l.guest.counts().taken<=l.sweeps+1);
            assert(c.turns+c.holds>=l.sweeps-1 && c.turns+c.holds<=l.sweeps+1 && c.longestMs<=2+2*loopMs && !l.guest.counts().unused && !l.guest.counts().lapsed);
            assert(l.sweeps<=20000/(60+loopMs)+1);                              // Never closer than the arbiter's rest.
        }
    }
    {   // A guest that stops wanting turns: from then on the arbiter is asked nothing and its counts stand still.
        Loop l;for(int i=0;i<3000;++i)l.pass(2,false,true);
        for(int i=0;i<20;++i)l.pass(2,false,false);                             // The sweep in hand ends.
        const own::Counts then=l.arbiter.counts();const uint32_t sweeps=l.sweeps;
        assert(then.turns>10 && !l.guest.busy());
        for(int i=0;i<10000;++i){l.pass(2,false,false);assert(!l.arbiter.away());}
        const auto& c=l.arbiter.counts();
        assert(c.turns==then.turns && c.holds==then.holds && c.awayMs==then.awayMs && c.longestMs==then.longestMs && l.sweeps==sweeps);
    }
    {   // A turn given and not taken: the sweep is no longer wanted at the pass the arbiter gives it. Nothing is
        // counted as a turn or as time away, and the guest says once that it let one go.
        Loop l;
        l.pass(2,false,true);                                                    // Wanted: asked at the next pass.
        l.pass(2,false,false);                                                   // Given at this one, and no longer wanted.
        for(int i=0;i<1000;++i)l.pass(2,false,false);
        const auto& c=l.arbiter.counts();
        assert(l.guest.counts().lapsed==1 && !l.guest.counts().taken && !c.turns && !c.holds && !c.awayMs && !l.sweeps);
    }
    {   // A turn taken that the task does nothing with: handed back before the arbiter hears the radio left.
        Loop l;for(int i=0;i<3000;++i){l.pass(2,false,true,false);assert(!l.arbiter.away());}
        const auto& c=l.arbiter.counts();
        assert(l.guest.counts().taken>10 && l.guest.counts().unused==l.guest.counts().taken && !c.turns && !c.holds && !c.awayMs && !l.sweeps);
    }
    {   // Two guests on one arbiter, both wanting: SPECTRUM's readings come first, the radio is never two guests'
        // at once, and the arbiter counts what was taken and no more.
        for(const uint32_t loopMs:{1u,5u,12u}) {
            Loop l;for(uint32_t t=0;t<30000;t+=loopMs)l.pass(loopMs,true,true);
            const auto& c=l.arbiter.counts();
            assert(l.readings>50 && !l.sweeps && !l.guest.counts().taken && !l.both);
            assert(c.turns+c.holds==l.readings || c.turns+c.holds+1==l.readings);
            // SPECTRUM left: the sweep has the turns from then, and the readings none.
            const uint32_t readings=l.readings;
            for(uint32_t t=0;t<30000;t+=loopMs)l.pass(loopMs,false,true);
            assert(l.sweeps>50 && l.readings==readings && !l.both);
            const uint32_t all=l.readings+l.sweeps;
            assert(c.turns+c.holds>=all-1 && c.turns+c.holds<=all+1);
            // And back: a sweep in hand ends, and then only readings are taken.
            const uint32_t sweeps=l.sweeps;
            for(uint32_t t=0;t<10000;t+=loopMs)l.pass(loopMs,true,true);
            assert(l.sweeps<=sweeps+1 && l.readings>readings+10 && !l.both);
        }
    }
    {   // Whose a turn is: settled when it is given, and kept to its end.
        burst::Share s;
        assert(!s.second(false,false) && s.second(true,false) && s.second(true,true) && !s.second(false,true));   // The sweep's, though SPECTRUM asked meanwhile.
        assert(!s.second(true,true) && !s.second(true,false) && !s.second(false,false) && s.second(true,false));  // SPECTRUM's, though it left meanwhile.
    }
    {   // The rooms (burst::Rooms): had while the page is open or the cable's sweeps are asked, and freed only
        // once the task has let go.
        using R=burst::Rooms;using Do=R::Do;
        const auto now=[](bool page,bool cable=false,bool turn=false,bool holds=false,bool painting=false,bool away=false) {
            R::Now n;n.page=page;n.cable=cable;n.turn=turn;n.taskHolds=holds;n.painting=painting;n.away=away;return n;
        };
        {   // Opened, taken, left, given back: and never in the step that finds them unwanted.
            R r;
            assert(r.step(now(false))==Do::Nothing && !r.had() && !r.lent());
            assert(r.step(now(true))==Do::Take && !r.had() && !r.lent());       // Not lent until they are there.
            assert(r.step(now(true))==Do::Nothing);                             // took() not yet said: not asked twice.
            r.took(true);
            assert(r.had() && r.lent() && r.counts().takes==1);
            assert(r.step(now(true,false,true,true))==Do::Nothing && r.lent());
            assert(r.step(now(false))==Do::Nothing && r.had() && !r.lent());    // Left, the task idle: said first, freed after.
            assert(r.step(now(false))==Do::Give && !r.had() && !r.lent() && r.counts().gives==1);
            assert(r.step(now(false))==Do::Nothing);
        }
        {   // Left in the middle of a turn: not freed while the turn is in hand, nor while the task holds, nor
            // under a frame; freed at the first pass with none of them.
            R r;r.step(now(true));r.took(true);
            assert(r.step(now(false,false,true,true))==Do::Nothing && r.had() && !r.lent());
            for(int i=0;i<50;++i)assert(r.step(now(false,false,true,true))==Do::Nothing);
            assert(r.step(now(false,false,false,true))==Do::Nothing);           // The turn over, the arithmetic not.
            assert(r.step(now(false,false,true,false))==Do::Nothing);
            assert(r.step(now(false,false,false,false,true))==Do::Nothing);
            assert(r.had() && r.counts().gives==0);
            assert(r.step(now(false))==Do::Give && !r.had());
        }
        {   // Opened again at once: before they were freed they are lent again as they are, nothing freed or taken.
            R r;r.step(now(true));r.took(true);
            assert(r.step(now(false,false,true,true))==Do::Nothing && !r.lent());
            assert(r.step(now(true,false,true,true))==Do::Nothing && r.had() && r.lent());
            assert(r.counts().takes==1 && r.counts().gives==0);
            // Left once more: again a step that only says so, though the task's word reads idle.
            assert(r.step(now(false))==Do::Nothing && !r.lent() && r.step(now(false))==Do::Give);
            // And opened in the pass after they were freed: a clean give, then a take.
            assert(r.step(now(true))==Do::Take);r.took(true);
            assert(r.lent() && r.counts().takes==2 && r.counts().gives==1);
        }
        {   // Refused: said, counted, and not tried at every pass. Tried when the page is opened anew.
            R r;
            assert(r.step(now(true))==Do::Take);r.took(false);
            assert(!r.had() && !r.lent() && r.refused() && r.counts().refused==1 && r.counts().takes==0);
            for(int i=0;i<100;++i)assert(r.step(now(true))==Do::Nothing);
            assert(r.step(now(false))==Do::Nothing && r.step(now(false))==Do::Nothing);
            assert(r.step(now(true))==Do::Take && !r.refused());r.took(true);
            assert(r.lent() && r.counts().refused==1 && r.counts().takes==1);
        }
        {   // Not taken under a frame, in a turn, or with the radio away: at the first pass with none of them.
            R r;
            assert(r.step(now(true,false,false,false,true))==Do::Nothing && r.step(now(true,false,false,false,false,true))==Do::Nothing);
            assert(r.step(now(true,false,true))==Do::Nothing && !r.refused());
            assert(r.step(now(true))==Do::Take);
        }
        {   // The cable's sweeps with the page shut: taken, kept while asked, given back when switched off.
            R r;
            assert(r.step(now(false,true))==Do::Take);r.took(true);
            for(int i=0;i<20;++i)assert(r.step(now(false,true,i%2==0,true))==Do::Nothing && r.lent());
            assert(r.step(now(false,false,false,true))==Do::Nothing && !r.lent());
            assert(r.step(now(false,false,false,true))==Do::Nothing && r.step(now(false))==Do::Give);
            // Refused for the cable, then the page opened: a new asking, tried again.
            R q;
            assert(q.step(now(false,true))==Do::Take);q.took(false);
            assert(q.step(now(false,true))==Do::Nothing && q.step(now(true,true))==Do::Take);
        }
        {   // The page opened while the cable's sweeps hold the rooms: they are there already. Left with the
            // cable still asking: kept. The cable switched off after: given.
            R r;r.step(now(false,true));r.took(true);
            assert(r.step(now(true,true))==Do::Nothing && r.lent() && r.counts().takes==1);
            assert(r.step(now(false,true,true,true))==Do::Nothing && r.lent());
            assert(r.step(now(false,false))==Do::Nothing && !r.lent() && r.step(now(false))==Do::Give);
            assert(r.counts().takes==1 && r.counts().gives==1 && r.counts().refused==0);
        }
        {   // The two words between the tasks, every order of them: the loop says "lent no more" and later reads
            // the task's word; the task says it holds and then reads "lent". Whatever the order of those four,
            // the task never goes on to use a room in the round the loop frees it.
            // Orders of L1 (loop: lent=false), L2 (loop: reads holds), T1 (task: holds=true), T2 (task: reads lent).
            const char* orders[]={"LlTt","LTlt","LTtl","TLlt","TLtl","TtLl"};   // L=L1 l=L2 T=T1 t=T2; L before l, T before t.
            for(const char* order:orders) {
                bool lent=true,holds=false,loopSaw=true,taskSaw=false;
                for(const char* at=order;*at;++at) {
                    if(*at=='L')lent=false;else if(*at=='l')loopSaw=holds;
                    else if(*at=='T')holds=true;else {taskSaw=lent;if(!taskSaw)holds=false;}
                }
                const bool frees=!loopSaw,uses=taskSaw;
                assert(!(frees && uses));
            }
        }
    }
    std::puts("manager burst: all tests passed");
    return 0;
}
