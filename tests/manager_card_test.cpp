// A manager's card (src/manager_card.h), the files beside a drive (src/manager_drive_files.h) and a saved
// drive read back for its page (src/manager_drive_read.h), on the desk: a made-up ride written to a made-up
// card under build/, as the board's own task writes one, then listed, read and tidied as FILES asks.
// Made-up nodes, networks and devices, locally administered addresses, a made-up place within a degree of
// nothing. The card is left where it was made, for the computer's tools to be tried on.
#include "manager_drive_files.h"
#include "manager_drive_read.h"
#include "manager_matches.h"
#include "manager_poi.h"
#include "manager_record.h"
#include "met_before.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
namespace nl=skateboard::core::nodelink;
namespace wigle=skateboard::core::wigle;
namespace fs=std::filesystem;
using namespace lookout;
using F=lookout::FilesApp;
namespace cf=lookout::manager::cardfiles;
namespace {
constexpr uint32_t noon=1798113600;                            // 2026-12-24 12:00:00 UTC.
const uint8_t node[3]{0xA0,0x00,0x01},hand[3]{0xC0,0x00,0x05};
const char* root="build/manager-card/card";
std::string slurp(const std::string& path) {std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void spit(const std::string& path,const std::string& text) {std::ofstream out(path,std::ios::binary);out<<text;}
std::string on(const char* page) {return std::string(root)+page;}
size_t report(uint8_t* out,uint16_t sequence,int first,int count) {
    nl::ReportWriter w(out,250);assert(w.begin(0,node,sequence));
    for(int i=first;i<first+count;++i){nl::Network n;n.bssid[0]=0x02;n.bssid[4]=static_cast<uint8_t>(i>>8);n.bssid[5]=static_cast<uint8_t>(i);n.channel=static_cast<uint8_t>(i%3==0?1:i%3==1?6:36);n.security=1;n.cipher=4;n.signal=-60;std::snprintf(n.name,sizeof n.name,"MADE UP %d",i);assert(w.add(n));}
    return w.size();
}
size_t bluetooth(uint8_t* out,int first,int count) {
    nl::BluetoothWriter w(out,250);assert(w.begin(0,node));
    for(int i=first;i<first+count;++i){skateboard::core::BleHeard d;d.address[0]=0x06;d.address[5]=static_cast<uint8_t>(i);d.signal=-70;d.company=76;assert(w.add(d));}
    return w.size();
}
nl::PositionNow said(double north,double east,uint32_t utc,bool recording) {
    nl::PositionNow p;p.marks=static_cast<uint8_t>(nl::HasFix|nl::HasTime|(recording?nl::Recording:0));
    p.latitudeE7=nl::degreesE7(north);p.longitudeE7=nl::degreesE7(east);p.utc=utc;p.satellites=10;p.hdopTenths=9;
    return p;
}
// One made-up ride of `seconds`, written as the board's task writes one. The handheld is not heard for ten
// seconds from the thirtieth. Returns the drive's number.
struct Ride {int number=-1;drives::Summary sum;uint32_t points=0,rows=0,metres=0;};
Ride ride(manager::DriveFiles& files,uint32_t startMs,uint32_t utc,int seconds,int things,bool alert,bool finish=true) {
    static skateboard::core::RecordGate::Entry room[4096];
    manager::Record record(room,4096);
    Ride made;uint8_t f[250];std::string rows;
    const auto keep=[&](const char* text,size_t length){rows.append(text,length);files.kept(text,length);return true;};
    const auto place=[&](const nl::PositionNow& p,uint32_t now) {
        const uint32_t before=record.counts().places;
        record.place(hand,p,now);
        files.position(p,record.counts().places!=before,now);
    };
    place(said(0.5,0.5,utc,true),startMs);assert(record.wanted(startMs));
    made.number=cf::newDrive(root);assert(made.number>=0);
    record.began();files.began(made.number,startMs,{});
    char head[wigle::headerRoom];const int size=wigle::header(head,sizeof head,"lookout","ws-s31-43c","LOOKOUT");keep(head,static_cast<size_t>(size));
    uint16_t sequence=0;
    for(int s=0;s<=seconds;++s) {
        const uint32_t now=startMs+static_cast<uint32_t>(s)*1000;
        if(s<30 || s>=40)place(said(0.5,0.5+s*0.00009,utc+static_cast<uint32_t>(s),true),now);     // Ten metres a second, east.
        wigle::Stamp at;if(record.stamp(now,at))files.dated(at);
        if(s%2==0)record.take(f,report(f,++sequence,(s/2*3)%things,3),0,now+100,keep);
        if(s%5==0)record.take(f,bluetooth(f,(s/5*4)%things,4),0,now+200,keep);
        if(s%5==4)assert(files.flush());
    }
    if(alert) {
        char text[manager::matches::rowRoom];manager::matches::Row m;m.ms=startMs+5000;m.radio="WIFI";m.label="MADE UP CAMERA";m.alert=true;m.address[0]=0x02;m.address[5]=1;m.detail="6";m.dbm=-50;
        files.matched(text,manager::matches::line(text,sizeof text,m));
    }
    made.points=files.track().counts().points;made.metres=files.track().metres();
    std::string path=on("/Lookout/Drives/Drive ");char three[8];std::snprintf(three,sizeof three,"%03d",made.number);path+=three;
    spit(path+"/Sightings.csv",rows);
    for(const char c:rows)made.rows+=c=='\n';
    made.rows-=2;
    if(finish) {
        place(said(0.5,0.5+seconds*0.00009,utc+static_cast<uint32_t>(seconds)+1,false),startMs+static_cast<uint32_t>(seconds)*1000+1000);
        assert(!record.wanted(startMs+static_cast<uint32_t>(seconds)*1000+1000));
        made.sum=files.ended({});
    }
    return made;
}
bool has(const F::Entry* list,size_t count,const char* name,bool directory) {
    for(size_t i=0;i<count;++i)if(!std::strcmp(list[i].name,name) && list[i].directory==directory)return true;
    return false;
}
}
int main() {
    fs::remove_all("build/manager-card");
    fs::create_directories(root);
    // The page's paths: what leads elsewhere is refused.
    assert(cf::clean("") && cf::clean("/") && cf::clean("/Lookout/Drives/Drive 003") && !cf::clean("Lookout") && !cf::clean("/Lookout/") && !cf::clean("/Lookout//Drives"));
    assert(!cf::clean("/Lookout/../maps") && !cf::clean("/Lookout/./x") && cf::clean("/Lookout/..x"));
    assert(cf::inLookout("/Lookout") && cf::inLookout("/Lookout/Logs/Alerts/a.csv") && !cf::inLookout("/Lookouts") && !cf::inLookout("/maps/1") && !cf::inLookout("/Lookout/../maps"));
    assert(cf::topFile("/vendors.bin") && !cf::topFile("/") && !cf::topFile("/maps/1") && !cf::topFile(""));
    // A new card: the folders are made, and the first drive is the first number, as the handheld's.
    assert(cf::newLog(root,cf::alerts,cf::alertsStem)==0);
    assert(fs::is_directory(on("/Lookout/Drives")) && fs::is_directory(on(cf::alerts)) && fs::is_directory(on(cf::clients)));
    spit(on("/Lookout/Logs/Alerts/skateboard_matches_000.csv"),manager::matches::header);
    spit(on("/Lookout/Logs/Alerts/skateboard_matches_001.csv"),manager::matches::header);
    assert(cf::newLog(root,cf::alerts,cf::alertsStem)==2 && cf::newLog(root,cf::clients,cf::clientsStem)==0);

    std::vector<uint32_t> a(drives::Distinct::slots),b(1024);
    drives::Distinct things(a.data(),a.size()),told(b.data(),b.size());
    std::vector<char> waiting(4096);
    manager::DriveFiles files(root,waiting.data(),waiting.size(),&things,&told);
    assert(!files.open());

    // A ride of two minutes: the three files, in the drive's own folder.
    const Ride first=ride(files,100000,noon,120,40,true);
    assert(first.number==0 && !files.open() && files.counts().tracks==1 && files.counts().summaries==1 && files.counts().trackErrors==0);
    const std::string track=slurp(on("/Lookout/Drives/Drive 000/Track.gpx"));
    assert(track.rfind(gpx::header,0)==0 && track.size()>sizeof gpx::footer && track.compare(track.size()-(sizeof gpx::footer-1),sizeof gpx::footer-1,gpx::footer)==0);
    unsigned points=0;for(size_t at=0;(at=track.find("<trkpt ",at))!=std::string::npos;++at)++points;
    assert(points==first.points && points==111);                                  // One a second, less the ten seconds unheard.
    assert(first.metres>=1195 && first.metres<=1215);                             // 121 seconds at ten metres a second, straight across the gap.
    assert(track.find("<ele>")==std::string::npos && track.find("<sat>10</sat><hdop>0.9</hdop>")!=std::string::npos);
    const std::string summary=slurp(on("/Lookout/Drives/Drive 000/Summary.csv"));
    drives::Summary back;assert(back.parse(summary.data(),summary.size()));
    assert(back.recorded && !std::strcmp(back.started,"2026-12-24 12:00") && back.seconds==120 && back.metres==first.metres);
    assert(back.networks==42 && back.devices==40 && back.alerts==1 && back.cardErrors==0 && back.rowsLost==0 && !back.atLeast);
    assert(first.sum.networks==back.networks && first.rows>80);

    // The handheld's own reader takes the two files as it takes a handheld's: the same counts, the same way.
    auto way=std::make_unique<drives::Route>();way->clear();
    std::vector<uint32_t> c(drives::Distinct::slots);drives::Distinct readThings(c.data(),c.size());
    std::vector<char> piece(manager::DriveRead::pieceBytes);
    manager::DriveRead read(root,&readThings,way.get(),piece.data());
    read.start(0,false,-1,nullptr);
    assert(!read.reading() && read.facts().state==F::DriveFacts::Ready && read.facts().summary.recorded && read.facts().summary.alerts==1 && !read.routed() && read.counts().fromSummary==1);
    read.start(0,true,-1,nullptr);                                                // TRACK: read through, whatever the small file says.
    assert(read.reading() && read.facts().state==F::DriveFacts::Reading && read.routed());
    uint32_t now=1,moved=read.moved();bool sawReading=false;
    while(read.reading()){read.step(now+=400);sawReading|=read.moved()!=moved && read.facts().state==F::DriveFacts::Reading;}
    assert(sawReading && read.facts().state==F::DriveFacts::Ready && read.facts().whole && read.routed());
    assert(read.reader().points()==points && read.reader().rows()==first.rows && read.reader().strange()==0);
    assert(read.route().pointCount>50 && read.facts().summary.recorded && read.facts().summary.alerts==1);   // The figures stay the drive's own.
    {   // Where the way was not heard, the points on either side are far apart and long apart: marked as not known.
        unsigned gaps=0;for(size_t i=0;i<read.route().pointCount;++i)gaps+=read.route().points[i].gap;
        assert(gaps==0);                                                          // A hundred metres in ten seconds is under the reader's 150: drawn straight across.
    }
    // A drive without its small file is read through, and says what only the recording could.
    fs::remove(on("/Lookout/Drives/Drive 000/Summary.csv"));
    read.start(0,false,-1,nullptr);
    while(read.reading())read.step(now+=400);
    assert(read.facts().state==F::DriveFacts::Ready && !read.facts().summary.recorded && read.facts().summary.networks==42 && read.facts().summary.devices==40);
    assert(read.facts().summary.seconds==120 && read.facts().summary.metres>=1195 && read.facts().summary.metres<=1215 && !std::strcmp(read.facts().summary.started,"2026-12-24 12:00"));
    spit(on("/Lookout/Drives/Drive 000/Summary.csv"),summary);
    read.start(0,false,0,nullptr);assert(read.facts().state==F::DriveFacts::BeingRecorded);
    fs::create_directories(on("/Lookout/Drives/Drive 007"));
    read.start(7,false,-1,nullptr);assert(read.facts().state==F::DriveFacts::NoFiles);
    read.start(9,false,-1,nullptr);assert(read.facts().state==F::DriveFacts::NoFiles);
    {   // The card lost with a drive's page open and its read under way: the file is forgotten, not closed (the
        // unmount frees it; the number may be another file's by then), the page is told there is no card, and
        // the drive is asked about again once a card is mounted.
        const int probe=::open(on("/Lookout/Drives/Drive 000/Track.gpx").c_str(),O_RDONLY);assert(probe>=0);::close(probe);   // The number the read's file will have.
        manager::DriveAsked asked;uint32_t asking=1,card=1;
        assert(asked.due(asking,card));asked.answering(asking,card);read.start(0,true,-1,nullptr);
        assert(!asked.due(asking,card));                                          // Answered: not read again while nothing changes.
        read.step(now+=400);                                                      // The first turn opens the track.
        assert(read.reading() && ::fcntl(probe,F_GETFD)!=-1);                     // Its file is open.
        const uint32_t before=read.moved(),failed=read.counts().failed;
        read.forget();
        assert(!read.reading() && !read.routed() && read.facts().state==F::DriveFacts::NoCard && read.moved()==before+1 && read.counts().failed==failed);
        assert(::fcntl(probe,F_GETFD)!=-1);                                       // Not closed: on the board the unmount frees it.
        read.step(now+=400);assert(read.facts().state==F::DriveFacts::NoCard && read.moved()==before+1);   // Nothing more is asked of it.
        read.stop();assert(::fcntl(probe,F_GETFD)!=-1);                           // Forgotten: a later stop closes nothing either.
        ::close(probe);                                                           // The desk has no unmount to free it.
        assert(!asked.due(asking,card));                                          // The card out: the same asking, the same mount, nothing to do.
        ++card;                                                                   // Mounted again, the page still open on the drive.
        assert(asked.due(asking,card));asked.answering(asking,card);read.start(0,true,-1,nullptr);
        assert(asked.asking()==asking && !asked.due(asking,card));
        while(read.reading())read.step(now+=400);
        assert(read.facts().state==F::DriveFacts::Ready && read.facts().whole && read.routed() && read.reader().points()==points);
        ++asking;assert(asked.due(asking,card));                                  // And the page asking anew is answered as before.
        asked.answering(asking,card);read.start(0,false,-1,nullptr);assert(read.facts().state==F::DriveFacts::Ready);
        // stop(), with the card in, does close: the page left in the middle of a read.
        read.start(0,true,-1,nullptr);read.step(now+=400);assert(::fcntl(probe,F_GETFD)!=-1);
        read.stop();assert(::fcntl(probe,F_GETFD)==-1 && !read.reading());
        // A drive read whole and on show when the card goes is not the next card's drive either.
        read.start(0,false,-1,nullptr);assert(read.facts().state==F::DriveFacts::Ready);
        read.forget();assert(read.facts().state==F::DriveFacts::NoCard && !read.facts().summary.recorded);
        // The page asked anew just before the card went, and no read had begun for it: NO CARD is for what it
        // asks now, so the page (which shows only what is for its asking) is told.
        asked.answering(asking,card);read.start(0,false,-1,nullptr);assert(asked.asking()==asking);
        ++asking;                                                                 // Asked anew; the card's task has not had its turn.
        uint32_t moved=read.moved();
        manager::driveNoCard(read,asked,asking,card);
        assert(asked.asking()==asking && read.facts().state==F::DriveFacts::NoCard && read.moved()==moved+1);
        assert(!asked.due(asking,card));                                          // Told once: the card out, nothing more to do.
        // A drive's page opened while the card is out: due, told NO CARD for that asking, once.
        ++asking;assert(asked.due(asking,card));
        moved=read.moved();manager::driveNoCard(read,asked,asking,card);
        assert(asked.asking()==asking && read.facts().state==F::DriveFacts::NoCard && read.moved()==moved+1 && !asked.due(asking,card));
        ++card;assert(asked.due(asking,card));                                    // A card mounted: that same asking is read.
        asked.answering(asking,card);read.start(0,false,-1,nullptr);
        assert(read.facts().state==F::DriveFacts::Ready && asked.asking()==asking);
        // With no card ever mounted (mount 0) a page opened is told the same.
        manager::DriveAsked fresh;assert(fresh.due(1,0));
        manager::driveNoCard(read,fresh,1,0);assert(fresh.asking()==1 && !fresh.due(1,0) && fresh.due(1,1) && read.facts().state==F::DriveFacts::NoCard);
    }
    {   // Without the memory to read with, it says it failed rather than nothing.
        manager::DriveRead bare(root,nullptr,nullptr,nullptr);
        bare.start(0,true,-1,nullptr);assert(bare.facts().state==F::DriveFacts::Failed && bare.counts().failed==1);
        bare.start(0,false,-1,nullptr);assert(bare.facts().state==F::DriveFacts::Ready);     // The small file needs none.
    }

    // A ride cut by a power loss: a track without its closing line and no summary. The next drive closes it.
    const Ride cut=ride(files,400000,noon+600,20,12,false,false);
    assert(cut.number==1 && files.open());
    assert(files.flush());
    const std::string before=slurp(on("/Lookout/Drives/Drive 001/Track.gpx"));
    assert(before.find("</gpx>")==std::string::npos && !fs::exists(on("/Lookout/Drives/Drive 001/Summary.csv")));
    manager::DriveFiles again(root,waiting.data(),waiting.size(),&things,&told);  // The board has started again.
    const Ride third=ride(again,50000,noon+1200,30,9,false);
    assert(third.number==2 && again.counts().closedEarlier==1);                   // Drive 007 is taken; the first free is 2.
    const std::string after=slurp(on("/Lookout/Drives/Drive 001/Track.gpx"));
    assert(after.size()==before.size()+sizeof gpx::footer-1 && after.compare(before.size(),std::string::npos,gpx::footer)==0);
    assert(third.sum.seconds==29 && third.sum.networks==9 && third.sum.alerts==0);    // Its last word of recording was at the twenty-ninth second: the silence after is not the drive's.
    // A drive that never heard a place makes no track, and its summary says nothing was met.
    {
        manager::DriveFiles none(root,waiting.data(),waiting.size(),&things,&told);
        const int n=cf::newDrive(root);assert(n==3);
        none.began(n,1000,{2,5});
        assert(none.flush());
        const auto sum=none.ended({3,6});
        assert(!fs::exists(on("/Lookout/Drives/Drive 003/Track.gpx")) && fs::exists(on("/Lookout/Drives/Drive 003/Summary.csv")));
        assert(sum.networks==0 && sum.metres==0 && sum.cardErrors==1 && sum.rowsLost==1 && none.counts().tracks==0);
    }
    // A drive the card goes from under: its track is forgotten as it is, with no closing line and no summary,
    // and the points that waited are counted lost. The drive begun on the card put back closes it.
    {
        manager::DriveFiles gone(root,waiting.data(),waiting.size(),&things,&told);
        const int n=cf::newDrive(root);assert(n==4);
        gone.began(n,1000,{});
        gone.position(said(0.5,0.5,noon+2000,true),true,2000);
        assert(gone.flush() && !gone.refused() && gone.trackOpen() && gone.counts().tracks==1);
        gone.position(said(0.5,0.5002,noon+2005,true),true,7000);                     // A point waiting when the card goes.
        const uint32_t lostBefore=gone.counts().pointsLost;
        gone.cardLost();
        assert(!gone.open() && !gone.trackOpen() && gone.counts().cardsLost==1 && gone.counts().pointsLost==lostBefore+1 && gone.counts().summaries==0 && gone.counts().summariesFailed==0);
        gone.cardLost();assert(gone.counts().cardsLost==1);                           // Nothing open: nothing to lose.
        assert(gone.flush() && !gone.refused());                                      // Nor anything to send.
        assert(slurp(on("/Lookout/Drives/Drive 004/Track.gpx")).find("</gpx>")==std::string::npos && !fs::exists(on("/Lookout/Drives/Drive 004/Summary.csv")));
        const int next=cf::newDrive(root);assert(next==5);
        gone.began(next,9000,{});
        assert(gone.counts().closedEarlier==1 && slurp(on("/Lookout/Drives/Drive 004/Track.gpx")).find("</gpx>")!=std::string::npos);
        gone.ended({});
        fs::remove_all(on("/Lookout/Drives/Drive 004"));fs::remove_all(on("/Lookout/Drives/Drive 005"));   // What follows counts the drives before these.
    }

    // FILES. What this board wrote before it had folders stays in the Lookout folder; the card's other folders are not shown.
    spit(on("/Lookout/alerts_0001.csv"),manager::matches::header);spit(on("/Lookout/rec_0001.csv"),"WigleWifi-1.6\n");
    spit(on("/vendors.bin"),"made up");spit(on("/Lookout_Watch.txt"),"wifi=Home\n");fs::create_directories(on("/maps/12"));spit(on("/maps/12/1.565"),"made up");
    const char* open="/Lookout/Logs/Alerts/skateboard_matches_001.csv";
    const auto openNow=[&](const char* page){return !strcasecmp(page,open) || !strcasecmp(page,"/Lookout/Drives/Drive 002/Sightings.csv");};
    F::Entry list[F::most];F::Listing q;
    std::snprintf(q.folder,sizeof q.folder,"%s",folders::home);
    auto got=cf::list(root,q,list,openNow);
    assert(got.read && got.count==got.total && has(list,got.count,"SD root",true) && has(list,got.count,"Drives",true) && has(list,got.count,"Logs",true));
    assert(has(list,got.count,"alerts_0001.csv",false) && has(list,got.count,"rec_0001.csv",false) && list[0].directory);   // Folders first.
    q={};q.drives=true;std::snprintf(q.folder,sizeof q.folder,"%s",folders::drives);
    got=cf::list(root,q,list,openNow);
    assert(got.read && got.total==5 && has(list,got.count,"Drive 000",true) && has(list,got.count,"Drive 007",true));
    for(size_t i=0;i<got.count;++i)assert(folders::driveNumber(list[i].name)>=0);                 // No way up from here: a board has no recordings from before folders.
    q={};q.drives=true;std::snprintf(q.folder,sizeof q.folder,"/Lookout/Drives/Drive 002");
    got=cf::list(root,q,list,openNow);
    assert(got.read && got.total==3 && has(list,got.count,"Sightings.csv",false) && has(list,got.count,"Track.gpx",false) && has(list,got.count,"Summary.csv",false));
    for(size_t i=0;i<got.count;++i)assert(list[i].open==!std::strcmp(list[i].name,"Sightings.csv") && list[i].bytes>0);
    q={};                                                                         // The card's top: its files and the Lookout folder, and no other folder.
    got=cf::list(root,q,list,openNow);
    assert(got.read && got.total==2 && has(list,got.count,"Lookout",true) && has(list,got.count,"vendors.bin",false) && !has(list,got.count,"maps",true));
    q={};std::snprintf(q.folder,sizeof q.folder,"/maps");
    got=cf::list(root,q,list,openNow);assert(got.read && got.total==0);
    q={};std::snprintf(q.folder,sizeof q.folder,"/Lookout/Logs/Nowhere");
    got=cf::list(root,q,list,openNow);assert(got.read && got.total==0);           // A folder not made yet is an empty one.
    q={};std::snprintf(q.csv,sizeof q.csv,"lookout_wardrive_003.csv");
    got=cf::list(root,q,list,openNow);assert(got.read && got.total==0);
    {   // No card there: not read.
        q={};std::snprintf(q.folder,sizeof q.folder,"%s",folders::home);
        got=cf::list("build/manager-card/no-card",q,list,openNow);assert(!got.read && got.total==0);
        assert(cf::newDrive("build/manager-card/no-card")==-1);
    }
    {   // What FILES leaves out, by the rule the handheld lists by (src/card_hidden.h): the keys, the marks, the owner's own watch names.
        using lookout::cardfiles::hidden;using lookout::cardfiles::marksOf;
        const char* kept[]={"lookout_upload.cfg","lookout_upload.tmp","lookout_upload.old","lookout_watch.txt","lookout_wardrive_007.upl","LOOKOUT_UPLOAD.CFG"};
        for(const char* name:kept)assert(hidden(name));
        for(const char* name:{"lookout_upload.txt","my_lookout_upload.cfg","lookout_wardrive_007.csv","Sightings.csv","Track.gpx","Summary.csv","vendors.bin",".upl","upl"})assert(!hidden(name));
        for(const char* name:kept)spit(on((std::string("/")+name).c_str()),"made up");
        spit(on("/Lookout/Drives/Drive 000/Sightings.upl"),"made up");spit(on("/Lookout/lookout_upload.cfg"),"made up");
        q={};got=cf::list(root,q,list,openNow);
        assert(got.read && got.total==2 && has(list,got.count,"vendors.bin",false));
        q={};std::snprintf(q.folder,sizeof q.folder,"/Lookout/Drives/Drive 000");
        got=cf::list(root,q,list,openNow);assert(got.read && got.total==3 && !has(list,got.count,"Sightings.upl",false));
        q={};std::snprintf(q.folder,sizeof q.folder,"%s",folders::home);
        got=cf::list(root,q,list,openNow);assert(got.read && !has(list,got.count,"lookout_upload.cfg",false));
        // A recording deleted takes its marks with it, in a drive's folder or at the card's top; nothing else does.
        char path[96];
        const auto marks=[&](const char* page) {std::snprintf(path,sizeof path,"%s",page);return marksOf(path);};
        assert(marks("/Lookout/Drives/Drive 007/Sightings.csv") && !std::strcmp(path,"/Lookout/Drives/Drive 007/Sightings.upl"));
        assert(marks("/lookout_wardrive_007.csv") && !std::strcmp(path,"/lookout_wardrive_007.upl"));
        assert(!marks("/Lookout/Drives/Drive 007/Track.gpx") && !marks("/Lookout/Drives/Drive 007/Summary.csv") && !marks("/lookout_track_007.gpx") && !std::strcmp(path,"/lookout_track_007.gpx"));
        fs::create_directories(on("/Lookout/Drives/Drive 020"));
        for(const char* leaf:{"Sightings.csv","Sightings.upl","Track.gpx"})spit(on((std::string("/Lookout/Drives/Drive 020/")+leaf).c_str()),"made up");
        spit(on("/lookout_wardrive_007.csv"),"made up");
        assert(cf::removeFile(root,"/Lookout/Drives/Drive 020/Track.gpx",openNow) && fs::exists(on("/Lookout/Drives/Drive 020/Sightings.upl")));
        assert(cf::removeFile(root,"/Lookout/Drives/Drive 020/Sightings.csv",openNow) && !fs::exists(on("/Lookout/Drives/Drive 020/Sightings.upl")));
        assert(cf::removeFile(root,"/lookout_wardrive_007.csv",openNow) && !fs::exists(on("/lookout_wardrive_007.upl")) && fs::exists(on("/lookout_upload.cfg")));
        fs::remove_all(on("/Lookout/Drives/Drive 020"));fs::remove(on("/Lookout/Drives/Drive 000/Sightings.upl"));fs::remove(on("/Lookout/lookout_upload.cfg"));
        for(const char* name:kept)fs::remove(on((std::string("/")+name).c_str()));
    }
    // DELETE: one file, by the page's path; never one being written, never outside what the page may reach.
    assert(!cf::removeFile(root,"/Lookout/Drives/Drive 002/Sightings.csv",openNow) && fs::exists(on("/Lookout/Drives/Drive 002/Sightings.csv")));
    assert(!cf::removeFile(root,"/maps/12/1.565",openNow) && !cf::removeFile(root,"/Lookout/../maps/12/1.565",openNow) && fs::exists(on("/maps/12/1.565")));
    assert(!cf::removeFile(root,"/Lookout/Drives/Drive 007",openNow) && !cf::removeFile(root,"",openNow) && !cf::removeFile(root,"/Lookout/none.csv",openNow));
    assert(cf::removeFile(root,"/Lookout/rec_0001.csv",openNow) && !fs::exists(on("/Lookout/rec_0001.csv")));
    assert(cf::removeFile(root,"/vendors.bin",openNow) && !fs::exists(on("/vendors.bin")));
    {   // What DELETE OLD LOGS looks in: the card's top and every log folder there is (card_folders.h) but the captures'.
        const auto looked=[](const char* path) {for(const char* each:oldlogs::folders)if(!std::strcmp(each,path))return true;return false;};
        size_t logs=0;char path[64];
        for(const char* each:folders::logFolders)if(each) {
            assert(folders::join(path,sizeof path,folders::logs,each));
            const bool kept=!std::strcmp(each,"Captures");
            assert(looked(path)==!kept);logs+=!kept;
        }
        assert(logs==6 && looked("/") && std::size(oldlogs::folders)==logs+1);
        for(const char* each:{"skateboard_matches_001.csv","lookout_journal_001.txt","lookout_coverage_001.csv","lookout_nodes_001.csv","lookout_clients_001.csv","lookout_channels_001.csv"})assert(oldlogs::named(each));
        for(const char* each:{"lookout_capture_001.pcap","lookout_wardrive_001.csv","lookout_wardrive_001.upl","lookout_track_001.gpx","lookout_upload.cfg","lookout_watch.txt","Sightings.csv","Track.gpx","Summary.csv","vendors.bin"})assert(!oldlogs::named(each));
    }
    // What was met on earlier drives (met_before.h): listed with the Lookout folder's files, left by a drive's deleting and by DELETE
    // OLD LOGS, and gone when it is the one deleted.
    spit(on(met::path),"made-up");
    q={};std::snprintf(q.folder,sizeof q.folder,"%s",folders::home);
    got=cf::list(root,q,list,openNow);assert(got.read && has(list,got.count,"Met before.bin",false));
    assert(cf::removeFile(root,"/Lookout/Drives/Drive 002/Summary.csv",openNow));
    // DELETE OLD LOGS: the match logs not being written, old and new; nothing of a drive's.
    assert(cf::purge(root,openNow)==2);
    assert(!fs::exists(on("/Lookout/alerts_0001.csv")) && !fs::exists(on("/Lookout/Logs/Alerts/skateboard_matches_000.csv")) && fs::exists(on(open)));
    assert(fs::exists(on("/Lookout/Drives/Drive 000/Sightings.csv")) && fs::exists(on("/Lookout/Drives/Drive 000/Track.gpx")) && cf::purge(root,openNow)==0);
    assert(fs::exists(on(met::path)) && cf::removeFile(root,met::path,openNow) && !fs::exists(on(met::path)));
    // More logs than one look holds are all deleted.
    for(int i=10;i<60;++i){char name[80];std::snprintf(name,sizeof name,"/Lookout/Logs/Alerts/skateboard_matches_%03d.csv",i);spit(on(name),"x");}
    assert(cf::purge(root,openNow)==50);
    {   // A few a step, so that what a drive is sent meanwhile is written between two; and none is missed for it.
        for(int i=10;i<31;++i){char name[80];std::snprintf(name,sizeof name,"/Lookout/Logs/Alerts/skateboard_matches_%03d.csv",i);spit(on(name),"x");}
        cf::Purge old;old.begin();unsigned before=0,steps=0;
        for(bool done=false;!done;++steps){done=old.step(root,openNow);assert(old.gone()-before<=cf::Purge::most);before=old.gone();}
        assert(old.gone()==21 && steps>=6 && steps<40 && old.step(root,openNow) && old.gone()==21);
    }
    {   // The folders the handheld clears, and the logs a card has at its top from before there were folders; whatever else is there stays.
        const char* logs[]={"/skateboard_matches_003.csv","/lookout_journal_003.txt","/lookout_coverage_003.csv","/lookout_nodes_003.csv","/lookout_clients_003.csv","/lookout_channels_003.csv",
                            "/Lookout/Logs/Alerts/skateboard_matches_090.csv","/Lookout/Logs/Scan journals/lookout_journal_090.txt",
                            "/Lookout/Logs/Coverage/lookout_coverage_090.csv","/Lookout/Logs/Nodes/lookout_nodes_090.csv",
                            "/Lookout/Logs/Clients/lookout_clients_090.csv","/Lookout/Logs/Channels/lookout_channels_090.csv",
                            "/Lookout/alerts_0002.csv","/Lookout/clients_0002.csv"};                    // The last two as this board named them before it had folders.
        const char* stays[]={"/lookout_wardrive_003.csv","/lookout_wardrive_003.upl","/lookout_track_003.gpx","/lookout_upload.cfg","/lookout_watch.txt","/vendors.bin","/maps/town.map","/maps/cameras.cam","/lookout_capture_003.pcap","/Lookout/rec_0002.csv",
                             "/Lookout/Drives/Drive 030/Sightings.csv","/Lookout/Drives/Drive 030/Sightings.upl","/Lookout/Drives/Drive 030/Track.gpx","/Lookout/Drives/Drive 030/Summary.csv",
                             "/Lookout/Logs/Captures/lookout_capture_003.pcap","/Lookout/Logs/Clients/notes.txt","/Lookout/Logs/Channels/notes.txt",
                             "/Lookout/Logs/Alerts/notes.txt","/Lookout/skateboard_matches_004.csv",
                             "/Lookout/Clients_2026.xlsx","/Lookout/clients_2026.csv.bak","/Lookout/clients_smith.csv","/Lookout/clients_00021.csv","/Lookout/alerts_mine.txt"};   // The owner's, whatever the first word.
        const char* writing[]={"/Lookout/Logs/Scan journals/lookout_journal_091.txt","/Lookout/Logs/Coverage/lookout_coverage_091.csv","/Lookout/Logs/Nodes/lookout_nodes_091.csv",
                               "/Lookout/Logs/Clients/lookout_clients_091.csv","/Lookout/Logs/Channels/lookout_channels_091.csv"};
        for(const char* folder:{"/Lookout/Logs/Scan journals","/Lookout/Logs/Coverage","/Lookout/Logs/Nodes","/Lookout/Logs/Channels","/Lookout/Logs/Captures","/Lookout/Drives/Drive 030"})fs::create_directories(on(folder));
        for(const char* each:logs)spit(on(each),"made up");
        for(const char* each:stays)spit(on(each),"made up");
        for(const char* each:writing)spit(on(each),"made up");
        const auto nowOpen=[&](const char* page) {for(const char* each:writing)if(!strcasecmp(page,each))return true;return openNow(page);};
        assert(cf::purge(root,nowOpen)==std::size(logs));
        for(const char* each:logs)assert(!fs::exists(on(each)));
        for(const char* each:stays)assert(fs::exists(on(each)));
        for(const char* each:writing)assert(fs::exists(on(each)));
        assert(fs::exists(on(open)) && cf::purge(root,nowOpen)==0);
        for(const char* each:stays)fs::remove(on(each));
        for(const char* each:writing)fs::remove(on(each));
        fs::remove_all(on("/Lookout/Drives/Drive 030"));
    }
    // Left for the computer's tools: a match log of the last ride, a POI in it.
    {
        std::string log=manager::matches::header;char text[manager::matches::rowRoom];
        manager::matches::Row m;m.ms=55000;m.radio="WIFI";m.label="MADE UP CAMERA";m.alert=true;m.address[0]=0x02;m.address[5]=1;m.name="MADE UP 1";m.detail="6";m.dbm=-50;m.placed=true;m.latitude=0.5;m.longitude=0.5004;
        log.append(text,manager::matches::line(text,sizeof text,m));
        manager::poi::Ask ask;ask.ms=60000;ask.number=1;ask.networks=9;ask.devices=9;wigle::Stamp at;at.latitude=0.5;at.longitude=0.5009;
        log.append(text,manager::poi::row(text,sizeof text,ask,&at));
        spit(on(open),log);
    }
    std::puts("manager card, drive files and drive read: pass");
    return 0;
}
