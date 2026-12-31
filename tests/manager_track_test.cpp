// A manager's track (src/manager_track.h), what its drive came to (src/manager_tally.h) and its POI
// (src/manager_poi.h), on the desk. A made-up handheld, made-up addresses, locally administered, and a
// made-up place within a degree of nothing.
#include "manager_figures.h"
#include "manager_poi.h"
#include "manager_tally.h"
#include "manager_track.h"
#include "manager_matches.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
namespace nl=skateboard::core::nodelink;
namespace wigle=skateboard::core::wigle;
using namespace lookout;
namespace {
constexpr uint32_t noon=1798113600;                            // 2026-12-24 12:00:00 UTC.
nl::PositionNow said(double north,double east,uint32_t utc,bool fix=true,bool recording=true) {
    nl::PositionNow p;p.marks=static_cast<uint8_t>((fix?nl::HasFix|nl::HasTime:0)|(recording?nl::Recording:0));
    if(fix){p.latitudeE7=nl::degreesE7(north);p.longitudeE7=nl::degreesE7(east);p.utc=utc;p.satellites=9;p.hdopTenths=11;}
    return p;
}
}
int main() {
    {   // The track: the handheld's own lines, by its own rule for which places are points.
        manager::Track track;std::string file;bool refuse=false;
        const auto keep=[&](const char* text,std::size_t length){if(refuse)return false;file.append(text,length);return true;};
        track.began();
        assert(!track.said(said(0,0,0,false),1000,keep) && track.counts().noFix==1 && file.empty());   // No fix: no point.
        assert(track.said(said(0.5,0.5,noon),2000,keep));
        assert(file=="<trkpt lat=\"0.500000\" lon=\"0.500000\"><time>2026-12-24T12:00:00Z</time><sat>9</sat><hdop>1.1</hdop></trkpt>\n");
        assert(file.find("<ele>")==std::string::npos);                                  // The frame carries no height.
        assert(!track.said(said(0.5,0.50001,noon+1),3000,keep) && track.counts().held==1);    // About a metre on: not yet.
        assert(!track.said(said(0.5,0.5002,noon+1),2500,keep) && track.counts().held==2);     // Far enough, but within the second.
        assert(track.said(said(0.5,0.5002,noon+2),4000,keep) && track.counts().points==2);
        assert(track.metres()==22);                                                     // 0.0002 of a degree of longitude, near the equator.
        refuse=true;
        assert(!track.said(said(0.5,0.5010,noon+9),11000,keep) && track.counts().notWritten==1 && track.metres()==22);   // A point the card's task could not keep is not in the distance.
        refuse=false;
        assert(track.said(said(0.5,0.5020,noon+20),22000,keep) && track.counts().points==3);
        assert(track.metres()==22+200);                                                 // Straight across what was not heard.
        // A frame that does not say its satellites or its spread leaves them out.
        auto bare=said(0.6,0.6,noon+30);bare.satellites=0;bare.hdopTenths=0;file.clear();
        assert(track.said(bare,33000,keep) && file=="<trkpt lat=\"0.600000\" lon=\"0.600000\"><time>2026-12-24T12:00:30Z</time></trkpt>\n");
        track.began();
        assert(track.counts().points==0 && track.metres()==0);
        assert(track.said(said(0.6,0.6,noon+31),33100,keep));                           // A new drive's first place is a point, wherever the last was.
    }
    {   // What the drive came to.
        std::vector<uint32_t> a(1024),b(64);
        drives::Distinct things(a.data(),a.size()),told(b.data(),b.size());
        manager::Tally tally(&things,&told);
        assert(tally.ready() && !tally.open());
        char row[192];wigle::Stamp at;manager::Record::civil(noon+5,at);at.latitude=0.5;at.longitude=0.5;
        const uint8_t net[6]={0x02,0x00,0x00,0x00,0x00,0x01},dev[6]={0x06,0x00,0x00,0x00,0x00,0x02};
        int n=wigle::wifiRow(row,sizeof row,net,"MADE UP",  "[WPA2-PSK-CCMP][ESS]",6,-60,at);
        tally.kept(row,static_cast<std::size_t>(n));assert(tally.networks()==0);         // No drive is open: nothing is counted.
        tally.began(10000,{3,7});
        assert(tally.open());
        char head[wigle::headerRoom];const int size=wigle::header(head,sizeof head,"lookout","made-up","LOOKOUT");
        tally.kept(head,static_cast<std::size_t>(size));assert(tally.networks()==0 && tally.devices()==0);   // The file's opening lines are no rows.
        tally.kept(row,static_cast<std::size_t>(n));tally.kept(row,static_cast<std::size_t>(n));assert(tally.networks()==1);
        n=wigle::bleRow(row,sizeof row,dev,"",-70,at,76);
        tally.kept(row,static_cast<std::size_t>(n));assert(tally.devices()==1);
        n=wigle::bleRow(row,sizeof row,net,"",-70,at);                                  // The same address on the other radio is another thing.
        tally.kept(row,static_cast<std::size_t>(n));assert(tally.devices()==2 && tally.networks()==1);
        tally.kept("not a row at all\n",17);tally.kept(row,5);assert(tally.devices()==2 && tally.networks()==1);
        tally.dated(at);
        wigle::Stamp later;manager::Record::civil(noon+400,later);tally.dated(later);    // The first time stands.
        // The match log's lines: an alert and a warning count once an address, a row marked only and a POI do not.
        char text[manager::matches::rowRoom];
        manager::matches::Row m;m.ms=11000;m.radio="WIFI";m.label="MADE UP CAMERA";m.alert=true;std::memcpy(m.address,net,6);m.name="";m.detail="6";m.dbm=-50;
        std::size_t length=manager::matches::line(text,sizeof text,m);tally.matched(text,length);tally.matched(text,length);
        m.radio="BLE";m.warn=true;std::memcpy(m.address,dev,6);length=manager::matches::line(text,sizeof text,m);tally.matched(text,length);
        m.alert=false;m.address[5]=9;length=manager::matches::line(text,sizeof text,m);tally.matched(text,length);
        manager::poi::Ask ask;ask.ms=12000;ask.number=1;ask.networks=4;ask.devices=2;
        length=manager::poi::row(text,sizeof text,ask,&at);tally.matched(text,length);
        {   // What a line told, for what is kept of earlier drives: the list's word, the radio, and nothing for a row marked only.
            uint8_t a[6];bool bluetooth=false;char list[manager::Tally::listRoom];
            const char* told="5,BT CLASSIC,A MADE-UP LIST WORD LONGER THAN ITS ROOM,WARN,02:00:00:00:00:07,,,-50,,\n";
            assert(manager::Tally::told(told,std::strlen(told),a,bluetooth,list) && bluetooth && a[0]==2 && a[5]==7 && std::strlen(list)==sizeof list-1);
            told="5,WIFI,DEAUTH FLOOD,ALERT,02:00:00:00:00:07,,,-50,,\n";
            assert(manager::Tally::told(told,std::strlen(told),a,bluetooth,list) && !bluetooth && !std::strcmp(list,"DEAUTH FLOOD"));
            told="5,WIFI,MADE UP,CORROBORATE,02:00:00:00:00:07,,,-50,,\n";assert(!manager::Tally::told(told,std::strlen(told),a,bluetooth,list));
        }
        tally.matched("123,WIFI\n",9);                                                   // Cut short: passed over.
        tally.word(70000);tally.word(130000);
        const auto sum=tally.ended(1234,{4,9});
        assert(!tally.open() && sum.recorded && !std::strcmp(sum.started,"2026-12-24 12:00"));
        assert(sum.seconds==120 && sum.metres==1234 && sum.networks==1 && sum.devices==2 && sum.alerts==2 && !sum.atLeast);
        assert(sum.cardErrors==1 && sum.rowsLost==2 && sum.cardRestarts==0);            // What was added outside since it began.
        // The handheld's own file, to the letter, and read back by the handheld's own reader.
        char out[drives::Summary::formatRoom];const std::size_t wrote=sum.format(out,sizeof out);
        assert(wrote && !std::strcmp(out,"lookout_summary,1\nstarted_utc,2026-12-24 12:00\nseconds,120\nmetres,1234\nwifi_networks,1\nbluetooth_devices,2\nat_least,0\nalerts,2\n"
                                         "card_errors,1\ncard_restarts,0\nrows_lost,2\nend,1\n"));
        drives::Summary back;assert(back.parse(out,wrote) && back.networks==1 && back.alerts==2 && back.recorded);
        // A drive ended by silence is as long as the handheld's last word, and one with no word has no length.
        tally.began(200000,{4,9});
        const auto none=tally.ended(0,{4,9});
        assert(none.seconds==0 && !none.started[0] && none.networks==0 && none.cardErrors==0 && none.rowsLost==0);
        // Without the memory there is no such file.
        manager::Tally bare(nullptr,nullptr);assert(!bare.ready());
        bare.began(1,{});assert(!bare.open());
    }
    {   // A POI: the handheld's row, with a place or not at all.
        using namespace manager::poi;
        char text[rowRoom];Ask ask;ask.ms=654321;ask.number=3;ask.networks=41;ask.devices=17;
        assert(row(text,sizeof text,ask,nullptr)==0);
        wigle::Stamp at;at.latitude=0.123456;at.longitude=-0.654321;
        const std::size_t n=row(text,sizeof text,ask,&at);
        assert(n && n==std::strlen(text) && !std::strcmp(text,"654321,POI,MARK,POI,,3,W41 B17,,0.123456,-0.654321\n"));
        const auto commas=[](const char* s){unsigned c=0;for(;*s;++s)c+=*s==',';return c;};
        assert(commas(text)==commas(manager::matches::header));                         // The match log's columns, every one.
        assert(row(text,20,ask,&at)==0);
        // The page's half: each mark asked once, and the page told once.
        Marks marks;std::vector<Ask> asked;bool room=true;
        const auto offer=[&](const Ask& a){if(!room)return false;asked.push_back(a);return true;};
        assert(marks.step(0,1000,5,6,offer)==Marks::Tell::Nothing && asked.empty());
        assert(marks.step(1,2000,5,6,offer)==Marks::Tell::Nothing && asked.size()==1 && asked[0].number==1 && asked[0].ms==2000 && asked[0].networks==5 && asked[0].devices==6);
        assert(marks.waiting() && marks.step(1,2100,5,6,offer)==Marks::Tell::Nothing && asked.size()==1);
        assert(marks.answered(Answer::Saved)==Marks::Tell::Saved && !marks.waiting());
        assert(marks.answered(Answer::Saved)==Marks::Tell::Nothing);                    // Nothing waited.
        assert(marks.step(2,3000,5,6,offer)==Marks::Tell::Nothing && marks.answered(Answer::NoPlace)==Marks::Tell::Failed);
        assert(marks.step(3,4000,5,6,offer)==Marks::Tell::Nothing && marks.answered(Answer::NotWritten)==Marks::Tell::Failed);
        room=false;
        assert(marks.step(4,5000,5,6,offer)==Marks::Tell::Failed && !marks.waiting());  // No room to ask: told at once.
        const auto& c=marks.counts();
        assert(c.asked==3 && c.saved==1 && c.noPlace==1 && c.notWritten==1 && c.noRoom==1);
    }
    {   // DRIVE's figures (src/manager_figures.h): this drive's while it records, the finished one's after, until the next.
        lookout::manager::Figures f;
        auto s=f.step(1000,false,false,0,370,212);assert(!s.seconds && !s.metres && !s.wifiRows && !s.bleRows);          // Before any drive: nothing, whatever was written at the desk.
        s=f.step(5000,true,false,0,370,212);assert(!s.seconds && !s.metres && !s.wifiRows && !s.bleRows);                 // It begins: its own rows from nothing.
        s=f.step(9000,true,true,12,380,215);assert(s.seconds==4 && s.metres==12 && s.wifiRows==10 && s.bleRows==3);
        s=f.step(605000,true,true,1898,30442,4455);assert(s.seconds==600 && s.metres==1898 && s.wifiRows==30072 && s.bleRows==4243);
        s=f.step(606000,false,true,1898,30442,4455);assert(s.seconds==600 && s.metres==1898 && s.wifiRows==30072);          // Over: the figures stay,
        s=f.step(906000,false,false,1898,30442,4455);assert(s.seconds==600 && s.metres==1898 && s.wifiRows==30072 && s.bleRows==4243);   // and are still there five minutes on.
        s=f.step(910000,true,false,1898,30442,4455);assert(!s.seconds && !s.metres && !s.wifiRows && !s.bleRows);          // The next begins: not the last one's distance while its own files are not yet open.
        s=f.step(913000,true,true,0,30450,4456);assert(s.seconds==3 && s.metres==0 && s.wifiRows==8 && s.bleRows==1);
        s=f.step(915000,true,true,40,30460,4460);assert(s.seconds==5 && s.metres==40);
        s=f.step(916000,false,false,40,30460,4460);assert(s.seconds==5 && s.metres==40 && s.wifiRows==18 && s.bleRows==5);
        lookout::manager::Figures none;                                                                                  // A drive whose files never opened (no card): its time, and no distance from the drive before.
        none.step(0,true,true,500,0,0);none.step(60000,false,false,500,0,0);
        s=none.step(70000,true,false,500,0,0);s=none.step(100000,true,false,500,0,0);assert(s.seconds==30 && !s.metres);
        s=none.step(101000,false,false,500,0,0);assert(s.seconds==30 && !s.metres);
        lookout::manager::Figures wrap;wrap.step(0xFFFFF000u,true,true,0,0,0);                                            // The clock going round does not shorten a drive.
        s=wrap.step(0x00001000u,true,true,5,1,0);assert(s.seconds==8 && s.metres==5 && s.wifiRows==1);
    }
    std::puts("manager track, tally and POI: pass");
    return 0;
}
