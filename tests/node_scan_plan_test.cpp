// SCAN PLAN for the nodes (src/node_scan_plan.h), on the desk, through the dealing a manager does
// (src/manager_deal.h): BALANCE is the round the nodes had before the plan reached them, to the letter; each
// other plan visits each group of channels as often as it promises, for 3, 6, 12 and 18 nodes; the longer stay
// is a node's whole plan; a changed plan, and PASSIVE SCAN, are every node's after one Hello each. Made-up nodes.
#include "manager_deal.h"
#include "node_health.h"
#include "node_scan_plan.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace link=skateboard::core::nodelink;
namespace plan=lookout::nodeplan;
namespace d=lookout::wifidwell;
using lookout::NodeRotation;using lookout::NodeRoles;using lookout::manager::Deal;
using plan::Chosen;

// What a fleet of made-up nodes is dealt: every node says Hello twice, and the second answers are counted.
struct Fleet {
    unsigned visits[256]{};                 // By channel, over the nodes that sweep.
    unsigned group[d::Groups]{};            // The same by group.
    double time[d::Groups]{};               // The share of the Wi-Fi nodes' scanning time, the meeting channel left out.
    unsigned bluetooth=0,lingering=0,sweeping=0,longest=0,asking=0,nodes=0;
    uint16_t stayMs=0,longMs=0;
    link::Plan each[Deal::most];
};
static void hello(Deal& deal,unsigned i,uint32_t now,bool active,const Chosen& chosen,link::Plan& p) {
    const uint8_t id[3]{0x02,0xA0,static_cast<uint8_t>(i)};
    link::Status s;s.build=21;s.upSeconds=now/1000;
    assert(deal.hello(id,s,now,active,p,0,chosen));
}
static Fleet count(Deal& deal,unsigned nodes,uint32_t now,bool active,const Chosen& chosen) {
    Fleet f;f.nodes=nodes;
    for(unsigned i=0;i<nodes;++i) {
        link::Plan& p=f.each[i];hello(deal,i,now+i,active,chosen,p);
        f.asking+=p.active;
        // It goes through the link's own bytes whole, and a node of today would take it.
        uint8_t frame[link::maxFrame];const uint8_t id[3]{0x02,0xA0,static_cast<uint8_t>(i)};
        const std::size_t size=link::writeAssign(frame,sizeof frame,0,id,p);link::Plan back;
        assert(size && link::readAssign(frame,size,back) && (back.count || back.bluetooth));
        assert(back.count==p.count && back.dwellMs==p.dwellMs && back.active==p.active && back.bluetooth==p.bluetooth && !std::memcmp(back.channels,p.channels,p.count));
        if(p.bluetooth){++f.bluetooth;assert(!p.count);continue;}
        assert(p.count && p.count<=link::Plan::most);
        if(p.count>f.longest)f.longest=p.count;
        const bool lingers=p.dwellMs!=Deal::dwellMs;
        if(lingers){++f.lingering;f.longMs=p.dwellMs;}else{++f.sweeping;f.stayMs=p.dwellMs;}
        unsigned own[d::Groups]{};
        for(unsigned k=0;k<p.count;++k) {
            const uint8_t c=p.channels[k];
            assert(c!=link::reportChannel);                               // The meeting channel is in no round: a node scans it at every visit.
            ++own[d::groupOf(c)];
            if(!lingers){++f.visits[c];++f.group[d::groupOf(c)];}
        }
        for(unsigned g=0;g<d::Groups;++g)f.time[g]+=double(own[g])/p.count;
    }
    const unsigned wifi=f.lingering+f.sweeping;
    for(double& t:f.time)t=wifi?t/wifi:0;
    return f;
}
static Fleet dealt(unsigned nodes,const Chosen& chosen,bool active=true) {
    static Deal deal;deal=Deal{};link::Plan p;
    for(unsigned i=0;i<nodes;++i)hello(deal,i,1000+i,active,chosen,p);
    return count(deal,nodes,2000,active,chosen);
}
static bool everyChannel(const Fleet& f) {for(const uint8_t c:NodeRotation::plain)if(!f.visits[c])return false;return true;}
static unsigned total(const Fleet& f) {unsigned n=0;for(const unsigned g:f.group)n+=g;return n;}
static void row(const char* name,const Fleet& f) {
    std::printf("  %-22s %2u nodes: %u bluetooth, %2u sweep at %u ms, %u stay at %4u ms; visits a round %3u/%3u/%3u/%3u of %3u; time %4.1f/%4.1f/%4.1f/%4.1f %%\n",name,f.nodes,f.bluetooth,f.sweeping,
                unsigned(f.stayMs),f.lingering,unsigned(f.longMs),f.group[0],f.group[1],f.group[2],f.group[3],total(f),100*f.time[0],100*f.time[1],100*f.time[2],100*f.time[3]);
}
static bool near(double a,double b) {return std::fabs(a-b)<0.02;}

int main() {
    constexpr unsigned sizes[]={3,6,12,18};
    const Chosen balance{d::Balance},even{d::Even},linger{d::Linger},custom{d::Custom},customLong{d::Custom,d::customDefault,true};
    {   // The plan as a task hands it to another, and as a line says it.
        for(unsigned choice=0;choice<d::Count;++choice)for(unsigned own=0;own<256;++own)for(unsigned stay=0;stay<2;++stay) {
            const Chosen c{static_cast<uint8_t>(choice),static_cast<uint8_t>(own),stay!=0},back=plan::unpacked(plan::packed(c));
            assert(back.choice==c.choice && back.custom==c.custom && back.longStay==c.longStay);
            char word[plan::wordRoom];plan::word(word,sizeof word,c);assert(std::strlen(word)<plan::wordRoom-1 && !std::strchr(word,','));
        }
        const Chosen fresh;assert(fresh.choice==d::Balance && plan::packed(fresh)==plan::packed(Chosen{}));
        char word[plan::wordRoom];
        plan::word(word,sizeof word,balance);assert(!std::strcmp(word,"balanced"));
        plan::word(word,sizeof word,even);assert(!std::strcmp(word,"normal"));
        plan::word(word,sizeof word,linger);assert(!std::strcmp(word,"busy_longer"));
        plan::word(word,sizeof word,custom);assert(!std::strcmp(word,"custom_1_1_2_4"));
        plan::word(word,sizeof word,customLong);assert(!std::strcmp(word,"custom_1_1_2_4_long"));
        assert(plan::longStayMs(balance)==0 && plan::longStayMs(even)==0 && plan::longStayMs(linger)==1000 && plan::longStayMs(custom)==0 && plan::longStayMs(customLong)==d::customLongMs);
    }
    {   // BALANCE is the round as it was: every share, for nodes with 5 GHz and without, and the same stay.
        for(std::size_t all=0;all<=32;++all)for(std::size_t place=0;place<=all;++place)for(unsigned wide=0;wide<2;++wide) {
            uint8_t was[link::Plan::most]{},now[link::Plan::most]{};
            const std::size_t before=wide?NodeRotation::share(place,all,was,sizeof was):NodeRotation::shareLow(place,all,was,sizeof was);
            assert(plan::share(balance,wide,place,all,now,sizeof now)==before && !std::memcmp(was,now,sizeof was));
            link::Plan p;plan::deal(balance,wide,place,all,Deal::dwellMs,p);
            assert(p.count==before && p.dwellMs==Deal::dwellMs && !std::memcmp(p.channels,was,before));
            assert(plan::lingerers(balance,all)==0 && plan::lingerers(even,all)==0 && plan::lingerers(custom,all)==0);
        }
        // And through the dealing: a manager told nothing of a plan deals what one told BALANCE does.
        for(const unsigned nodes:sizes) {
            static Deal untold,told;untold=Deal{};told=Deal{};
            for(unsigned turn=0;turn<2;++turn)for(unsigned i=0;i<nodes;++i) {
                const uint8_t id[3]{0x02,0xA0,static_cast<uint8_t>(i)};link::Status s;s.build=21;link::Plan a,b;
                assert(untold.hello(id,s,1000+i,true,a) && told.hello(id,s,1000+i,true,b,0,balance));
                assert(a.count==b.count && a.dwellMs==b.dwellMs && a.dwellMs==Deal::dwellMs && a.bluetooth==b.bluetooth && a.active==b.active && !std::memcmp(a.channels,b.channels,sizeof a.channels));
            }
            const Fleet f=dealt(nodes,balance);
            assert(f.bluetooth==NodeRoles::wanted(nodes) && !f.lingering && total(f)==NodeRotation::roundLength && everyChannel(f));
            for(const auto& o:NodeRotation::often)assert(f.visits[o.channel]==o.times);
        }
    }
    {   // EVEN: every channel as often as every other, three times a round, and on three nodes when three sweep.
        for(const unsigned nodes:sizes) {
            const Fleet f=dealt(nodes,even);
            assert(f.bluetooth==NodeRoles::wanted(nodes) && !f.lingering && f.stayMs==Deal::dwellMs && everyChannel(f));
            for(const uint8_t c:NodeRotation::plain)assert(f.visits[c]==3);
            assert(total(f)==3*sizeof NodeRotation::plain && near(f.time[d::Busy24],2/37.0) && near(f.time[d::Busy5],8/37.0) && near(f.time[d::Other5],17/37.0) && near(f.time[d::Other24],10/37.0));
            for(const uint8_t c:NodeRotation::plain) {
                unsigned holders=0;
                for(unsigned i=0;i<nodes;++i){bool has=false;for(unsigned k=0;k<f.each[i].count;++k)has|=f.each[i].channels[k]==c;holders+=has;}
                assert(holders>=(f.sweeping<3?f.sweeping:3u));
            }
        }
        // One node alone: the plain list, each channel once, as it always was.
        uint8_t alone[link::Plan::most];
        assert(plan::share(even,true,0,1,alone,sizeof alone)==sizeof NodeRotation::plain && !std::memcmp(alone,NodeRotation::plain,sizeof NodeRotation::plain));
    }
    {   // LINGER: EVEN's round among the nodes that sweep, and about a fifth of the Wi-Fi nodes on 6 and 11 alone at 1 s.
        assert(plan::lingerers(linger,0)==0 && plan::lingerers(linger,1)==0 && plan::lingerers(linger,2)==1 && plan::lingerers(linger,5)==1 && plan::lingerers(linger,7)==1);
        assert(plan::lingerers(linger,8)==2 && plan::lingerers(linger,10)==2 && plan::lingerers(linger,12)==2 && plan::lingerers(linger,13)==3 && plan::lingerers(linger,15)==3);
        for(const unsigned nodes:sizes) {
            const Fleet f=dealt(nodes,linger);const unsigned wifi=nodes-static_cast<unsigned>(NodeRoles::wanted(nodes));
            assert(f.bluetooth==NodeRoles::wanted(nodes) && f.lingering==plan::lingerers(linger,wifi) && f.lingering && f.sweeping==wifi-f.lingering);
            assert(f.longMs==1000 && f.stayMs==Deal::dwellMs && everyChannel(f));
            for(unsigned i=0;i<nodes;++i)if(!f.each[i].bluetooth && f.each[i].dwellMs==1000)assert(f.each[i].count==2 && f.each[i].channels[0]==6 && f.each[i].channels[1]==11);
            // The nodes that sweep are dealt what that many are dealt by EVEN: every channel as often as every other.
            const unsigned times=f.visits[36];
            for(const uint8_t c:NodeRotation::plain)assert(f.visits[c]==times);
            assert(times==(f.sweeping>=2?3u:1u));
            for(unsigned place=0;place<f.sweeping;++place) {
                uint8_t same[link::Plan::most];const std::size_t n=plan::share(even,true,place,f.sweeping,same,sizeof same);
                unsigned at=0,seen=0;for(;at<nodes;++at)if(!f.each[at].bluetooth && f.each[at].dwellMs!=1000 && seen++==place)break;
                assert(at<nodes && f.each[at].count==n && !std::memcmp(f.each[at].channels,same,n));
            }
            // A fifth of the Wi-Fi nodes' time or more on 6 and 11, where EVEN gives a twentieth; the other groups as EVEN has them among themselves.
            const double stay=double(f.lingering)/wifi;
            assert(stay>=0.19 && near(f.time[d::Busy24],stay+(1-stay)*2/37.0) && near(f.time[d::Other5]/f.time[d::Other24],1.7) && near(f.time[d::Busy5]/f.time[d::Other24],0.8));
            if(nodes>=6)assert(near(stay,0.2));
        }
        // A node that stays a second on a channel is one the handheld's scan health still follows.
        lookout::NodeScanProgress progress;progress.observe(21,4,2,1000,1000);assert(progress.state(1500)==lookout::NodeScanState::Starting);
        // Alone, a node cannot be spared: EVEN's list at the ordinary stay.
        link::Plan p;plan::deal(linger,true,0,1,Deal::dwellMs,p);assert(p.count==sizeof NodeRotation::plain && p.dwellMs==Deal::dwellMs);
    }
    {   // CUSTOM as a new board has it (every pass, every pass, one in two, one in four): 4, 4, 2 and 1 visits a round.
        for(const unsigned nodes:sizes) {
            const Fleet f=dealt(nodes,custom);
            assert(f.bluetooth==NodeRoles::wanted(nodes) && !f.lingering && everyChannel(f) && total(f)==84);
            for(const uint8_t c:NodeRotation::plain){constexpr unsigned want[d::Groups]={4,4,2,1};assert(f.visits[c]==want[d::groupOf(c)]);}
            assert(near(f.time[d::Busy24],8/84.0) && near(f.time[d::Busy5],32/84.0) && near(f.time[d::Other5],34/84.0) && near(f.time[d::Other24],10/84.0));
            // With the longer stay: the same nodes linger as LINGER's, at 500 ms.
            const Fleet g=dealt(nodes,customLong);const unsigned wifi=nodes-static_cast<unsigned>(NodeRoles::wanted(nodes));
            assert(g.lingering==plan::lingerers(linger,wifi) && g.longMs==d::customLongMs && g.stayMs==Deal::dwellMs && everyChannel(g));
            for(const uint8_t c:NodeRotation::plain)assert(g.visits[c]==(g.sweeping>=2?f.visits[c]:d::groupOf(c)<=d::Busy5?2u:1u));   // One node left to sweep: coarser, 2, 2, 1, 1.
        }
    }
    {   // Every CUSTOM there is, for every number of nodes, with 5 GHz and without: no channel left out, no share
        // over what an Assign holds or empty, the groups in the order asked, and to the letter whenever it fits.
        unsigned exact=0,coarser=0;
        for(unsigned own=0;own<256;++own)for(std::size_t all=1;all<=Deal::most;++all)for(unsigned wide=0;wide<2;++wide) {
            const Chosen c{d::Custom,static_cast<uint8_t>(own),false};
            unsigned visits[256]{};
            if(!wide && all>6) {     // More nodes with no 5 GHz than a short round has visits: each is still given a channel, and a 2.4 GHz one.
                for(std::size_t place=0;place<all;++place){uint8_t out[link::Plan::most];const std::size_t n=plan::share(c,false,place,all,out,sizeof out);assert(n);for(std::size_t k=0;k<n;++k)assert(out[k]>=2 && out[k]<=13);}
                continue;
            }
            for(std::size_t place=0;place<all;++place) {
                uint8_t out[link::Plan::most];const std::size_t n=plan::share(c,wide,place,all,out,sizeof out);
                assert(n && n<=link::Plan::most);
                for(std::size_t k=0;k<n;++k){assert(wide || out[k]<=14);++visits[out[k]];}
            }
            unsigned times[d::Groups]{};
            for(const uint8_t ch:NodeRotation::plain) {
                if(!wide && ch>14){assert(!visits[ch]);continue;}
                assert(visits[ch] && (!times[d::groupOf(ch)] || times[d::groupOf(ch)]==visits[ch]));
                times[d::groupOf(ch)]=visits[ch];
            }
            assert(!visits[link::reportChannel]);
            bool letter=true;
            for(unsigned g=0;g<d::Groups;++g)for(unsigned h=0;h<d::Groups;++h) {
                if(!times[g] || !times[h])continue;
                if(d::customEvery(c.custom,g)<d::customEvery(c.custom,h))assert(times[g]>=times[h]);      // Asked for more often: never visited less.
                if(d::customEvery(c.custom,g)==d::customEvery(c.custom,h))assert(times[g]==times[h]);
                letter=letter && times[g]*d::customEvery(c.custom,g)==times[h]*d::customEvery(c.custom,h);
            }
            const bool fitsAsAsked=plan::fits(plan::candidate(plan::exact(c),1),wide,all,link::Plan::most);
            assert(!fitsAsAsked || letter);
            ++(letter?exact:coarser);
        }
        assert(exact>coarser);
        // Six nodes and more, with 5 GHz: five sweep, and only the longest rounds there are do not fit them.
        unsigned over=0;
        for(unsigned own=0;own<256;++own)over+=!plan::fits(plan::candidate(plan::exact({d::Custom,static_cast<uint8_t>(own),false}),1),true,5,link::Plan::most);
        std::printf("  CUSTOM: %u of %u deals to the letter, %u coarser; of 256 settings %u are too long for five nodes that sweep\n",exact,exact+coarser,coarser,over);
        // A channel in every sweep rests on three nodes whenever three sweep, in a round of three sweeps or more.
        for(unsigned own=0;own<256;++own)for(std::size_t all=3;all<=Deal::most;++all) {
            const Chosen c{d::Custom,static_cast<uint8_t>(own),false};
            const plan::Round r=plan::fitted(plan::exact(c),true,all,link::Plan::most);
            if(r.sweeps<3)continue;
            uint32_t holders[256]{};
            plan::walk(r,true,all,[&](uint8_t ch,std::size_t node,uint8_t){holders[ch]|=1u<<node;});
            for(const uint8_t ch:NodeRotation::plain)if(r.times[d::groupOf(ch)]==r.sweeps)assert(__builtin_popcount(holders[ch])>=3);
        }
    }
    {   // A node with no 5 GHz: 2.4 GHz only whatever the plan, at the ordinary stay, and never the one that lingers.
        for(const Chosen& c:{balance,even,linger,custom,customLong}) {
            static Deal deal;deal=Deal{};link::Plan p;link::Status s;s.build=21;
            const uint8_t low[3]{0x02,0xB0,1};
            for(unsigned turn=0;turn<2;++turn) {
                for(unsigned i=0;i<5;++i)hello(deal,i,1000+i,true,c,p);
                assert(deal.hello(low,s,1010,true,p,0,c));deal.radio(low,link::Wifi24Ghz);       // No Bluetooth either, so it sweeps.
            }
            assert(deal.hello(low,s,1020,true,p,0,c) && !p.bluetooth && p.count && p.dwellMs==Deal::dwellMs);
            unsigned seen[256]{};for(unsigned k=0;k<p.count;++k){assert(p.channels[k]>=2 && p.channels[k]<=13);++seen[p.channels[k]];}
            for(unsigned ch=2;ch<=13;++ch)assert(seen[ch]);                                      // Alone of its kind: every 2.4 GHz channel but the meeting one.
        }
    }
    {   // A changed plan is every node's after one Hello each, and so is PASSIVE SCAN: no node is left on the old.
        static Deal deal;deal=Deal{};link::Plan p;
        for(unsigned i=0;i<12;++i)hello(deal,i,1000+i,true,balance,p);
        const Fleet was=count(deal,12,2000,true,balance);
        assert(total(was)==NodeRotation::roundLength && was.asking==12);
        const Fleet now=count(deal,12,3000,false,linger);                // One Hello from each, no more.
        assert(now.asking==0 && now.bluetooth==2 && now.lingering==2 && now.sweeping==8 && now.longMs==1000);
        for(const uint8_t c:NodeRotation::plain)assert(now.visits[c]==3);
        lookout::NodeDiagnostics list[Deal::most];unsigned passive=0,long1=0;
        assert(deal.diagnostics(list,Deal::most,3100)==12);
        for(unsigned i=0;i<12;++i){passive+=!list[i].askedActive;long1+=list[i].askedDwellMs==1000;}
        assert(passive==12 && long1==2);                                 // And the NODES page is told what each was asked.
        const Fleet back=count(deal,12,4000,true,balance);               // Back again: what it was, to the letter.
        assert(back.asking==12 && total(back)==NodeRotation::roundLength);
        for(unsigned i=0;i<12;++i)assert(back.each[i].count==was.each[i].count && back.each[i].dwellMs==was.each[i].dwellMs && !std::memcmp(back.each[i].channels,was.each[i].channels,was.each[i].count));
        // The nodes that listen for Bluetooth are told to ask or not as the rest are.
        for(unsigned i=0;i<12;++i)if(now.each[i].bluetooth)assert(!now.each[i].active && back.each[i].bluetooth && back.each[i].active);
    }
    std::puts("node scan plan: visits a round and share of the Wi-Fi nodes' time by group (1 6 11 / busy 5G / other 5G / other 2.4G; channel 1 is at every visit, in no round)");
    for(const unsigned nodes:{6u,12u}) {
        row("BALANCE",dealt(nodes,balance));row("EVEN",dealt(nodes,even));row("LINGER",dealt(nodes,linger));
        row("CUSTOM 1/1/2/4",dealt(nodes,custom));row("CUSTOM 1/1/2/4 LONGER",dealt(nodes,customLong));
    }
    std::puts("node scan plan: BALANCE is the round as it was; EVEN, LINGER and CUSTOM as promised for 3, 6, 12 and 18 nodes; a changed plan and PASSIVE reach every node in one Hello each");
}
