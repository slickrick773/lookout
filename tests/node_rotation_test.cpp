// The nodes' rotation: every channel is still covered by someone, each as often as the table
// says, the busy ten most, and no node is sent more than an Assign can hold.
#include "node_rotation.h"
#include "skateboard/core/node_link.h"
#include <cassert>
#include <cstdio>
int main() {
    using lookout::NodeRotation;
    namespace link=skateboard::core::nodelink;
    static_assert(NodeRotation::roundLength==105,"the round's size");
    assert(NodeRotation::counted()==NodeRotation::roundLength);          // The table and the round agree on the size.
    unsigned round[256]{};
    for(std::size_t i=0;i<NodeRotation::roundLength;++i)++round[NodeRotation::at(i)];
    assert(!round[0]);                                                  // No slot of the round was left unfilled.
    assert(!round[link::reportChannel]);                                // The meeting channel is the node's own business.
    assert(sizeof NodeRotation::often/sizeof NodeRotation::often[0]==sizeof NodeRotation::plain);
    for(std::size_t i=0;i<sizeof NodeRotation::plain;++i) {
        const uint8_t c=NodeRotation::plain[i];
        assert(NodeRotation::often[i].channel==c && round[c]==NodeRotation::often[i].times);
        const bool quiet=(c>=100 && c<=144) || c==12 || c==13,between=(c>=2 && c<=5) || (c>=7 && c<=10);
        bool busy=false;for(const uint8_t b:NodeRotation::again)busy|=b==c;
        assert(round[c]==(quiet?1u:between?2u:busy?6u:3u));
    }
    // Three sweeps of the same length, the busy ten twice in each.
    const std::size_t sweep=NodeRotation::roundLength/NodeRotation::sweeps;
    for(std::size_t s=0;s<NodeRotation::sweeps;++s)for(const uint8_t b:NodeRotation::again) {
        unsigned seen=0;
        for(std::size_t i=0;i<sweep;++i)seen+=NodeRotation::at(s*sweep+i)==b;
        assert(seen==2);
    }
    unsigned listed=0;for(unsigned c=0;c<256;++c)listed+=round[c]!=0;
    assert(listed==sizeof NodeRotation::plain);                        // Nothing in the round that is not in the plain list.
    // Dealt to two nodes and up: together exactly the round, each share within an Assign.
    for(std::size_t total=2;total<=32;++total) {
        unsigned dealt[256]{};std::size_t all=0;
        for(std::size_t place=0;place<total;++place) {
            uint8_t out[link::Plan::most];
            const std::size_t n=NodeRotation::share(place,total,out,sizeof out);
            assert(n && n<=link::Plan::most);
            for(std::size_t i=0;i<n;++i)++dealt[out[i]];
            all+=n;
        }
        assert(all==NodeRotation::roundLength);
        for(unsigned c=0;c<256;++c)assert(dealt[c]==round[c]);
        // With three nodes or more, no busy channel rests on fewer than three of them.
        if(total>=3)for(const uint8_t b:NodeRotation::again) {
            unsigned holders=0;
            for(std::size_t place=0;place<total;++place) {
                uint8_t out[link::Plan::most];bool has=false;
                const std::size_t n=NodeRotation::share(place,total,out,sizeof out);
                for(std::size_t i=0;i<n;++i)has|=out[i]==b;
                holders+=has;
            }
            assert(holders>=3);
        }
    }
    // One node alone cannot be sent a round: it gets the plain list, each channel once.
    uint8_t alone[link::Plan::most];
    assert(NodeRotation::share(0,1,alone,sizeof alone)==sizeof NodeRotation::plain);
    for(std::size_t i=0;i<sizeof NodeRotation::plain;++i)assert(alone[i]==NodeRotation::plain[i]);
    assert(NodeRotation::share(0,0,alone,sizeof alone)==0 && NodeRotation::share(3,3,alone,sizeof alone)==0);
    // Nodes with no 5 GHz share the round's 2.4 GHz visits and nothing else: thirty, as often
    // as the round has each, whole however many share them.
    unsigned low[256]={};std::size_t lowAll=0;
    for(unsigned c=1;c<=14;++c){low[c]=round[c];lowAll+=round[c];}
    assert(lowAll==NodeRotation::lowLength && low[6]==6 && low[11]==6 && low[2]==2 && low[13]==1 && low[1]==0 && low[14]==0);
    for(std::size_t total=1;total<=6;++total) {
        unsigned dealt[256]={};std::size_t all=0;
        for(std::size_t place=0;place<total;++place) {
            uint8_t out[link::Plan::most];
            const std::size_t n=NodeRotation::shareLow(place,total,out,sizeof out);
            assert(n && n<=link::Plan::most);
            for(std::size_t i=0;i<n;++i){assert(out[i]>=2 && out[i]<=13);++dealt[out[i]];}
            all+=n;
        }
        assert(all==NodeRotation::lowLength);
        for(unsigned c=0;c<256;++c)assert(dealt[c]==low[c]);
    }
    assert(NodeRotation::shareLow(0,0,alone,sizeof alone)==0 && NodeRotation::shareLow(2,2,alone,sizeof alone)==0);
    assert(NodeRotation::shareLow(0,1,alone,7)==7);                       // No more than there is room for.
    std::printf("node rotation: 105 visits a round, quiet channels once, between channels twice, busy ten six times, the rest three; every share fits an Assign\n");
}
