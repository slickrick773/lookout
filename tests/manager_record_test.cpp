// A manager's record (src/manager_record.h), on the desk: no row unless a handheld says it is recording and
// has said a place lately; a row's time and place are the handheld's; a thing heard again as it was gets no
// second row; a second handheld is not listened to while the first still speaks. Made-up nodes, networks,
// devices and a made-up place, locally administered addresses.
#include "manager_record.h"
#include <cassert>
#include <cstdio>
#include <string>
namespace link=skateboard::core::nodelink;
using lookout::manager::Record;
namespace {
const uint8_t node[3]{0xA0,0x00,0x01},hand[3]{0xC0,0x00,0x05},other[3]{0xC0,0x00,0x06};
size_t report(uint8_t* out,uint16_t sequence,int networks,int8_t signal=-60) {
    link::ReportWriter w(out,250);assert(w.begin(0,node,sequence));
    for(int i=0;i<networks;++i){link::Network n;n.bssid[0]=0x02;n.bssid[5]=static_cast<uint8_t>(i);n.channel=6;n.security=1;n.cipher=4;n.signal=signal;std::snprintf(n.name,sizeof n.name,"MADE UP %d",i);assert(w.add(n));}
    return w.size();
}
size_t bluetooth(uint8_t* out,int devices) {
    link::BluetoothWriter w(out,250);assert(w.begin(0,node));
    for(int i=0;i<devices;++i){skateboard::core::BleHeard d;d.address[0]=0x06;d.address[5]=static_cast<uint8_t>(i);d.signal=-70;d.company=76;assert(w.add(d));}
    return w.size();
}
size_t classic(uint8_t* out,int8_t signal,uint32_t kind,bool known=true) {
    link::ClassicWriter w(out,250);assert(w.begin(0,node));
    skateboard::core::ClassicHeard d;d.address[0]=0x0A;d.address[5]=0x31;d.signal=signal;d.signalKnown=known;d.classKnown=kind!=skateboard::core::noDeviceClass;d.deviceClass=d.classKnown?kind:0;d.named("MADE UP",7,false);
    assert(w.add(d));return w.size();
}
link::PositionNow said(bool fix,bool recording,uint32_t utc=1700000000) {
    link::PositionNow p;p.marks=static_cast<uint8_t>((fix?link::HasFix|link::HasTime:0)|(recording?link::Recording:0));
    if(fix){p.latitudeE7=5000000;p.longitudeE7=2500000;p.hdopTenths=12;p.utc=utc;}
    return p;
}
}
int main() {
    uint8_t f[250];std::string file;
    const auto keep=[&](const char* text,size_t length){file.append(text,length);return true;};
    static skateboard::core::RecordGate::Entry room[64];
    {   // The date and the time of day from seconds since 1970.
        skateboard::core::wigle::Stamp s;
        Record::civil(0,s);assert(s.year==1970 && s.month==1 && s.day==1 && !s.hour && !s.minute && !s.second);
        Record::civil(951782400,s);assert(s.year==2000 && s.month==2 && s.day==29 && !s.hour);
        Record::civil(1700000000,s);assert(s.year==2023 && s.month==11 && s.day==14 && s.hour==22 && s.minute==13 && s.second==20);
    }
    {   // No handheld, then one not recording, then one recording with no place: no row, and each counted.
        Record r(room,64);file.clear();
        assert(!r.wanted(1000));
        r.take(f,report(f,1,3),0,1000,keep);assert(file.empty() && r.counts().notRecording==3);
        r.place(hand,said(true,false),2000);assert(!r.wanted(2000));
        r.take(f,report(f,2,3),0,2100,keep);assert(file.empty() && r.counts().notRecording==6);
        r.place(hand,said(false,true),3000);assert(r.wanted(3000));
        r.take(f,report(f,3,3),0,3100,keep);assert(file.empty() && r.counts().noPlace==3);   // It has just said it has no place: the one said at 2000 is not used.
    }
    {
        Record r(room,64);file.clear();r.began();
        r.place(hand,said(false,true),1000);
        r.take(f,report(f,1,2),0,1100,keep);assert(file.empty() && r.counts().noPlace==2);    // Recording, and no place yet.
        r.place(hand,said(true,true),2000);
        r.take(f,report(f,2,2),0,4000,keep);                                               // Two seconds after the place was said.
        assert(r.counts().wifiRows==2);
        assert(file.find("02:00:00:00:00:00,MADE UP 0,")==0);
        assert(file.find(",2023-11-14 22:13:22,6,2437,-60,0.500000,0.250000,0.0,6.0,,,WIFI\n")!=std::string::npos);
        // The same again, as it was: no second row. Six stronger: a row again.
        r.take(f,report(f,3,2),0,4100,keep);assert(r.counts().wifiRows==2 && r.counts().same==2);
        r.take(f,report(f,4,2,-54),0,4200,keep);assert(r.counts().wifiRows==4);
        // Bluetooth devices, with the maker's number.
        const size_t before=file.size();
        r.take(f,bluetooth(f,3),0,4300,keep);assert(r.counts().bleRows==3);
        assert(file.find("06:00:00:00:00:02,,Misc [LE],",before)!=std::string::npos && file.find(",76,BLE\n",before)!=std::string::npos);
        // One the manager's own radio heard: a row of its own, once; the same device a node told of, none.
        {
            const uint8_t own[6]={0x06,0,0,0,0,0x7A},told[6]={0x06,0,0,0,0,0x02};const size_t mark=file.size();
            r.heard(own,"MADE UP OWN",-70,76,4310,keep);assert(r.counts().bleRows==4 && r.counts().ownRows==1);
            assert(file.find("06:00:00:00:00:7a,MADE UP OWN,Misc [LE],",mark)!=std::string::npos);
            r.heard(own,"MADE UP OWN",-70,76,4320,keep);assert(r.counts().bleRows==4 && r.counts().ownRows==1);
            const uint32_t same=r.counts().same;r.heard(told,"",-90,76,4330,keep);assert(r.counts().ownRows==1 && r.counts().same==same+1);
        }
        // Another handheld speaks: not listened to while the first still does.
        r.place(other,said(true,false),4400);assert(r.wanted(4400) && r.counts().otherHands==1);
        // The place grows old with no word since: no row, and counted. A new file makes every thing worth a row again.
        r.take(f,report(f,5,2,-40),0,2000+Record::placeGoodMs+1,keep);assert(r.counts().noPlace==4 && r.counts().wifiRows==4);
        r.place(hand,said(true,true,1700000100),8000);r.began();
        r.take(f,report(f,6,2),0,8100,keep);assert(r.counts().wifiRows==6);
        // Silent for long enough: no longer wanted, and the other handheld is then the one listened to.
        assert(r.wanted(8000+Record::wordGoodMs-1) && !r.wanted(8000+Record::wordGoodMs));
        r.place(other,said(true,true),8000+Record::wordGoodMs);assert(r.wanted(8000+Record::wordGoodMs));
        // A row that could not be written is counted so, and not as a row.
        const auto full=[](const char*,size_t){return false;};
        r.began();r.take(f,report(f,7,1),0,8100+Record::wordGoodMs,full);assert(r.counts().notWritten==1 && r.counts().wifiRows==6);
        // A handheld's own frame, or one of another network, is not a node's.
        const size_t size=link::writePosition(f,250,0,hand,said(true,true));
        r.take(f,size,0,8200+Record::wordGoodMs,keep);r.take(f,report(f,8,1),1,8200+Record::wordGoodMs,keep);
        assert(r.counts().wifiRows==6 && !r.counts().bad);
    }
    {   // Two handhelds: the first is listened to, until the other says it is recording and the first does not.
        Record r(room,64);file.clear();
        r.place(hand,said(true,false),1000);r.place(other,said(true,false),1100);assert(!r.wanted(1200) && r.counts().otherHands==1);
        r.place(other,said(true,true,1700000200),1200);assert(r.wanted(1300));
        r.began();r.take(f,report(f,1,1),0,1300,keep);assert(r.counts().wifiRows==1 && file.find(",2023-11-14 22:16:40,")!=std::string::npos);
        r.place(hand,said(true,true),1400);assert(r.counts().otherHands==2);                 // The first again: the other is recording, and kept.
    }
    // A place carried forward: ten metres a second due east, six seconds on, is sixty metres east and no
    // further north; the same said standing is where it was said; older than the limit, no place at all.
    {
        static skateboard::core::RecordGate::Entry room[64];Record r(room,64);
        const uint8_t hand[3]={0x0A,0x0B,0x0C};
        link::PositionNow p=said(true,true);p.marks|=link::HasSpeed|link::HasCourse;p.speedCms=1000;p.courseCdeg=9000;
        r.place(hand,p,1000);
        skateboard::core::wigle::Stamp at;
        assert(r.stamp(7000,at));
        const double east=60.0/(111320.0*std::cos(0.5*3.14159265358979323846/180.0));
        assert(std::fabs(at.latitude-0.5)<1e-7 && std::fabs(at.longitude-(0.25+east))<1e-7);
        assert(at.second==(1700000000u+6)%60);
        p.courseCdeg=0;r.place(hand,p,1000);assert(r.stamp(7000,at) && std::fabs(at.latitude-(0.5+60.0/111320.0))<1e-7 && std::fabs(at.longitude-0.25)<1e-7);
        p.speedCms=50;r.place(hand,p,1000);assert(r.stamp(7000,at) && at.latitude==0.5 && at.longitude==0.25);
        assert(r.stamp(1000+Record::carriedGoodMs,at) && !r.stamp(1000+Record::carriedGoodMs+1,at));
        // Standing, and no course said, as a receiver at rest gives none: where it was said, for the ten seconds.
        p.speedCms=3;p.marks&=static_cast<uint8_t>(~link::HasCourse);r.place(hand,p,1000);
        assert(r.stamp(1000+Record::carriedGoodMs,at) && at.latitude==0.5 && at.longitude==0.25 && !r.stamp(1000+Record::carriedGoodMs+1,at));
        p.marks|=link::HasCourse;
        // Moving, said without its course: used as said, and for the five seconds only.
        p.speedCms=1000;p.marks&=static_cast<uint8_t>(~link::HasCourse);r.place(hand,p,1000);
        assert(r.stamp(4000,at) && at.latitude==0.5 && at.longitude==0.25);
        assert(r.stamp(1000+Record::placeGoodMs,at) && !r.stamp(1000+Record::placeGoodMs+1,at));
    }
    {   // Bluetooth Classic from a node: a row of type BT by the same rules, and counted with the Bluetooth rows.
        static skateboard::core::RecordGate::Entry room[64];Record r(room,64);file.clear();
        r.take(f,classic(f,-60,0x240418),0,900,keep);assert(file.empty() && r.counts().notRecording==1);
        r.place(hand,said(true,true),1000);r.began();
        r.take(f,classic(f,-60,0x240418,false),0,1100,keep);assert(file.empty() && !r.counts().bleRows);       // No strength: it waits for one.
        r.take(f,classic(f,-60,0x240418),0,1200,keep);r.take(f,classic(f,-60,0x240418),0,1300,keep);
        assert(r.counts().bleRows==1 && r.counts().classicRows==1 && r.counts().same==1 && !r.counts().bad);
        assert(file=="0a:00:00:00:00:31,MADE UP,Headphones;10,2023-11-14 22:13:20,0,1048,-60,0.500000,0.250000,0.0,6.0,,,BT\n");
        r.began();file.clear();r.take(f,classic(f,-60,skateboard::core::noDeviceClass),0,1400,keep);assert(file.find(",Uncategorized;10,")!=std::string::npos);
    }
    std::puts("manager record: pass");
}
