// FIND through a lent node (src/manager_lend_follow.h), the dealing with a node lent out (src/manager_deal.h),
// and a node that finds it cannot after all (src/node_lend.h): a made-up board and made-up nodes, a pass at a
// time, the words between them given straight to each side. Nothing was heard and no board was asked: the
// addresses and strengths are made up.
#include "manager_deal.h"
#include "manager_lend.h"
#include "manager_lend_follow.h"
#include "node_lend.h"
#include <cassert>
#include <cstdio>

using namespace lookout;
namespace link=skateboard::core::nodelink;
using lend::State;
using lend::End;
using Say=lend::Follow::Say;

namespace {
const uint8_t one[3]{0x0A,0x0B,0x01},two[3]{0x0A,0x0B,0x02},three[3]{0x0A,0x0B,0x03};
const uint8_t target[6]{0x02,0xA0,0x10,0x20,0x30,0x40},other[6]{0x02,0xA0,0x10,0x20,0x30,0x41};

lend::Candidate candidate(const uint8_t id[3],int8_t signal=-50) {
    lend::Candidate c;std::memcpy(c.id,id,3);c.build=lend::firstBuild;c.live=true;c.signal=signal;return c;
}
lend::Want find(uint8_t channel,const uint8_t* whom=target) {
    lend::Want w;w.purpose=link::LendFind;w.channel=channel;std::memcpy(w.target,whom,6);return w;
}
// The node the board chose says it is sitting, and hands over one frame of `count` readings.
void sits(lend::Manager& m,uint32_t now) {
    link::LentNow l;l.asking=m.asking();l.state=link::LentSitting;l.purpose=link::LendFind;l.channel=m.wanted().channel;
    m.lent(m.node(),l,now);
}
void hands(lend::Manager& m,lend::Follow& f,uint16_t sequence,unsigned count,uint32_t now) {
    uint8_t frame[link::maxFrame];link::ReadingsWriter w(frame,sizeof frame);
    link::ReadingsHead h;h.asking=m.asking();h.sequence=sequence;h.channel=m.wanted().channel;h.listenedMs=500;h.heard=static_cast<uint16_t>(count);
    assert(w.begin(0,m.node(),h));
    for(unsigned i=0;i<count;++i){link::Reading r;r.ageMs=static_cast<uint16_t>((count-i)*5);r.dbm=-60;r.steady=true;assert(w.add(r));}
    link::ReadingsReader reader;assert(reader.begin(frame,w.size()));
    m.readings(m.node(),reader,now,[&f](int8_t dbm,uint32_t at,bool steady){f.reading(dbm,at,steady);});
}
}

int main() {
    const lend::Candidate fleet[3]={candidate(one,-40),candidate(two,-50),candidate(three,-60)};
    // Nothing wanted: nothing asked, nothing said.
    {
        lend::Manager m;lend::Follow f;
        assert(f.step(m,false,{},fleet,3,1000)==Say::Nothing && m.state()==State::Idle && !f.telling(m,1000));
    }
    // Wanted: a node is asked, comes to sit, its readings reach the page oldest first; the page left, it is given back.
    {
        lend::Manager m;lend::Follow f;uint32_t now=1000;
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Asking && m.state()==State::Asking && !std::memcmp(m.node(),one,3));
        assert(f.step(m,true,find(149),fleet,3,now+10)==Say::Asking && m.counts().askings==1);       // The same want at every pass is one asking.
        now+=600;sits(m,now);
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Sitting && f.counts().lent==1);
        hands(m,f,0,10,now);
        lend::Follow::Heard h;unsigned got=0;uint32_t last=0;
        while(f.next(h)){assert(h.dbm==-60 && h.steady && h.at<=now && h.at>=last);last=h.at;++got;}
        assert(got==10 && m.counts().readings==10);
        // Quiet for three seconds: stale, and the page is still as with a radio there (it says lost by its own clock).
        now+=3100;
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Sitting && m.state()==State::Stale && f.counts().stale==1);
        hands(m,f,1,3,now);
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Sitting && m.state()==State::Lent);
        // The page is left: given back, the readings not yet taken let go.
        assert(f.step(m,false,{},fleet,3,now+1)==Say::Nothing && m.state()==State::GivingBack && !f.next(h) && f.telling(m,now+1));
        link::LentNow l;l.asking=m.asking();l.state=link::LentStopped;m.lent(m.node(),l,now+500);
        assert(f.step(m,false,{},fleet,3,now+501)==Say::Nothing && m.state()==State::Idle && f.counts().ends[static_cast<int>(End::GivenBack)]==1);
        assert(f.telling(m,now+5000) && !f.telling(m,now+10600));                                    // Told for ten seconds after, then not.
    }
    // None to lend: said, and asked again every two seconds, not at every pass.
    {
        lend::Manager m;lend::Follow f;const lend::Candidate alone[1]={candidate(one)};
        assert(f.step(m,true,find(149),alone,1,1000)==Say::NoNode && f.counts().noNode==1);
        assert(f.step(m,true,find(149),alone,1,2900)==Say::NoNode && f.counts().noNode==1);
        assert(f.step(m,true,find(149),alone,1,3000)==Say::NoNode && f.counts().noNode==2);
        assert(f.step(m,true,find(149),fleet,3,5000)==Say::Asking);                                  // One came live.
    }
    // A node that never answers is given up after five seconds and passed over: the next loudest is asked. One
    // that refuses, likewise.
    {
        lend::Manager m;lend::Follow f;uint32_t now=1000;
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Asking && !std::memcmp(m.node(),one,3));
        now+=5000;
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Asking && !std::memcmp(m.node(),two,3));
        assert(f.counts().ends[static_cast<int>(End::NodeSilent)]==1 && m.counts().askings==2);
        link::LentNow l;l.asking=m.asking();l.state=link::LentBusy;m.lent(two,l,now+100);
        assert(m.state()==State::Idle && m.ended()==End::Refused);
        assert(f.step(m,true,find(149),fleet,3,now+101)==Say::Asking && !std::memcmp(m.node(),one,3));   // Only the last to fail is passed over.
        assert(f.counts().ends[static_cast<int>(End::Refused)]==1);
        // With two nodes, the one passed over is the only one that may be lent: none this time, and it is asked again the next.
        lend::Manager m2;lend::Follow f2;const lend::Candidate pair[2]={candidate(one,-40),candidate(two,-50)};
        assert(f2.step(m2,true,find(149),pair,2,1000)==Say::Asking);
        assert(f2.step(m2,true,find(149),pair,2,6000)==Say::Asking && !std::memcmp(m2.node(),two,3));
        assert(f2.step(m2,true,find(149),pair,2,11000)==Say::Asking && !std::memcmp(m2.node(),one,3));
    }
    // Another target while a node sits: the same node is asked the new thing, a new asking, its own ten minutes.
    {
        lend::Manager m;lend::Follow f;uint32_t now=1000;
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Asking);
        sits(m,now+600);hands(m,f,0,5,now+600);
        const uint16_t first=m.asking();
        assert(f.step(m,true,find(36,other),fleet,3,now+700)==Say::Asking && m.asking()!=first && !std::memcmp(m.node(),one,3) && f.counts().reasked==1);
        lend::Follow::Heard h;assert(!f.next(h));                                                    // The first target's readings are not the second's.
        assert(m.wanted().channel==36 && f.counts().wanted==2);
    }
    // A band's sweep at its limit: the node given back and one asked for again, the page never told it is over.
    {
        lend::Manager m;lend::Follow f(5000);
        lend::Candidate sweepers[3]={candidate(one),candidate(two),candidate(three)};
        for(auto& c:sweepers)c.build=lend::firstSweepBuild;
        lend::Want w;w.purpose=link::LendSpectrum;w.channel=36;
        assert(f.step(m,true,w,sweepers,3,1000)==Say::Asking);
        const uint16_t first=m.asking();
        link::LentNow l;l.asking=first;l.state=link::LentSitting;l.purpose=link::LendSpectrum;l.channel=36;
        for(uint32_t t=1500;t<6000;t+=500){m.lent(m.node(),l,t);assert(f.step(m,true,w,sweepers,3,t)==Say::Sitting);}
        assert(f.step(m,true,w,sweepers,3,6000)==Say::Asking && f.counts().capped==1);
        bool again=false;
        for(uint32_t t=6100;t<9000 && !again;t+=100){const Say s=f.step(m,true,w,sweepers,3,t);assert(s!=Say::GivenBack);again=m.asking()!=first && m.state()==State::Asking;}
        assert(again);
    }
    // Ten minutes of one FIND: the node is given back, the page says so and no node is asked again, until the
    // page shows something else.
    {
        lend::Manager m;lend::Follow f;uint32_t now=1000;uint16_t sequence=0;
        assert(f.step(m,true,find(149),fleet,3,now)==Say::Asking);
        sits(m,now+600);
        for(now+=1000;now<1000+600000;now+=1000){hands(m,f,sequence++,2,now);assert(f.step(m,true,find(149),fleet,3,now)==Say::Sitting);lend::Follow::Heard h;while(f.next(h)){}}
        assert(f.step(m,true,find(149),fleet,3,now)==Say::GivenBack && m.state()==State::GivingBack && f.counts().capped==1);
        const uint32_t askings=m.counts().askings;
        for(uint32_t t=now;t<now+60000;t+=500)assert(f.step(m,true,find(149),fleet,3,t)==Say::GivenBack);
        assert(m.state()==State::Idle && m.counts().askings==askings);                               // Its lease ran out unheard: not asked again.
        assert(f.step(m,true,find(36,other),fleet,3,now+60000)==Say::Asking);                        // Another target: asked.
    }
    // The ten minutes run through a change of node: a silent node does not start them again.
    {
        lend::Manager m;lend::Follow f(20000);
        assert(f.step(m,true,find(149),fleet,3,1000)==Say::Asking);
        assert(f.step(m,true,find(149),fleet,3,6000)==Say::Asking && m.counts().askings==2);
        sits(m,6500);
        assert(f.step(m,true,find(149),fleet,3,6600)==Say::Sitting);
        assert(f.step(m,true,find(149),fleet,3,21000)==Say::GivenBack);
    }
    // Kept (nodes being updated, or the link put aside): the node is given back and none asked until it is over.
    {
        lend::Manager m;lend::Follow f;
        assert(f.step(m,true,find(149),fleet,3,1000)==Say::Asking);
        sits(m,1600);
        assert(f.step(m,true,find(149),fleet,3,1700,true)==Say::NoNode && m.state()==State::GivingBack);
        assert(f.step(m,true,find(149),fleet,3,1800,true)==Say::NoNode);
        assert(f.step(m,true,find(149),fleet,3,1900,false)==Say::Asking && m.state()==State::Asking);
    }
    // Readings the page does not take in time: the oldest are let go and counted, the newest kept.
    {
        lend::Follow f;
        for(unsigned i=0;i<lend::Follow::room+5;++i)f.reading(-50,i,false);
        lend::Follow::Heard h;assert(f.next(h) && h.at==5 && f.counts().passedOver==5);
    }
    // Manager::giving(): why it is being given back, while it is.
    {
        lend::Limits limits;limits.mostMs=3000;lend::Manager m(limits);
        assert(m.giving()==End::None && m.want(find(149),fleet,3,1000));
        sits(m,1500);m.step(4000);
        assert(m.state()==State::GivingBack && m.giving()==End::TimedOut);
        lend::Follow f;assert(f.step(m,true,find(149),fleet,3,4001)==Say::GivenBack && f.counts().capped==1);   // The Manager's own limit is the page's too.
    }
    // A node that took an asking and then cannot (its radio would not go to the channel): over, and said as a
    // refusal the board passes on from.
    {
        lend::Sitter node;link::LendAsk ask;ask.asking=3;ask.purpose=link::LendFind;ask.channel=149;ask.sitMs=500;ask.leaseSeconds=10;std::memcpy(ask.target,target,6);
        node.cannot(link::LentNoChannel);link::LentNow says;assert(!node.toSay(says));               // Not lent: nothing to say.
        node.asked(ask,lend::Has{},1000);assert(node.lent());
        node.cannot(link::LentNoChannel);
        assert(!node.lent() && node.step(1001).what==lend::Sitter::Do::Round && node.toSay(says) && says.asking==3 && says.state==link::LentNoChannel && node.counts().refused==1);
        lend::Manager m(lend::Limits{},2);assert(m.want(find(149),fleet,3,1000) && m.asking()==3);
        m.lent(m.node(),says,1100);assert(m.state()==State::Idle && m.ended()==End::Refused && m.refusal()==link::LentNoChannel);
    }
    // The dealing with a node lent out: it is told the plan it had, the others share every channel between them
    // as if it were not there, and it takes its share again when it is back.
    {
        using manager::Deal;
        Deal deal;link::Status s;s.build=lend::firstBuild;link::Plan p,pa,pb,pc;
        assert(deal.hello(one,s,1000,true,p) && deal.hello(two,s,1000,true,p));
        assert(deal.hello(one,s,1100,true,pa) && deal.hello(two,s,1100,true,pb) && !pa.bluetooth && !pb.bluetooth);
        link::Plan alone;{Deal single;assert(single.hello(two,s,1000,true,alone));}                  // What one node by itself is dealt.
        assert(pb.count!=alone.count || std::memcmp(pb.channels,alone.channels,alone.count));       // Two share the round: not what one alone is dealt.
        // Node one lent: node two is dealt what a node alone is; node one keeps what it had.
        link::Plan lentPlan;
        assert(deal.hello(two,s,1200,true,p,0,{},one) && p.count==alone.count && !std::memcmp(p.channels,alone.channels,alone.count));
        assert(deal.hello(one,s,1200,true,lentPlan,0,{},one) && lentPlan.count==pa.count && !std::memcmp(lentPlan.channels,pa.channels,pa.count) && !lentPlan.bluetooth);
        assert(deal.live(1200)==2);
        // Back: the shares as before.
        assert(deal.hello(one,s,1300,true,p) && p.count==pa.count && deal.hello(two,s,1300,true,p) && p.count==pb.count && !std::memcmp(p.channels,pb.channels,pb.count));
        // With three, the Bluetooth role never goes to the lent node, though its place is the lowest.
        Deal trio;
        assert(trio.hello(one,s,1000,true,p) && trio.hello(two,s,1000,true,p) && trio.hello(three,s,1000,true,p,0,{},one));
        assert(trio.hello(one,s,1100,true,pa,0,{},one) && !pa.bluetooth && trio.hello(two,s,1100,true,pb,0,{},one) && pb.bluetooth);
        assert(trio.hello(three,s,1100,true,pc,0,{},one) && !pc.bluetooth && pc.count==alone.count && !std::memcmp(pc.channels,alone.channels,alone.count));  // The one left on Wi-Fi covers it all.
        // What the choosing is given of each place, and where a node is.
        const Deal::Seen seen=trio.seen(1,1100);
        assert(seen.live && seen.bluetooth && !std::memcmp(seen.id,two,3) && seen.build==lend::firstBuild && seen.radio==link::radioBefore);
        assert(!trio.seen(5,1100).live && !trio.seen(Deal::most,1100).live && trio.place(three)==2 && trio.place(target)==Deal::most);
        assert(!trio.seen(0,1100+Deal::goneMs).live);
        // A lent node is not judged by its sweeps: a fleet whose only other node sweeps is healthy or not yet known, never stalled by it.
        Deal health;link::Status sweeping=s;
        for(uint32_t t=1000,n=0;t<120000;t+=2000,++n) {
            sweeping.sweeps=n;sweeping.upSeconds=t/1000;sweeping.channels=20;
            link::Status still=s;still.upSeconds=t/1000;still.channels=20;                           // The lent one: no sweep finished since.
            assert(health.hello(one,still,t,true,p,0,{},one) && health.hello(two,sweeping,t,true,p,0,{},one));
        }
        assert(health.scanState(119000)!=NodeScanState::Stalled);
    }
    std::puts("manager lend follow: ok");
}
