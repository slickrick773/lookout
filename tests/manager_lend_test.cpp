// A node lent to a board that manages (src/manager_lend.h, src/node_lend.h): which node is chosen, then one
// made-up node and one made-up board a millisecond at a time, every word between them passed as the frame it
// would be on the air. Nothing was heard and no board was asked: the addresses and strengths are made up.
#include "finder.h"
#include "spectrum_sweep.h"
#include "manager_lend.h"
#include "node_lend.h"
#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>

using namespace lookout;
namespace link=skateboard::core::nodelink;
using lend::State;
using lend::End;
using Do=lend::Sitter::Do;

namespace {
const uint8_t nodeId[3]{0x0A,0x0B,0x0C},otherId[3]{0x0A,0x0B,0x0D},thirdId[3]{0x0A,0x0B,0x0E};
const uint8_t target[6]{0x02,0xA0,0x10,0x20,0x30,0x40},stranger[6]{0x02,0xA0,0x10,0x20,0x30,0x41};
constexpr uint8_t network=0;

lend::Candidate candidate(const uint8_t id[3],uint16_t build=lend::firstBuild,int8_t signal=-50,uint8_t radio=link::radioBefore) {
    lend::Candidate c;std::memcpy(c.id,id,3);c.build=build;c.radio=radio;c.live=true;c.signal=signal;return c;
}
lend::Want find(uint8_t channel,const uint8_t* whom=target) {
    lend::Want w;w.purpose=link::LendFind;w.channel=channel;std::memcpy(w.target,whom,6);return w;
}
// A frame as a radio hands it over: its first byte, then who sent it in the second address.
void frameFrom(uint8_t* f,uint8_t control,const uint8_t from[6]) {
    std::memset(f,0,36);f[0]=control;std::memset(f+4,0xFF,6);std::memcpy(f+10,from,6);
}

// One node and one board, and the air between them. A millisecond a pass. The node does what its firmware
// would: sits where it is told and hears the target's beacons there, visits, says its Hello, says what came of
// the asking and what it heard, and takes the board's word at the end of the visit.
struct Bench {
    explicit Bench(lend::Limits limits={}):board(limits) {}
    lend::Manager board;lend::Sitter node;lend::Has has;
    Finder finder;                                       // FIND's own arithmetic, fed by the board.
    uint32_t now=1000;
    bool boardUp=true;                                   // The board is there to answer a Hello.
    bool airUp=true;                                     // The node's frames reach the board.
    bool deafNode=false;                                 // The node's firmware is from before the frame: it refuses a Lend.
    uint8_t where=link::reportChannel;                   // Where the node's radio is.
    uint8_t targetOn=149;int8_t targetDbm=-60;uint32_t beaconEveryMs=100;   // The thing being found.
    uint32_t visits=0,roundVisits=0,lendsHeard=0,satMs=0,readingsTaken=0,lastReadingAt=0;
    uint32_t nextRoundVisit=0;std::vector<uint8_t> lentSaid;
    uint32_t lastRoundAt=0;bool everRound=false;

    void visit() {
        ++visits;where=link::reportChannel;
        uint8_t frame[link::maxFrame];
        // What came of the asking, and what was heard: said before the board's word of this visit is taken.
        link::LentNow says;
        if(node.toSay(says)) {
            const std::size_t n=link::writeLent(frame,sizeof frame,network,nodeId,says);assert(n==link::lentSize);
            if(airUp && boardUp) {
                link::Header h;link::LentNow got;assert(link::read(frame,n,network,h) && h.kind==link::Lent && link::readLent(frame,n,got));
                board.lent(h.node,got,now);lentSaid.push_back(got.state);
            }
            node.said(airUp && boardUp);
        }
        if(const std::size_t n=node.write(frame,sizeof frame,network,nodeId,now)) {
            assert(n<=link::maxFrame);
            if(airUp && boardUp) {
                link::Header h;assert(link::read(frame,n,network,h) && h.kind==link::Readings);
                link::ReadingsReader reader;assert(reader.begin(frame,n));
                board.readings(h.node,reader,now,[&](int8_t dbm,uint32_t at,bool){finder.add(dbm,at);++readingsTaken;lastReadingAt=at;});
            }
        }
        // The board's answer to the Hello, heard in the moment the node waits.
        link::LendAsk say;
        if(boardUp && airUp && board.hello(nodeId,now,say)) {
            const std::size_t n=link::writeLend(frame,sizeof frame,network,nodeId,say);assert(n==link::lendSize);
            link::LendAsk heard;assert(link::readLend(frame,n,heard));
            if(!deafNode){node.asked(heard,has,now);++lendsHeard;}
        }
        now+=80;                                         // A visit's length.
        node.visited(now);
    }
    void pass() {
        ++now;
        if(boardUp)board.step(now);
        const lend::Sitter::Now todo=node.step(now);
        if(todo.what==Do::Sit) {
            where=todo.channel;++satMs;node.listened(1);
            if(where==targetOn && now%beaconEveryMs==0) {
                uint8_t f[36];frameFrom(f,0x80,target);assert(node.frame(f,sizeof f,targetDbm,now));
                frameFrom(f,0x80,stranger);assert(!node.frame(f,sizeof f,-30,now));
            }
        } else if(todo.what==Do::Visit)visit();
        else {                                            // The round: a visit every 2.2 s, as measured of a node on a board.
            lastRoundAt=now;everRound=true;
            if(static_cast<int32_t>(now-nextRoundVisit)>=0){++roundVisits;visit();nextRoundVisit=now+2200;}
        }
    }
    void run(uint32_t ms) {const uint32_t until=now+ms;while(static_cast<int32_t>(until-now)>0)pass();}
    bool want(uint8_t channel) {const lend::Candidate c[2]={candidate(nodeId),candidate(otherId)};return board.want(find(channel),c,2,now);}
};
}

int main() {
    // Which node. None of one alone: a node must be left sweeping.
    {
        lend::Candidate c[4]={candidate(nodeId)};
        assert(lend::pick(c,1,149)==lend::none && lend::pick(c,1,149,0)==0);
        // Of two the louder; one that heard the target before a louder one that did not.
        c[1]=candidate(otherId,lend::firstBuild,-40);
        assert(lend::pick(c,2,149)==1);
        c[0].heardTarget=true;assert(lend::pick(c,2,149)==0);c[0].heardTarget=false;
        // Not one from before the frame, one listening for Bluetooth, one being updated, or one passed over.
        c[1].build=lend::firstBuild-1;assert(lend::pick(c,2,149)==0);c[1].build=lend::firstBuild;
        c[1].busy=true;assert(lend::pick(c,2,149)==0);c[1].busy=false;
        c[1].stranger=true;assert(lend::pick(c,2,149)==0);c[1].stranger=false;     // Nor one without this board's key, when it has one.
        assert(lend::pick(c,2,149,1,otherId)==0);
        c[1].bluetooth=true;assert(lend::pick(c,2,149)==lend::none);              // And a Bluetooth node is not one left sweeping.
        c[2]=candidate(thirdId,lend::firstBuild,-70);assert(lend::pick(c,3,149)==0);
        c[1].bluetooth=false;
        // A radio without 5 GHz is not lent for a 5 GHz channel, and is for 2.4.
        c[1].radio=link::Wifi24Ghz|link::BluetoothLe;
        assert(lend::pick(c,3,149)==0 && lend::pick(c,3,6)==1);
        // A node not heard to say how loud it is counts as the quietest; a dead one not at all.
        c[0].signal=0;assert(lend::pick(c,3,149)==2);
        c[2].live=false;assert(lend::pick(c,3,149)==0);
        c[0].live=false;assert(lend::pick(c,3,149)==lend::none);
    }
    // Asked, lent, readings arriving, given back.
    {
        Bench b;
        b.run(3000);
        assert(b.board.state()==State::Idle && b.roundVisits>=1 && !b.node.lent() && !b.lendsHeard);
        assert(b.want(149) && b.board.state()==State::Asking && b.board.lentTo(nodeId) && !b.board.lentTo(otherId));
        assert(b.want(149) && b.board.counts().askings==1);                       // The same thing wanted again is the same asking.
        b.run(2300);                                                              // Its next visit, in the round, is when it hears.
        assert(b.node.lent() && b.node.counts().taken==1 && b.lendsHeard>=1);
        b.run(700);                                                               // A sit and a visit on.
        assert(b.board.state()==State::Lent && b.where==149);
        const uint32_t visitsBefore=b.visits,satBefore=b.satMs,readingsBefore=b.readingsTaken;
        b.run(10000);
        // Ten seconds lent: a visit about every 580 ms, the radio on the target's channel about six parts in seven.
        const uint32_t visits=b.visits-visitsBefore,sat=b.satMs-satBefore,readings=b.readingsTaken-readingsBefore;
        assert(visits>=16 && visits<=18 && sat>=8400 && sat<=8800);
        assert(readings>=80 && readings<=90);                                     // Its beacons, ten a second while the node sat.
        assert(b.board.state()==State::Lent && b.board.counts().missed==0 && b.board.counts().again==0);
        assert(b.board.counts().heard==b.board.counts().readings && b.node.counts().thinned==0);
        assert(b.node.counts().renewed>=16 && b.node.counts().expired==0);
        // FIND's own figures from them: heard, at the strength it has, no older than a sit and a visit.
        assert(b.finder.heard(b.now) && b.finder.now(b.now)==-60 && b.now-b.lastReadingAt<=700);
        assert(b.finder.trend(b.now)==Finder::Trend::Steady);
        // It comes nearer: the page's figure follows within a second and a bit.
        b.targetDbm=-48;b.run(1800);
        assert(b.finder.now(b.now)==-48);
        // The page is left.
        b.board.leave(b.now);
        assert(b.board.state()==State::GivingBack && b.board.lentTo(nodeId));
        b.run(1300);
        assert(b.board.state()==State::Idle && b.board.ended()==End::GivenBack && b.board.confirmed() && !b.board.lentTo(nodeId));
        assert(!b.node.lent() && b.node.counts().stopped==1 && b.node.step(b.now).what==Do::Round);
        assert(b.lentSaid.back()==link::LentStopped);
        const uint32_t said=b.board.counts().stops;
        b.run(6000);
        assert(b.board.counts().stops==said && b.board.state()==State::Idle && b.board.counts().strays==0);   // And nothing more is said of it.
    }
    // The board goes silent: the node comes back by itself, in the lease's ten seconds.
    {
        Bench b;b.run(100);assert(b.want(149));b.run(3000);
        assert(b.node.lent() && b.board.state()==State::Lent);
        b.boardUp=false;const uint32_t from=b.now;
        b.everRound=false;
        while(!b.everRound && b.now-from<20000)b.pass();
        const uint32_t took=b.now-from;
        assert(b.everRound && took<=10000+600 && took>=9000);                     // No longer than the lease, and a visit's slack.
        assert(!b.node.lent() && b.node.counts().expired==1);
        // It says so when the board is back, and the board, which had given it up, hears nothing it must act on.
        b.boardUp=true;b.run(3000);
        assert(b.lentSaid.back()==link::LentExpired);
        link::LentNow none;assert(!b.node.toSay(none));
    }
    // The node's frames stop arriving: stale after three seconds, over after eight, and the node, which goes on
    // hearing nothing either, is back at its round when its lease is out.
    {
        Bench b;b.run(100);assert(b.want(149));b.run(3000);
        assert(b.board.state()==State::Lent);
        b.airUp=false;
        b.run(3200);assert(b.board.state()==State::Stale && b.board.lentTo(nodeId));
        b.run(5000);assert(b.board.state()==State::Idle && b.board.ended()==End::NodeSilent && !b.board.lentTo(nodeId));
        b.run(3000);assert(!b.node.lent() && b.node.counts().expired==1);
        // Stale is not the end: its word comes again and it is lent as before.
        Bench c;c.run(100);assert(c.want(149));c.run(3000);
        c.airUp=false;c.run(3500);assert(c.board.state()==State::Stale);
        c.airUp=true;c.run(700);assert(c.board.state()==State::Lent && c.node.lent() && c.node.counts().expired==0);
    }
    // A node that never answers (its firmware refuses the frame, whatever its Hello says): given up after five
    // seconds, and it never left its round.
    {
        Bench b;b.deafNode=true;b.run(100);assert(b.want(149));
        b.run(4900);assert(b.board.state()==State::Asking);
        b.run(200);assert(b.board.state()==State::Idle && b.board.ended()==End::NodeSilent);
        assert(!b.node.lent() && b.satMs==0 && b.board.counts().sayings>=2);
        // The next asking passes it over.
        const lend::Candidate c[3]={candidate(nodeId),candidate(otherId,lend::firstBuild,-80),candidate(thirdId,lend::firstBuild,-85)};
        assert(b.board.want(find(149),c,3,b.now,b.board.node()) && !std::memcmp(b.board.node(),otherId,3));
    }
    // Refused, each with its reason, and the node stays at its round.
    {
        Bench b;b.has.radio=link::Wifi24Ghz|link::BluetoothLe;b.run(100);assert(b.want(149));
        b.run(4600);
        assert(b.board.state()==State::Idle && b.board.ended()==End::Refused && b.board.refusal()==link::LentNoChannel && !b.node.lent() && b.satMs==0);
        Bench c;c.has.busy=true;c.run(100);assert(c.want(6));c.run(4600);
        assert(c.board.ended()==End::Refused && c.board.refusal()==link::LentBusy && c.node.counts().refused==1);
        // A purpose of a later day.
        lend::Sitter node;link::LendAsk later;later.asking=5;later.purpose=link::LendSpectrum;later.sitMs=500;later.leaseSeconds=10;
        node.asked(later,lend::Has{},10);
        link::LentNow says;assert(!node.lent() && node.toSay(says) && says.state==link::LentNotKnown && says.asking==5);
        node.said(false);node.said(false);assert(node.toSay(says));node.said(false);assert(!node.toSay(says));   // Said three visits at the most.
    }
    // No node to lend: said at once.
    {
        lend::Manager board;const lend::Candidate one[1]={candidate(nodeId)};
        assert(!board.want(find(149),one,1,10) && board.ended()==End::NoNode && board.state()==State::Idle);
        link::LendAsk say;assert(!board.hello(nodeId,20,say));
    }
    // The board's own limit: a node is not kept longer than that, whatever the page does.
    {
        lend::Limits limits;limits.mostMs=20000;
        Bench b(limits);b.run(100);assert(b.want(149));
        b.run(19000);assert(b.board.state()==State::Lent);
        b.run(1100);assert(b.board.state()==State::GivingBack);
        b.run(1300);assert(b.board.state()==State::Idle && b.board.ended()==End::TimedOut && b.board.confirmed() && !b.node.lent());
    }
    // Told to stop and never heard to say so: once its lease must have run out, it is counted as back.
    {
        Bench b;b.run(100);assert(b.want(149));b.run(3000);assert(b.board.state()==State::Lent);
        b.board.leave(b.now);b.airUp=false;
        b.run(11900);assert(b.board.state()==State::GivingBack);
        b.run(200);assert(b.board.state()==State::Idle && b.board.ended()==End::NotConfirmed && !b.board.confirmed());
        assert(!b.node.lent());                                                   // And so it is, by its own clock.
    }
    // Another target while one is lent: the same node, a new asking, the old readings gone.
    {
        Bench b;b.run(100);assert(b.want(149));b.run(3000);assert(b.board.state()==State::Lent);
        const uint16_t first=b.board.asking();
        const lend::Candidate c[2]={candidate(nodeId),candidate(otherId)};
        b.targetOn=44;
        assert(b.board.want(find(44),c,2,b.now) && b.board.state()==State::Asking && b.board.asking()==static_cast<uint16_t>(first+1));
        b.run(1400);
        assert(b.board.state()==State::Lent && b.node.asking().channel==44 && b.where==44 && b.node.counts().taken==2 && b.board.counts().strays==0);
        // The page left and opened again before the node heard the stop: asked anew, and never back in the round.
        b.board.leave(b.now);assert(b.want(44) && b.board.state()==State::Asking);
        b.run(1400);assert(b.board.state()==State::Lent && b.node.lent() && b.node.counts().stopped==0);
    }
    // A board that started again while its node sat: it knows of no asking, hears the node say it is sitting,
    // and tells it to stop; the node would have come back by its lease without that.
    {
        Bench b;b.run(100);assert(b.want(149));b.run(3000);assert(b.node.lent());
        b.board=lend::Manager{};
        b.run(1300);
        assert(!b.node.lent() && b.node.counts().stopped==1 && b.board.counts().strays==1 && b.board.state()==State::Idle);
    }
    // The node alone. A stop for another asking than the one held is a late word and changes nothing; a stop
    // with nothing held is answered, so that the board may stop saying it.
    {
        lend::Sitter node;link::LendAsk ask;ask.asking=7;ask.purpose=link::LendFind;ask.channel=36;ask.sitMs=300;ask.leaseSeconds=2;std::memcpy(ask.target,target,6);
        link::LendAsk stop;stop.purpose=link::LendStop;stop.asking=6;
        node.asked(stop,lend::Has{},0);
        link::LentNow says;assert(node.toSay(says) && says.state==link::LentStopped && says.asking==6);node.said(true);assert(!node.toSay(says));
        node.asked(ask,lend::Has{},1000);assert(node.lent());
        node.asked(stop,lend::Has{},1001);assert(node.lent());
        // It sits for the stay asked and no longer, then visits.
        assert(node.step(1000).what==Do::Sit && node.step(1000).channel==36 && node.step(1000).leftMs==300 && node.step(1299).leftMs==1);
        assert(node.step(1300).what==Do::Visit && node.step(1300).channel==link::reportChannel);
        assert(node.toSay(says) && says.state==link::LentSitting && says.asking==7 && says.channel==36);
        node.visited(1380);assert(node.step(1380).what==Do::Sit);
        // A sit never runs past the lease: its last is cut to what is left, and then the node is at its round.
        node.visited(2900);assert(node.step(2900).what==Do::Sit && node.step(2900).leftMs==100);
        assert(node.step(3000).what==Do::Round && !node.lent() && node.counts().expired==1);
        assert(node.toSay(says) && says.state==link::LentExpired);
        // The clock going round changes nothing.
        lend::Sitter late;late.asked(ask,lend::Has{},0xFFFFFF00u);
        assert(late.step(0xFFFFFF00u+299).what==Do::Sit && late.step(0x2Cu).what==Do::Visit);
        late.asked(ask,lend::Has{},0x30u);late.visited(0x30u);assert(late.step(0x30u+1999).what!=Do::Round && late.step(0x30u+2000).what==Do::Round);
        // Let go of its board: nothing is owed.
        lend::Sitter gone;gone.asked(ask,lend::Has{},0);gone.lost();assert(!gone.lent() && !gone.toSay(says) && gone.step(1).what==Do::Round);
    }
    // More of the target's frames than a frame holds: what is handed over is spread across the sit, the count
    // says how many there were, and the frame is whole.
    {
        lend::Sitter node;link::LendAsk ask;ask.asking=1;ask.purpose=link::LendFind;ask.channel=6;ask.sitMs=500;ask.leaseSeconds=10;std::memcpy(ask.target,target,6);
        node.asked(ask,lend::Has{},0);
        uint8_t f[36];
        for(uint32_t t=0;t<500;++t) {
            frameFrom(f,0x08,target);assert(node.frame(f,sizeof f,static_cast<int8_t>(-40-static_cast<int>(t%20)),t));   // A data frame a millisecond.
            frameFrom(f,0xB4,target);assert(!node.frame(f,sizeof f,-40,t));          // A control frame names no sender there.
            frameFrom(f,0x08,target);assert(!node.frame(f,20,-40,t) && !node.frame(f,sizeof f,0,t));
        }
        node.listened(500);
        uint8_t out[link::maxFrame];const std::size_t n=node.write(out,sizeof out,network,nodeId,500);
        link::ReadingsReader reader;assert(n && n<=link::maxFrame && reader.begin(out,n));
        assert(reader.head().heard==500 && reader.head().listenedMs==500 && reader.head().sequence==0 && reader.head().channel==6);
        const unsigned count=reader.remaining();assert(count>=32 && count<=link::readingsMost);
        link::Reading r;unsigned oldest=0,newest=0xFFFF,steady=0,firstHalf=0,widest=0,before=500;
        while(reader.next(r)) {
            oldest=std::max<unsigned>(oldest,r.ageMs);newest=std::min<unsigned>(newest,r.ageMs);steady+=r.steady;
            firstHalf+=r.ageMs>250;widest=std::max<unsigned>(widest,before-r.ageMs);before=r.ageMs;
        }
        assert(oldest==500 && newest<=16 && !steady);                               // From the sit's first millisecond to its last few,
        assert(firstHalf*2>=count-2 && firstHalf*2<=count+2 && widest<=16);         // as many from its first half as its second, and no gap.
        assert(node.counts().heard==500 && node.counts().thinned==500-count);
        // The next frame starts empty, with the next number; an empty one is still a frame.
        const std::size_t again=node.write(out,sizeof out,network,nodeId,600);
        assert(again==link::readingsFixed && reader.begin(out,again) && reader.remaining()==0 && reader.head().sequence==1 && reader.head().heard==0);
        // Not lent: nothing to write.
        lend::Sitter idle;assert(!idle.write(out,sizeof out,network,nodeId,0));
    }
    // The board and frames out of order: one heard twice is taken once, one missed is counted, one for another
    // asking or from another node is not taken.
    {
        lend::Manager board;const lend::Candidate c[2]={candidate(nodeId),candidate(otherId)};
        assert(board.want(find(149),c,2,0));
        uint8_t out[link::maxFrame];unsigned taken=0;uint32_t at=0;
        const auto send=[&](const uint8_t* from,uint16_t asking,uint16_t sequence,uint32_t now) {
            link::ReadingsWriter w(out,sizeof out);link::ReadingsHead h;h.asking=asking;h.sequence=sequence;h.channel=149;h.heard=2;h.listenedMs=500;
            assert(w.begin(network,from,h));
            link::Reading r;r.dbm=-55;r.ageMs=link::readingAgeMost;assert(w.add(r));r.ageMs=250;assert(w.add(r));
            link::ReadingsReader reader;assert(reader.begin(out,w.size()));
            return board.readings(from,reader,now,[&](int8_t,uint32_t when,bool){++taken;at=when;});
        };
        const uint16_t asking=board.asking();
        assert(send(nodeId,asking,10,1000) && taken==1 && at==750);                 // The one too old to say how old is left out.
        assert(board.state()==State::Lent);                                         // Readings are word enough that it is sitting.
        assert(!send(nodeId,asking,10,1010) && taken==1 && board.counts().again==1);
        assert(send(nodeId,asking,13,1600) && taken==2 && board.counts().missed==2);
        // A frame numbered before the last, come late: its reading taken, not thousands missed, the number not moved back.
        assert(send(nodeId,asking,12,1650) && taken==3 && board.counts().missed==2 && board.counts().again==2);
        assert(send(nodeId,asking,14,1680) && taken==4 && board.counts().missed==2);
        assert(!send(nodeId,static_cast<uint16_t>(asking-1),14,1700) && !send(otherId,asking,14,1700) && taken==4);
        assert(board.counts().strays==1);                                           // The other node, said to be sitting for this board: to be stopped.
        link::LendAsk say;assert(board.hello(otherId,1800,say) && say.purpose==link::LendStop && !board.hello(otherId,1900,say));
        assert(board.hello(nodeId,1800,say) && say.purpose==link::LendFind && say.channel==149 && say.sitMs==500 && say.leaseSeconds==10 && !std::memcmp(say.target,target,6));
        uint8_t frame[link::maxFrame];assert(link::writeLend(frame,sizeof frame,network,nodeId,say)==link::lendSize);
    }
    // A band's sweep through a lent node: asked of a node that sweeps, rows handed over a frame each.
    {
        lend::Manager board;lend::Sitter node;lend::Has has;has.sweeps=true;
        lend::Want w;w.purpose=link::LendSpectrum;w.channel=36;
        // Only a node of the build that sweeps is asked: two of the build before it, none.
        lend::Candidate c[2]={candidate(nodeId),candidate(otherId)};
        assert(!board.want(w,c,2,1000) && board.ended()==lend::End::NoNode);
        c[0].build=lend::firstSweepBuild;
        assert(board.want(w,c,2,1000) && !std::memcmp(board.node(),nodeId,3));
        link::LendAsk say;assert(board.hello(nodeId,1010,say) && say.purpose==link::LendSpectrum && say.channel==36);
        // A node that cannot sweep says it does not know the purpose; one that can is lent, and sweeps.
        {lend::Sitter old;lend::Has plain;old.asked(say,plain,1010);link::LentNow no;assert(!old.lent() && old.toSay(no) && no.state==link::LentNotKnown);}
        node.asked(say,has,1010);
        assert(node.lent() && node.step(1011).what==Do::Sweep && node.step(1011).channel==36);
        uint8_t frame[link::maxFrame];
        assert(!node.writeRow(frame,sizeof frame,network,nodeId) && !node.write(frame,sizeof frame,network,nodeId,1011));   // Nothing swept yet, and no readings of a sweep.
        lend::Row r;r.band=1;r.count=124;r.quietTenths=655;r.gain=64;r.bursts=124;
        for(unsigned i=0;i<124;++i)r.levels[i]=static_cast<uint8_t>(i%50);
        r.levels[3]=link::rowUnheard;
        // Three finished before a visit: the oldest let go, two handed over, oldest first.
        node.row(r);r.levels[0]=7;node.row(r);r.levels[0]=8;node.row(r);
        assert(node.counts().rows==3 && node.counts().rowsLetGo==1);
        unsigned taken=0;uint8_t first=0,unheardAt3=0;int quiet=0;
        const auto hand=[&](uint32_t now) {
            const std::size_t n=node.writeRow(frame,sizeof frame,network,nodeId);
            if(!n)return false;
            link::Header h;link::RowHead head;const uint8_t* levels=nullptr;
            assert(link::read(frame,n,network,h) && h.kind==link::Rows && link::readRows(frame,n,head,levels));
            return board.rows(h.node,head,levels,now,[&](const link::RowHead& got,const uint8_t* l){++taken;first=l[0];unheardAt3=l[3];quiet=got.quietTenths;assert(got.band==1 && got.count==124);});
        };
        assert(hand(1900) && taken==1 && first==7 && unheardAt3==link::rowUnheard && quiet==655 && board.state()==State::Lent);
        assert(hand(1910) && taken==2 && first==8 && !hand(1920) && board.counts().rows==2 && board.counts().missed==0);
        // The loop's clock a moment behind the radio task's: the node is not called silent for it.
        board.step(1905);assert(board.state()==State::Lent);
        // The same frame heard again, and one come late: neither drawn.
        {link::RowHead head;head.asking=board.asking();head.sequence=1;head.band=1;head.count=124;
         assert(!board.rows(nodeId,head,r.levels,1930,[&](const link::RowHead&,const uint8_t*){++taken;}));
         head.sequence=0;assert(!board.rows(nodeId,head,r.levels,1940,[&](const link::RowHead&,const uint8_t*){++taken;}) && taken==2 && board.counts().again==2);
         // And rows for a FIND's asking are not taken as a sweep's.
         head.asking=static_cast<uint16_t>(board.asking()+1);assert(!board.rows(nodeId,head,r.levels,1950,[&](const link::RowHead&,const uint8_t*){++taken;}) && taken==2);}
        // Given back: the stop said, the node at its round, nothing held.
        board.leave(2000);assert(board.hello(nodeId,2010,say) && say.purpose==link::LendStop);
        node.row(r);node.asked(say,has,2010);
        assert(!node.lent() && node.step(2011).what==Do::Round && !node.writeRow(frame,sizeof frame,network,nodeId));
    }
    // A handheld working as a node (src/hand_over.h): lent with no node on at all, and only when no true node can be.
    {
        lend::Candidate c[3]={candidate(nodeId,lend::firstSweepBuild,-30)};c[0].handheld=true;
        assert(lend::pick(c,1,149)==0);
        // One node beside it: that one is left sweeping, and the handheld is asked. It is not one left sweeping itself.
        c[1]=candidate(otherId,lend::firstSweepBuild,-20);assert(lend::pick(c,2,149)==0);
        // Two nodes: a node, however much louder the handheld is, wherever it stands in the list.
        c[2]=candidate(thirdId,lend::firstSweepBuild,-80);assert(lend::pick(c,3,149)==1);
        std::swap(c[0],c[2]);assert(lend::pick(c,3,149)==1);
        // Passed over, or busy: not asked.
        assert(lend::pick(c+2,1,149,1,nodeId)==lend::none);c[2].busy=true;assert(lend::pick(c+2,1,149)==lend::none);
    }
    // The whole of it with the handheld alone: asked at its word of its place, a row drawn, its own page opened (busy), back.
    {
        lend::Manager board;lend::Sitter hand;lend::Has has;has.sweeps=true;
        lend::Want w;w.purpose=link::LendSpectrum;w.channel=36;
        lend::Candidate c[1]={candidate(nodeId,lend::firstSweepBuild)};c[0].handheld=true;
        assert(board.want(w,c,1,1000));
        link::LendAsk say;assert(board.hello(nodeId,1500,say));hand.asked(say,has,1500);
        assert(hand.lent() && hand.step(1501).what==Do::Sweep);
        uint8_t frame[link::maxFrame];lend::Row r;r.band=1;r.count=124;for(unsigned i=0;i<124;++i)r.levels[i]=static_cast<uint8_t>(i%50);
        hand.row(r);const std::size_t n=hand.writeRow(frame,sizeof frame,network,nodeId);assert(n && n<=link::maxFrame);
        link::RowHead head;const uint8_t* levels=nullptr;unsigned drawn=0;assert(link::readRows(frame,n,head,levels));
        assert(board.rows(nodeId,head,levels,2000,[&](const link::RowHead&,const uint8_t*){++drawn;}) && drawn==1 && board.state()==State::Lent);
        hand.cannot(link::LentBusy);link::LentNow word;
        assert(!hand.lent() && hand.toSay(word) && word.state==link::LentBusy);
        board.lent(nodeId,word,2100);assert(board.state()!=State::Lent);
    }
    // The sweep's own keeping of a row worked out elsewhere.
    {
        lookout::spectrum::Sweep s(1);uint8_t levels[124];
        for(unsigned i=0;i<124;++i)levels[i]=static_cast<uint8_t>(i%40);
        levels[5]=lookout::spectrum::Sweep::unheard;
        assert(s.row(levels,0,124,650) && s.sweeps()==1 && s.rowsFilled()==1 && s.live(4)==4 && s.live(5)==lookout::spectrum::Sweep::unheard && s.held(39)==39 && s.quietTenths()==650);
        levels[39]=2;assert(s.row(levels,0,124,651) && s.live(39)==2 && s.held(39)==39 && s.past(1,39)==39 && s.past(0,39)==2);
        assert(!s.row(levels,1,124,0) && !s.row(nullptr,0,4,0) && s.sweeps()==2);        // Past the band, or nothing: not taken.
        assert(s.row(levels,10,4,0) && s.live(9)==lookout::spectrum::Sweep::unheard && s.live(10)==0);   // Part of a band: the rest unheard.
    }
    std::printf("lend: a band's sweep asked of a node that sweeps, its rows handed over and drawn in turn\n");
    std::printf("lend: a node chosen, asked, lent and given back; a silent board, a silent node, refusals, the board's own limit and frames out of order hold\n");
}
