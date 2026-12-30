// Which nodes listen for Bluetooth (node_roles.h), and what such a node hands over and when
// (ble_relay.h).
#include "node_roles.h"
#include "ble_relay.h"
#include <cassert>
#include <cstdio>
#include <vector>
using lookout::NodeRoles;using lookout::BleRelay;
int main() {
    // How many: none of one or two, one of three to eleven, two of twelve to sixteen, then three.
    assert(NodeRoles::wanted(0)==0 && NodeRoles::wanted(2)==0 && NodeRoles::wanted(3)==1 && NodeRoles::wanted(6)==1 && NodeRoles::wanted(11)==1);
    assert(NodeRoles::wanted(12)==2 && NodeRoles::wanted(16)==2 && NodeRoles::wanted(17)==3 && NodeRoles::wanted(32)==3);
    using One=NodeRoles::One;
    auto count=[](const std::vector<One>& n){std::size_t c=0;for(const One& o:n)c+=o.bluetooth;return c;};
    // Six live nodes that know the role: the lowest place gets it, and keeps it at the next deal.
    std::vector<One> six(6,One{true,true,false});
    assert(NodeRoles::deal(six.data(),six.size())==1 && six[0].bluetooth && count(six)==1);
    assert(NodeRoles::deal(six.data(),six.size())==1 && six[0].bluetooth && count(six)==1);
    // It goes silent: the next one takes it. It comes back: the one that has it keeps it.
    six[0].live=false;
    assert(NodeRoles::deal(six.data(),six.size())==1 && !six[0].bluetooth && six[1].bluetooth);
    six[0].live=true;
    assert(NodeRoles::deal(six.data(),six.size())==1 && !six[0].bluetooth && six[1].bluetooth && count(six)==1);
    // Down to two live nodes: both are wanted on Wi-Fi.
    for(std::size_t i=2;i<6;++i)six[i].live=false;
    assert(NodeRoles::deal(six.data(),six.size())==0 && count(six)==0);
    // Older firmware is never asked: three nodes, only the last knows the role.
    std::vector<One> mixed{{true,false,false},{true,false,false},{true,true,false}};
    assert(NodeRoles::deal(mixed.data(),mixed.size())==1 && mixed[2].bluetooth && count(mixed)==1);
    std::vector<One> old(6,One{true,false,false});
    assert(NodeRoles::deal(old.data(),old.size())==0 && count(old)==0);
    // Twelve: two. Seventeen: three. Back to eleven: one, the lowest that had it.
    std::vector<One> many(17,One{true,true,false});
    assert(NodeRoles::deal(many.data(),12)==2 && many[0].bluetooth && many[1].bluetooth);
    assert(NodeRoles::deal(many.data(),17)==3 && many[2].bluetooth && count(many)==3);
    for(std::size_t i=11;i<17;++i)many[i].live=false;
    assert(NodeRoles::deal(many.data(),17)==1 && many[0].bluetooth && count(many)==1);
    // A node whose radio has no 5 GHz is first for the role, wherever it sits: it takes it from
    // the one that had it, and keeps it at the next deal.
    std::vector<One> narrow(6,One{true,true,false});
    assert(NodeRoles::deal(narrow.data(),narrow.size())==1 && narrow[0].bluetooth);
    narrow[4].first=true;
    assert(NodeRoles::deal(narrow.data(),narrow.size())==1 && narrow[4].bluetooth && !narrow[0].bluetooth && count(narrow)==1);
    assert(NodeRoles::deal(narrow.data(),narrow.size())==1 && narrow[4].bluetooth && count(narrow)==1);
    // Two such nodes and one wanted: the one that has it keeps it, though the other sits lower.
    narrow[2].first=true;
    assert(NodeRoles::deal(narrow.data(),narrow.size())==1 && narrow[4].bluetooth && !narrow[2].bluetooth && count(narrow)==1);
    // It goes silent: the other such node takes it, not the lowest place.
    narrow[4].live=false;
    assert(NodeRoles::deal(narrow.data(),narrow.size())==1 && narrow[2].bluetooth && !narrow[0].bluetooth && count(narrow)==1);
    // Being first does not make a node able, nor make the role wanted of two.
    std::vector<One> unable{{true,true,false},{true,true,false},{true,false,false,true}};
    assert(NodeRoles::deal(unable.data(),unable.size())==1 && unable[0].bluetooth && !unable[2].bluetooth);
    std::vector<One> pair{{true,true,false},{true,true,false,true}};
    assert(NodeRoles::deal(pair.data(),pair.size())==0 && count(pair)==0);
    // Twelve with one such node: it and the lowest other. Then down to eleven: it alone.
    std::vector<One> dozen(12,One{true,true,false});dozen[7].first=true;
    assert(NodeRoles::deal(dozen.data(),dozen.size())==2 && dozen[7].bluetooth && dozen[0].bluetooth && count(dozen)==2);
    dozen[11].live=false;
    assert(NodeRoles::deal(dozen.data(),dozen.size())==1 && dozen[7].bluetooth && !dozen[0].bluetooth && count(dozen)==1);
    // A place marked for the role that is not live does not hold it.
    std::vector<One> stale{{false,true,true},{true,true,false},{true,true,false},{true,true,false}};
    assert(NodeRoles::deal(stale.data(),stale.size())==1 && !stale[0].bluetooth && stale[1].bluetooth);

    // The relay: first heard, due; heard again at once, not; ten seconds on, due again.
    std::vector<BleRelay::Entry> memory(BleRelay::room);
    BleRelay relay;relay.begin(memory.data());
    const uint8_t a[6]={0x02,0,0,0,0,1},b[6]={0x02,0,0,0,0,2},zero[6]={};
    assert(relay.due(a,-80,false,1000) && !relay.due(a,-80,false,4000) && !relay.due(a,-76,false,7000));
    assert(relay.due(a,-80,false,11000) && !relay.due(a,-80,false,12000));
    // 6 dB stronger than when last handed over: due at once; and so is a name it did not have.
    assert(relay.due(a,-74,false,13000) && !relay.due(a,-70,false,14000) && relay.due(a,-68,false,15000));
    assert(relay.due(a,-90,true,16000) && !relay.due(a,-90,true,17000) && !relay.due(a,-90,false,18000));
    // No reading is not a stronger one; a reading after none is.
    assert(relay.due(b,BleRelay::noSignal,false,1000) && !relay.due(b,BleRelay::noSignal,false,2000) && relay.due(b,-95,false,3000));
    // An address of all noughts is a device like any other.
    assert(relay.due(zero,-60,false,1000) && !relay.due(zero,-60,false,2000) && relay.used==3);
    // Something new is known of it: due at once, and once for each thing. A device sends its name, its maker's data and
    // its services in turn, and the list may know it by the one that comes last.
    {
        using D=skateboard::core::DeviceKind::Sighting;relay.begin(memory.data());std::memset(memory.data(),0,memory.size()*sizeof memory[0]);
        const uint8_t c[6]={0x02,0,0,0,0,3};uint32_t t=30000;
        D d{};d.company=skateboard::core::noCompany;
        const auto fresh=[&]{t+=100;const bool due=relay.due(c,-70,BleRelay::evidence(d),t);assert(!relay.due(c,-70,BleRelay::evidence(d),t+50));return due;};
        assert(!BleRelay::evidence(d) && fresh());
        d.name="MADE U";d.shortenedName=true;assert(fresh());           // A name cut short; then the whole of it.
        d.name="MADE UP";d.shortenedName=false;assert(fresh());
        d.company=0x0123;assert(fresh());d.makerData=0x0102;assert(fresh());d.makerData=0x0103;assert(fresh());
        d.service=0xFEAA;assert(fresh());d.moreServices[0]=0x1812;assert(fresh());
        // Less known in a later pass is nothing new, and neither is the same again.
        D less{};less.company=skateboard::core::noCompany;assert(!relay.due(c,-70,BleRelay::evidence(less),t+200) && !relay.due(c,-70,BleRelay::evidence(d),t+300));
        // Data that is never the same twice cannot have it handed over without end: thirty-two times at most.
        unsigned extra=0;for(unsigned i=0;i<4000;++i){d.makerData=static_cast<uint16_t>(0x2000+i);extra+=relay.due(c,-70,BleRelay::evidence(d),t+400+i);}
        assert(extra<=32);
        relay.begin(memory.data());std::memset(memory.data(),0,memory.size()*sizeof memory[0]);
        assert(relay.due(a,-90,1,16000) && relay.due(b,-95,0,16000) && relay.due(zero,-60,0,16000));
    }
    // Three quarters full: emptied, and everything is due again.
    uint8_t one[6]={0x02,1,0,0,0,0};
    for(unsigned i=0;relay.used<BleRelay::room*3/4;++i){one[4]=static_cast<uint8_t>(i>>8);one[5]=static_cast<uint8_t>(i);assert(relay.due(one,-70,false,20000));}
    assert(relay.emptied==0 && !relay.due(a,-90,true,20000));
    one[3]=1;assert(relay.due(one,-70,false,20000) && relay.emptied==1 && relay.used==1);
    assert(relay.due(a,-90,true,20000) && !relay.due(a,-90,true,20001));
    // With no memory everything is due: nothing is held back for want of it.
    BleRelay none;assert(none.due(a,-80,false,0) && none.due(a,-80,false,1));
    std::printf("node roles: how many listen for Bluetooth, who, and what one hands over when\n");
}
