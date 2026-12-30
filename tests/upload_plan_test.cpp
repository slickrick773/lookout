// Sending recordings to the services, at the desk: made-up keys, names and addresses only.
#include "upload_plan.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace lookout::upload;

static Keys keysFrom(const std::string& text,unsigned* unused=nullptr) {
    Keys k;const unsigned n=parseKeys(text.data(),text.size(),k);
    if(unused)*unused=n;
    return k;
}
static Marks marksFrom(const std::string& text,uint32_t size) {return parseMarks(text.data(),text.size(),size);}
static std::string line(Service s,uint32_t size,unsigned part,unsigned parts,Outcome o,int status=0) {
    char out[64];const auto n=markLine(out,sizeof out,s,size,part,parts,o,status);
    assert(n);return std::string(out,n);
}

int main() {
    // ---- The keys file ----
    unsigned unused=9;
    Keys keys=keysFrom("# made up\r\nwifi_name= Desk Net \r\nwifi_password=not a real one\r\n\r\n"
                       "wardrift_key = wdk_made_up_0001\nwigle_name=AIDmadeup\nwigle_token=tokenmadeup\n",&unused);
    assert(unused==0 && keys.network());
    assert(std::string(keys.wifiName)==" Desk Net" && std::string(keys.wifiPassword)=="not a real one");
    assert(std::string(keys.wardriftKey)=="wdk_made_up_0001");
    assert(keys.on(Service::Wardrift) && keys.on(Service::Wigle));
    // WDG Wars: off without its key, on with it, and its key alone turns on nothing else.
    assert(!keys.present(Service::WdgWars) && !keys.on(Service::WdgWars));
    Keys wdg=keysFrom("wdgwars_key=made_up_wdg_0001\n");
    assert(wdg.on(Service::WdgWars) && !wdg.on(Service::Wardrift) && !wdg.on(Service::Wigle));
    // WiGLE needs both halves. Lines that cannot be used are counted, not kept.
    Keys half=keysFrom("wigle_name=AIDmadeup\nnonsense\nunknown=1\nwardrift_key="+std::string(200,'k')+"\n",&unused);
    assert(!half.on(Service::Wigle) && !half.on(Service::Wardrift) && unused==3);
    // A last line with no line end still counts.
    assert(keysFrom("wardrift_key=wdk_made_up_0002").on(Service::Wardrift));
    keys.wipe();assert(!keys.network() && !keys.on(Service::Wardrift));
    keys=keysFrom("wifi_name=Desk Net\nwardrift_key=wdk_made_up_0001\nwigle_name=AIDmadeup\nwigle_token=tokenmadeup\n");

    // ---- The marks ----
    char name[40];
    assert(marksName(name,sizeof name,"lookout_wardrive_007.csv") && std::string(name)=="lookout_wardrive_007.upl");
    assert(!marksName(name,sizeof name,"lookout_track_007.gpx") && !marksName(name,sizeof name,"lookout_wardrive_.csv"));
    assert(!marksName(name,sizeof name,"lookout_wardrive_0x7.csv") && !marksName(name,10,"lookout_wardrive_007.csv"));
    assert(line(Service::Wardrift,1830412,1,2,Outcome::Sent)=="wardrift 1830412 1/2 sent\n");
    assert(line(Service::Wigle,1830412,1,1,Outcome::Refused,500)=="wigle 1830412 1/1 refused 500\n");
    char small[8];assert(!markLine(small,sizeof small,Service::Wigle,1,1,1,Outcome::Sent));
    assert(!markLine(name,sizeof name,Service::Wigle,1,2,1,Outcome::Sent) && !markLine(name,sizeof name,Service::Wigle,1,0,1,Outcome::Sent));

    const uint32_t size=1830412;
    Recording file{size,false,120};
    Marks none;
    assert(due(Service::Wardrift,keys,file,none)==Due::Yes && due(Service::Wigle,keys,file,none)==Due::Yes);
    assert(due(Service::WdgWars,keys,file,none)==Due::Off);
    assert(due(Service::Wigle,Keys{},file,none)==Due::Off);
    assert(due(Service::Wigle,keys,Recording{size,true,120},none)==Due::Open);
    assert(due(Service::Wigle,keys,Recording{120,false,120},none)==Due::Empty);
    // WDG Wars: due with its key alone.
    assert(due(Service::WdgWars,wdg,file,none)==Due::Yes && due(Service::Wigle,wdg,file,none)==Due::Off);
    // A long recording goes in pieces, so what a service takes in one file no longer keeps one back. What does is
    // more pieces than there are marks for, and that for all three alike.
    assert(wardriftMost==10u*1024*1024 && wardriftMostRows==200000 && wigleMost==180u*1024*1024 && wdgwarsMost==30000000);
    for(const uint32_t bytes:{30000001u,50000000u,wigleMost+1,recordingMost})
        assert(due(Service::WdgWars,wdg,Recording{bytes,false,120},none)==Due::Yes && due(Service::Wigle,keys,Recording{bytes,false,120},none)==Due::Yes &&
               due(Service::Wardrift,keys,Recording{bytes,false,120},none)==Due::Yes);
    assert(due(Service::WdgWars,wdg,Recording{recordingMost+1,false,120},none)==Due::TooLarge && due(Service::Wigle,keys,Recording{recordingMost+1,false,120},none)==Due::TooLarge &&
           due(Service::Wardrift,keys,Recording{recordingMost+1,false,120},none)==Due::TooLarge);
    assert(due(Service::WdgWars,wdg,Recording{size,true,120},none)==Due::Open && due(Service::WdgWars,wdg,Recording{120,false,120},none)==Due::Empty);
    assert(due(Service::Wigle,keys,Recording{30000001,false,120},none)==Due::Yes && due(Service::Wardrift,keys,Recording{30000001,false,120},none)==Due::Yes);
    // SEND ALL and SEND on one recording both have all three.
    for(Service s:{Service::Wardrift,Service::Wigle,Service::WdgWars})assert(takesPart(s,false) && takesPart(s,true));
    // Its marks are its own, and tied to the size as the others' are.
    assert(line(Service::WdgWars,size,1,1,Outcome::Sent)=="wdgwars 1830412 1/1 sent\n" && line(Service::WdgWars,size,1,1,Outcome::Refused,413)=="wdgwars 1830412 1/1 refused 413\n");
    assert(due(Service::WdgWars,wdg,file,marksFrom("wdgwars 1830412 1/1 sent\n",size))==Due::Sent);
    assert(due(Service::WdgWars,wdg,file,marksFrom("wdgwars 1830412 1/1 refused 413\n",size))==Due::Refused);
    assert(due(Service::WdgWars,wdg,file,marksFrom("wardrift 1830412 1/1 sent\nwigle 1830412 1/1 sent\n",size))==Due::Yes);
    assert(due(Service::WdgWars,wdg,Recording{size+57,false,120},marksFrom("wdgwars 1830412 1/1 sent\n",size+57))==Due::Yes);
    assert(due(Service::Wigle,keys,file,marksFrom("wdgwars 1830412 1/1 sent\n",size))==Due::Yes);

    // One of two parts sent: still due, and only the other part is left.
    std::string text=line(Service::Wardrift,size,1,2,Outcome::Sent);
    Marks m=marksFrom(text,size);
    assert(due(Service::Wardrift,keys,file,m)==Due::Yes);
    assert(m.partSent(Service::Wardrift,size,1,2) && !m.partSent(Service::Wardrift,size,2,2));
    // Each service has its own marks.
    assert(due(Service::Wigle,keys,file,m)==Due::Yes);
    text+=line(Service::Wardrift,size,2,2,Outcome::Sent);
    m=marksFrom(text,size);
    assert(due(Service::Wardrift,keys,file,m)==Due::Sent && due(Service::Wigle,keys,file,m)==Due::Yes);
    text+=line(Service::Wigle,size,1,1,Outcome::Sent);
    assert(due(Service::Wigle,keys,file,marksFrom(text,size))==Due::Sent);
    // Never twice: the same line again changes nothing.
    assert(due(Service::Wigle,keys,file,marksFrom(text+text,size))==Due::Sent);
    // Another recording took the number: its size differs, so it is due again.
    assert(due(Service::Wardrift,keys,Recording{size+57,false,120},marksFrom(text,size+57))==Due::Yes);
    // A refusal is for good, and for that service only.
    Marks refused=marksFrom(line(Service::Wardrift,size,1,1,Outcome::Refused,413),size);
    assert(due(Service::Wardrift,keys,file,refused)==Due::Refused && due(Service::Wigle,keys,file,refused)==Due::Yes);
    // Power went while the line was being written: no line end, no mark.
    assert(due(Service::Wigle,keys,file,marksFrom("wigle 1830412 1/1 sent",size))==Due::Yes);
    assert(due(Service::Wigle,keys,file,marksFrom("wigle 1830412 1/1 se\n",size))==Due::Yes);
    assert(due(Service::Wigle,keys,file,marksFrom("wigle 1830412 1/1 sentinel\n",size))==Due::Yes);
    // Rubbish around good lines does not hide them.
    assert(due(Service::Wigle,keys,file,marksFrom("\n\x01\x02\nwigle 18\n"+std::string(300,'x')+"\nwigle 1830412 1/1 sent\nwigle 1830412 3/2 sent\n",size))==Due::Sent);
    // Cut another way since (the limits changed): the old lines no longer count.
    m=marksFrom(line(Service::Wardrift,size,1,2,Outcome::Sent)+line(Service::Wardrift,size,2,2,Outcome::Sent)+line(Service::Wardrift,size,1,3,Outcome::Sent),size);
    assert(due(Service::Wardrift,keys,file,m)==Due::Yes && m.partSent(Service::Wardrift,size,1,3) && !m.partSent(Service::Wardrift,size,2,3));

    // Marks from before every service got a long recording in pieces: sent whole is sent, refused is refused, and
    // neither is asked for again. A recording that was too long for WDG Wars has no mark, and is due.
    {
        const uint32_t longOne=25000000;const Recording big{longOne,false,120};
        Keys all=keysFrom("wardrift_key=wdk_made_up_0001\nwigle_name=AIDmadeup\nwigle_token=tokenmadeup\nwdgwars_key=made_up_wdg_0001\n");
        const std::string old=line(Service::Wardrift,longOne,1,3,Outcome::Sent)+line(Service::Wigle,longOne,1,1,Outcome::Sent)+line(Service::Wardrift,longOne,2,3,Outcome::Sent)+
                              line(Service::WdgWars,longOne,1,1,Outcome::Sent);
        m=marksFrom(old,longOne);
        assert(due(Service::Wigle,all,big,m)==Due::Sent && due(Service::WdgWars,all,big,m)==Due::Sent && due(Service::Wardrift,all,big,m)==Due::Yes);
        assert(m.partSent(Service::Wardrift,longOne,1,3) && m.partSent(Service::Wardrift,longOne,2,3) && !m.partSent(Service::Wardrift,longOne,3,3));
        m=marksFrom(line(Service::WdgWars,longOne,1,1,Outcome::Refused,413),longOne);
        assert(due(Service::WdgWars,all,big,m)==Due::Refused && due(Service::Wigle,all,big,m)==Due::Yes);
        assert(due(Service::WdgWars,all,Recording{40000000,false,120},marksFrom(line(Service::Wardrift,40000000,1,4,Outcome::Sent),40000000))==Due::Yes);
        // In pieces, cut off after one, then sent whole by a board that does not know of pieces: it is had.
        m=marksFrom(line(Service::Wigle,longOne,1,3,Outcome::Sent)+line(Service::Wigle,longOne,1,1,Outcome::Sent),longOne);
        assert(due(Service::Wigle,all,big,m)==Due::Sent);
        // The longest recording there can be, had by all three but for the last piece: every line is in the room for marks.
        std::string full;
        for(unsigned part=1;part<=maxParts;++part)for(Service s:{Service::Wardrift,Service::Wigle,Service::WdgWars})
            full+=part<maxParts?line(s,recordingMost,part,maxParts,Outcome::Sent):line(s,recordingMost,part,maxParts,Outcome::Refused,413);
        assert(full.size()<=marksRoom && full.size()>2048);
        m=marksFrom(full,recordingMost);
        for(Service s:{Service::Wardrift,Service::Wigle,Service::WdgWars})for(unsigned part=1;part<=maxParts;++part)assert(m.partSent(s,recordingMost,part,maxParts)==(part<maxParts));
    }

    // ---- Cutting ----
    const std::string head="WigleWifi-1.6,appRelease=lookout,model=ws-c5-35\nMAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\n";
    auto row=[](unsigned i){
        char r[160];std::snprintf(r,sizeof r,"02:00:00:00:%02x:%02x,desk net %u,[WPA2-PSK-CCMP][ESS],2026-01-02 03:04:05,6,2437,-60,10.000000," "20.000000,5,3.0,,,WIFI\n",i>>8&255,i&255,i);
        return std::string(r);
    };
    auto cut=[&](const std::string& csv,uint32_t mostBytes,uint32_t mostRows,bool* tooLong=nullptr){
        Cutter c(mostBytes,mostRows);std::vector<Cutter::Part> parts;
        for(unsigned char b:csv)if(c.feed(b))parts.push_back(c.part());
        if(c.finish())parts.push_back(c.part());
        assert(c.headerBytes()==(csv.size()>=head.size()?head.size():0));
        if(tooLong)*tooLong=c.tooLong();
        return parts;
    };
    std::string csv=head;for(unsigned i=0;i<1000;++i)csv+=row(i);
    // Fits in one body: one part, all the rows.
    auto parts=cut(csv,10u*1024*1024,199000);
    assert(parts.size()==1 && parts[0].begin==head.size() && parts[0].end==csv.size());
    // By bytes: every body (opening lines and rows) within the limit, whole rows, nothing lost or twice.
    for(uint32_t most:{1000u,4096u,50000u}) {
        parts=cut(csv,most,199000);
        assert(parts.size()>1 && parts.size()<=maxParts*40);
        uint32_t at=head.size();
        for(const auto& p:parts) {
            assert(p.begin==at && p.end>p.begin && head.size()+(p.end-p.begin)<=most);
            assert(csv[p.end-1]=='\n' && csv[p.begin-1]=='\n');
            at=p.end;
        }
        assert(at==csv.size());
        // The same file cuts the same way: a part sent again is the same bytes.
        auto again=cut(csv,most,199000);
        assert(again.size()==parts.size());
        for(std::size_t i=0;i<parts.size();++i)assert(again[i].begin==parts[i].begin && again[i].end==parts[i].end);
    }
    // By rows.
    parts=cut(csv,10u*1024*1024,300);
    assert(parts.size()==4);
    {unsigned rows=0;for(char ch:csv.substr(parts[0].begin,parts[0].end-parts[0].begin))rows+=ch=='\n';assert(rows==300);}
    {unsigned rows=0;for(char ch:csv.substr(parts[3].begin,parts[3].end-parts[3].begin))rows+=ch=='\n';assert(rows==100);}
    // A recording cut off mid-row by power: the half row is left out.
    parts=cut(csv+"02:00:00:00:ff:ff,half a ro",10u*1024*1024,199000);
    assert(parts.size()==1 && parts[0].end==csv.size());
    // Opening lines only, or less: nothing to send.
    assert(cut(head,1000,10).empty() && cut("WigleWifi-1.6\n",1000,10).empty() && cut("",1000,10).empty());
    // A row that no body could hold is reported, not sent short.
    bool tooLong=false;cut(head+std::string(2000,'x')+"\n",1000,10,&tooLong);assert(tooLong);
    cut(csv,1000,10,&tooLong);assert(!tooLong);

    // One body, found without reading the file through: the limits, and the two ends.
    assert(onePart(1) && onePart(10u*1024*1024) && !onePart(10u*1024*1024+1));
    assert(onePart(5300,10000,100) && !onePart(5353,10000,100) && !onePart(10001,10000,1000));
    // The shortest rows there could be are still longer than the figure the rule leans on.
    assert(std::string("02:00:00:00:00:01,,[ESS],2026-01-02 03:04:05,1,2412,-9,1.0,2.0,0,0,,,WIFI\n").size()>=leastRowBytes);
    assert(std::string("02:00:00:00:00:01,,[BLE],2026-01-02 03:04:05,0,,-9,1.0,2.0,0,0,,,BLE\n").size()>=leastRowBytes);
    assert(bodyMostBytes/leastRowBytes<=bodyMostRows);
    {
        const auto* bytes=reinterpret_cast<const uint8_t*>(csv.data());
        assert(headerEnd(bytes,edgeBytes)==head.size() && headerEnd(bytes,20)==0 && headerEnd(bytes,0)==0);
        const uint32_t from=static_cast<uint32_t>(csv.size()-edgeBytes);
        assert(lastRowEnd(bytes+from,edgeBytes,from)==csv.size());
        // Cut off mid-row: the half row is left out, as the cutter leaves it out.
        const std::string torn=csv+"02:00:00:00:ff:ff,half a ro";const auto* t=reinterpret_cast<const uint8_t*>(torn.data());
        const uint32_t tornFrom=static_cast<uint32_t>(torn.size()-edgeBytes);
        assert(lastRowEnd(t+tornFrom,edgeBytes,tornFrom)==csv.size());
        // The same answer as the cutter gives for one part.
        auto whole=cut(torn,bodyMostBytes,bodyMostRows);
        assert(whole.size()==1 && whole[0].begin==headerEnd(t,edgeBytes) && whole[0].end==lastRowEnd(t+tornFrom,edgeBytes,tornFrom));
        assert(lastRowEnd(reinterpret_cast<const uint8_t*>("no line end"),11,40)==0);
        // Opening lines only: the last line end is the header's, so there is nothing to send.
        const auto* h=reinterpret_cast<const uint8_t*>(head.data());
        assert(lastRowEnd(h,head.size(),0)==headerEnd(h,head.size()));
    }

    // The cuts of one recording, found once and kept for the next service.
    {
        struct File {
            const std::string& text;uint32_t mount=1;unsigned reads=0,tenths=0;std::size_t most=0,bytes=0;int stopAfter=-1,failAfter=-1;
            explicit File(const std::string& of):text(of) {}
            int read(uint32_t at,uint8_t* out,std::size_t room) {
                if(failAfter>=0 && int(reads)>=failAfter){++reads;return -1;}
                ++reads;const std::size_t n=std::min(room,text.size()-at);std::memcpy(out,text.data()+at,n);most=std::max(most,n);bytes+=n;return int(n);
            }
            bool stopped() {return stopAfter>=0 && int(reads)>=stopAfter;}
            uint32_t card() {return mount;}
            void alive() {++tenths;}
        };
        uint8_t room[1024];const auto length=static_cast<uint32_t>(csv.size());
        Cuts c;File f(csv);const uint32_t most=20000;
        assert(!c.of(1007,length,1) && findCuts(c,f,1007,length,room,sizeof room,most,1000)==Cuts::Ready);
        const auto same=cut(csv,most,1000);
        assert(c.count==same.size() && c.count>3 && c.headerBytes==head.size() && c.rows().begin==head.size() && c.rows().end==csv.size());
        uint32_t rowBytes=0;
        for(unsigned i=0;i<c.count;++i){assert(c.part[i].begin==same[i].begin && c.part[i].end==same[i].end && c.bodyBytes(i+1)<=most);rowBytes+=c.bodyBytes(i+1)-c.headerBytes;}
        assert(rowBytes==csv.size()-head.size() && f.bytes==csv.size() && f.tenths>=9 && f.tenths<=10);
        // Asked again for the next service it is not read; for another recording, size or mount of the card it is.
        const unsigned once=f.reads;
        assert(findCuts(c,f,1007,length,room,sizeof room,most,1000)==Cuts::Ready && f.reads==once);
        assert(findCuts(c,f,1008,length,room,sizeof room,most,1000)==Cuts::Ready && f.reads==2*once && !c.of(1007,length,1));
        const std::string shorter=csv.substr(0,csv.size()-row(999).size());File g(shorter);
        assert(findCuts(c,g,1008,static_cast<uint32_t>(shorter.size()),room,sizeof room,most,1000)==Cuts::Ready && g.reads && c.rows().end==shorter.size());
        const unsigned before=g.reads;g.mount=2;
        assert(findCuts(c,g,1008,static_cast<uint32_t>(shorter.size()),room,sizeof room,most,1000)==Cuts::Ready && g.reads==2*before);
        c.forget();assert(!c.of(1008,static_cast<uint32_t>(shorter.size()),2));
        // One body: its two ends, and no more of it.
        File whole(csv);assert(findCuts(c,whole,1,length,room,sizeof room)==Cuts::Ready && c.count==1 && whole.reads==2 && whole.bytes==2*edgeBytes && c.bodyBytes(1)==csv.size());
        // Not read through: said to every service without reading again. The run over: not kept.
        c.forget();File bad(csv);bad.failAfter=5;
        assert(findCuts(c,bad,1,length,room,sizeof room,most,1000)==Cuts::Unread && bad.reads==6 && findCuts(c,bad,1,length,room,sizeof room,most,1000)==Cuts::Unread && bad.reads==6);
        c.forget();File ended(csv);ended.stopAfter=3;
        assert(findCuts(c,ended,1,length,room,sizeof room,most,1000)==Cuts::Unread && ended.reads==3 && !c.of(1,length,1));
        // No row, and more pieces than there are marks for.
        File bare(head);assert(findCuts(c,bare,2,static_cast<uint32_t>(head.size()),room,sizeof room)==Cuts::NoRows);
        c.forget();File many(csv);assert(findCuts(c,many,1,length,room,sizeof room,1000,1000)==Cuts::CannotCut && many.bytes==csv.size());
        const unsigned read=many.reads;assert(findCuts(c,many,1,length,room,sizeof room,1000,1000)==Cuts::CannotCut && many.reads==read);
        // A stretch with no line end longer than a body, in the middle: no part holds it, so it is all the rows or nothing,
        // read through once for the three services; a last row cut short is left out as ever.
        const std::string damaged=csv+std::string(30000,'x')+"\n"+csv.substr(head.size()),cutShort=damaged+"02:00:00:00:ff:ff,half";
        const auto odd=static_cast<uint32_t>(cutShort.size());c.forget();File hurt(cutShort);
        assert(findCuts(c,hurt,3,odd,room,sizeof room,most,1000)==Cuts::OnlyWhole && c.count==1 && c.part[0].begin==head.size() && c.part[0].end==damaged.size());
        const unsigned through=hurt.reads;assert(findCuts(c,hurt,3,odd,room,sizeof room,most,1000)==Cuts::OnlyWhole && hurt.reads==through);
        // To those that take a file that long, by their own limits and with room for the form; pieces go to all, and nothing else to any.
        const auto goes=[&](uint32_t bytes,Cuts::State state) {
            Cuts d;d.state=state;d.count=1;d.headerBytes=100;d.part[0]={100,bytes};
            return std::string(d.goesTo(Service::Wardrift)?"d":"")+(d.goesTo(Service::Wigle)?"w":"")+(d.goesTo(Service::WdgWars)?"g":"");
        };
        assert(goes(wardriftMost+1,Cuts::OnlyWhole)=="wg" && goes(wdgwarsMost-2*edgeBytes,Cuts::OnlyWhole)=="wg" && goes(wdgwarsMost,Cuts::OnlyWhole)=="w" && goes(wigleMost,Cuts::OnlyWhole).empty());
        assert(goes(5000,Cuts::Ready)=="dwg");for(const auto no:{Cuts::None,Cuts::Unread,Cuts::NoRows,Cuts::CannotCut})assert(goes(5000,no).empty());
        char piece[48];
        assert(bodyName(piece,sizeof piece,7,1,1) && std::string(piece)=="lookout_wardrive_007.csv" && bodyName(piece,sizeof piece,7,2,3) && std::string(piece)=="lookout_wardrive_007_part2.csv");
        assert(!bodyName(piece,20,7,2,3));
    }
    // How far a service is: across the recording, never backwards, and a sign of life for each tenth of a step.
    {
        const Cutter::Part all{100,40100},one{100,20100},two{20100,40100};
        Way w(all);w.step(one,Way::Sending,20000);assert(w.percent()==0);
        unsigned signs=0;for(int i=0;i<20;++i)signs+=w.moved(1000);
        assert(signs==10 && w.percent()==50);
        w.step(two,Way::Sending,20000);assert(w.percent()==50 && w.moved(4000) && w.percent()==60);
        w.step(two,Way::Sending,20000);assert(w.percent()==60 && !w.moved(1000) && w.percent()==60);      // A second try: it waits where it was.
        w.moved(19000);assert(w.percent()==100 && !w.moved(5));
        // Packed first: half the piece is the packing, whatever it packs to. A piece that would not pack goes on from there.
        Way z(all);z.step(one,Way::Packing,20000);z.moved(20000);assert(z.percent()==20);      // 25, by tens.
        z.step(one,Way::SendingPacked,3000);z.moved(3000);assert(z.percent()==50);
        z.step(two,Way::Packing,20000);z.moved(20000);assert(z.percent()==70);
        z.step(two,Way::Sending,20000);z.moved(5000);assert(z.percent()==70);z.moved(15000);assert(z.percent()==100);
        // Only the second piece is owed: it begins half way.
        Way late(all);late.step(two,Way::Sending,20000);assert(late.percent()==50);
        // The longest recording: no figure runs over, and a tenth of the way is many signs of life.
        Way longest(Cutter::Part{260,recordingMost});signs=0;
        for(uint32_t at=260;at<recordingMost;){const uint32_t end=std::min(recordingMost,at+bodyMostBytes-1024);longest.step({at,end},Way::Sending,end-at);for(uint32_t left=end-at;left;){const uint32_t n=std::min(16384u,left);signs+=longest.moved(n);left-=n;}at=end;}
        assert(longest.percent()==100 && signs>=310);
    }

    // ---- Requests ----
    char b64[16];
    assert(base64(b64,sizeof b64,reinterpret_cast<const uint8_t*>("a"),1)==4 && std::string(b64)=="YQ==");
    assert(base64(b64,sizeof b64,reinterpret_cast<const uint8_t*>("ab"),2)==4 && std::string(b64)=="YWI=");
    assert(base64(b64,sizeof b64,reinterpret_cast<const uint8_t*>("abc"),3)==4 && std::string(b64)=="YWJj");
    assert(base64(b64,sizeof b64,reinterpret_cast<const uint8_t*>("foobar"),6)==8 && std::string(b64)=="Zm9vYmFy");
    assert(!base64(b64,8,reinterpret_cast<const uint8_t*>("foobar"),6));

    Request w=wardriftRequest(keys,"lookout_wardrive_007.csv",123456);
    assert(w.ok() && std::string(w.host)=="wardrift.net" && !w.beforeBytes && !w.afterBytes);
    assert(std::string(w.head,w.headBytes)==
        "POST /v1/ingest/signals HTTP/1.1\r\nHost: wardrift.net\r\nX-API-Key: wdk_made_up_0001\r\nContent-Type: text/csv\r\n"
        "X-File-Name: lookout_wardrive_007.csv\r\nContent-Length: 123456\r\nConnection: close\r\n\r\n");
    w.wipe();assert(!w.ok() && std::string(w.head,sizeof w.head).find("wdk_")==std::string::npos);

    Request g=wigleRequest(keys,"lookout_wardrive_007.csv",123456);
    assert(g.ok() && std::string(g.host)=="api.wigle.net");
    const std::string gh(g.head,g.headBytes),before(g.before,g.beforeBytes),after(g.after,g.afterBytes);
    assert(gh.rfind("POST /api/v2/file/upload HTTP/1.1\r\nHost: api.wigle.net\r\n",0)==0);
    // base64 of "AIDmadeup:tokenmadeup".
    assert(gh.find("Authorization: Basic QUlEbWFkZXVwOnRva2VubWFkZXVw\r\n")!=std::string::npos);
    assert(gh.find(std::string("Content-Type: multipart/form-data; boundary=")+boundary+"\r\n")!=std::string::npos);
    assert(gh.find("Content-Length: "+std::to_string(before.size()+123456+after.size())+"\r\n")!=std::string::npos);
    assert(gh.size()>4 && gh.substr(gh.size()-4)=="\r\n\r\n");
    assert(before==std::string("--")+boundary+"\r\nContent-Disposition: form-data; name=\"file\"; filename=\"lookout_wardrive_007.csv\"\r\nContent-Type: text/csv\r\n\r\n");
    assert(after==std::string("\r\n--")+boundary+"--\r\n");
    // Commercial use is not offered.
    assert(before.find("donate")==std::string::npos);
    // No row can hold the boundary: it is longer than a name and has no comma.
    assert(std::strlen(boundary)>32 && std::strlen(boundary)<=70 && !std::strchr(boundary,','));

    Request d=wdgwarsRequest(wdg,"lookout_wardrive_007.csv",123456);
    assert(d.ok() && std::string(d.host)=="wdgwars.pl");
    const std::string dh(d.head,d.headBytes),db(d.before,d.beforeBytes),da(d.after,d.afterBytes);
    // The form is the one WiGLE gets. 176 bytes go before the file and 72 after: 123456+248.
    assert(db==before && da==after && db.size()==176 && da.size()==72);
    assert(dh=="POST /api/upload-csv HTTP/1.1\r\nHost: wdgwars.pl\r\nX-API-Key: made_up_wdg_0001\r\nAccept: application/json\r\n"
               "Content-Type: multipart/form-data; boundary=lookout-upload-boundary-4f1c9a7e2b6d4c0e9a3f5b8d7e6c1a2b3c4d5e6f\r\n"
               "Content-Length: 123704\r\nConnection: close\r\n\r\n");
    // The key is in the head, once, and nowhere else: not round the file, not in a mark, not after the wipe.
    assert(dh.find("made_up_wdg")==dh.rfind("made_up_wdg") && (db+da).find("made_up_wdg")==std::string::npos);
    assert(line(Service::WdgWars,size,1,1,Outcome::Refused,401).find("made_up_wdg")==std::string::npos);
    d.wipe();assert(!d.ok() && std::string(d.head,sizeof d.head).find("made_up_wdg")==std::string::npos);
    // The longest keys the file can hold still make a whole request.
    Keys longest;std::memset(longest.wigleName,'n',Keys::room-1);std::memset(longest.wigleToken,'t',Keys::room-1);std::memset(longest.wardriftKey,'k',Keys::room-1);std::memset(longest.wdgwarsKey,'w',Keys::room-1);
    assert(wigleRequest(longest,"lookout_wardrive_99999.csv",wigleMost).ok() && wardriftRequest(longest,"lookout_wardrive_99999.csv",10u*1024*1024).ok());
    assert(wdgwarsRequest(longest,"lookout_wardrive_99999.csv",wdgwarsMost).ok());

    {   // And with the longest name a piece can have, plain and as a zip.
        const lookout::zip::Contents c{1,bodyMostBytes,3u<<20};char piece[48];assert(bodyName(piece,sizeof piece,999,maxParts,maxParts));
        assert(wigleRequest(longest,piece,3u<<20,&c).ok() && wigleRequest(longest,piece,bodyMostBytes).ok() && wdgwarsRequest(longest,piece,bodyMostBytes).ok() && wardriftRequest(longest,piece,bodyMostBytes).ok());
    }

    // ---- Answers ----
    assert(jsonFlag("{\"success\":true}","success")==1 && jsonFlag("{ \"success\" :\n false }","success")==0);
    assert(jsonFlag("{\"successful\":true}","success")==-1 && jsonFlag("{}","success")==-1 && jsonFlag("{\"success\":\"true\"}","success")==-1);
    assert(jsonError("{\"error\":\"sequence_conflict\",\"message\":\"x\"}","sequence_conflict"));
    assert(jsonError("{ \"error\" : \"sequence_conflict\" }","sequence_conflict"));
    assert(!jsonError("{\"error\":\"sequence_conflict_more\"}","sequence_conflict") && !jsonError("{\"message\":\"sequence_conflict\"}","sequence_conflict"));

    const Service W=Service::Wardrift,G=Service::Wigle;
    assert(judge(W,200,"{\"accepted\":true,\"duplicate\":false}")==Verdict::Sent);
    assert(judge(W,200,"{\"accepted\":true,\"duplicate\":true}")==Verdict::Sent);
    assert(judge(W,409,"{\"error\":\"sequence_conflict\",\"message\":\"x\"}")==Verdict::Again);
    assert(judge(W,409,"{\"error\":\"idempotency_key_reused\",\"message\":\"x\"}")==Verdict::Refused);
    for(int status:{400,413,415})assert(judge(W,status,"{}")==Verdict::Refused);
    for(int status:{401,403,429})assert(judge(W,status,"{}")==Verdict::StopService && judge(G,status,"{}")==Verdict::StopService);
    for(int status:{0,408,502,503,504})assert(judge(W,status,"")==Verdict::Again && judge(G,status,"")==Verdict::Again);
    assert(judge(W,500,"")==Verdict::Later && judge(W,404,"")==Verdict::Later);
    assert(judge(G,200,"{\"success\":true,\"results\":{\"transids\":[]}}")==Verdict::Sent);
    assert(judge(G,200,"{\"success\":false}")==Verdict::Later && judge(G,200,"<html>")==Verdict::Later);
    assert(judge(G,500,"{\"success\":false,\"message\":\"x\"}")==Verdict::Later);
    // WDG Wars: sent only on a 200 that says so; anything unclear leaves the file due.
    const Service D=Service::WdgWars;
    for(const char* good:{"{\"ok\":true}","{ \"ok\" : true, \"merged_samples\" : 3 }","{\"success\":true,\"imported\":0}","{\"ok\":true,\"success\":true}"})assert(judge(D,200,good)==Verdict::Sent);
    for(const char* unclear:{"","{}","<html>","{\"merged_samples\":3}","{\"ok\":false}","{\"success\":false}","{\"ok\":true,\"success\":false}","{\"ok\":false,\"success\":true}","{\"ok\":\"true\"}","{\"status\":\"ok\"}","{\"ok\":1}"})
        assert(judge(D,200,unclear)==Verdict::Later);
    for(int status:{401,403,429})assert(judge(D,status,"{\"ok\":true}")==Verdict::StopService);
    for(int status:{400,413,415})assert(judge(D,status,"{\"ok\":true}")==Verdict::Refused);
    for(int status:{0,408,502,503,504})assert(judge(D,status,"")==Verdict::Again);
    // Taken in and waiting its turn: the service has it, unless it says otherwise.
    for(const char* body:{"{\"job_id\":7}","{\"ok\":true,\"job_id\":7}","{}",""})assert(judge(D,202,body)==Verdict::Sent);
    for(const char* body:{"{\"ok\":false}","{\"success\":false,\"job_id\":7}"})assert(judge(D,202,body)==Verdict::Later);
    for(int status:{-1,201,204,301,302,404,409,422,500})assert(judge(D,status,"{\"ok\":true}")==Verdict::Later);   // -1: a dry run.
    // Three tries in a run, 2 s then 4 s between them.
    assert(waitMs(0)==0 && waitMs(1)==2000 && waitMs(2)==4000 && waitMs(3)==0 && waitMs(9)==0);
    // ---- Changing the keys file from the board ----
    {
        auto rewrite=[](const std::string& text,const KeyEdits& e){
            char out[keysFileLongest];const auto n=rewriteKeys(text.data(),text.size(),e,out,sizeof out);
            return std::string(out,n);
        };
        const std::string before="# made up\r\nwifi_name=Desk Net\r\nwardrift_key=old_made_up\nextra_thing=kept\nwardrift_key=older\nwigle_name=AIDmadeup";
        KeyEdits e;e.set(KeyField::WardriftKey,"new-key_!@#$%^&*()");e.set(KeyField::WigleToken,"tok:en/made+up=");
        const std::string after=rewrite(before,e);
        // Comments, unknown names, untouched fields and line ends stay; the changed field takes the
        // first line and loses its later one; a missing field comes at the end; the last line gets its break.
        assert(after=="# made up\r\nwifi_name=Desk Net\r\nwardrift_key=new-key_!@#$%^&*()\nextra_thing=kept\nwigle_name=AIDmadeup\nwigle_token=tok:en/made+up=\n");
        Keys k=keysFrom(after);
        assert(std::string(k.wardriftKey)=="new-key_!@#$%^&*()" && std::string(k.wigleToken)=="tok:en/made+up=" &&
               std::string(k.wifiName)=="Desk Net" && std::string(k.wigleName)=="AIDmadeup");
        // Nothing changed: the same text back. A new file: just the fields.
        KeyEdits none;assert(rewrite(before+"\n",none)==before+"\n");
        KeyEdits net;net.set(KeyField::WifiName," Spaced Net");net.set(KeyField::WifiPassword,"");
        assert(rewrite("",net)=="wifi_name= Spaced Net\nwifi_password=\n");
        Keys open=keysFrom(rewrite("",net));assert(std::string(open.wifiName)==" Spaced Net" && !open.wifiPassword[0] && open.network());
        // A value longer than its field is cut to fit; a line break in a value is refused; so is no room.
        KeyEdits longName;longName.set(KeyField::WifiName,std::string(40,'n').c_str());assert(std::strlen(longName.value[0])==32);
        KeyEdits broken;broken.set(KeyField::WigleName,"a\nwifi_name=evil");
        char small[8];assert(!rewriteKeys("",0,broken,small,sizeof small));
        assert(!rewriteKeys(before.data(),before.size(),e,small,sizeof small));
        // What the page may know: the name and which fields are there.
        const KeyStatus st=KeyStatus::of(k);
        assert(std::string(st.wifiName)=="Desk Net" && st.present[0] && !st.present[1] && st.present[2] && st.present[3] && st.present[4]);
        // WDG Wars' key goes in like the others', after them, and the page is told only that it is there.
        assert(!st.present[5]);
        KeyEdits w;w.set(KeyField::WdgwarsKey,"made_up_wdg_0002");
        const std::string with=rewrite(after,w);assert(with==after+"wdgwars_key=made_up_wdg_0002\n");
        const KeyStatus there=KeyStatus::of(keysFrom(with));assert(there.present[5] && there.present[2] && !there.present[1]);
        e.wipe();for(auto& v:e.value)for(char c:v)assert(!c);
    }
    {   // The keys file on a card that loses power at any step, or refuses any one step: what is read afterwards
        // is the old file whole or the new one whole, never a part and never nothing.
        struct Disk {
            std::string file[4];bool there[4]{};int left=1000;bool cut=false;int refuse=-1,calls=0;
            bool step() {if(cut)return false;if(left--<=0){cut=true;return false;}return calls++!=refuse;}
            bool exists(KeysFile f) {return there[int(f)];}
            bool rename(KeysFile a,KeysFile b) {if(!step() || !there[int(a)] || there[int(b)])return false;file[int(b)]=file[int(a)];there[int(b)]=true;there[int(a)]=false;return true;}
            bool remove(KeysFile f) {if(!step())return false;there[int(f)]=false;return true;}
            bool write(KeysFile f,const char* text,std::size_t n) {
                if(cut)return false;
                there[int(f)]=true;file[int(f)].clear();
                if(left--<=0){cut=true;file[int(f)].assign(text,n/2);return false;}      // Power went half way through.
                if(calls++==refuse){file[int(f)].assign(text,n/2);return false;}
                file[int(f)].assign(text,n);return true;
            }
            int read(KeysFile f,char* out,std::size_t room) {if(cut || !there[int(f)] || file[int(f)].size()>room)return -1;std::memcpy(out,file[int(f)].data(),file[int(f)].size());return int(file[int(f)].size());}
            std::string now() {const auto from=keysSource(there[1],there[2],there[3]);return from==KeysFile::None?std::string("<none>"):file[int(from)];}
        };
        const std::string before="wifi_ssid=HOME\nwigle_name=AB\n",after="wifi_ssid=AWAY\nwigle_name=AB\nwardrift_key=K\n";
        char scratch[256];
        for(int start=0;start<4;++start)for(int mode=0;mode<2;++mode)for(int at=0;at<12;++at) {
            Disk d;
            // The four ways a card can be found: the file; a change cut short before the swap, in it, and after it.
            if(start==0){d.there[1]=true;d.file[1]=before;}
            if(start==1){d.there[1]=true;d.file[1]=before;d.there[2]=true;d.file[2]=before.substr(0,7);}
            if(start==2){d.there[3]=true;d.file[3]="old";d.there[2]=true;d.file[2]=before;}
            if(start==3){d.there[1]=true;d.file[1]=before;d.there[3]=true;d.file[3]="old";}
            assert(d.now()==before);
            if(mode==0)d.left=at;else d.refuse=at;
            const bool saved=replaceKeys(d,after.data(),after.size(),scratch,sizeof scratch);
            d.cut=false;d.left=1000;d.refuse=-1;
            const std::string found=d.now();
            assert(found==before || found==after);
            if(saved)assert(found==after);
            if(mode==1 && !saved)assert(found==before);                   // A refused step puts nothing new in the file's place.
            // And the next change, with the card behaving, goes through from wherever that left it.
            assert(replaceKeys(d,after.data(),after.size(),scratch,sizeof scratch) && d.now()==after && d.there[1] && !d.there[2] && !d.there[3]);
        }
        // The first save of all, with nothing on the card, cut or refused at every step: what is read afterwards
        // is nothing or the whole new file. Never the half of one that was being written, which is what a
        // temporary file alone used to be taken for.
        assert(keysSource(false,true,false)==KeysFile::None && keysSource(false,true,true)==KeysFile::Temp);
        for(int mode=0;mode<2;++mode)for(int at=0;at<8;++at) {
            Disk d;
            if(mode==0)d.left=at;else d.refuse=at;
            const bool saved=replaceKeys(d,after.data(),after.size(),scratch,sizeof scratch);
            d.cut=false;d.left=1000;d.refuse=-1;
            const std::string found=d.now();
            assert(found=="<none>" || found==after);
            if(saved)assert(found==after);
            assert(settleKeys(d) && (d.now()=="<none>" || d.now()==after));    // Settling promotes nothing unproven.
            assert(replaceKeys(d,after.data(),after.size(),scratch,sizeof scratch) && d.now()==after && d.there[1] && !d.there[2] && !d.there[3]);
        }
        {   // Half a file under the temporary name and nothing else, as a cut first save leaves it: not the keys.
            Disk half;half.there[2]=true;half.file[2]=after.substr(0,after.size()/2);
            assert(half.now()=="<none>" && settleKeys(half) && !half.there[1]);
        }
        {   // A card that says the file is not there when it is: the save does not go through, and the file is as it was.
            struct Blind : Disk {bool blind=true;bool exists(KeysFile f) {return f==KeysFile::Main && blind?false:Disk::exists(f);}} d;
            d.there[1]=true;d.file[1]=before;
            assert(!replaceKeys(d,after.data(),after.size(),scratch,sizeof scratch));
            d.blind=false;assert(d.now()==before);
            assert(replaceKeys(d,after.data(),after.size(),scratch,sizeof scratch) && d.now()==after);
        }
        // Nothing on the card: the first change makes the file. A file that does not read back the same is not swapped in.
        Disk empty;assert(empty.now()=="<none>" && replaceKeys(empty,after.data(),after.size(),scratch,sizeof scratch) && empty.now()==after);
        struct Liar : Disk {int read(KeysFile f,char* out,std::size_t room) {const int n=Disk::read(f,out,room);if(n>0)out[0]^=1;return n;}} liar;
        liar.there[1]=true;liar.file[1]=before;
        assert(!replaceKeys(liar,after.data(),after.size(),scratch,sizeof scratch) && liar.now()==before && !liar.there[2]);
        char tight[8];Disk small;small.there[1]=true;small.file[1]=before;
        assert(!replaceKeys(small,after.data(),after.size(),tight,sizeof tight) && small.now()==before);
    }
    std::puts("upload: keys, marks, due files, parts, requests and answers; the keys file whole through a power cut at every step");
}
