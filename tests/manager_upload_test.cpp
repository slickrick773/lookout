// A drive sent from the 4.3" board (src/manager_upload.h), on the desk: a made-up card under
// build/manager-upload, and a made-up network that keeps what it is given and answers as it is told to.
// No radio, no connection and no service: what is proved here is the card's side and the run's order, not
// the joining, the checked connection or the chip's compressor, which only a board has.
// Made-up names, keys and networks, locally administered addresses, a made-up place within a degree of nothing.
#include "manager_upload.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
namespace fs=std::filesystem;
namespace snd=lookout::manager::sending;
namespace up=lookout::upload;
namespace zip=lookout::zip;
using View=snd::View;
using Card=snd::KeysCard;
namespace {
const char* root="build/manager-upload/card";
std::string on(const std::string& page) {return std::string(root)+page;}
std::string slurp(const std::string& path) {std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void spit(const std::string& path,const std::string& text) {std::ofstream out(path,std::ios::binary);out<<text;assert(out.good());}
std::string drive(int number,const char* leaf="Sightings.csv") {char page[96];std::snprintf(page,sizeof page,"/Lookout/Drives/Drive %03d/%s",number,leaf);return on(page);}
void fresh() {fs::remove_all(root);fs::create_directories(on("/Lookout/Drives"));}
bool holds(const void* at,std::size_t bytes,const std::string& text) {
    const std::string all(static_cast<const char*>(at),bytes);return all.find(text)!=std::string::npos;
}

// The keys as a handheld's owner would have written them, by hand, with a line this board does not know.
const std::string password="not a real one",wardriftKey="wdk_made_up_0001",wigleToken="tokenmadeup",wdgKey="made_up_wdg_0001";
const std::string keysText="# made up\r\nwifi_name=Desk Net\r\nwifi_password="+password+"\r\nextra_thing=kept\n"
                           "wardrift_key = "+wardriftKey+"\nwigle_name=AIDmadeup\nwigle_token="+wigleToken+"\nwdgwars_key="+wdgKey+"\n";
void keysOnCard(const std::string& text=keysText) {spit(on(snd::keysPath),text);}

// A recording's two opening lines as a handheld writes them, and as this board does: not the same length.
const std::string columns="MAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\n";
const std::string handheldTop="WigleWifi-1.6,appRelease=lookout,model=ws-c5-35,release=1,device=lookout,display=,board=,brand=lookout\n"+columns;
const std::string boardTop="WigleWifi-1.6,appRelease=lookout,model=s31-43c-manager,release=1,device=lookout manager,display=,board=,brand=lookout\n"+columns;
std::string rows(int first,int count) {
    std::string text;
    for(int i=first;i<first+count;++i) {
        char row[200];
        std::snprintf(row,sizeof row,"02:00:00:00:%02X:%02X,Made Up Net %d,[WPA2-PSK-CCMP][ESS],2026-12-24 12:%02d:%02d,6,2437,-60,0.50%04d,0.25%04d,0,5,,,WIFI\n",
                      i>>8&255,i&255,i,i/60%60,i%60,i%10000,i%10000);
        text+=row;
    }
    return text;
}
void recordDrive(int number,const std::string& text) {fs::create_directories(fs::path(drive(number)).parent_path());spit(drive(number),text);}

// The made-up network.
struct Said {int status=200;std::string body;};
struct Exchange {std::string host,bytes;};
struct Air final : snd::Wire {
    uint32_t clock=0;std::vector<uint32_t> waits;
    bool canJoin=true,on=false,dropped=false,rec=false,canPack=false,packGrows=false;
    int joins=0,leaves=0,closes=0,packs=0,packFrees=0,locked=0;
    std::string joinedName,joinedPassword,fed,packedOut;uint32_t endRaw=0,endCrc=0;
    std::vector<Exchange> seen;std::size_t written=0;
    std::function<Said(const Exchange&,std::size_t)> says;      // What the far end answers to the nth request.
    std::function<bool(std::size_t)> opening;                   // Just before the nth connection: false, and it is not made.
    std::function<bool(std::size_t,std::size_t)> writing;       // After each write to the nth: false, and the connection breaks.
    bool cardIn=true;int inside=0,turns=0;uint32_t mounts=1;      // The card's gate, as the board's.
    bool cardEnter() override {assert(inside==0);if(!cardIn)return false;++inside;++turns;return true;}
    void cardLeave() override {assert(inside==1);--inside;}
    uint32_t cardGeneration() override {return mounts;}
    void lock() override {assert(locked==0);++locked;}
    void unlock() override {assert(locked==1);--locked;}
    uint32_t ms() override {return clock;}
    std::function<void(uint32_t)> waiting;
    void wait(uint32_t ms) override {waits.push_back(ms);clock+=ms;if(waiting)waiting(ms);}
    bool recording() override {return rec;}
    uint32_t joinTakes=0,writeTakes=0,answerTakes=0,joinMost=0;std::vector<uint32_t> answerMost;   // What each costs on the made-up clock.
    bool join(const up::Keys& keys,const std::atomic<bool>& stop,uint32_t mostMs) override {
        ++joins;joinMost=mostMs;clock+=joinTakes;joinedName=keys.wifiName;joinedPassword=keys.wifiPassword;on=canJoin && !stop.load();return on;
    }
    void leave() override {++leaves;on=false;}
    bool joined() override {return on && !dropped;}
    uint32_t openTakes=0;
    bool open(const char* host,uint32_t mostMs) override {
        if(openTakes>=mostMs){clock+=mostMs;return false;}
        clock+=openTakes;
        const bool made=!opening || opening(seen.size());
        seen.push_back({host,{}});
        return made && joined();
    }
    bool write(const void* bytes,std::size_t count,uint32_t mostMs) override {
        if(writeTakes>=mostMs){clock+=mostMs;return false;}
        seen.back().bytes.append(static_cast<const char*>(bytes),count);written+=count;clock+=writeTakes;
        return !writing || writing(seen.size()-1,seen.back().bytes.size());
    }
    std::size_t answer(char* out,std::size_t room,const std::atomic<bool>&,uint32_t mostMs) override {
        answerMost.push_back(mostMs);
        if(answerTakes>=mostMs){clock+=mostMs;return 0;}        // Not answered in the time it was given.
        clock+=answerTakes;
        Said said;
        if(says)said=says(seen.back(),seen.size()-1);
        else said.body=seen.back().host==up::wardriftHost?"{\"receipt\":\"made-up\",\"duplicate\":false}":
                       seen.back().host==up::wigleHost?"{\"success\":true}":"{\"ok\":true}";
        if(!said.status)return 0;                               // Nothing came back.
        char head[96];std::snprintf(head,sizeof head,"HTTP/1.1 %d MADE UP\r\nContent-Type: application/json\r\n\r\n",said.status);
        const std::string all=head+said.body;const std::size_t n=std::min(room,all.size());
        std::memcpy(out,all.data(),n);return n;
    }
    void close() override {++closes;}
    // A made-up packing, which is not deflate: every other byte, or with `packGrows` more than it was given.
    bool packBegin(uint32_t) override {if(!canPack)return false;++packs;fed.clear();return true;}
    bool packFeed(const uint8_t* bytes,std::size_t count) override {fed.append(reinterpret_cast<const char*>(bytes),count);return true;}
    bool packEnd(uint32_t rawBytes,uint32_t crc,const uint8_t*& data,uint32_t& bytes) override {
        packedOut.clear();
        if(packGrows)packedOut=fed+"more";else for(std::size_t i=0;i<fed.size();i+=2)packedOut+=fed[i];
        endRaw=rawBytes;endCrc=crc;
        data=reinterpret_cast<const uint8_t*>(packedOut.data());bytes=static_cast<uint32_t>(packedOut.size());return true;
    }
    void packFree() override {++packFrees;}
};
// A run with its room, as the board gives it.
struct Bench {
    Air air;std::unique_ptr<snd::Found[]> found{new snd::Found[snd::mostFound]};std::unique_ptr<uint8_t[]> work{new uint8_t[snd::workBytes]};
    snd::Run run{root,air,found.get(),work.get()};
    View send(const snd::Asked& asked={},bool carded=true,int openDrive=-1) {run.ask(asked,carded,openDrive);run.run(true);return run.view();}
    View count(bool carded=true,int openDrive=-1) {run.ask({},carded,openDrive);run.run(false);return run.view();}
};
// A request as it went: its head, and the body after the blank line.
std::string headOf(const Exchange& e) {return e.bytes.substr(0,e.bytes.find("\r\n\r\n")+4);}
std::string bodyOf(const Exchange& e) {return e.bytes.substr(e.bytes.find("\r\n\r\n")+4);}
unsigned long lengthSaid(const Exchange& e) {const auto at=e.bytes.find("Content-Length: ");assert(at!=std::string::npos);return std::strtoul(e.bytes.c_str()+at+16,nullptr,10);}
bool whole(const Exchange& e) {return lengthSaid(e)==bodyOf(e).size();}
std::string mark(up::Service s,std::size_t size,unsigned part,unsigned parts,bool sent=true,int status=0) {
    char line[64];const std::size_t n=up::markLine(line,sizeof line,s,static_cast<uint32_t>(size),part,parts,sent?up::Outcome::Sent:up::Outcome::Refused,status);
    assert(n);return {line,n};
}
const auto wigle=static_cast<std::size_t>(up::Service::Wigle),wardrift=static_cast<std::size_t>(up::Service::Wardrift),wdg=static_cast<std::size_t>(up::Service::WdgWars);

// ---- The keys file: read and written as a handheld's is ------------------------------------------------
void keysFile() {
    const auto work=std::make_unique<snd::KeysWork>();
    const auto blank=[&] {const std::string all(reinterpret_cast<const char*>(work.get()),sizeof *work);return all.find_first_not_of('\0')==std::string::npos;};
    const auto read=[&](bool carded=true) {const auto a=snd::keysPage(root,carded,nullptr,*work);assert(blank());return a;};
    const auto save=[&](const up::KeyEdits& e) {const auto a=snd::keysPage(root,true,&e,*work);assert(blank());return a;};
    const auto names=[&] {return std::string(fs::exists(on(snd::keysPath))?"M":"")+(fs::exists(on(snd::keysTempPath))?"T":"")+(fs::exists(on(snd::keysOldPath))?"O":"");};
    // The three names a handheld uses, and the places a handheld's recordings and marks are.
    assert(!std::strcmp(snd::keysPath,"/lookout_upload.cfg") && !std::strcmp(snd::keysTempPath,"/lookout_upload.tmp") && !std::strcmp(snd::keysOldPath,"/lookout_upload.old"));
    {
        char path[snd::pathRoom];
        assert(snd::recordingPath(path,sizeof path,"/card",1007,false) && !std::strcmp(path,"/card/Lookout/Drives/Drive 007/Sightings.csv"));
        assert(snd::recordingPath(path,sizeof path,"/card",1007,true) && !std::strcmp(path,"/card/Lookout/Drives/Drive 007/Sightings.upl"));
        assert(snd::recordingPath(path,sizeof path,"/card",7,false) && !std::strcmp(path,"/card/lookout_wardrive_007.csv"));
        assert(snd::recordingPath(path,sizeof path,"/card",7,true) && !std::strcmp(path,"/card/lookout_wardrive_007.upl"));
        assert(!snd::recordingPath(path,20,"/card",1007,false));
    }
    // The card's own rule, kept at the desk: a name that is taken is not renamed onto.
    fresh();spit(on(snd::keysPath),"wifi_name=Desk Net\n");spit(on(snd::keysTempPath),"wifi_name=Other\n");
    {
        snd::KeysDisk disk(root);assert(disk.source()==up::KeysFile::Main && disk.exists(up::KeysFile::Temp) && !disk.exists(up::KeysFile::Old));
        assert(!disk.rename(up::KeysFile::Temp,up::KeysFile::Main) && slurp(on(snd::keysPath))=="wifi_name=Desk Net\n" && slurp(on(snd::keysTempPath))=="wifi_name=Other\n");
        char text[64];assert(disk.read(up::KeysFile::Main,text,sizeof text)==19 && disk.read(up::KeysFile::Main,text,10)==-1 && disk.read(up::KeysFile::Old,text,sizeof text)==-1);
        assert(disk.rename(up::KeysFile::Temp,up::KeysFile::Old) && disk.source()==up::KeysFile::Main && disk.remove(up::KeysFile::Old) && !disk.remove(up::KeysFile::Old));
    }
    // No card, and a card with no file yet: neither is an error.
    fresh();
    assert(read(false).card==Card::NoCard);
    {const auto a=read();assert(a.card==Card::NoFile && !a.status.wifiName[0]);for(bool p:a.status.present)assert(!p);}
    // A file a handheld's owner wrote: the page is told the network's name and which fields hold something.
    keysOnCard();
    {
        const auto a=read();assert(a.card==Card::Ready && !std::strcmp(a.status.wifiName,"Desk Net"));
        for(bool p:a.status.present)assert(p);
        assert(!holds(&a,sizeof a,password) && !holds(&a,sizeof a,wardriftKey) && !holds(&a,sizeof a,wigleToken) && !holds(&a,sizeof a,wdgKey));
    }
    // SAVE: the lines not asked about stay as they were, and the file is the one upload_plan.h's rewriteKeys() makes.
    {
        up::KeyEdits e;e.set(up::KeyField::WifiName,"Other Desk Net");e.set(up::KeyField::WdgwarsKey,"made_up_wdg_0002");
        char expected[up::keysFileLongest];const std::size_t n=up::rewriteKeys(keysText.data(),keysText.size(),e,expected,sizeof expected);assert(n);
        const auto a=save(e);
        assert(a.card==Card::Saved && !std::strcmp(a.status.wifiName,"Other Desk Net") && a.status.present[static_cast<std::size_t>(up::KeyField::WifiPassword)]);
        const std::string now=slurp(on(snd::keysPath));
        assert(now==std::string(expected,n) && now.find("extra_thing=kept\n")!=std::string::npos && now.find("# made up\r\n")==0 && names()=="M");
        up::Keys keys;View::Ended why=View::Never;assert(snd::loadKeys(root,true,keys,why) && !std::strcmp(keys.wifiName,"Other Desk Net") && keys.wifiPassword==password);
        // A handheld reads what this board wrote: the same parser, the same file.
        up::Keys again;assert(up::parseKeys(now.data(),now.size(),again)==1);assert(!std::strcmp(again.wdgwarsKey,"made_up_wdg_0002") && again.wardriftKey==wardriftKey);
    }
    // The first save of all makes the file.
    fresh();
    {
        up::KeyEdits e;e.set(up::KeyField::WifiName,"Desk Net");e.set(up::KeyField::WifiPassword,password.c_str());
        assert(save(e).card==Card::Saved && slurp(on(snd::keysPath))=="wifi_name=Desk Net\nwifi_password="+password+"\n" && names()=="M");
    }
    // A change that power-off cut short. The temporary file beside the old one is the keys: it had been read back.
    fresh();spit(on(snd::keysTempPath),keysText);spit(on(snd::keysOldPath),"wifi_name=Older Net\n");
    {
        const auto a=read();assert(a.card==Card::Ready && !std::strcmp(a.status.wifiName,"Desk Net") && names()=="TO");   // Reading moves nothing.
        up::Keys keys;View::Ended why=View::Never;assert(snd::loadKeys(root,true,keys,why) && keys.wardriftKey==wardriftKey);
        up::KeyEdits e;e.set(up::KeyField::WifiName,"Third Net");
        assert(save(e).card==Card::Saved && names()=="M" && slurp(on(snd::keysPath)).find("wifi_name=Third Net\r\n")==std::string::npos &&
               slurp(on(snd::keysPath)).find("wifi_name=Third Net\n")!=std::string::npos && slurp(on(snd::keysPath)).find(wardriftKey)!=std::string::npos);
    }
    // The old one alone is the keys; a temporary one alone is the first save cut short, and is not taken for them.
    fresh();spit(on(snd::keysOldPath),keysText);
    assert(read().card==Card::Ready && !std::strcmp(read().status.wifiName,"Desk Net"));
    fresh();spit(on(snd::keysTempPath),keysText);
    {
        assert(read().card==Card::NoFile);
        up::Keys keys;View::Ended why=View::Never;assert(!snd::loadKeys(root,true,keys,why) && why==View::NoKeysFile);
        assert(!snd::loadKeys(root,false,keys,why) && why==View::NoCard);
        up::KeyEdits e;e.set(up::KeyField::WifiName,"Desk Net");
        assert(save(e).card==Card::Saved && names()=="M" && slurp(on(snd::keysPath))=="wifi_name=Desk Net\n");
    }
    // A file too long to hold is not read short and saved shorter: it is left alone.
    fresh();
    {
        const std::string longOne=keysText+std::string(up::keysFileLongest,'#')+"\n";keysOnCard(longOne);
        assert(read().card==Card::TooLong);
        up::KeyEdits e;e.set(up::KeyField::WifiName,"Desk Net");
        assert(save(e).card==Card::TooLong && slurp(on(snd::keysPath))==longOne && names()=="M");
        up::Keys keys;View::Ended why=View::Never;assert(!snd::loadKeys(root,true,keys,why) && why==View::NoKeysFile);
        // What would not fit once changed, and a value with a line break in it, are not written either.
        const std::string nearly=std::string(up::keysFileLongest-40,'#')+"\nwifi_name=Desk Net\n";keysOnCard(nearly);
        up::KeyEdits big;big.set(up::KeyField::WardriftKey,std::string(90,'k').c_str());
        assert(read().card==Card::Ready && save(big).card==Card::TooLong && slurp(on(snd::keysPath))==nearly);
        up::KeyEdits broken;broken.set(up::KeyField::WifiName,"Desk\nNet");
        assert(save(broken).card==Card::TooLong && slurp(on(snd::keysPath))==nearly);
    }
    // A card that will not take the change says so, and the keys are as they were.
    fresh();keysOnCard();fs::create_directories(on(snd::keysTempPath));
    {
        up::KeyEdits e;e.set(up::KeyField::WifiName,"Other Desk Net");
        assert(save(e).card==Card::Failed && slurp(on(snd::keysPath))==keysText);
        assert(read().card==Card::Ready);
    }
    std::printf("keys file: read, saved, settled and refused as a handheld's is\n");
}

// ---- The recordings on the card ------------------------------------------------------------------------
void listing() {
    fresh();
    std::unique_ptr<snd::Found[]> found(new snd::Found[snd::mostFound]);
    assert(snd::listRecordings(root,-1,found.get(),snd::mostFound)==0);
    const std::string three=handheldTop+rows(0,3),five=boardTop+rows(100,5);
    spit(on("/lookout_wardrive_007.csv"),three);                    // A handheld's, from before its folders.
    spit(on("/lookout_wardrive_abc.csv"),three);                    // Not a recording's name.
    spit(on("/lookout_wardrive_0007.csv"),three);                   // Nor this, of another length.
    spit(on("/lookout_coverage_001.csv"),three);
    recordDrive(3,five);recordDrive(0,three);
    recordDrive(4,boardTop+rows(0,2));                               // Being written now.
    recordDrive(5,handheldTop);                                      // Opening lines and no row: a handheld's.
    recordDrive(6,boardTop);                                         // And this board's, longer.
    recordDrive(8,boardTop+rows(0,1).substr(0,40));                  // A row cut short by power-off, and no other.
    fs::create_directories(on("/Lookout/Drives/Drive 009"));         // A drive with no sightings.
    fs::create_directories(on("/Lookout/Drives/Not a drive"));
    const int n=snd::listRecordings(root,4,found.get(),snd::mostFound);
    assert(n==6);
    const unsigned numbers[]={7,1000,1003,1005,1006,1008};const bool withRows[]={true,true,true,false,false,false};
    for(int i=0;i<n;++i)assert(found[i].number==numbers[i] && found[i].rows==withRows[i]);
    assert(found[0].size==three.size() && found[2].size==five.size());
    // Too many for the room, and a card that is not there, are not a shorter list: a drive would count as never sent.
    assert(snd::listRecordings(root,4,found.get(),3)<0);
    assert(snd::listRecordings("build/manager-upload/no-card",-1,found.get(),snd::mostFound)<0);
    // No folder of drives yet is an empty one.
    fs::remove_all(on("/Lookout"));assert(snd::listRecordings(root,-1,found.get(),snd::mostFound)==1);
    // Marks: none, a handheld's, and only the newest of a long file's.
    fresh();recordDrive(0,three);
    assert(!snd::marksOf(root,1000,static_cast<uint32_t>(three.size())).sent(up::Service::Wardrift,static_cast<uint32_t>(three.size())));
    std::string old;for(int i=0;i<200;++i)old+=mark(up::Service::Wardrift,999,1,1);
    spit(drive(0,"Sightings.upl"),old+mark(up::Service::Wigle,three.size(),1,1));
    assert(snd::marksOf(root,1000,static_cast<uint32_t>(three.size())).sent(up::Service::Wigle,static_cast<uint32_t>(three.size())));
    const std::string line=mark(up::Service::WdgWars,three.size(),1,1,false,400);
    assert(snd::addMark(root,1000,line.data(),line.size()) && slurp(drive(0,"Sightings.upl"))==old+mark(up::Service::Wigle,three.size(),1,1)+line);
    assert(snd::marksOf(root,1000,static_cast<uint32_t>(three.size())).refused(up::Service::WdgWars,static_cast<uint32_t>(three.size())));
    spit(on("/lookout_wardrive_007.csv"),three);
    assert(snd::addMark(root,7,line.data(),line.size()) && slurp(on("/lookout_wardrive_007.upl"))==line);
    std::printf("recordings: a handheld's and this board's listed, the open and the empty left out\n");
}

// ---- A run ---------------------------------------------------------------------------------------------
void sendAll() {
    fresh();keysOnCard();
    // Three drives: a handheld's with a last row cut short, this board's, and one with no row at all.
    const std::string first=handheldTop+rows(0,40),tail="02:00:00:00:FF:FF,Cut Sh";
    const std::string second=boardTop+rows(200,300);
    recordDrive(1,first+tail);recordDrive(2,second);recordDrive(3,boardTop);recordDrive(9,boardTop+rows(0,4));
    Bench b;
    assert(b.run.view().stays && b.run.view().state==View::Unknown);
    // The count the page asks for: what each service is owed, and nothing joined for it.
    {
        const View v=b.count(true,9);
        assert(v.state==View::Idle && v.ended==View::Never && v.network && v.stays && b.air.joins==0 && b.air.seen.empty());
        for(const auto& s:v.service)assert(s.key && s.described && s.sendAll && s.due==2 && !s.sent && !s.refused && !s.stopped);
        assert(v.due()==6 && v.recordings()==2 && b.run.tally().recordings==3);
    }
    // SEND ALL sends: a drive at a time, to each service in turn, and the network is joined once and left once.
    std::vector<View> seenAt;
    b.air.opening=[&](std::size_t){seenAt.push_back(b.run.view());return true;};
    const uint32_t before=b.run.revision();
    const View v=b.send({},true,9);
    assert(b.air.joins==1 && b.air.leaves==1 && !b.air.on && b.air.joinedName=="Desk Net" && b.air.joinedPassword==password);
    assert(v.state==View::Idle && v.ended==View::Done && v.sentNow==2 && v.askedNow==2 && b.run.revision()!=before);
    assert(b.air.seen.size()==6 && b.air.closes==6);
    const char* hosts[]={up::wardriftHost,up::wigleHost,up::wdgwarsHost};
    for(std::size_t i=0;i<6;++i)assert(b.air.seen[i].host==hosts[i%3] && whole(b.air.seen[i]));
    // What went: the opening lines and the whole rows, and none of the row that was cut short.
    assert(bodyOf(b.air.seen[0])==first && bodyOf(b.air.seen[3])==second);
    assert(headOf(b.air.seen[0]).find("POST /v1/ingest/signals HTTP/1.1\r\n")==0 && headOf(b.air.seen[0]).find("X-File-Name: lookout_wardrive_001.csv\r\n")!=std::string::npos &&
           headOf(b.air.seen[0]).find("X-API-Key: "+wardriftKey+"\r\n")!=std::string::npos);
    assert(bodyOf(b.air.seen[1]).find("filename=\"lookout_wardrive_001.csv\"")!=std::string::npos && bodyOf(b.air.seen[1]).find(first)!=std::string::npos &&
           bodyOf(b.air.seen[1]).find(tail)==std::string::npos && headOf(b.air.seen[1]).find("Authorization: Basic ")!=std::string::npos);
    assert(bodyOf(b.air.seen[5]).find("filename=\"lookout_wardrive_002.csv\"")!=std::string::npos && bodyOf(b.air.seen[5]).find(second)!=std::string::npos &&
           headOf(b.air.seen[5]).find("POST /api/upload-csv HTTP/1.1\r\n")==0 && headOf(b.air.seen[5]).find("X-API-Key: "+wdgKey+"\r\n")!=std::string::npos);
    // The marks are a handheld's own lines, in the order the services were asked.
    const std::size_t one=first.size()+tail.size();
    assert(slurp(drive(1,"Sightings.upl"))==mark(up::Service::Wardrift,one,1,1)+mark(up::Service::Wigle,one,1,1)+mark(up::Service::WdgWars,one,1,1));
    assert(slurp(drive(2,"Sightings.upl"))==mark(up::Service::Wardrift,second.size(),1,1)+mark(up::Service::Wigle,second.size(),1,1)+mark(up::Service::WdgWars,second.size(),1,1));
    assert(!fs::exists(drive(3,"Sightings.upl")) && !fs::exists(drive(9,"Sightings.upl")));
    // The page while it went: which drive of how many, to which service, and what each had taken of this run.
    assert(seenAt.size()==6 && seenAt[0].state==View::Sending && seenAt[0].job==1 && seenAt[0].jobs==2 && seenAt[0].to==wardrift && seenAt[0].phase==View::Moving);
    assert(seenAt[4].job==2 && seenAt[4].to==wigle && seenAt[4].service[wardrift].ran==2 && seenAt[4].service[wigle].ran==1 && seenAt[4].service[wdg].ran==1);
    for(const auto& s:v.service)assert(s.due==0 && s.sent==2 && !s.refused);
    // The counts for the one line: tries, bodies taken, and every byte the connections took.
    {
        const auto& t=b.run.tally();std::size_t bytes=0;for(const auto& e:b.air.seen)bytes+=e.bytes.size();
        assert(t.tries==6 && t.sent==6 && !t.refused && !t.later && t.bytes==bytes && t.bytes==b.air.written && !t.packed && !t.notMarked && !t.stopped);
        assert(t.drives==2 && t.asked==2 && !t.left && t.recordings==3 && t.lastStatus==200 && t.joined && t.ended==View::Done);
        // Counts, and nothing else: no key, no passphrase and no network's name in what is kept or shown.
        for(const std::string& secret:{password,wardriftKey,wigleToken,wdgKey,std::string("Desk Net"),std::string("AIDmadeup")})
            assert(!holds(&t,sizeof t,secret) && !holds(&v,sizeof v,secret) && !holds(b.work.get(),snd::workBytes,secret));
    }
    // Asked again, there is nothing to send, and the network is not joined to find that out.
    {
        const View again=b.send({},true,9);
        assert(again.ended==View::Done && !again.askedNow && !again.sentNow && b.air.joins==1 && b.air.leaves==1 && b.air.seen.size()==6);
        assert(b.run.tally().tries==0 && !b.run.tally().joined);
    }
    // The drive that was being written is closed now, and is the one thing due.
    {
        const View v2=b.count();for(const auto& s:v2.service)assert(s.due==1 && s.sent==2);
        assert(v2.ended==View::Done);                                // A count leaves the last run's word standing.
        const View v3=b.send();assert(v3.sentNow==1 && v3.askedNow==1 && b.air.joins==2 && b.air.seen.size()==9 && b.air.seen[6].host==up::wardriftHost);
        assert(headOf(b.air.seen[6]).find("X-File-Name: lookout_wardrive_009.csv\r\n")!=std::string::npos);
    }
    // A handheld's marks count here: what it has sent is not sent again.
    {
        const std::string third=handheldTop+rows(500,6);recordDrive(12,third);
        spit(drive(12,"Sightings.upl"),mark(up::Service::Wardrift,third.size(),1,1)+mark(up::Service::WdgWars,third.size(),1,1));
        const View v4=b.send();
        assert(v4.sentNow==1 && v4.askedNow==1 && b.air.seen.size()==10 && b.air.seen[9].host==up::wigleHost);
        assert(slurp(drive(12,"Sightings.upl"))==mark(up::Service::Wardrift,third.size(),1,1)+mark(up::Service::WdgWars,third.size(),1,1)+mark(up::Service::Wigle,third.size(),1,1));
    }
    std::printf("send all: %zu requests in the handheld's order, marks as a handheld's, counts only kept\n",b.air.seen.size());
}

void named() {
    fresh();keysOnCard();
    const std::string a=handheldTop+rows(0,5),c=boardTop+rows(50,7),d=boardTop+rows(90,9);
    spit(on("/lookout_wardrive_002.csv"),a);recordDrive(2,c);recordDrive(3,d);recordDrive(12,c+rows(0,1));
    {
        // One recording by its name: a handheld's from the card's top.
        Bench b;snd::Asked one;one.onlyFile=2+1;
        const View v=b.send(one);
        assert(v.ended==View::Done && v.sentNow==1 && v.askedNow==1 && b.air.seen.size()==3 && bodyOf(b.air.seen[0])==a);
        assert(fs::exists(on("/lookout_wardrive_002.upl")) && !fs::exists(drive(2,"Sightings.upl")));
        for(const auto& s:v.service)assert(s.due==3 && s.sent==1);
        // Again: it has been had, and nothing is joined.
        const View again=b.send(one);assert(again.ended==View::Done && !again.askedNow && b.air.joins==1);
        // One that is not on the card.
        snd::Asked gone;gone.onlyFile=44+1;
        const View none=b.send(gone);assert(none.ended==View::DriveUnavailable && b.air.joins==1 && none.state==View::Idle);
    }
    {
        // The drives ticked, by the numbers their recordings go by: the two asked for and not the third.
        Bench b;snd::Asked ticked;ticked.ticked[0]=1012;ticked.ticked[1]=1003;ticked.tickedCount=2;
        const View v=b.send(ticked);
        assert(v.ended==View::Done && v.sentNow==2 && v.askedNow==2 && b.air.seen.size()==6);
        assert(bodyOf(b.air.seen[0])==d && headOf(b.air.seen[0]).find("X-File-Name: lookout_wardrive_003.csv\r\n")!=std::string::npos);
        assert(headOf(b.air.seen[3]).find("X-File-Name: lookout_wardrive_012.csv\r\n")!=std::string::npos);
        assert(!fs::exists(drive(2,"Sightings.upl")) && fs::exists(drive(3,"Sightings.upl")) && fs::exists(drive(12,"Sightings.upl")));
        assert(b.run.tally().left==0 && b.run.tally().asked==2);
        for(const auto& s:v.service)assert(s.due==1 && s.sent==3);          // The whole card's, as the page shows it.
        // A length that came with a name must be the recording's: another file has taken the number since.
        snd::Asked sized;sized.onlyFile=1002+1;sized.onlyFileBytes=static_cast<uint32_t>(c.size())+1;
        assert(b.send(sized).ended==View::DriveUnavailable);
        sized.onlyFileBytes=static_cast<uint32_t>(c.size());
        assert(b.send(sized).sentNow==1);
    }
    std::printf("named: one recording, the drives ticked, and one that is not there\n");
}

void stops() {
    const std::string a=boardTop+rows(0,6),c=boardTop+rows(20,8);
    const auto card=[&](const std::string& keys=keysText) {fresh();keysOnCard(keys);recordDrive(0,a);recordDrive(1,c);};
    // No card, no keys file, no network's name, a network that is not joined: each says so, and nothing is sent.
    {
        card();Bench b;
        const View v=b.send({},false);
        assert(v.ended==View::NoCard && v.state==View::Idle && !v.network && b.air.joins==0 && b.air.leaves==0);
        for(const auto& s:v.service)assert(!s.key && s.described && !s.due);
    }
    {
        card();fs::remove(on(snd::keysPath));Bench b;
        assert(b.count().ended==View::NoKeysFile && b.send().ended==View::NoKeysFile && b.air.joins==0);
        // The keys put there since: a count says what is due, and the last word stands until SEND is asked again.
        keysOnCard();const View v=b.count();assert(v.network && v.due()==6 && v.ended==View::NoKeysFile);
        assert(b.send().ended==View::Done);
    }
    {
        card("wardrift_key="+wardriftKey+"\n");Bench b;
        const View v=b.send();assert(v.ended==View::NoNetworkName && !v.network && b.air.joins==0 && v.service[wardrift].due==2 && !v.service[wigle].key);
    }
    {
        // Not joined: the node link is brought back all the same.
        card();Bench b;b.air.canJoin=false;
        const View v=b.send();
        assert(v.ended==View::NotJoined && b.air.joins==1 && b.air.leaves==1 && b.air.seen.empty() && !v.sentNow && v.askedNow==2);
        assert(!b.run.tally().joined && b.run.tally().left==2 && b.run.tally().ended==View::NotJoined);
        // The next SEND starts clean: the last one's word is gone while it runs.
        b.air.canJoin=true;std::vector<View> during;b.air.opening=[&](std::size_t){during.push_back(b.run.view());return true;};
        assert(b.send().ended==View::Done && during[0].ended==View::Never && !during[0].askedNow);
    }
    {
        // A SEND that is not begun at all (a recording going on) says why in the page's own words.
        card();Bench b;b.run.refuse(View::Recording);
        assert(b.run.view().ended==View::Recording && b.run.view().state==View::Idle && b.air.joins==0);
    }
    // CANCEL: the body in hand is given up, nothing more is asked, the network is left.
    {
        card();Bench b;std::vector<View::State> states;
        b.air.writing=[&](std::size_t nth,std::size_t){if(nth==1)b.run.cancel();return true;};
        const View v=b.send();
        assert(v.ended==View::Done && v.sentNow==0 && v.askedNow==2 && b.air.seen.size()==2 && b.air.leaves==1 && b.air.waits.empty());
        assert(slurp(drive(0,"Sightings.upl"))==mark(up::Service::Wardrift,a.size(),1,1) && !fs::exists(drive(1,"Sightings.upl")));
        assert(b.run.tally().sent==1 && b.run.tally().later==1 && b.run.tally().left==2 && b.run.cancelled());
        // A CANCEL from before is forgotten when SEND is asked again.
        b.air.writing=nullptr;const View next=b.send();
        assert(!b.run.cancelled() && next.sentNow==2 && next.askedNow==2 && b.air.seen.size()==2+5);
    }
    {
        // Cancelled while joining: nothing is sent, and the network is left.
        card();Bench b;b.run.ask({},true,-1);b.run.cancel();b.run.run(true);
        assert(b.run.view().ended==View::NotJoined && b.air.joins==1 && b.air.leaves==1 && b.air.seen.empty());
    }
    // A recording begun: the radio is wanted, and the run ends after the body in hand.
    {
        card();Bench b;b.air.opening=[&](std::size_t nth){if(nth==1)b.air.rec=true;return true;};
        const View v=b.send();
        assert(v.ended==View::Done && b.air.seen.size()==2 && b.air.leaves==1 && v.sentNow==0 && v.askedNow==2);
        assert(slurp(drive(0,"Sightings.upl"))==mark(up::Service::Wardrift,a.size(),1,1)+mark(up::Service::Wigle,a.size(),1,1));
    }
    // The network lost: the same, and what was in hand is left for another run.
    {
        card();Bench b;b.air.writing=[&](std::size_t nth,std::size_t){if(nth==2){b.air.dropped=true;return false;}return true;};
        const View v=b.send();
        assert(v.ended==View::Done && b.air.seen.size()==3 && b.air.leaves==1 && b.air.waits.empty() && b.run.tally().later==1 && b.run.tally().sent==2);
        assert(slurp(drive(0,"Sightings.upl"))==mark(up::Service::Wardrift,a.size(),1,1)+mark(up::Service::Wigle,a.size(),1,1));
    }
    std::printf("stops: no card, no keys, no network, not joined, cancelled, a recording begun, the network lost\n");
}

void answers() {
    const std::string a=boardTop+rows(0,6),c=boardTop+rows(20,8);
    const auto card=[&] {fresh();keysOnCard();recordDrive(0,a);recordDrive(1,c);};
    // A passing fault: the same bytes again after a wait, and then it is taken.
    {
        card();Bench b;
        b.air.says=[&](const Exchange& e,std::size_t nth) {return nth==0?Said{503,""}:Said{200,e.host==up::wigleHost?"{\"success\":true}":"{\"ok\":true}"};};
        const View v=b.send();
        assert(v.sentNow==2 && b.air.seen.size()==7 && b.air.waits==std::vector<uint32_t>{2000} && b.air.seen[0].bytes==b.air.seen[1].bytes && b.run.tally().tries==7);
    }
    // No answer three times: given up for this run, unmarked, and the other services still asked.
    {
        card();Bench b;
        b.air.opening=[&](std::size_t nth){return nth>2;};
        const View v=b.send();
        assert((b.air.waits==std::vector<uint32_t>{2000,4000}) && b.air.seen.size()==3+2+3 && v.sentNow==1 && v.askedNow==2);
        assert(slurp(drive(0,"Sightings.upl"))==mark(up::Service::Wigle,a.size(),1,1)+mark(up::Service::WdgWars,a.size(),1,1));
        assert(b.run.tally().later==1 && b.run.tally().sent==5 && b.run.tally().left==1 && v.service[wardrift].due==1 && v.service[wardrift].sent==1);
    }
    // A key refused: that service is asked no more in this run, the others go on, and nothing is marked for it.
    {
        card();Bench b;
        b.air.says=[&](const Exchange& e,std::size_t) {return e.host==up::wigleHost?Said{401,"{\"success\":false}"}:Said{200,"{\"ok\":true}"};};
        const View v=b.send();
        assert(b.air.seen.size()==5 && v.service[wigle].stopped && !v.service[wardrift].stopped && v.service[wigle].due==2 && v.sentNow==0 && v.askedNow==2);
        assert(b.run.tally().stopped==1 && b.run.tally().sent==4 && b.run.tally().lastStatus==200);
        assert(slurp(drive(1,"Sightings.upl"))==mark(up::Service::Wardrift,c.size(),1,1)+mark(up::Service::WdgWars,c.size(),1,1));
        // The next SEND asks it again.
        b.air.says=nullptr;const View next=b.send();assert(!next.service[wigle].stopped && next.sentNow==2 && b.air.seen.size()==7);
    }
    // Refused for good: marked so, counted so, and not sent again.
    {
        card();Bench b;
        b.air.says=[&](const Exchange& e,std::size_t) {return e.host==up::wardriftHost?Said{400,"{\"error\":\"bad_rows\"}"}:Said{200,e.host==up::wigleHost?"{\"success\":true}":"{\"ok\":true}"};};
        const View v=b.send();
        assert(v.service[wardrift].refused==2 && !v.service[wardrift].due && v.sentNow==0 && b.run.tally().refused==2 && b.run.tally().sent==4);
        assert(slurp(drive(0,"Sightings.upl")).find(mark(up::Service::Wardrift,a.size(),1,1,false,400))==0);
        const View again=b.send();assert(!again.askedNow && b.air.joins==1);
    }
    // An answer that does not say it went well leaves the drive due; a file taken in to wait its turn is had.
    {
        card();Bench b;
        b.air.says=[&](const Exchange& e,std::size_t) {return e.host==up::wigleHost?Said{200,"{\"success\":false}"}:e.host==up::wdgwarsHost?Said{202,"{\"queued\":true}"}:Said{200,"{}"};};
        const View v=b.send();
        assert(v.service[wigle].due==2 && !v.service[wdg].due && v.service[wdg].sent==2 && v.sentNow==0 && b.run.tally().later==2 && b.run.tally().lastStatus==202);
    }
    // A mark the card will not take: the body went, the drive is still due, and the line of counts says so.
    {
        card();Bench b;fs::create_directories(drive(0,"Sightings.upl"));
        const View v=b.send();
        assert(b.run.tally().notMarked==3 && b.run.tally().sent==6 && v.service[wardrift].due==1 && v.service[wardrift].sent==1);
    }
    // A recording gone between the count and the sending is left, and the next one goes.
    {
        card();Bench b;b.air.opening=[&](std::size_t nth){if(nth==0)fs::remove(drive(1));return true;};
        const View v=b.send();
        assert(v.sentNow==1 && v.askedNow==2 && b.air.seen.size()==3 && b.run.tally().later==3);
    }
    // The card pulled while a body is on its way: the rest of the run sends nothing and marks nothing, and nobody is left at the card.
    {
        card();Bench b;b.air.opening=[&](std::size_t nth){if(nth==1)b.air.cardIn=false;return true;};
        const View v=b.send();
        // The body in hand is tried its three times, as on a handheld whose card will not be read; nothing after it is begun.
        assert(b.air.inside==0 && b.air.turns>0 && b.air.seen.size()==1+3 && v.ended==View::Done && v.sentNow==0 && b.run.tally().sent==1);
        assert(slurp(drive(0,"Sightings.upl"))==mark(up::Service::Wardrift,a.size(),1,1) && !fs::exists(drive(1,"Sightings.upl")));
        // No card at all: said so, and the gate was not come through.
        const int turns=b.air.turns;assert(b.send().ended==View::NoCard && b.air.turns==turns);
    }
    // Another mount between two bodies: the recording is opened again and the run goes on whole.
    {
        card();Bench b;b.air.opening=[&](std::size_t nth){if(nth==1 || nth==4)++b.air.mounts;return true;};
        const View v=b.send();assert(v.sentNow==2 && b.air.seen.size()==6 && bodyOf(b.air.seen[3])==c && b.air.inside==0);
    }
    std::printf("answers: again after a wait, given up, a service stopped, refused for good, not marked\n");
}

// The board stays on the network until the drive is sent. What ends a run that never would is a spell's length: back to the nodes
// between two, a body not through given up. Tried here with a short one.
void spells() {
    snd::Aside brief;brief.mostMs=25000;
    const std::string a=boardTop+rows(0,6),c=boardTop+rows(20,8);
    const auto card=[&] {fresh();keysOnCard();recordDrive(0,a);recordDrive(1,c);};
    {
        // The rule itself.
        const snd::Aside whole;
        assert(whole.mostMs==600000 && whole.answerMostMs==180000 && whole.restMs>=3*2500);   // 30 MB at 56 KB/s, the slowest service measured, is 536 s; three visits back with the nodes.
        const snd::Aside& rule=brief;
        assert(rule.left(1000,1000)==25000 && rule.left(26000,1000)==0 && rule.left(90000,1000)==0 && rule.left(5,0xFFFFFFF0u)==25000-21);
        assert(rule.mayBegin(18000,1000) && !rule.mayBegin(18001,1000));
    }
    {
        // Each body costs six seconds: three go in a spell, then the board is back with its nodes before the next three.
        card();Bench b;b.run.aside(brief);b.air.joinTakes=3000;b.air.answerTakes=6000;std::vector<View::State> states;std::vector<uint32_t> at;
        b.air.opening=[&](std::size_t){at.push_back(b.air.clock);return true;};
        const uint32_t before=b.run.revision();(void)before;
        const View v=b.send();
        assert(v.ended==View::Done && v.sentNow==2 && v.askedNow==2 && b.air.seen.size()==6 && b.air.joins==2 && b.air.leaves==2 && b.air.joinMost==12000);
        const auto& t=b.run.tally();
        assert(t.spells==2 && !t.cut && t.asideLongestMs==21000 && t.asideMs==42000 && t.asideLongestMs<=brief.mostMs);
        assert(at[3]-at[2]==6000+10000+3000);                    // The last body's answer, the rest with the nodes, the joining again.
        assert(std::count(b.air.waits.begin(),b.air.waits.end(),250u)==40);
        for(const uint32_t most:b.air.answerMost)assert(most<=25000 && most>=8000);
    }
    {
        // A body that is not through when the spell ends is given up, counted, not tried again, and the next still goes.
        card();Bench b;b.run.aside(brief);b.air.joinTakes=3000;
        b.air.opening=[&](std::size_t nth){b.air.answerTakes=nth==0?60000:1000;return true;};
        const View v=b.send();
        const auto& t=b.run.tally();
        assert(t.cut==1 && t.later==1 && t.sent==5 && t.spells==2 && t.asideLongestMs==25000 && b.air.seen.size()==6 && v.sentNow==1 && v.askedNow==2);
        assert(slurp(drive(0,"Sightings.upl"))==mark(up::Service::Wigle,a.size(),1,1)+mark(up::Service::WdgWars,a.size(),1,1));
    }
    {
        // Sending itself outlasting the spell: the writing stops where the spell does.
        card();Bench b;b.run.aside(brief);b.air.writeTakes=9000;
        const View v=b.send();
        assert(b.run.tally().cut>0 && b.run.tally().asideLongestMs<=25000 && v.sentNow==0 && b.run.tally().sent==0 && b.air.leaves==b.air.joins);
    }
    {
        // A connection that will not open in what is left of the spell: given up at the spell's end, not after.
        card();Bench b;b.run.aside(brief);b.air.joinTakes=3000;b.air.openTakes=40000;
        const View v=b.send();
        assert(b.run.tally().cut>0 && b.run.tally().asideLongestMs<=25000 && b.run.tally().sent==0 && v.sentNow==0 && b.air.leaves==b.air.joins);
    }
    {
        // As the board has it: a drive that takes four minutes a service goes in one spell, and nothing is cut.
        card();Bench b;b.air.joinTakes=3000;b.air.answerTakes=80000;
        const View v=b.send();const auto& t=b.run.tally();
        assert(v.sentNow==2 && t.sent==6 && !t.cut && t.spells==1 && t.asideLongestMs==3000+6*80000 && b.air.joins==1);
        for(const uint32_t most:b.air.answerMost)assert(most<=180000);
        for(const auto& e:t.each)assert(e.tries==2 && e.opened==2 && e.whole==2 && !e.early && !e.cut && e.status==200 && e.ms==160000 && e.bytes && e.verdict==1);
        // A service that never answers holds it for its own three minutes and three tries, not for ever.
        card();Bench q;q.air.opening=[&](std::size_t){q.air.answerTakes=q.air.seen.size()<1?400000:1000;return true;};
        q.send();assert(q.air.answerMost[0]==180000 && !q.run.tally().cut);
    }
    {
        // A service that refuses while the file is still being written, and closes: what it said is read, and not tried again.
        const auto breaks=[&](int status,const char* body) {
            card();auto b=std::make_unique<Bench>();
            b->air.writing=[air=&b->air](std::size_t,std::size_t bytes){return air->seen.back().host!=up::wdgwarsHost || bytes<200;};
            b->air.says=[=](const Exchange& e,std::size_t){return e.host==up::wdgwarsHost?Said{status,body}:Said{200,"{\"success\":true}"};};
            b->send();return b;
        };
        const auto key=breaks(403,"{}");const auto& e=key->run.tally().each[2];
        assert(e.tries==1 && e.early==1 && !e.whole && e.status==403 && key->run.tally().stopped==1 && key->air.answerMost.back()<=180000);
        // One that says all is well without having had it all is not believed: tried again, and never marked.
        const auto odd=breaks(200,"{\"ok\":true}");const auto& o=odd->run.tally().each[2];
        assert(o.tries==6 && !o.whole && o.status==0 && odd->run.view().sentNow==0 && slurp(drive(0,"Sightings.upl")).find("wdgwars")==std::string::npos);
        // One that says nothing: a bad line, as before.
        const auto silent=breaks(0,"");assert(silent->run.tally().each[2].tries==6 && !silent->run.tally().each[2].early);
    }
    {
        // CANCEL or a recording while back with the nodes ends the run there: the network is not joined again.
        card();Bench b;b.run.aside(brief);b.air.joinTakes=3000;b.air.answerTakes=6000;
        b.air.waiting=[&](uint32_t ms){if(ms==250)b.run.cancel();};
        const View v=b.send();
        assert(b.air.joins==1 && b.air.leaves==2 && v.ended==View::Done && b.air.seen.size()==3 && b.run.tally().spells==1);
        card();Bench r;r.run.aside(brief);r.air.joinTakes=3000;r.air.answerTakes=6000;int rests=0;
        r.air.opening=[&](std::size_t){return true;};
        r.air.says=[&](const Exchange& e,std::size_t nth) {if(nth==2)r.air.canJoin=false;(void)rests;return Said{200,e.host==up::wigleHost?"{\"success\":true}":"{\"ok\":true}"};};
        const View w=r.send();
        assert(r.air.joins==2 && r.air.leaves==2 && w.ended==View::Done && w.sentNow==1 && r.air.seen.size()==3);   // Not joined again: what went, went.
    }
    {
        // The radio brought back: never given up, the network left again after twenty refusals, back only when the channel is taken.
        using R=snd::LinkReturn;R back;assert(!back.going());
        back.begin(1000);assert(back.going() && back.next(1000)==R::Do::Disconnect && back.next(1100)==R::Do::Nothing && back.next(1300)==R::Do::Forget);
        uint32_t now=1300;int disconnects=0,asks=0;
        for(int i=0;i<1000;++i,now+=10) {
            const R::Do what=back.next(now);
            if(what==R::Do::Disconnect)++disconnects;
            if(what==R::Do::Channel){++asks;back.channel(false);}
            assert(back.going());
        }
        assert(asks>150 && disconnects==asks/20 && back.tries()==static_cast<uint32_t>(asks));
        while(back.next(now)!=R::Do::Channel)now+=10;
        back.channel(true);assert(!back.going() && back.next(now+1000)==R::Do::Nothing);
        back.begin(now);assert(back.going() && back.tries()==0);
    }
    {
        // SEND as it is tapped: begun or refused with a word, never left to begin later.
        using B=snd::Begin;
        assert(snd::begin(false,false,false)==B::Start && snd::begin(true,false,false)==B::Recording && snd::begin(true,true,true)==B::Recording &&
               snd::begin(false,true,false)==B::RadioBusy && snd::begin(false,false,true)==B::RadioBusy);
        card();Bench b;b.run.refuse(View::RadioBusy);assert(b.run.view().ended==View::RadioBusy && b.run.view().state==View::Idle && b.air.joins==0);
    }
    std::printf("spells: one until the drive is sent, ten minutes at most; an early refusal read, a line for each service\n");
}

// A long recording goes to Wardrift as several bodies, each the opening lines and whole rows; the others take it whole.
void parts() {
    fresh();keysOnCard();
    const std::string body=rows(0,30),all=boardTop+body;recordDrive(4,all);
    Bench b;b.run.limits(static_cast<uint32_t>(boardTop.size()+rows(0,12).size()),1000);
    // The cut, as upload_plan.h makes it.
    std::vector<up::Cutter::Part> cut;
    {up::Cutter c(static_cast<uint32_t>(boardTop.size()+rows(0,12).size()),1000);for(const char ch:all)if(c.feed(static_cast<uint8_t>(ch)))cut.push_back(c.part());if(c.finish())cut.push_back(c.part());}
    assert(cut.size()==3);
    // The second body is not answered: the third is not sent after it, and the drive is not counted as sent.
    b.air.opening=[&](std::size_t nth){return nth<1 || nth>3;};
    View v=b.send();
    assert(b.air.seen.size()==1+3+2 && v.sentNow==0 && v.askedNow==1 && b.run.tally().later==1);
    assert(bodyOf(b.air.seen[0])==boardTop+all.substr(cut[0].begin,cut[0].end-cut[0].begin) && whole(b.air.seen[0]));
    assert(headOf(b.air.seen[0]).find("X-File-Name: lookout_wardrive_004_part1.csv\r\n")!=std::string::npos);
    assert(bodyOf(b.air.seen[4]).find(all)!=std::string::npos && bodyOf(b.air.seen[5]).find(all)!=std::string::npos);
    assert(slurp(drive(4,"Sightings.upl"))==mark(up::Service::Wardrift,all.size(),1,3)+mark(up::Service::Wigle,all.size(),1,1)+mark(up::Service::WdgWars,all.size(),1,1));
    assert(v.service[wardrift].due==1 && !v.service[wigle].due);
    // The next run sends what is left of it, and not the part that was had.
    b.air.opening=nullptr;v=b.send();
    assert(b.air.seen.size()==6+2 && v.sentNow==1 && v.askedNow==1 && !v.service[wardrift].due);
    assert(bodyOf(b.air.seen[6])==boardTop+all.substr(cut[1].begin,cut[1].end-cut[1].begin) && headOf(b.air.seen[6]).find("lookout_wardrive_004_part2.csv")!=std::string::npos);
    assert(bodyOf(b.air.seen[7])==boardTop+all.substr(cut[2].begin,cut[2].end-cut[2].begin) && whole(b.air.seen[7]));
    assert(bodyOf(b.air.seen[0]).size()+bodyOf(b.air.seen[6]).size()+bodyOf(b.air.seen[7]).size()==all.size()+2*boardTop.size());
    std::printf("parts: three bodies for Wardrift, the one not answered sent at the next run\n");
}

// WiGLE takes a zip: the body is packed when the board can and it pays, and goes as it is when not.
void packed() {
    const std::string a=boardTop+rows(0,60),tail="02:00:00:00:FF:FE,Cut";
    const auto card=[&] {fresh();keysOnCard("wifi_name=Desk Net\nwigle_name=AIDmadeup\nwigle_token="+wigleToken+"\n");recordDrive(7,a+tail);};
    {
        card();Bench b;b.air.canPack=true;std::vector<View::Phase> phases;
        b.air.opening=[&](std::size_t){phases.push_back(b.run.view().phase);return true;};
        const View v=b.send();
        assert(v.sentNow==1 && b.air.seen.size()==1 && b.air.packs==1 && b.air.packFrees==1 && b.run.tally().packed==1);
        // What was packed is the opening lines and the whole rows, and the zip says so of itself.
        assert(b.air.fed==a && b.air.endRaw==a.size() && b.air.endCrc==zip::crc32(0,reinterpret_cast<const uint8_t*>(a.data()),a.size()));
        const std::string body=bodyOf(b.air.seen[0]);assert(whole(b.air.seen[0]));
        assert(body.find("filename=\"lookout_wardrive_007.zip\"")!=std::string::npos && body.find("Content-Type: application/zip\r\n")!=std::string::npos);
        const std::size_t at=body.find("PK\x03\x04");assert(at!=std::string::npos);
        const auto word=[&](std::size_t offset,int bytes) {uint32_t value=0;for(int i=0;i<bytes;++i)value|=static_cast<uint32_t>(static_cast<uint8_t>(body[at+offset+i]))<<(8*i);return value;};
        assert(word(8,2)==8 && word(14,4)==b.air.endCrc && word(18,4)==b.air.packedOut.size() && word(22,4)==a.size() && word(26,2)==24);
        assert(body.substr(at+30,24)=="lookout_wardrive_007.csv" && body.substr(at+30+24,b.air.packedOut.size())==b.air.packedOut);
        assert(body.find(a)==std::string::npos && body.find("PK\x05\x06")!=std::string::npos);
        assert(slurp(drive(7,"Sightings.upl"))==mark(up::Service::Wigle,a.size()+tail.size(),1,1));
    }
    {
        // Packing that does not pay, and a board with no compressor: the recording goes as it is.
        card();Bench b;b.air.canPack=b.air.packGrows=true;
        assert(b.send().sentNow==1 && b.air.packs==1 && b.air.packFrees==1 && !b.run.tally().packed && bodyOf(b.air.seen[0]).find(a)!=std::string::npos);
        card();Bench none;
        assert(none.send().sentNow==1 && none.air.packs==0 && none.air.packFrees==0 && bodyOf(none.air.seen[0]).find("filename=\"lookout_wardrive_007.csv\"")!=std::string::npos);
    }
    {
        // Sent again after a passing fault, it is packed once and the same bytes go twice.
        card();Bench b;b.air.canPack=true;
        b.air.says=[&](const Exchange&,std::size_t nth) {return nth==0?Said{502,""}:Said{200,"{\"success\":true}"};};
        assert(b.send().sentNow==1 && b.air.seen.size()==2 && b.air.packs==1 && b.air.packFrees==1 && b.air.seen[0].bytes==b.air.seen[1].bytes);
    }
    std::printf("packed: a zip for WiGLE when it pays, the recording as it is when not\n");
}
} // namespace

int main() {
    keysFile();
    listing();
    sendAll();
    named();
    stops();
    answers();
    spells();
    parts();
    packed();
    std::printf("manager upload: a drive sent as a handheld sends one, on a made-up card and a made-up network\n");
    return 0;
}
