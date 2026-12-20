// What a node did on each channel: gathered between lines, a line for every channel asked for.
#include "node_channel_record.h"
#include <cassert>
#include <cstdio>
#include <string>
static int fields(const std::string& line) {int n=1;for(char c:line)n+=c==',';return n;}
int main() {
    using lookout::NodeChannels;
    static NodeChannels c;
    const uint8_t plan[]={6,44,124};
    c.asked(plan,3);assert(c.count()==3 && c.at(0).channel==6 && c.at(2).channel==124);
    c.activity({6,40,-55,220});c.activity({6,10,-70,110});c.activity({44,0,-128,110});
    c.network(6);c.network(6);c.network(44);c.network(0);
    assert(c.at(0).frames==50 && c.at(0).listenedMs==330 && c.at(0).strongest==-55 && c.at(0).networks==2);
    assert(c.at(1).frames==0 && c.at(1).listenedMs==110 && c.at(1).strongest==-128 && c.at(1).networks==1);
    assert(c.at(2).frames==0 && c.at(2).listenedMs==0 && c.at(2).networks==0);      // Asked for and never listened on: still a line.
    const uint8_t id[3]={0x02,0xAB,0x0C};char line[128];
    c.scanTotals(6,{3,1,32});c.scanTotals(6,{3,1,32}); // Repeated snapshot.
    std::size_t n=NodeChannels::format(line,sizeof line,90500,id,12,c.at(0));
    assert(n && std::string(line)=="90500,02AB0C,12,6,330,50,-55,2,3,1,32\n");
    n=NodeChannels::format(line,sizeof line,90500,id,12,c.at(1));assert(n && std::string(line)=="90500,02AB0C,12,44,110,0,,1,,,\n");
    n=NodeChannels::format(line,sizeof line,90500,id,12,c.at(2));assert(n && std::string(line)=="90500,02AB0C,12,124,0,0,,0,,,\n");
    const std::string header=NodeChannels::header;assert(fields(header)==11 && fields(line)==11 && header.back()=='\n');
    // A channel outside the plan is counted as well; written() starts the counts again and keeps the channels.
    c.activity({149,5,-80,60});assert(c.count()==4 && c.at(3).channel==149 && c.at(3).frames==5);
    c.written();assert(c.count()==4 && c.at(0).channel==6 && c.at(0).frames==0 && c.at(0).listenedMs==0 && c.at(0).strongest==-128 && c.at(3).frames==0);
    assert(!c.at(0).sampled);
    c.scanTotals(44,{19,4,67});
    // A new plan keeps what its channels had gathered and lets the others go.
    c.activity({44,7,-60,110});
    const uint8_t next[]={44,44,0,157};c.asked(next,4);
    assert(c.count()==2 && c.at(0).channel==44 && c.at(0).frames==7 && c.at(0).scans.attempts==19 && c.at(1).channel==157 && c.at(1).frames==0);
    c.restarted();assert(!c.at(0).sampled && c.at(0).frames==7);
    c.scanTotals(44,{0,0,0});
    assert(NodeChannels::format(line,sizeof line,1,id,1,c.at(0)) && std::string(line)=="1,02AB0C,1,44,110,7,-60,0,0,0,0\n");
    // Never more than there is room for; the largest line fits and too little room gives nothing.
    uint8_t all[64];for(int i=0;i<64;++i)all[i]=static_cast<uint8_t>(i+1);
    c.asked(all,64);assert(c.count()==NodeChannels::most);
    c.activity({200,1,-50,10});assert(c.count()==NodeChannels::most);
    NodeChannels::Slot big;big.channel=177;big.frames=big.listenedMs=big.networks=0xFFFFFFFFu;big.strongest=-127;
    big.sampled=true;big.scans={0xffffffffu,0xffffffffu,0xffffffffu};
    const uint8_t ff[3]={0xFF,0xFF,0xFF};
    assert(NodeChannels::format(line,sizeof line,0xFFFFFFFFu,ff,32,big) && fields(line)==11 && NodeChannels::format(line,30,0xFFFFFFFFu,ff,32,big)==0);
    std::printf("node channels: a line for every channel asked for, counts between lines\n");
}
