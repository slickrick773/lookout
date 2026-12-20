#include "../firmware/xiao_c5_node/src/bench_productive.h"
#include <cassert>
#include "fleet_stagger_bench.h"
int main() {
    using namespace lookout::fleetbench;
    RecentHighs fleet;
    const uint32_t t=UINT32_MAX-200;
    fleet.observe(1,t);fleet.observe(166,t);
    assert(fleet.select(t)==Targets{});
    fleet.observe(6,t);
    assert((fleet.select(t)==Targets{6,0}));
    fleet.observe(9,t+500);
    assert((fleet.select(t+500)==Targets{6,9}));
    fleet.observe(11,t+600);
    assert((fleet.select(t+600)==Targets{6,9}));
    assert((fleet.select(t+15000)==Targets{9,11}));
    assert((fleet.select(t+15500)==Targets{11,0}));
    assert(fleet.select(t+15600)==Targets{});
    for(unsigned place=0;place<3;++place) {
        Plan partition{};
        for(unsigned ch=2+place;ch<=13;ch+=3)partition.channels[partition.count++]=ch;
        for(Targets targets:{Targets{},Targets{6,0},Targets{6,9},Targets{9,0}}) {
            auto planned=partition;
            stagger(planned,place,targets);
            unsigned next=0;
            for(unsigned i=0;i<planned.count;++i) {
                const auto ch=planned.channels[i];
                assert(std::count(planned.channels,planned.channels+planned.count,ch)==1);
                if(ch==targets[0] || ch==targets[1])continue;
                while(next<partition.count && (partition.channels[next]==targets[0] || partition.channels[next]==targets[1]))++next;
                assert(next<partition.count && ch==partition.channels[next++]);
            }
            for(unsigned i=0;i<partition.count;++i)
                assert(std::count(planned.channels,planned.channels+planned.count,partition.channels[i])==1);
            if(targets[0])assert(planned.channels[place*planned.count/3]==targets[0]);
            if(targets[1])assert(planned.channels[(place*planned.count/3+planned.count/2)%planned.count]==targets[1]);
            if(!targets[0])assert(planned.count==partition.count);
        }
    }
    constexpr uint8_t pool[]={2,3,4,5,6,7,8,9,10,11,12,13};
    for (const uint8_t target : {6,9}) {
        unsigned visits[14]{};
        for (unsigned place=0;place<3;++place) {
            Plan plan{};
            plan.dwellMs=110;
            camp(plan,place,target,pool);
            assert(plan.dwellMs==110);
            if (place==0) assert(plan.count==1 && plan.channels[0]==target);
            else assert(plan.count==5 || plan.count==6);
            for(unsigned i=0;i<plan.count;++i) ++visits[plan.channels[i]];
            auto before=plan;
            camp(plan,place,0,pool);
            assert(plan.count==before.count && std::equal(plan.channels,plan.channels+plan.count,before.channels));
        }
        for(auto channel:pool) assert(visits[channel]==1);
    }
    uint8_t local[]={2,0,0,0,0,1};
    assert(!productive::directHigh(local,"PineapplX_SYNTH",0));
    assert(productive::directHigh(local,"Pineapple_SYNTH",0));
    assert(productive::directHigh(local,"",skateboard::core::networkRemoteId));
    productive::Recent recent;
    productive::Recent::Plan plan{};
    plan.count=3;plan.channels[0]=6;plan.channels[1]=9;plan.channels[2]=11;
    const uint32_t start=UINT32_MAX-100;
    recent.observe(plan,1,start);
    assert(!recent.choose(plan,start));
    recent.observe(plan,6,start);
    recent.observe(plan,9,start+20);
    assert(recent.choose(plan,start+30)==6);
    assert(recent.choose(plan,start+40)==9);
    assert(recent.choose(plan,start+14999)==6);
    assert(recent.choose(plan,start+15000)==9);
    assert(!recent.choose(plan,start+15020));
    recent.observe(plan,6,start+15500);
    recent={};
    assert(!recent.choose(plan,start+15500));
}
