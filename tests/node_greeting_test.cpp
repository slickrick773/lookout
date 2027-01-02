// Recorded Hellos said again to a handheld that has started since: answered, and no place, role or channel given for them.
// The node itself has its place at its second Hello. Keys, addresses and frames are made up; the lock and the dealing are the real ones.
#include "../src/manager_deal.h"
#include "../src/node_greeting.h"
#include "skateboard/core/node_lock.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <vector>
using namespace skateboard::core::nodelink;
struct Board {
    uint8_t address[6]{2,0,0,0x40,0,0};LockPeer peers[8];NodeLock lock;
    Board(uint8_t end,uint32_t start) {address[5]=end;on(start);}
    void on(uint32_t start) {static const uint8_t key[32]{1,2,3};const bool ok=lock.begin(key,address,start,peers,8);assert(ok);}
    std::vector<uint8_t> say(const uint8_t* frame,std::size_t n,const uint8_t to[6]) {
        LockTicket t;assert(lock.ticket(to,frame,n,t)==Say::Locked);std::vector<uint8_t> out(lockedMost);out.resize(lock.seal(t,to,frame,n,out.data(),out.size()));return out;
    }
    Heard hear(const std::vector<uint8_t>& s,const uint8_t from[6],const uint8_t to[6],uint8_t* in,std::size_t& n) {
        LockTicket t;const Heard opened=lock.open(s.data(),s.size(),from,to,in,n,t);return lock.judge(opened,from,t,in[3],in+5);
    }
};
int main() {
    const uint8_t all[6]{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    Board node(1,7),hand(2,9);uint8_t f[maxFrame],in[maxFrame];std::size_t n=0;
    auto deal=std::make_unique<lookout::manager::Deal>();
    unsigned answers=0;
    // As both handhelds do with one (main.cpp, manager.cpp): the plan said, or none for a Hello that was not taken.
    const auto hello=[&](const std::vector<uint8_t>& said,const uint8_t to[6],uint32_t now,Plan& plan) {
        if(hand.hear(said,node.address,to,in,n)!=Heard::Taken)return false;
        Status status;assert(readHello(in,n,status));
        if(hand.lock.heldUnproven(in+5)){plan=lookout::greeting::plan(status);++answers;return true;}
        return deal->hello(in+5,status,now,true,plan);
    };
    Status status;status.build=32;status.channels=12;
    std::vector<std::vector<uint8_t>> old;
    for(int i=0;i<700;++i){status.upSeconds=uint32_t(i*14);status.sweeps=uint32_t(i);const std::size_t size=writeHello(f,sizeof f,0,node.address+3,status);assert(size);old.push_back(node.say(f,size,all));}
    hand.on(10);uint32_t now=1000;Plan plan;
    for(const auto& s:old){const bool taken=hello(s,all,now,plan);assert(taken && !deal->live(now) && !deal->sweeping(now));now+=14000;}
    assert(answers==700);
    // The node itself, here now: greeted, and in its place at the next. What it is told first is short, and asks nothing of the air.
    std::size_t size=writeHello(f,sizeof f,0,node.address+3,status);
    assert(hello(node.say(f,size,all),all,now,plan) && !deal->live(now) && plan.count==2 && !plan.active && !plan.bluetooth);
    std::size_t out=writeAssign(f,sizeof f,0,node.address+3,plan);const auto answer=hand.say(f,out,all);
    assert(node.hear(answer,hand.address,all,in,n)==Heard::Taken);Plan told;assert(readAssign(in,n,told) && told.count==2);
    size=writeHello(f,sizeof f,0,node.address+3,status);
    assert(hello(node.say(f,size,hand.address),hand.address,now+2000,plan) && deal->live(now+2000)==1 && plan.count>2);
    // One that says no channels is on Bluetooth, and is left at it. One from before that role is not.
    status.channels=0;assert(lookout::greeting::plan(status).bluetooth && !lookout::greeting::plan(status).inquire);
    status.build=8;assert(!lookout::greeting::plan(status).bluetooth && lookout::greeting::plan(status).count==2);
    std::puts("node greeting: 700 old Hellos answered and none given a place; the node itself has one at its second");
}
