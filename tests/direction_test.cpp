// The direction in FIND, from turns and signals made here. The body's shade is a model: how true
// the arrow is on a real street is for the board to show.
#include "direction.h"
#include "turn.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace lookout;

namespace {
std::mt19937 dice(11);
// The board held at any tilt, turning at `rate` degrees a second clockwise, with a drifting gyro.
Turn::Motion held(double tilt,double lean,double rate,const double drift[3],double shake=0) {
    const double up[3]={std::sin(tilt)*std::cos(lean),std::sin(tilt)*std::sin(lean),std::cos(tilt)};
    std::normal_distribution<double> n(0,shake);
    return {float(up[0]+n(dice)/50),float(up[1]+n(dice)/50),float(up[2]+n(dice)/50),float(-rate*up[0]+drift[0]+n(dice)),float(-rate*up[1]+drift[1]+n(dice)),float(-rate*up[2]+drift[2]+n(dice))};
}
double apart(double a,double b){double d=std::fmod(std::abs(a-b),360);return d>180?360-d:d;}
// Level from `source` while facing `way`: an open front, a shaded back, and fading.
int8_t level(double way,double source,double shade,double fade) {
    std::normal_distribution<double> n(0,fade);
    const double off=apart(way,source)/57.29578;
    return int8_t(std::lround(-62-shade*(off>1.2?std::min(1.0,(off-1.2)/1.0):0)+n(dice)));
}
}

int main() {
    const double drift[3]={1.8,-2.4,1.1};
    {   // In a hand that never rests the drift goes unmeasured and the angle creeps; begun with the drift of an
        // earlier rest it stays put, and a turn is still a turn.
        Turn bare,seeded;seeded.seed({float(drift[0]),float(drift[1]),float(drift[2])});uint32_t ms=1000;
        for(int i=0;i<3000;++i,ms+=20){const auto m=held(0.4,1.0,i%2?4.0:-4.0,drift,1.2);bare.add(m,ms);seeded.add(m,ms);}      // A minute of tremor.
        assert(!bare.rested() && std::abs(bare.angle())>20 && seeded.rested() && seeded.measured()==0 && std::abs(seeded.angle())<6);
        const double from=seeded.angle();
        for(double done=0;done<360;done+=60*0.02,ms+=20)seeded.add(held(0.4,1.0,60,drift,0.4),ms);
        assert(std::abs(seeded.angle()-from-360)<6);
        for(int i=0;i<60;++i,ms+=20)seeded.add(held(0.4,1.0,0,drift,0.1),ms);
        assert(seeded.measured()>=1);
    }
    // A quarter, a whole and two turns, both ways, at any tilt, after a second at rest.
    for(double tilt:{0.0,0.8,1.5,2.6})for(double lean:{0.0,2.0})for(double turn:{90.0,-90.0,360.0,-720.0}) {
        Turn t;uint32_t ms=1000;
        for(int i=0;i<60;++i,ms+=20)t.add(held(tilt,lean,0,drift,0.1),ms);
        assert(t.rested() && std::abs(t.angle())<1.5);
        const double from=t.angle(),rate=turn>0?60:-60;
        for(double done=0;std::abs(done)<std::abs(turn);done+=rate*0.02,ms+=20)t.add(held(tilt,lean,rate,drift,0.4),ms);
        assert(std::abs(t.angle()-from-turn)<6 && t.gaps()==0);
        // Uneven looks and one of 300 ms, as when the bus is busy, lose nothing.
        const double before=t.angle();uint32_t last=ms;
        for(int i=0;i<40;++i){last=ms;ms+=i==20?300:15+i%3*10;t.add(held(tilt,lean,45,drift,0.2),ms);}
        (void)last;assert(std::abs(t.angle()-before)>35 && t.gaps()==0);
        ms+=2000;t.add(held(tilt,lean,45,drift),ms);assert(t.gaps()==1);                       // Too long to bridge: not guessed.
    }
    // A minute at rest after the drift is known moves it less than three degrees.
    {Turn t;uint32_t ms=0;for(int i=0;i<3000;++i,ms+=20)t.add(held(0.6,0.3,0,drift,0.2),ms);assert(std::abs(t.angle())<3);}

    // A late reading gets the way faced when it was heard.
    {
        TurnLog log;float d=0;assert(!log.facing(5,d));
        for(uint32_t ms=1000;ms<=2000;ms+=20)log.add(float(ms-1000)/10,ms);
        assert(log.facing(1510,d) && std::abs(d-51)<0.1 && log.facing(2100,d) && d==100 && !log.facing(2400,d) && !log.facing(900,d));
    }

    // One slow turn finds the source wherever it is, with fading; the way back is from where one faces.
    int shown=0,near=0,runs=0;double worst=0;
    for(int source=0;source<360;source+=15)for(double fade:{1.0,3.0}) {
        Direction d;uint32_t ms=5000;
        for(double way=0;way<360;way+=4,ms+=100)d.add(float(way+37),level(way+37,source,12,fade),ms);
        const auto& r=d.solve(ms);++runs;
        assert(r.covered==int(Direction::sectors));
        if(r.known){++shown;const double off=apart(r.toward,source);worst=std::max(worst,off);near+=off<=20;}
    }
    std::printf("direction: one turn, %d of %d shown, %d within 20 degrees, worst %.0f\n",shown,runs,near,worst);
    assert(shown>=runs*9/10 && near>=shown*9/10 && worst<35);
    assert(Direction::from(90,90)==0 && Direction::from(0,90)==90 && Direction::from(350,10)==20 && Direction::from(-370,0)==10 && Direction::from(725,0)==355);

    // No shade is no direction; nor is half a turn; nor is hardly any signal.
    {
        int wrong=0;
        for(int run=0;run<200;++run){Direction d;uint32_t ms=0;for(int way=0;way<360;way+=4,ms+=100)d.add(float(way),level(way,90,0,3),ms);wrong+=d.solve(ms).known;}
        std::printf("direction: with nothing to find, %d of 200 turns showed one\n",wrong);
        assert(wrong<=10);
        Direction half;uint32_t ms=0;for(int way=0;way<180;way+=4,ms+=100)half.add(float(way),level(way,90,12,1),ms);
        assert(!half.solve(ms).known && half.result().covered==12);
        Direction none;assert(!none.solve(0).known && none.result().covered==0);
        none.add(0,0,0);none.add(0,-125,0);assert(none.solve(0).covered==0);
    }
    // Heard round the circle is what counts, not how many parts in a row: every other part of a whole turn is
    // enough to look, three quarters of a turn in a row is not, nor is a whole turn heard in a few places.
    {
        Direction spread;uint32_t ms=0;
        for(int lap=0;lap<3;++lap)for(int way=0;way<360;way+=30,ms+=400)spread.add(float(way+3),level(way+3,120,12,1),ms);
        const auto& r=spread.solve(ms);
        assert(r.covered==12 && r.gap==1 && r.round && r.known && apart(r.toward,120)<25);
        Direction most;ms=0;for(int way=0;way<280;way+=4,ms+=100)most.add(float(way),level(way,90,12,1),ms);
        assert(most.solve(ms).covered>=18 && most.result().gap>Direction::gapMost && !most.result().round && !most.result().known);
        Direction few;ms=0;for(int way=0;way<360;way+=45,ms+=400)few.add(float(way),level(way,90,12,1),ms);
        assert(few.solve(ms).covered==8 && !few.result().round && !few.result().known);
        Direction none;assert(none.solve(0).gap==int(Direction::sectors) && !none.result().round);
    }
    // RADAR's devices keep a turn longer. A network heard once in each part of a 50 s turn: FIND's fading has
    // let the start go by the end; RADAR's still has it. Neither shows a direction where there is none.
    {
        int quick=0,lasting=0,near=0,wrongQuick=0,wrongLasting=0;const int runs=300;
        for(int run=0;run<runs;++run)for(int shade:{12,0}) {
            Direction a,b;b.lasting(true);uint32_t ms=0;const int source=(run*37)%360;
            for(int way=0;way<360;way+=17,ms+=2400){const int8_t v=level(way,source,shade,3);a.add(float(way),v,ms);b.add(float(way),v,ms);}
            const bool ka=a.solve(ms).known,kb=b.solve(ms).known;
            if(shade){quick+=ka;lasting+=kb;if(kb)near+=apart(b.result().toward,source)<=30;}else{wrongQuick+=ka;wrongLasting+=kb;}
        }
        std::printf("direction: once a part, a 50 s turn: FIND's fading placed %d of %d, RADAR's %d (%d within 30 degrees); with nothing to find %d and %d\n",quick,runs,lasting,near,wrongQuick,wrongLasting);
        assert(lasting>=runs*8/10 && lasting>quick*3 && near>=lasting*98/100 && wrongLasting<=runs/50);
        // And it lets them go in the end: nothing of a turn is left 100 s on.
        Direction old;old.lasting(true);uint32_t ms=0;for(int way=0;way<360;way+=4,ms+=100)old.add(float(way),level(way,90,12,1),ms);
        assert(old.solve(ms).known && old.solve(ms+61000).covered>0 && old.solve(ms+Direction::lastingGoneMs+1000).covered==0);
    }
    // A network heard only from the front: the silence behind stands for a weak reading.
    {
        Direction d;uint32_t ms=0;
        for(int lap=0;lap<2;++lap)for(int way=0;way<360;way+=2,ms+=100){if(apart(way,200)<100)d.add(float(way),int8_t(-84+way%3),ms);d.silence(float(way),ms);}
        const auto& r=d.solve(ms);assert(r.known && apart(r.toward,200)<15);
        // One heard once in a while is not held against the way faced.
        Direction rare;ms=0;for(int way=0;way<360;way+=2,ms+=100){if(way%40==0)rare.add(float(way),-70,ms);rare.silence(float(way),ms);}
        assert(rare.solve(ms).covered<=9);
    }
    // Old readings fade and go: after a minute away it starts again.
    {
        Direction d;uint32_t ms=0;for(int way=0;way<360;way+=4,ms+=100)d.add(float(way),level(way,90,12,1),ms);
        assert(d.solve(ms).known);assert(!d.solve(ms+61000).known && d.result().covered==0);
        // It moved: the next turn says so.
        ms+=8000;for(int way=0;way<360;way+=4,ms+=100)d.add(float(way),level(way,270,12,1),ms);
        assert(d.solve(ms).known && apart(d.result().toward,270)<25);
    }
    // A Bluetooth device while Wi-Fi keeps taking the radio: heard in bursts, 300 ms of every 1,100. The time the
    // radio was away is not silence. Told so, the front stays as loud as it was heard; and untold too, since the
    // rhythm rule (five usual gaps) takes the turns for the rhythm they are. Before either, it was dragged down.
    {
        Direction told,untold;uint32_t ms=0;
        for(double way=0;way<720;way+=1.5,ms+=50) {
            const bool listening=ms%1100<300;
            if(listening && ms%100==0){const int8_t v=level(way,200,12,2);told.add(float(way),v,ms);untold.add(float(way),v,ms);}
            told.silence(float(way),ms,listening);untold.silence(float(way),ms);
        }
        const auto& r=told.solve(ms);const std::size_t front=Direction::sectorAt(200);
        std::printf("direction: heard in bursts, toward %d within %d; front %.0f dBm told, %.0f untold\n",r.toward,r.within,told.level(front,ms),untold.level(front,ms));
        assert(r.known && apart(r.toward,200)<20 && told.level(front,ms)>-66 && untold.level(front,ms)>-66);
    }
    // Standing still after the turn, facing it, the mark stays for as long as one stands: three minutes here.
    // Without the looks that say one is standing still it goes, as before; and it goes when what is heard changes.
    {
        const auto turnThen=[&](bool looks,int lower) {
            Direction d;uint32_t ms=0;
            for(int way=0;way<360;way+=4,ms+=100){d.add(float(way),level(way,90,12,1),ms);if(looks)d.silence(float(way),ms);}
            assert(d.solve(ms).known);
            for(int i=0;i<1800;++i,ms+=100){d.add(90,int8_t(level(90,90,12,1)-lower),ms);if(looks)d.silence(90,ms);if(i%10==0)d.solve(ms);}
            return d.solve(ms);
        };
        const auto stood=turnThen(true,0),unseen=turnThen(false,0),changed=turnThen(true,15);
        std::printf("direction: stood three minutes, known %d toward %d covered %d; unseen %d; changed %d\n",stood.known,stood.toward,stood.covered,unseen.known,changed.known);
        assert(stood.known && apart(stood.toward,90)<25 && stood.covered>=Direction::needSectors && !unseen.known && !changed.known);
    }
    // A Wi-Fi network heard about twice a second, unevenly and now and then twice together (a handheld, 2026-12-18: 8 to
    // 17 frames in 5 s). The gaps between frames are its rhythm, not silence: written down as silence they filled
    // the later half of the first circle with weak readings and the mark sat a quarter turn off.
    {
        Direction d;uint32_t ms=0,next=0,seed=7;
        for(double way=360;way>-360;way-=0.6,ms+=50) {              // A circle to the left, and on round again.
            if(ms>=next) {
                d.add(float(way),level(way,0,10,1),ms);
                seed=seed*1103515245u+12345u;const uint32_t pick=(seed>>16)%10;
                next=ms+(pick==0?50:pick<4?250:pick<8?500:1100);
            }
            d.silence(float(way),ms);
        }
        const auto& r=d.solve(ms);
        std::printf("direction: heard twice a second, toward %d within %d swing %d; %lu readings, %lu silences\n",r.toward,r.within,r.swingDb,
                    static_cast<unsigned long>(d.readings()),static_cast<unsigned long>(d.silences()));
        assert(r.known && apart(r.toward,0)<20 && d.silences()*10<=d.readings());
    }
    std::puts("direction: turns at any tilt, drift, late readings, the fit, silence, bursts, a slow rhythm, standing still and fading hold");
}
