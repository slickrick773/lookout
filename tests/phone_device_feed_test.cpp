// The Bluetooth devices waiting for the phone: each once for a connection, in the order first
// heard, refreshed while heard, dropped after a minute unheard, and counted when turned away.
#include "phone_device_feed.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>

using Feed=lookout::PhoneDeviceFeed<8,64>;
static Feed::Bt heard(unsigned id,uint32_t at,int8_t rssi=-70) {
    Feed::Bt bt{};
    bt.mac[0]=2;bt.mac[4]=static_cast<uint8_t>(id>>8);bt.mac[5]=static_cast<uint8_t>(id);bt.rssi=rssi;bt.at=at;bt.random=true;
    return bt;
}
int main() {
    auto owned=std::make_unique<Feed>();Feed& feed=*owned;Feed::Bt bt;
    assert(feed.next(bt,0)==0 && feed.pending()==0);

    // In the order first heard, and each once: heard again after the phone had it, it does not wait again.
    for(unsigned i=0;i<5;++i)feed.observe(heard(i,1000));
    assert(feed.pending()==5);
    for(unsigned i=0;i<5;++i)assert(feed.next(bt,1100)==1 && bt.mac[5]==i);
    assert(feed.next(bt,1100)==0 && feed.given()==5);
    for(unsigned i=0;i<5;++i)feed.observe(heard(i,2000));
    assert(feed.pending()==0 && feed.next(bt,2000)==0);

    // Heard again while waiting: one place in the line, the newest reading, a name and a maker kept.
    auto named=heard(10,3000,-80);std::snprintf(named.name,sizeof named.name,"Made Up Tag");named.hasCompany=true;named.company=0x1234;
    feed.observe(named);feed.observe(heard(11,3000));
    feed.observe(heard(10,3500,-55));
    assert(feed.pending()==2);
    assert(feed.next(bt,3600)==1 && bt.mac[5]==10 && bt.rssi==-55 && bt.at==3500 && !std::strcmp(bt.name,"Made Up Tag") && bt.hasCompany && bt.company==0x1234);
    assert(feed.next(bt,3600)==1 && bt.mac[5]==11);

    // That it takes connections: said once while waiting is enough, and counted when it goes.
    {auto yes=heard(12,3700);yes.connectable=true;feed.observe(yes);feed.observe(heard(12,3800));feed.observe(heard(13,3800));}
    assert(feed.givenConnectable()==0 && feed.next(bt,3900)==1 && bt.mac[5]==12 && bt.connectable && feed.next(bt,3900)==1 && !bt.connectable && feed.givenConnectable()==1);

    // A name goes whole, and one longer than the table's twelve characters is counted.
    {auto longName=heard(14,3950);std::snprintf(longName.name,sizeof longName.name,"Made Up Tag With A Long Name");feed.observe(longName);}
    assert(feed.givenLongName()==0 && feed.next(bt,3960)==1 && !std::strcmp(bt.name,"Made Up Tag With A Long Name") && feed.givenLongName()==1);

    // A minute unheard: dropped and counted, not sent late. Still heard: it stays.
    feed.observe(heard(20,10000));feed.observe(heard(21,10000));
    feed.observe(heard(21,50000));
    assert(feed.next(bt,70000)==1 && bt.mac[5]==21 && feed.stale()==1 && feed.next(bt,70000)==0);
    feed.observe(heard(20,70000));                               // Never sent, so it may wait again.
    assert(feed.next(bt,70001)==1 && bt.mac[5]==20);

    // Full: a new one is turned away and counted, unless the longest waiting has had its minute.
    for(unsigned i=30;i<38;++i)feed.observe(heard(i,100000));
    feed.observe(heard(38,100500));
    assert(feed.pending()==8 && feed.overflow()==1);
    feed.observe(heard(39,160000));
    assert(feed.pending()==8 && feed.overflow()==1 && feed.stale()==2);
    assert(feed.next(bt,160000)==1 && bt.mac[5]==39 && feed.stale()==9);   // The seven others had their minute too.
    assert(feed.pending()==0);

    // A new phone has had nothing.
    feed.observe(heard(0,200000));assert(feed.pending()==0);
    feed.forgetSent();
    feed.observe(heard(0,200000));assert(feed.next(bt,200000)==1 && bt.mac[5]==0);

    // The memory of what was sent starts again when it fills, without losing its place or stalling.
    const uint32_t before=feed.given();
    for(unsigned i=1000;i<1200;++i){feed.observe(heard(i,300000));assert(feed.next(bt,300000)==1);}
    assert(feed.given()==before+200);

    // Bluetooth only: what was sent goes again at the switch and once each ten seconds, not
    // within one; and outside that mode a device is still sent once.
    {
        Feed only;Feed::Bt got;
        only.mode(false,1000);only.observe(heard(1,1000));assert(only.next(got,1000)==1 && only.windows()==0);
        only.mode(false,2000);only.observe(heard(1,2000));assert(only.pending()==0);          // Once for a connection.
        only.mode(true,3000);assert(only.windows()==1);                                      // The switch: a window begins.
        only.observe(heard(1,3000));assert(only.next(got,3000)==1 && got.mac[5]==1);
        only.mode(true,6000);only.observe(heard(1,6000));assert(only.pending()==0 && only.windows()==1);   // The same window.
        only.mode(true,13000);assert(only.windows()==2);
        only.observe(heard(1,13000));only.observe(heard(2,13000));assert(only.pending()==2);  // The next window: again.
        assert(only.next(got,13000)==1 && only.next(got,13000)==1 && only.given()==4);
        only.mode(false,14000);only.observe(heard(1,14000));assert(only.pending()==0);         // Back: once, as before.
        only.mode(false,40000);only.observe(heard(1,40000));assert(only.pending()==0 && only.windows()==2);
        only.mode(true,0xfffffff0u);assert(only.windows()==3);only.mode(true,5);assert(only.windows()==3);   // A time that wraps.
        only.mode(true,0xfffffff0u+10000u);assert(only.windows()==4);
    }

    // Times that wrap.
    feed.observe(heard(5000,0xffffff00u));
    assert(feed.next(bt,10)==1 && bt.mac[4]==(5000>>8));
    std::printf("phone device feed: once for a connection, in order, refreshed, stale after a minute, again each window in Bluetooth only, full and wrap hold\n");
}
