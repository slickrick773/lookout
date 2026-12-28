// A watcher's count of what nodes hand over (src/manager_watch.h), on the desk: reports counted once each
// however often sent, the ones never heard told by their numbers, networks overheard set beside what a
// node says was acknowledged, Bluetooth frames likewise, and a node that starts again. Made-up nodes,
// networks and devices, locally administered addresses.
#include "manager_watch.h"
#include <cassert>
#include <cstdio>
namespace link=skateboard::core::nodelink;
using lookout::manager::Watch;
namespace {
const uint8_t one[3]{0xA0,0x00,0x01},two[3]{0xB0,0x00,0x02};
size_t hello(uint8_t* out,const uint8_t node[3],uint32_t sent,uint32_t up) {link::Status s;s.build=20;s.sent=sent;s.upSeconds=up;return link::writeHello(out,250,0,node,s);}
size_t report(uint8_t* out,const uint8_t node[3],uint16_t sequence,int networks,uint8_t first=0) {
    link::ReportWriter w(out,250);assert(w.begin(0,node,sequence));
    for(int i=0;i<networks;++i){link::Network n;n.bssid[0]=0x02;n.bssid[4]=first;n.bssid[5]=static_cast<uint8_t>(i);n.channel=6;std::snprintf(n.name,sizeof n.name,"MADE UP %d",i);assert(w.add(n));}
    return w.size();
}
size_t bluetooth(uint8_t* out,const uint8_t node[3],int devices,uint8_t first) {
    link::BluetoothWriter w(out,250);assert(w.begin(0,node));
    for(int i=0;i<devices;++i){skateboard::core::BleHeard d;d.address[0]=0x02;d.address[4]=first;d.address[5]=static_cast<uint8_t>(i);d.signal=-60;assert(w.add(d));}
    return w.size();
}
}
int main() {
    uint8_t f[250];
    {   // Reports: once each, the same again not counted, a number never heard counted missed.
        Watch w;
        w.take(f,hello(f,one,100,10),0);
        w.take(f,report(f,one,7,3),0);
        w.take(f,report(f,one,7,3),0);w.take(f,report(f,one,7,3),0);            // Sent again twice.
        w.take(f,report(f,one,8,2),0);
        w.take(f,report(f,one,11,4),0);                                         // 9 and 10 never heard.
        w.take(f,report(f,one,10,1),0);                                         // One from before, late: not counted again as new.
        w.take(f,hello(f,one,112,13),0);
        assert(w.count()==1);
        const Watch::Node& n=w.node(0);
        assert(n.hellos==2 && n.reports==3 && n.reportRepeats==3 && n.reportsMissed==2 && n.networks==9);
        assert(n.acknowledged()==12 && n.overheard()==9);                       // Its handheld had 12; 9 were overheard between the two Hellos.
        // What came before the first Hello is counted, and is not in the comparison.
        Watch early;early.take(f,report(f,one,1,5),0);early.take(f,hello(f,one,5,3),0);early.take(f,report(f,one,2,6),0);early.take(f,hello(f,one,11,6),0);
        assert(early.node(0).networks==11 && early.node(0).acknowledged()==6 && early.node(0).overheard()==6);
    }
    {   // The numbers go round: 65535 then 0 is the next, not a miss.
        Watch w;w.take(f,report(f,one,65534,1),0);w.take(f,report(f,one,65535,1),0);w.take(f,report(f,one,0,1),0);w.take(f,report(f,one,2,1),0);
        assert(w.node(0).reports==4 && w.node(0).reportsMissed==1 && w.node(0).reportRepeats==0);
    }
    {   // Two nodes apart; Bluetooth frames by their bytes; other kinds counted; what is not a node's left alone.
        Watch w;
        w.take(f,report(f,one,1,2),0);w.take(f,report(f,two,1,3),0);w.take(f,report(f,two,2,1),0);
        w.take(f,bluetooth(f,two,4,1),0);w.take(f,bluetooth(f,two,4,1),0);      // The same frame again.
        w.take(f,bluetooth(f,two,4,2),0);w.take(f,bluetooth(f,two,2,3),0);
        link::Diagnostics d;uint8_t detail[64];const size_t size=link::writeDetail(detail,sizeof detail,0,one,d);assert(size);w.take(detail,size,0);
        link::Plan p;p.count=1;p.channels[0]=6;uint8_t assign[250];w.take(assign,link::writeAssign(assign,sizeof assign,0,one,p),0);   // A handheld's.
        link::PositionNow at;uint8_t position[64];w.take(position,link::writePosition(position,sizeof position,0,two,at),0);
        w.take(f,report(f,one,2,2),1);                                          // Another network's.
        uint8_t noise[40]{};w.take(noise,sizeof noise,0);w.take(nullptr,0,0);
        assert(w.count()==2 && w.node(0).reports==1 && w.node(0).others==1 && w.node(1).reports==2 && w.node(1).networks==4);
        assert(w.node(1).bluetooth==3 && w.node(1).bluetoothRepeats==1 && w.node(1).devices==10);
        const Watch::Totals t=w.totals();
        assert(t.nodes==2 && t.reports==3 && t.networks==6 && t.bluetooth==3 && t.devices==10 && t.others==1 && t.bad==0 && t.reportsMissed==0);
        f[report(f,one,3,2)-1]=40;w.take(f,report(f,one,3,2)-3,0);              // Cut short: bad, and not counted.
        assert(w.node(0).bad==1 && w.node(0).reports==1);
    }
    {   // A node that starts again: its numbers begin again, and that is no miss; the comparison begins again.
        Watch w;
        w.take(f,hello(f,one,500,900),0);w.take(f,report(f,one,400,5),0);w.take(f,hello(f,one,505,903),0);
        w.take(f,hello(f,one,0,2),0);w.take(f,report(f,one,0,4),0);w.take(f,report(f,one,1,4),0);w.take(f,hello(f,one,8,5),0);
        const Watch::Node& n=w.node(0);
        assert(n.restarts==1 && n.reportsMissed==0 && n.reports==3 && n.acknowledged()==8 && n.overheard()==8);
    }
    {   // More nodes than are kept: the rest counted as such, none of the kept disturbed.
        Watch w;
        for(unsigned i=0;i<Watch::most+3;++i){const uint8_t id[3]{0xC0,0,static_cast<uint8_t>(i)};w.take(f,report(f,id,1,1),0);}
        assert(w.count()==Watch::most && w.noRoom()==3 && w.totals().reports==Watch::most);
    }
    {   // The air's side: a frame's sendings counted, the radio's own again told from the code's, answered or not.
        using lookout::manager::AirWatch;
        AirWatch a;
        const uint8_t node[6]{0x02,0,0,0xA0,0x00,0x01},hand[6]{0x02,0,0,0xD0,0x00,0x09},other[6]{0x02,0,0,0xB0,0x00,0x02};
        const size_t r1=report(f,one,1,3);
        a.sending(node,hand,f,r1,false);a.answer(node);                         // Once, answered.
        const size_t r2=report(f,one,2,3);
        a.sending(node,hand,f,r2,false);a.sending(node,hand,f,r2,true);a.sending(node,hand,f,r2,true);a.answer(node);   // Three times: the radio's again twice, no answer heard between.
        const size_t r3=report(f,one,3,2);
        a.sending(node,hand,f,r3,false);a.answer(node);a.sending(node,hand,f,r3,false);a.answer(node);   // Answered, and yet asked again by the code.
        link::Plan p;p.count=1;p.channels[0]=6;uint8_t assign[250];const size_t as=link::writeAssign(assign,sizeof assign,0,one,p);
        a.sending(hand,node,assign,as,false);a.answer(hand);
        a.answer(other);                                                        // For a board that has sent nothing: no one's.
        assert(a.count()==2);
        const AirWatch::Pair up=a.pair(0),down=a.pair(1);
        assert(up.frames==3 && up.sendings==6 && up.radioAgain==2 && up.codeAgain==1 && up.againUnanswered==2 && up.againAnswered==1 && up.answers==4 && up.assigns==0);
        assert(up.times[0]==1 && up.times[1]==1 && up.times[2]==1 && up.times[3]==0 && up.times[4]==0);
        assert(down.frames==1 && down.sendings==1 && down.assigns==1 && down.answers==1 && down.times[0]==1);
        assert(a.quiet().stretches==1 && a.quiet().sendings==3);              // The three sendings of the second report.
        {   // Stretches with no answer, by how long they ran; two sendings before an answer is not one.
            AirWatch q;
            q.sending(node,hand,f,r1,false,1000);q.answer(node,1001);
            q.sending(node,hand,f,r2,false,2000);q.sending(node,hand,f,r2,true,2004);q.answer(node,2005);
            q.sending(node,hand,f,r3,false,3000);q.sending(other,hand,f,r3,false,3050);q.sending(node,hand,f,r3,true,3100);q.sending(other,hand,f,r3,true,3190);q.answer(other,3200);
            q.sending(node,hand,f,r1,false,5000);q.sending(node,hand,f,r1,true,5600);q.sending(node,hand,f,r1,true,6400);q.answer(hand,6450);q.answer(node,6500);   // The handheld's own answer from a node ends nothing here: it has sent nothing.
            assert(q.quiet().stretches==2 && q.quiet().sendings==7 && q.quiet().longestMs==1500 && q.quiet().totalMs==1700 && q.quiet().by[3]==1 && q.quiet().by[5]==1);
        }
        for(int i=0;i<7;++i)a.sending(other,hand,f,r1,i>0);                     // Seven times: five or more.
        assert(a.pair(2).times[4]==1 && a.pair(2).radioAgain==6 && a.pair(2).frames==1);
        for(unsigned i=0;i<AirWatch::most;++i){const uint8_t more[6]{0x02,0,0,0xE0,0,static_cast<uint8_t>(i)};a.sending(more,hand,f,r1,false);}
        assert(a.count()==AirWatch::most && a.noRoom()==3);
    }
    std::printf("manager watch: reports once each, missed ones by their numbers, overheard beside acknowledged, Bluetooth by its bytes, a restart no miss\n");
}
