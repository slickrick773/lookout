// The four diagnostic files a manager keeps (src/manager_logs.h), on the desk: a made-up fleet hands made-up
// networks and devices to the real lists, feed and dealing, a made-up handheld records a drive in the middle,
// and the two tasks' halves write a made-up card under build/ as the board writes one. Then the card is read
// back: the handheld's names and columns, the journal by Skateboard's strict reader, each node's figures
// against what it was made to say. A card that refuses, a card that is not there and a second start are tried
// on cards of their own.
// The card is left where it was made for tools/ride_report.py (tests/manager_logs_report_test.py), with what
// its tables must come to in build/manager-logs/expected.txt.
// Made-up nodes and names, locally administered addresses, a made-up place within a degree of nothing.
#include "manager_card.h"
#include "manager_logs.h"
#include "manager_matches.h"
#include "manager_record.h"
#include "skateboard/core/journal.h"
#include <cassert>
#include <csignal>
#include <sys/resource.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace nl=skateboard::core::nodelink;
namespace wigle=skateboard::core::wigle;
namespace fs=std::filesystem;
using namespace lookout;
namespace cf=lookout::manager::cardfiles;
using manager::Logs;
namespace {
constexpr uint32_t noon=1798113600;                            // 2026-12-24 12:00:00 UTC.
constexpr uint8_t network=0;
constexpr int nodeCount=4;
constexpr uint32_t rideMs=200000,recordFromMs=40000,recordToMs=rideMs+1000,restartMs=100000;   // Recording from the fortieth second to the ride's end.
const uint8_t hand[3]{0xC0,0x00,0x05};
std::string slurp(const std::string& path) {std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void spit(const std::string& path,const std::string& text) {std::ofstream out(path,std::ios::binary);out<<text;}
std::vector<std::string> split(const std::string& text,char by) {
    std::vector<std::string> parts;std::size_t from=0;
    for(;;){const std::size_t at=text.find(by,from);parts.push_back(text.substr(from,at==std::string::npos?at:at-from));if(at==std::string::npos)break;from=at+1;}
    return parts;
}
// A file of the handheld's: a line of names and rows of as many cells.
struct Csv {
    std::vector<std::string> head;std::vector<std::vector<std::string>> rows;
    Csv(const std::string& text,const char* header) {
        assert(!text.empty() && text.back()=='\n');                               // No line cut short.
        auto all=split(text.substr(0,text.size()-1),'\n');
        assert(all[0]+"\n"==header);                                              // The handheld's own first line, to the letter.
        head=split(all[0],',');
        for(std::size_t i=1;i<all.size();++i){rows.push_back(split(all[i],','));assert(rows.back().size()==head.size());}
    }
    std::size_t at(const char* name) const {for(std::size_t i=0;i<head.size();++i)if(head[i]==name)return i;assert(!"no such column");return 0;}
    const std::string& cell(std::size_t row,const char* name) const {return rows[row][at(name)];}
    uint32_t number(std::size_t row,const char* name) const {const auto& c=cell(row,name);assert(!c.empty());return static_cast<uint32_t>(std::stoul(c));}
};
std::string tail(const uint8_t id[3]) {char text[8];std::snprintf(text,sizeof text,"%02X%02X%02X",id[0],id[1],id[2]);return text;}
nl::PositionNow said(double north,double east,uint32_t utc,bool recording) {
    nl::PositionNow p;p.marks=static_cast<uint8_t>(nl::HasFix|nl::HasTime|(recording?nl::Recording:0));
    p.latitudeE7=nl::degreesE7(north);p.longitudeE7=nl::degreesE7(east);p.utc=utc;p.satellites=10;p.hdopTenths=9;
    return p;
}
// A made-up node: what it says of itself, and what the board has been handed by it.
struct Node {
    uint8_t id[3]{};nl::Status status,heard;nl::Diagnostics detail;nl::Plan plan; // `heard`: its last Hello. `plan`: the one it works to.
    uint32_t born=0;uint16_t sequence=0;unsigned visit=0,restarts=0;
    std::map<uint8_t,nl::ScanCounts> scans;                                       // Its own totals, by channel.
    nl::Diagnostics saidDetail;std::map<uint8_t,nl::ScanCounts> saidScans;        // As it last said them: what the board holds, which a restart does not change until it speaks.
    uint32_t frames=0,rows=0,networkRows=0;                                       // Handed over since the board first heard it; of the rows, the networks.
    uint32_t networks=0,counted=0,listened=0;                                     // Since the last ten seconds' lines.
};
// What ride_report.py adds up for a node, or for a channel, over a stretch: how far a running total rose, a
// fall being a restart counted from nought.
uint32_t gained(const std::vector<uint32_t>& totals) {
    uint32_t sum=0;
    for(std::size_t i=1;i<totals.size();++i)sum+=totals[i]>=totals[i-1]?totals[i]-totals[i-1]:totals[i];
    return sum;
}
const char* group(unsigned channel) {
    if(channel<=14)return channel==1?"2.4 GHz channel 1":channel==6?"2.4 GHz channel 6":channel==11?"2.4 GHz channel 11":"2.4 GHz other";
    return channel<=48?"5 GHz 36-48":channel<=64?"5 GHz 52-64":channel<=144?"5 GHz 100-144":"5 GHz 149-177";
}
struct Lists {
    std::unique_ptr<NetworkTracker> wifi=std::make_unique<NetworkTracker>();
    std::unique_ptr<DeviceTracker> ble=std::make_unique<DeviceTracker>();
    std::unique_ptr<ProbeTracker> probers=std::make_unique<ProbeTracker>();
    std::unique_ptr<skateboard::core::ClientTracker> clients=std::make_unique<skateboard::core::ClientTracker>();
    std::unique_ptr<manager::Feed> feed=std::make_unique<manager::Feed>(*wifi,*ble);
    std::unique_ptr<manager::Deal> deal=std::make_unique<manager::Deal>();
    Lists() {feed->wifiDevices(probers.get(),clients.get());}
};
const auto unlocked=[](bool){};
}
int main() {
    fs::remove_all("build/manager-logs");
    const char* root="build/manager-logs/card";
    fs::create_directories(root);

    // --- What one frame came to, as the feed says it for whoever counts by node.
    {
        Lists l;uint8_t f[250];const uint8_t a[3]{0x02,0xB0,0x01};
        const auto report=[&](int from,int count,uint8_t channel) {
            nl::ReportWriter w(f,250);assert(w.begin(network,a,1));
            for(int i=from;i<from+count;++i){nl::Network n;n.bssid[0]=0x02;n.bssid[4]=static_cast<uint8_t>(i>>8);n.bssid[5]=static_cast<uint8_t>(i);n.channel=channel;n.signal=-60;assert(w.add(n));}
            return w.size();
        };
        manager::Feed::Taken t;
        assert(l.feed->take(f,report(0,3,6),network,&t) && t.counted && !std::memcmp(t.node,a,3) && t.rows==3 && t.rowsNew==3 && !t.rowsRepeat && !t.rowsNoRoom);
        assert(t.channelCount==3 && t.channels[0]==6 && t.channels[2]==6);
        assert(l.feed->take(f,report(2,3,36),network,&t) && t.rows==3 && t.rowsNew==2 && t.rowsRepeat==1 && t.channels[1]==36);   // One of them was waiting.
        for(int k=0;k<60;++k)assert(l.feed->take(f,report(100+k*10,10,11),network,&t));
        assert(t.counted && t.rows==10 && t.rowsNoRoom==10 && !t.rowsNew && t.channelCount==10);       // The waiting list is full: counted for its node all the same.
        nl::BluetoothWriter w(f,250);assert(w.begin(network,a));
        for(int i=0;i<4;++i){skateboard::core::BleHeard d;d.address[0]=0x06;d.address[5]=static_cast<uint8_t>(i);d.signal=-70;assert(w.add(d));}
        assert(l.feed->take(f,w.size(),network,&t) && t.counted && t.rows==4 && !t.rowsNew && !t.channelCount);   // A Bluetooth frame's devices are rows and no more, as on the handheld.
        nl::Status hello;assert(!l.feed->take(f,nl::writeHello(f,sizeof f,network,a,hello),network,&t) && !t.counted);
        // The dealing counts them for a node it knows and for nobody else.
        assert(!l.deal->took(a,3,2,1,0));
        nl::Plan plan;assert(l.deal->hello(a,hello,0,true,plan));
        const uint8_t on[2]{plan.channels[0],plan.channels[0]};
        assert(l.deal->took(a,3,2,1,0,on,2) && l.deal->took(a,4,0,0,0));
        NodeRecord r;NodeChannels c;
        assert(l.deal->logged(0,100,r,c) && r.frames==2 && r.rows==7 && r.rowsNew==2 && r.rowsRepeat==1 && !r.rowsNoRoom && !std::memcmp(r.id,a,3) && r.atMs==100 && r.ageMs==100);
        std::size_t at=0;while(at<c.count() && c.at(at).channel!=plan.channels[0])++at;
        assert(at<c.count() && c.at(at).networks==2);
        assert(l.deal->logged(0,200,r,c) && r.frames==2 && c.at(at).networks==0);   // The channel counts started again; the node's totals go on.
        assert(!l.deal->logged(1,200,r,c) && !l.deal->logged(manager::Deal::most,200,r,c) && !l.deal->logged(0,200+manager::Deal::goneMs,r,c));
    }

    // --- A ride. Four nodes, one of them dealt Bluetooth; a handheld that records from the fortieth second to
    // the hundred and sixtieth; one node starts again at the hundredth.
    Lists l;
    std::vector<uint8_t> rings(Logs::ringBytes);
    WindowJournal::Settings windows;windows.windowMs=30000;
    auto logs=std::make_unique<Logs>(root,rings.data(),7,windows);
    static skateboard::core::RecordGate::Entry gate[4096];
    manager::Record record(gate,4096);
    Node nodes[nodeCount];
    for(int i=0;i<nodeCount;++i){nodes[i].id[0]=0xB0;nodes[i].id[2]=static_cast<uint8_t>(i+1);nodes[i].status.build=25;nodes[i].status.reset=1;nodes[i].status.starts=1;}
    std::string rows;bool open=false;int drive=-1;
    const auto keep=[&](const char* text,std::size_t length){if(!open)return false;rows.append(text,length);return true;};
    // A frame as the board takes one: into the lists, counted for its node, and to the drive's file.
    const auto frame=[&](Node& n,const uint8_t* f,std::size_t length,uint32_t ms) {
        manager::Feed::Taken taken;
        assert(l.feed->take(f,length,network,&taken));
        if(taken.counted){assert(l.deal->took(taken.node,taken.rows,taken.rowsNew,taken.rowsRepeat,taken.rowsNoRoom,taken.channels,taken.channelCount));++n.frames;n.rows+=taken.rows;n.networkRows+=taken.channelCount;}
        record.take(f,length,network,ms,keep);
    };
    uint32_t networksSaid=0,devicesSaid=0;
    const auto speak=[&](Node& n,int index,uint32_t ms) {
        const uint32_t up=(ms-n.born)/1000;
        n.status.upSeconds=up;n.status.channels=n.plan.bluetooth?0:n.plan.count;
        nl::Plan next;
        n.heard=n.status;
        assert(l.deal->hello(n.id,n.status,ms,true,next,static_cast<int8_t>(-50-index)));
        n.plan=next;
        n.detail.dwellMs=n.plan.dwellMs;n.detail.active=n.plan.active;n.detail.planSum=nl::planSum(n.plan);
        n.detail.delivered+=3+static_cast<uint32_t>(index);n.detail.held=static_cast<uint16_t>(index);n.detail.heldMost=5;n.detail.scanCounted=true;
        if(up%7==0)++n.detail.retries;
        if(up%50==49)++n.detail.dropped;
        if(up%20==19)++n.detail.scanOver;
        if(up%30==29)++n.status.refused;
        l.deal->detail(n.id,n.detail);n.saidDetail=n.detail;
        uint8_t f[250];
        if(n.plan.bluetooth) {                                 // Three devices of twenty, round and round.
            nl::BluetoothWriter w(f,250);assert(w.begin(network,n.id));
            for(int k=0;k<3;++k){skateboard::core::BleHeard d;d.address[0]=0x06;d.address[5]=static_cast<uint8_t>((n.visit*3+k)%20);d.signal=-70;d.company=76;assert(w.add(d));}
            ++n.visit;devicesSaid+=3;
            frame(n,f,w.size(),ms);
            return;
        }
        if(!n.plan.count)return;
        if(up%2)++n.status.sweeps;
        const uint8_t channel=n.plan.channels[n.visit%n.plan.count];
        // Its visit to that channel, and to the meeting channel, which it scans at each: totals, and how busy they were.
        n.scans[channel].record(true,2);n.scans[nl::reportChannel].record(true,1);
        for(std::size_t i=0;i<n.plan.count;++i)l.deal->scanTotals(n.id,n.plan.channels[i],n.scans[n.plan.channels[i]]);
        l.deal->scanTotals(n.id,nl::reportChannel,n.scans[nl::reportChannel]);n.saidScans=n.scans;
        skateboard::core::ChannelCount busy[2];
        busy[0].channel=nl::reportChannel;busy[0].frames=40;busy[0].strongest=-55;busy[0].listenedMs=20;
        busy[1].channel=channel;busy[1].frames=static_cast<uint16_t>(100+10*index);busy[1].strongest=static_cast<int8_t>(-40-index);busy[1].listenedMs=110;
        assert(l.deal->activity(n.id,busy,2));
        n.counted+=busy[0].frames+(channel==nl::reportChannel?0u:busy[1].frames)+(channel==nl::reportChannel?busy[1].frames:0u);
        n.listened+=busy[0].listenedMs+busy[1].listenedMs;
        // Two networks of that channel's six, and on the meeting channel the one every node hears.
        nl::ReportWriter w(f,250);assert(w.begin(network,n.id,++n.sequence));
        for(int k=0;k<2;++k) {
            nl::Network one;one.bssid[0]=0x02;one.bssid[2]=n.id[2];one.bssid[3]=channel;one.bssid[5]=static_cast<uint8_t>((n.visit*2+static_cast<unsigned>(k))%6);
            one.channel=channel;one.security=1;one.cipher=4;one.signal=-60;std::snprintf(one.name,sizeof one.name,"MADE UP %u %u",channel,one.bssid[5]);assert(w.add(one));
        }
        {nl::Network all;all.bssid[0]=0x02;all.bssid[5]=1;all.channel=nl::reportChannel;all.security=1;all.cipher=4;all.signal=-50;std::snprintf(all.name,sizeof all.name,"MADE UP ALL");assert(w.add(all));}
        ++n.visit;n.status.sent+=3;n.networks+=3;networksSaid+=3;
        frame(n,f,w.size(),ms);
        if(index==0 && up%5==0) {                              // And now and then a device asking for a network, and one on one.
            nl::DevicesWriter d(f,250);assert(d.begin(network,n.id));
            skateboard::core::HeardDevice p;p.probe=true;p.address[0]=0x02;p.address[1]=0x11;p.address[5]=static_cast<uint8_t>(up%9);p.signal=-66;p.channel=channel;std::snprintf(p.asked,sizeof p.asked,"MADE UP");assert(d.add(p));
            skateboard::core::HeardDevice c;c.address[0]=0x02;c.address[1]=0x22;c.address[5]=static_cast<uint8_t>(up%4);c.signal=-58;c.channel=channel;c.network[0]=0x02;c.network[5]=1;assert(d.add(c));
            frame(n,f,d.size(),ms);
        }
    };
    // What the phone link says, made up: a phone connected throughout, lines handed to it at a steady rate.
    manager::PhoneLink link;link.available=link.enabled=link.connected=link.streaming=true;link.interval=24;link.signal=-61;
    manager::PhoneFed fed;
    // What the tool's tables must come to: each node's totals at each ten seconds' lines within the recording.
    struct Told {std::vector<uint32_t> delivered,gaveUp,retries,dropped,over,restarts;};
    std::map<std::string,Told> told;
    std::map<std::pair<std::string,unsigned>,std::pair<std::vector<uint32_t>,std::vector<uint32_t>>> visits;   // Node and channel: attempts, returned.
    std::vector<uint32_t> fedGiven,fedNew,btGiven;
    struct Round {uint32_t ms;uint32_t networks[nodeCount],counted[nodeCount],listened[nodeCount];};
    std::vector<Round> rounds;
    uint32_t stretchFirst=0,stretchLast=0,stretchRows=0,passes=0,lastRound=0;
    Logs::Board lastBoard;
    for(uint32_t ms=0;ms<=rideMs;ms+=100) {
        if(ms==restartMs){Node& n=nodes[2];n.born=ms;n.status.sweeps=n.status.sent=n.status.refused=0;n.status.reset=3;++n.status.starts;n.detail=nl::Diagnostics{};n.scans.clear();++n.restarts;}
        if(ms%1000==500)record.place(hand,said(0.5,0.5+ms/1000*0.00009,noon+ms/1000,ms>=recordFromMs && ms<recordToMs),ms);
        // The card's task: the drive's file, as it opens and closes one.
        const bool wanted=record.wanted(ms);
        if(wanted && !open) {
            drive=cf::newDrive(root);assert(drive==0);
            record.began();open=true;
            char head[wigle::headerRoom];const int size=wigle::header(head,sizeof head,"lookout","ws-s31-43c","LOOKOUT");assert(size>0);rows.assign(head,static_cast<std::size_t>(size));
        }
        if(!wanted && open) {
            char path[cf::pathRoom];assert(cf::drivePath(path,sizeof path,root,drive,"Sightings.csv"));
            spit(path,rows);open=false;
        }
        for(int i=0;i<nodeCount;++i)if(ms%1000==static_cast<uint32_t>(i)*100)speak(nodes[i],i,ms);
        // The loop's task: a pass when one is due, and the logs' lines after it.
        if(l.feed->step(ms)) {
            ++passes;
            fed.given+=40;fed.givenNew+=25;fed.btGiven+=12;fed.btConnectable+=5;fed.btWaiting=3;++link.sent;
            Logs::Board b;b.now=ms;b.recording=open;b.recordingErrors=0;b.recordingDropped=record.counts().notWritten;
            b.handHeard=true;b.fix=true;b.dated=true;b.satellites=10;
            b.internalFree=90000-ms/100;b.internalLow=80000;b.psramFree=3000000;b.psramLow=2900000;b.link=&link;b.fed=&fed;
            b.spectrumOpen=ms>=60000 && ms<90000;               // The bench build's SPECTRUM page shown for half a minute.
            const uint32_t before=logs->counts().nodeLines;
            logs->pass(*l.feed,*l.wifi,*l.ble,l.probers.get(),l.clients.get(),*l.deal,b,unlocked);
            lastBoard=b;
            const bool written=logs->counts().nodeLines!=before;
            const bool round=ms%Logs::everyMs==0;               // Every ten seconds a node's channel counts begin anew, written or not.
            assert(written==(round && b.recording));
            if(b.recording){if(!stretchRows)stretchFirst=ms;stretchLast=ms;++stretchRows;fedGiven.push_back(fed.given);fedNew.push_back(fed.givenNew);btGiven.push_back(fed.btGiven);}
            if(round) {
                Round r{};r.ms=ms;
                for(int i=0;i<nodeCount;++i){Node& n=nodes[i];r.networks[i]=n.networks;r.counted[i]=n.counted;r.listened[i]=n.listened;n.networks=n.counted=n.listened=0;}
                if(written){rounds.push_back(r);lastRound=ms;}
            }
            if(written)for(const Node& n:nodes) {
                Told& t=told[tail(n.id)];
                t.delivered.push_back(n.saidDetail.delivered);t.gaveUp.push_back(n.heard.refused);t.retries.push_back(n.saidDetail.retries);t.dropped.push_back(n.saidDetail.dropped);
                t.over.push_back(n.saidDetail.scanOver);t.restarts.push_back(n.restarts);
                if(n.plan.bluetooth)continue;
                for(std::size_t c=0;c<=n.plan.count;++c) {
                    const uint8_t channel=c<n.plan.count?n.plan.channels[c]:nl::reportChannel;
                    if(c==n.plan.count && std::find(n.plan.channels,n.plan.channels+n.plan.count,nl::reportChannel)!=n.plan.channels+n.plan.count)continue;
                    const auto found=n.saidScans.find(channel);
                    auto& held=visits[{tail(n.id),channel}];
                    held.first.push_back(found==n.saidScans.end()?0:found->second.attempts);held.second.push_back(found==n.saidScans.end()?0:found->second.apsReturned);
                }
            }
        }
        // The card's task again: one thing for each of the four files.
        logs->service(ms);
    }
    assert(open && drive==0 && passes==rideMs/2000+1 && lastRound==rideMs);
    {char path[cf::pathRoom];assert(cf::drivePath(path,sizeof path,root,drive,"Sightings.csv"));spit(path,rows);open=false;}   // The ride ends with the drive still kept: its file as it stood.
    constexpr uint32_t roundsKept=(rideMs-recordFromMs)/Logs::everyMs;       // A node's lines are written only while a drive is kept: at 50 s, and every ten to the end.
    assert(logs->finish(rideMs+1));
    const auto counts=logs->counts();
    assert(counts.files==4 && !counts.dropped && !counts.errors && !counts.restarts && !counts.waiting && !counts.journalRefused);
    for(const int number:counts.file)assert(number==0);
    int blue=0;for(const Node& n:nodes)blue+=n.plan.bluetooth;
    assert(blue==1);                                           // From three nodes up one listens for Bluetooth.

    // --- The card, read back. The handheld's folders and names.
    const std::string logsAt=std::string(root)+"/Lookout/Logs";
    const std::string journalText=slurp(logsAt+"/Scan journals/lookout_journal_000.txt");
    const Csv coverage(slurp(logsAt+"/Coverage/lookout_coverage_000.csv"),CoverageRecord::header);
    const Csv nodeRows(slurp(logsAt+"/Nodes/lookout_nodes_000.csv"),NodeRecord::header);
    const Csv channelRows(slurp(logsAt+"/Channels/lookout_channels_000.csv"),NodeChannels::header);
    assert(logs->writing("/Lookout/Logs/Coverage/lookout_coverage_000.csv") && logs->writing("/lookout/logs/scan journals/LOOKOUT_JOURNAL_000.TXT"));   // A card's names compare without regard to case.
    assert(logs->writing("/Lookout/Logs/Nodes/lookout_nodes_000.csv") && logs->writing("/Lookout/Logs/Channels/lookout_channels_000.csv"));
    assert(!logs->writing("/Lookout/Logs/Coverage/lookout_coverage_001.csv") && !logs->writing("/Lookout/Logs/Alerts/skateboard_matches_000.csv") && !logs->writing(""));

    // Coverage: a row a pass on the board's clock, the recording where the drive's file was open.
    assert(coverage.rows.size()==passes && counts.coverageRows==passes);
    uint32_t recordingRows=0;
    for(std::size_t i=0;i<coverage.rows.size();++i) {
        assert(coverage.number(i,"uptime_ms")==i*2000 && coverage.number(i,"pass")==i+1 && coverage.number(i,"published")==1 && coverage.number(i,"nodes_on")==1);
        assert(coverage.number(i,"spectrum_open")==(i*2000>=60000 && i*2000<90000));      // The page showing, as the board said it at each pass.
        assert(coverage.number(i,"live_nodes")==(i?4u:1u));    // At the first pass one node has spoken.
        const bool recording=coverage.number(i,"recording");
        assert(recording==(i*2000>=stretchFirst && i*2000<=stretchLast));
        recordingRows+=recording;
        assert(coverage.number(i,"rows_2g")+coverage.number(i,"rows_5g")<=6*3+1);
    }
    assert(recordingRows==stretchRows && stretchFirst==recordFromMs+2000 && stretchLast==rideMs);
    {
        const std::size_t last=coverage.rows.size()-1;const auto& c=l.feed->counts();
        assert(coverage.number(last,"node_frames_total")==c.reports && coverage.number(last,"node_rows_total")==c.networks+c.networksAgain && c.networksAgain>0);
        assert(c.networks+c.networksAgain+c.networksNoRoom==networksSaid && coverage.number(last,"node_no_room_total")==c.networksNoRoom);
        assert(coverage.number(last,"gps_heard")==1 && coverage.number(last,"gps_fix")==1 && coverage.number(last,"gps_dated")==1 && coverage.number(last,"gps_used")==10 && coverage.number(last,"gps_in_view")==10);
        assert(coverage.number(last,"phone_connected")==1 && coverage.cell(last,"phone_dbm")=="-61" && coverage.number(last,"phone_interval")==24);
        assert(coverage.number(last,"feed_given_total")==fed.given && coverage.number(last,"feed_new_total")==fed.givenNew && coverage.number(last,"bt_feed_given_total")==fed.btGiven);
        assert(coverage.number(last,"bt_feed_conn_total")==fed.btConnectable && coverage.number(last,"bt_feed_waiting")==3);
        assert(coverage.number(last,"internal_free")==lastBoard.internalFree && coverage.number(last,"internal_low")==80000 && coverage.number(last,"psram_free")==3000000 && coverage.number(last,"psram_low")==2900000);
        // What a board has none of is nought, never left out.
        for(const char* none:{"local_records","fallback_requests_total","rec_restarts_total","rec_fault_stage","rec_fault_errno","rec_fault_offset","rec_fault_ms","spectrum_open","radar_open","rec_errors_total"})
            assert(coverage.number(last,none)==0);
    }

    // Nodes: a line for each live node every ten seconds, with what it said of itself and what the board counted.
    assert(nodeRows.rows.size()==nodeCount*roundsKept && counts.nodeLines==nodeRows.rows.size() && rounds.size()==roundsKept && rounds.front().ms==recordFromMs+Logs::everyMs);
    for(const Node& n:nodes) {
        std::size_t last=nodeRows.rows.size();uint32_t lines=0;
        for(std::size_t i=0;i<nodeRows.rows.size();++i)if(nodeRows.cell(i,"node")==tail(n.id)){last=i;++lines;assert(nodeRows.number(i,"uptime_ms")%Logs::everyMs==0);}
        assert(last<nodeRows.rows.size() && lines==roundsKept);
        assert(nodeRows.number(last,"uptime_ms")==rideMs && nodeRows.number(last,"pass")==passes && nodeRows.number(last,"live_nodes")==4 && nodeRows.number(last,"build")==25);
        assert(nodeRows.number(last,"frames_total")==n.frames && nodeRows.number(last,"rows_total")==n.rows && n.frames>100);
        assert(nodeRows.number(last,"delivered_total")==n.detail.delivered && nodeRows.number(last,"retries_total")==n.detail.retries && nodeRows.number(last,"dropped_total")==n.detail.dropped);
        assert(nodeRows.number(last,"gave_up_total")==n.heard.refused && nodeRows.number(last,"sent_total")==n.heard.sent && nodeRows.number(last,"sweeps_total")==n.heard.sweeps);
        assert(nodeRows.number(last,"scan_over_total")==n.detail.scanOver && nodeRows.number(last,"restarts_seen")==n.restarts && nodeRows.number(last,"starts")==n.heard.starts && nodeRows.number(last,"up_s")==n.heard.upSeconds);
        assert(nodeRows.number(last,"detailed")==1 && nodeRows.number(last,"as_asked")==1 && nodeRows.number(last,"dwell_ms")==manager::Deal::dwellMs && nodeRows.number(last,"queue_most")==5);
        assert(nodeRows.number(last,"asked_channels")==n.plan.count && nodeRows.number(last,"applied_channels")==n.plan.count && nodeRows.number(last,"age_ms")<1000);
        const uint32_t fresh=nodeRows.number(last,"rows_new_total"),again=nodeRows.number(last,"rows_repeat_total"),none=nodeRows.number(last,"rows_no_room_total");
        assert(fresh+again+none==n.networkRows && !none);       // A network is new to its pass, a repeat or turned away; a Bluetooth device is a row and none of the three, as on the handheld.
        if(n.plan.bluetooth)assert(n.rows-n.networkRows>500 && n.networkRows<30);   // It swept Wi-Fi only until the roles were dealt.
        else assert(n.rows==n.networkRows && fresh && again);  // What every node hears is a repeat from all but the first to say it.
    }
    assert(nodes[2].restarts==1 && nodes[0].restarts==0);

    // Channels: a line for each channel of a node's plan and for the meeting channel, and none for the node on Bluetooth.
    assert(counts.channelLines==channelRows.rows.size());
    for(int i=0;i<nodeCount;++i) {
        const Node& n=nodes[i];
        std::map<uint32_t,uint32_t> networks,counted,listened;std::map<uint32_t,std::vector<unsigned>> channels;
        for(std::size_t r=0;r<channelRows.rows.size();++r) {
            if(channelRows.cell(r,"node")!=tail(n.id))continue;
            const uint32_t at=channelRows.number(r,"uptime_ms");
            networks[at]+=channelRows.number(r,"networks");counted[at]+=channelRows.number(r,"frames");listened[at]+=channelRows.number(r,"listened_ms");
            channels[at].push_back(channelRows.number(r,"channel"));
            assert(channelRows.number(r,"live_nodes")==4);
            assert(channelRows.cell(r,"strongest_dbm").empty()==(channelRows.number(r,"frames")==0));
        }
        if(n.plan.bluetooth){assert(networks.empty());continue;}
        for(const Round& round:rounds) {
            if(round.ms<20000)continue;                        // Before that the plans were still being dealt as the nodes came.
            assert(networks.at(round.ms)==round.networks[i] && counted.at(round.ms)==round.counted[i] && listened.at(round.ms)==round.listened[i] && round.networks[i]==30);
            std::map<uint8_t,bool> distinct;                    // A plan may visit a channel more than once: a line a channel, and one for the meeting channel.
            for(std::size_t c=0;c<n.plan.count;++c)distinct[n.plan.channels[c]]=true;
            distinct[nl::reportChannel]=true;
            assert(channels.at(round.ms).size()==distinct.size());
        }
        // The last lines' scan totals are the node's own.
        for(std::size_t r=0;r<channelRows.rows.size();++r) {
            if(channelRows.cell(r,"node")!=tail(n.id) || channelRows.number(r,"uptime_ms")!=rideMs)continue;
            const auto& mine=n.scans.at(static_cast<uint8_t>(channelRows.number(r,"channel")));
            assert(channelRows.number(r,"scan_attempts_total")==mine.attempts && channelRows.number(r,"aps_returned_total")==mine.apsReturned && channelRows.number(r,"zero_ap_scans_total")==mine.zeroApScans);
        }
    }

    // The journal, by Skateboard's strict reader: windows of thirty seconds, each sealed but the one open at the end.
    {
        skateboard::core::JournalReader reader;
        reader.beginFile();reader.feed(journalText.data(),journalText.size());reader.endFile();reader.endStream();
        const auto& sessions=reader.sessions();
        assert(sessions.size()==rideMs/30000+1 && !reader.orphans() && !reader.cutHeads() && !reader.cutTails());
        uint32_t records=0;
        for(std::size_t i=0;i<sessions.size();++i) {
            assert(sessions[i].id==7*10000+i+1 && !sessions[i].repeats);
            assert(sessions[i].verdict==(i+1<sessions.size()?skateboard::core::JournalReader::Verdict::Sealed:skateboard::core::JournalReader::Verdict::Unsealed));
            records+=sessions[i].passes;
        }
        assert(records==passes*4 && counts.passRecords==records && counts.windowsOpened==sessions.size() && counts.windowsClosed==sessions.size()-1);
        // Each list's records add up to what the feed handed it, and every one balances.
        std::map<std::string,uint32_t> kept,heard;
        for(const auto& line:split(journalText.substr(0,journalText.size()-1),'\n')) {
            std::map<std::string,std::string> fields;
            for(const auto& part:split(line,',')){const auto eq=part.find('=');if(eq!=std::string::npos)fields[part.substr(0,eq)]=part.substr(eq+1);}
            if(line.find(",pass,")==std::string::npos)continue;
            assert(fields.at("balanced")=="1" && fields.at("before")=="unknown" && fields.at("over")=="0");
            kept[fields.at("source")]+=static_cast<uint32_t>(std::stoul(fields.at("kept")));heard[fields.at("source")]+=static_cast<uint32_t>(std::stoul(fields.at("heard")));
        }
        const auto& c=l.feed->counts();
        assert(kept.size()==4 && kept.at("networks")==c.networks && kept.at("ble")==c.devices && kept.at("probers")==c.probes && kept.at("clients")==c.clients);
        assert(heard==kept && c.networks>0 && c.devices>0 && c.probes>0 && c.clients>0 && c.devices+c.devicesAgain==devicesSaid);
    }

    // --- The match log beside them, on the same clock: two told in the recording, one marked only, one before it.
    {
        std::string text=manager::matches::header;
        const auto match=[&](uint32_t ms,const char* label,bool alert,bool warn,uint8_t last) {
            manager::matches::Row m;m.ms=ms;m.radio="WIFI";m.label=label;m.alert=alert;m.warn=warn;m.address[0]=0x02;m.address[5]=last;m.name="MADE UP";m.detail="6";m.dbm=-50;
            char line[manager::matches::rowRoom];const std::size_t n=manager::matches::line(line,sizeof line,m);assert(n);text.append(line,n);
        };
        match(20000,"MADE UP CAMERA",true,false,1);match(60000,"MADE UP CAMERA",true,false,2);match(90000,"MADE UP TRACKER",true,true,3);match(120000,"MADE UP ROUTER",false,false,4);
        assert(cf::newLog(root,cf::alerts,cf::alertsStem)==0);
        spit(logsAt+"/Alerts/skateboard_matches_000.csv",text);
    }

    // --- What the tool's tables must come to, for tests/manager_logs_report_test.py.
    {
        std::string expected;char line[160];
        const auto put=[&](const std::string& key,unsigned long value){std::snprintf(line,sizeof line,"%s=%lu\n",key.c_str(),value);expected+=line;};
        put("drive",0);put("stretch_ms",stretchLast-stretchFirst);put("passes",stretchRows);put("live_nodes",4);
        put("wifi_rows",record.counts().wifiRows);put("ble_rows",record.counts().bleRows);
        put("feed_given",gained(fedGiven));put("feed_new",gained(fedNew));put("bt_given",gained(btGiven));
        put("matches_told",2);put("matches_marked",1);
        for(const auto& [node,t]:told) {
            put("node."+node+".delivered",gained(t.delivered));put("node."+node+".gave_up",gained(t.gaveUp));put("node."+node+".retries",gained(t.retries));
            put("node."+node+".dropped",gained(t.dropped));put("node."+node+".scan_over",gained(t.over));put("node."+node+".restarts",gained(t.restarts));
        }
        std::map<std::string,std::pair<uint32_t,uint32_t>> groups;
        for(const auto& [slot,totals]:visits){auto& g=groups[group(slot.second)];g.first+=gained(totals.first);g.second+=gained(totals.second);}
        for(const auto& [name,g]:groups){put("visits."+name,g.first);put("returned."+name,g.second);}
        assert(told.size()==nodeCount && told.begin()->second.delivered.size()==roundsKept && groups.size()>=3);
        assert(gained(told.at(tail(nodes[2].id)).restarts)==1 && record.counts().wifiRows>50 && record.counts().bleRows>=20);
        spit("build/manager-logs/expected.txt",expected);
    }
    logs.reset();

    // --- A second start with the same card: the next number of each, never a file written over.
    {
        // On a copy, so that the ride's card is left as the ride left it for the report.
        const char* root="build/manager-logs/second";
        fs::copy("build/manager-logs/card",root,fs::copy_options::recursive);
        const std::string logsAt=std::string(root)+"/Lookout/Logs";
        Lists again;std::vector<uint8_t> room(Logs::ringBytes);
        Logs second(root,room.data(),8);
        nl::Status hello;hello.build=25;nl::Plan plan;const uint8_t a[3]{0xB0,0x00,0x01};
        assert(again.deal->hello(a,hello,0,true,plan));
        assert(again.feed->step(0));
        Logs::Board b;b.recording=true;
        second.pass(*again.feed,*again.wifi,*again.ble,again.probers.get(),again.clients.get(),*again.deal,b,unlocked);
        assert(second.finish(1));
        const auto c=second.counts();
        for(const int number:c.file)assert(number==1);
        assert(fs::exists(logsAt+"/Coverage/lookout_coverage_000.csv") && fs::file_size(logsAt+"/Coverage/lookout_coverage_000.csv")>10000);
        const Csv one(slurp(logsAt+"/Coverage/lookout_coverage_001.csv"),CoverageRecord::header);
        assert(one.rows.size()==1 && one.number(0,"live_nodes")==1 && one.number(0,"phone_connected")==0 && one.number(0,"feed_given_total")==0);   // No phone link in the build: noughts.
        const Csv lines(slurp(logsAt+"/Nodes/lookout_nodes_001.csv"),NodeRecord::header);
        assert(lines.rows.size()==1 && lines.cell(0,"node")=="B00001" && lines.cell(0,"scan_over_total").empty() && lines.number(0,"detailed")==0);   // It has sent no details: empty, as the handheld leaves it.
        const std::string journal=slurp(logsAt+"/Scan journals/lookout_journal_001.txt");
        assert(journal.rfind("J1,80001,1,open,measured,at_ms=0\n",0)==0);
        // With NODES off no node is counted and none has a line.
        Logs::Board off;off.now=20000;off.nodesOn=false;off.recording=true;
        assert(again.feed->step(20000));
        second.pass(*again.feed,*again.wifi,*again.ble,again.probers.get(),again.clients.get(),*again.deal,off,unlocked);
        assert(second.finish(20001) && second.counts().nodeLines==1 && second.counts().coverageRows==2);
        const Csv two(slurp(logsAt+"/Coverage/lookout_coverage_001.csv"),CoverageRecord::header);
        assert(two.rows.size()==2 && two.number(1,"nodes_on")==0 && two.number(1,"live_nodes")==0);
        // DELETE OLD LOGS while a drive is kept and again once it is over: the first start's logs go, and the four
        // being written stay, the channels file among them, though nothing is written to it outside a drive.
        const auto openNow=[&](const char* page) {return second.writing(page);};
        const char* mine[]={"/Scan journals/lookout_journal_001.txt","/Coverage/lookout_coverage_001.csv","/Nodes/lookout_nodes_001.csv","/Channels/lookout_channels_001.csv"};
        const auto left=[&] {for(const char* each:mine)if(!fs::exists(logsAt+each))return false;return true;};
        assert(fs::exists(logsAt+"/Channels/lookout_channels_000.csv") && cf::purge(root,openNow)==5 && left());     // The four of the first start, and its match log.
        assert(!fs::exists(logsAt+"/Channels/lookout_channels_000.csv") && fs::exists(std::string(root)+"/Lookout/Drives/Drive 000/Sightings.csv"));
        Logs::Board over;over.now=40000;over.recording=false;
        assert(again.feed->step(40000));
        second.pass(*again.feed,*again.wifi,*again.ble,again.probers.get(),again.clients.get(),*again.deal,over,unlocked);
        assert(second.finish(40001) && second.writing("/Lookout/Logs/Channels/lookout_channels_001.csv") && cf::purge(root,openNow)==0 && left());
    }

    // --- A card that refuses: nothing is lost while the queue has room, and what was not yet safe is written
    // again in the next file.
    {
        const char* refusing="build/manager-logs/refusing";
        fs::create_directories(std::string(refusing)+"/Lookout/Logs");
        spit(std::string(refusing)+"/Lookout/Logs/Nodes","in the way");                     // Where the folder should be.
        Lists r;std::vector<uint8_t> room(Logs::ringBytes);
        Logs held(refusing,room.data(),9);
        nl::Status hello;hello.build=25;nl::Plan plan;const uint8_t a[3]{0xB0,0x00,0x01};
        uint32_t ms=0;
        const auto turn=[&] {
            assert(r.deal->hello(a,hello,ms,true,plan));
            if(r.feed->step(ms)){Logs::Board b;b.now=ms;b.recording=true;held.pass(*r.feed,*r.wifi,*r.ble,r.probers.get(),r.clients.get(),*r.deal,b,unlocked);}
            held.service(ms);
        };
        for(;ms<=60000;ms+=500)turn();
        auto c=held.counts();
        assert(c.file[Logs::Nodes]==-1 && c.file[Logs::Coverage]==0 && c.errors>0 && !c.dropped && c.nodeLines==7 && !c.bytes[Logs::Nodes]);
        assert(!held.writing("/Lookout/Logs/Nodes/lookout_nodes_000.csv") && held.writing("/Lookout/Logs/Coverage/lookout_coverage_000.csv"));
        fs::remove(std::string(refusing)+"/Lookout/Logs/Nodes");                             // The card comes right.
        for(;ms<=70000;ms+=500)turn();
        assert(held.finish(ms));
        c=held.counts();
        assert(c.file[Logs::Nodes]==0 && !c.dropped && c.restarts>=1);
        const Csv lines(slurp(std::string(refusing)+"/Lookout/Logs/Nodes/lookout_nodes_000.csv"),NodeRecord::header);
        assert(lines.rows.size()==c.nodeLines && lines.number(0,"uptime_ms")==0 && c.nodeLines==8);   // Every line from the first, in the one file.
        // A file that stops taking writes part way: the next number, begun from what was last made safe.
        const std::string first=std::string(refusing)+"/Lookout/Logs/Coverage/lookout_coverage_000.csv";
        const Csv before(slurp(first),CoverageRecord::header);
        assert(before.rows.size()==c.coverageRows);
    }

    // --- A card pulled and put back, as the board's card task sees it: the files forgotten, never closed, and
    // the next lines in the next free number of whatever card is in. A refusal is said once, with its step.
    {
        const char* pulled="build/manager-logs/pulled";
        Lists r;std::vector<uint8_t> room(Logs::ringBytes);
        Logs kept(pulled,room.data(),11);
        int error=0;
        const auto pass=[&](uint32_t ms) {
            assert(r.feed->step(ms));
            Logs::Board b;b.now=ms;kept.pass(*r.feed,*r.wifi,*r.ble,r.probers.get(),r.clients.get(),*r.deal,b,unlocked);
        };
        pass(0);for(uint32_t ms=0;ms<=1500;ms+=500)kept.service(ms);
        assert(kept.refusal(error)==3 && kept.refusal(error)==0);                            // No such card: the file could not be begun. Said once.
        fs::create_directories(pulled);
        assert(kept.finish(2000) && kept.counts().file[Logs::Coverage]==0 && kept.synced()>0 && kept.refusal(error)==0);
        kept.forget();
        assert(kept.counts().file[Logs::Coverage]==-1 && !kept.writing("/Lookout/Logs/Coverage/lookout_coverage_000.csv"));
        pass(2000);pass(4000);
        assert(kept.finish(6000) && kept.counts().file[Logs::Coverage]==1 && !kept.counts().dropped);
        const Csv first(slurp(std::string(pulled)+"/Lookout/Logs/Coverage/lookout_coverage_000.csv"),CoverageRecord::header);
        const Csv next(slurp(std::string(pulled)+"/Lookout/Logs/Coverage/lookout_coverage_001.csv"),CoverageRecord::header);
        assert(first.rows.size()==1 && next.rows.size()==2 && next.number(0,"uptime_ms")==2000);
    }

    // --- A card lost with lines written and not yet made safe, as the card's task meets it: the file forgotten,
    // the next card's first turn. The card is not said to have refused anything, and those lines are written
    // again in the next file.
    {
        const char* lost="build/manager-logs/lost";
        fs::create_directories(lost);
        Lists r;std::vector<uint8_t> room(Logs::ringBytes);
        Logs kept(lost,room.data(),12);
        int error=0;
        const auto pass=[&](uint32_t ms) {
            assert(r.feed->step(ms));
            Logs::Board b;b.now=ms;kept.pass(*r.feed,*r.wifi,*r.ble,r.probers.get(),r.clients.get(),*r.deal,b,unlocked);
        };
        pass(0);
        for(uint32_t ms=0;ms<=1500;ms+=500)kept.service(ms);                                 // Written, and not yet synced.
        assert(kept.counts().file[Logs::Coverage]==0 && kept.counts().bytes[Logs::Coverage]>0 && kept.synced()==0 && kept.counts().waiting>0);
        kept.forget();
        pass(2000);
        for(uint32_t ms=2000;ms<=9000;ms+=500){kept.service(ms);assert(kept.refusal(error)==0);}   // Past the time a sync was due: no refusal of the card's.
        assert(kept.finish(9500) && kept.refusal(error)==0 && kept.counts().file[Logs::Coverage]==1 && !kept.counts().dropped);
        const Csv next(slurp(std::string(lost)+"/Lookout/Logs/Coverage/lookout_coverage_001.csv"),CoverageRecord::header);
        assert(next.rows.size()==2 && next.number(0,"uptime_ms")==0 && next.number(1,"uptime_ms")==2000);   // The line the lost card may not have kept, again.
        const std::string journal=slurp(std::string(lost)+"/Lookout/Logs/Scan journals/lookout_journal_001.txt");
        assert(journal.rfind("J1,120001,1,open,",0)==0);
        // One file a turn, and its refusal before the next: a write refused is said ahead of a file not begun.
        Logs one("build/manager-logs/lost/nowhere/at-all",room.data(),13);
        assert(!one.serviceOne(Logs::Coverage,0) && !one.serviceOne(Logs::fileCount,0) && one.refusalOf(Logs::Coverage,error)==0);
    }

    // --- A card with no room, made here as a limit of nothing on what a file may hold: a name can be made and
    // no byte written. No empty names pile up, no number is spent, the card is asked once a minute, and the
    // files begin again when there is room.
    {
        const char* full="build/manager-logs/full";
        fs::create_directories(full);
        Lists r;std::vector<uint8_t> room(Logs::ringBytes);
        Logs kept(full,room.data(),14);
        struct rlimit was{};getrlimit(RLIMIT_FSIZE,&was);
        signal(SIGXFSZ,SIG_IGN);
        struct rlimit none=was;none.rlim_cur=0;assert(setrlimit(RLIMIT_FSIZE,&none)==0);
        int error=0;unsigned said=0;uint32_t ms=0;
        const auto turn=[&] {
            if(r.feed->step(ms)){Logs::Board b;b.now=ms;kept.pass(*r.feed,*r.wifi,*r.ble,r.probers.get(),r.clients.get(),*r.deal,b,unlocked);}
            kept.service(ms);
            if(kept.refusal(error))++said;
        };
        for(;ms<=20*60000;ms+=500)turn();
        const auto names=[&](const char* folder) {std::size_t n=0;const std::string at=std::string(full)+"/Lookout/Logs/"+folder;if(fs::exists(at))for(const auto& entry:fs::directory_iterator(at)){(void)entry;++n;}return n;};
        assert(names("Coverage")==0 && names("Scan journals")==0 && kept.counts().files==0);  // Twenty minutes of a full card: not one name left behind.
        assert(said>=30 && said<=50);                                                          // Each of the two tried about once a minute, never once a second.
        assert(setrlimit(RLIMIT_FSIZE,&was)==0);                                               // Room again.
        for(;ms<=22*60000;ms+=500)turn();
        assert(kept.finish(ms) && kept.counts().file[Logs::Coverage]==0 && kept.counts().file[Logs::Journal]==0);   // The first numbers, never spent.
        const Csv rows(slurp(std::string(full)+"/Lookout/Logs/Coverage/lookout_coverage_000.csv"),CoverageRecord::header);
        assert(rows.rows.size()>=30 && names("Coverage")==1);
    }

    // --- No card at all: the passes go on, and what the queues cannot hold is counted.
    {
        Lists r;std::vector<uint8_t> room(Logs::ringBytes);
        Logs none("build/manager-logs/no-card/not-there",room.data(),10);
        for(uint32_t ms=0;ms<=400000;ms+=2000) {
            assert(r.feed->step(ms));
            Logs::Board b;b.now=ms;none.pass(*r.feed,*r.wifi,*r.ble,r.probers.get(),r.clients.get(),*r.deal,b,unlocked);
            none.service(ms);
        }
        const auto c=none.counts();
        assert(c.files==0 && c.dropped>0 && c.errors>0 && c.journalRefused>0 && c.coverageRows<201 && c.coverageRows>=Logs::coverageRing/CoverageRecord::lineRoom);
        for(const int number:c.file)assert(number==-1);
        assert(!none.finish(400001) && !fs::exists("build/manager-logs/no-card"));
    }
    std::puts("manager logs: pass");
    return 0;
}
