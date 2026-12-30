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
    bool canJoin=true,on=false,dropped=false,rec=false,canPack=false,packGrows=false,packStops=false;
    int joins=0,leaves=0,closes=0,packs=0,packFrees=0,locked=0;
    std::string joinedName,joinedPassword,fed,packedOut;uint32_t endRaw=0,endCrc=0;
    std::vector<Exchange> seen;std::size_t written=0;
    std::function<Said(const Exchange&,std::size_t)> says;      // What the far end answers to the nth request.
    std::function<bool(std::size_t)> opening;                   // Just before the nth connection: false, and it is not made.
    std::function<bool(std::size_t,std::size_t)> writing;       // After each write to the nth: false, and the connection breaks.
    bool cardIn=true;int inside=0,turns=0;uint32_t mounts=1;      // The card's gate, as the board's.
    bool cardEnter() override {assert(inside==0);if(!cardIn)return false;++inside;++turns;return true;}
    std::function<void()> leaving;                              // As each turn at the card ends.
    void cardLeave() override {assert(inside==1);--inside;if(leaving)leaving();}
    uint32_t cardGeneration() override {return mounts;}
    void lock() override {assert(locked==0);++locked;}
    void unlock() override {assert(locked==1);--locked;}
    uint32_t ms() override {return clock;}
    std::function<void(uint32_t)> waiting;
    void wait(uint32_t ms) override {waits.push_back(ms);clock+=ms;if(waiting)waiting(ms);}
    bool recording() override {return rec;}
    std::function<void()> feeding;                              // At each piece of a body fed to the packing.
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
    std::function<void()> closing;
    void close() override {++closes;if(closing)closing();}
    // A made-up packing, which is not deflate: every other byte, or with `packGrows` more than it was given.
    // What it makes goes to the run's store, as the board's compressor puts it: some at a time, whenever it likes.
    snd::PackedStore* store=nullptr;bool packRefuses=false,packWrong=false;
    bool packBegin(uint32_t,snd::PackedStore& to) override {if(!canPack)return false;++packs;heldMost=std::max(heldMost,++held);fed.clear();packedOut.clear();store=&to;return true;}
    int held=0,heldMost=0;                                      // Packings not let go yet: a board has room for one.
    bool give(const std::string& some) {packedOut+=some;return store->keep(some.data(),some.size());}
    bool packFeed(const uint8_t* bytes,std::size_t count) override {
        std::string some;
        for(std::size_t i=0;i<count;++i)if(packGrows || !((fed.size()+i)&1))some+=static_cast<char>(bytes[i]);
        fed.append(reinterpret_cast<const char*>(bytes),count);if(feeding)feeding();
        return give(some) && (!packStops || fed.size()<90000);  // `packStops`: it fails, most of the way through a body.
    }
    std::function<void()> ending;
    bool packEnd(uint32_t rawBytes,uint32_t crc) override {
        endRaw=rawBytes;endCrc=crc;
        if(ending)ending();
        if(!store->kept())return false;
        std::string back;
        for(const uint8_t* at=nullptr;back.size()<store->bytes();){const int n=store->read(static_cast<uint32_t>(back.size()),at);if(n<=0)return false;back.append(reinterpret_cast<const char*>(at),static_cast<std::size_t>(n));}
        assert(back==packedOut);                                // Read again as it was made, whatever the lengths it came in.
        return !packRefuses;
    }
    void packFree() override {++packFrees;--held;}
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
up::Marks marksOf(unsigned number,std::size_t size,std::size_t room=up::marksRoom) {std::string text(room,'\0');up::Marks marks;assert(snd::marksOf(root,number,static_cast<uint32_t>(size),&text[0],room,marks));return marks;}
// A file the card holds and will not open; and one it reads but takes no more into.
void shut(const std::string& path) {fs::permissions(path,fs::perms::none);}
void readOnly(const std::string& path) {fs::permissions(path,fs::perms::owner_read);}
void opened(const std::string& path) {fs::permissions(path,fs::perms::owner_read|fs::perms::owner_write);}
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
    assert(!marksOf(1000,three.size()).sent(up::Service::Wardrift,static_cast<uint32_t>(three.size())));
    std::string old;for(int i=0;i<200;++i)old+=mark(up::Service::Wardrift,999,1,1);
    spit(drive(0,"Sightings.upl"),old+mark(up::Service::Wigle,three.size(),1,1));
    assert(marksOf(1000,three.size()).sent(up::Service::Wigle,static_cast<uint32_t>(three.size())));
    const std::string line=mark(up::Service::WdgWars,three.size(),1,1,false,400);
    assert(snd::addMark(root,1000,line.data(),line.size()) && slurp(drive(0,"Sightings.upl"))==old+mark(up::Service::Wigle,three.size(),1,1)+line);
    assert(marksOf(1000,three.size()).refused(up::Service::WdgWars,static_cast<uint32_t>(three.size())));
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
        card();Bench b;spit(drive(0,"Sightings.upl"),mark(up::Service::Wardrift,1,1,1));readOnly(drive(0,"Sightings.upl"));
        const View v=b.send();
        assert(b.run.tally().notMarked==3 && b.run.tally().sent==6 && v.service[wardrift].due==1 && v.service[wardrift].sent==1);
    }
    // Marks that are there and will not be read are not "nothing sent yet": that drive is left for another run, still
    // counted as due, and the other goes. One that will not open, one that opens and will not read.
    for(const bool opens:{false,true}) {
        card();Bench b;const std::string marks=drive(0,"Sightings.upl");
        std::string all;for(const up::Service s:snd::order)all+=mark(s,a.size(),1,1);
        if(opens)fs::create_directories(marks);else {spit(marks,all);shut(marks);}
        const View v=b.send();
        assert(b.air.seen.size()==3 && bodyOf(b.air.seen[0])==c && v.sentNow==1 && v.askedNow==2 && b.run.tally().later==3 && b.run.tally().left==1 && v.service[wdg].due==1);
        // Read again, they say what they said.
        if(opens)fs::remove(marks);else opened(marks);
        if(opens)spit(marks,all);
        assert(!b.send().askedNow && b.air.seen.size()==3 && slurp(marks)==all);
    }
    {
        // It fails part of the way through a run: the service in hand has its body, and the two that had it before are not sent it.
        card();fs::remove_all(fs::path(drive(1)).parent_path());const std::string marks=drive(0,"Sightings.upl");
        spit(marks,mark(up::Service::Wigle,a.size(),1,1)+mark(up::Service::WdgWars,a.size(),1,1));
        Bench b;b.air.opening=[&](std::size_t){shut(marks);return true;};
        const View v=b.send();
        assert(b.air.seen.size()==1 && !v.sentNow && b.run.tally().notMarked==1 && b.run.tally().later==2);
        opened(marks);
    }
    // A mark cut short by power-off at any byte: what it was for goes once more, and the mark that follows holds.
    {
        const std::string before=mark(up::Service::Wardrift,a.size(),1,1)+mark(up::Service::Wigle,a.size(),1,1),last=mark(up::Service::WdgWars,a.size(),1,1);
        for(std::size_t kept=0;kept<=last.size();++kept) {
            card();fs::remove_all(fs::path(drive(1)).parent_path());spit(drive(0,"Sightings.upl"),before+last.substr(0,kept));
            Bench b;b.send();const std::size_t once=kept==last.size()?0:1;
            assert(b.air.seen.size()==once && !b.run.tally().notMarked);
            assert(!b.send().askedNow && b.air.seen.size()==once);
            if(once)assert(slurp(drive(0,"Sightings.upl"))==before+last.substr(0,kept)+(kept?"\n":"")+last);
        }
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
        assert(whole.mostMs==600000 && whole.answerMostMs==180000 && whole.restMs>=3*2500);   // Three visits back with the nodes.
        const snd::Aside& rule=brief;
        assert(rule.left(1000,1000)==25000 && rule.left(26000,1000)==0 && rule.left(90000,1000)==0 && rule.left(5,0xFFFFFFF0u)==25000-21);
        assert(rule.mayBegin(18000,1000) && !rule.mayBegin(18001,1000));
        // A body needs its own time too, and the longest there is can always begin in a spell just joined.
        assert(whole.needMs(0)==8000 && whole.needMs(5600000)==208000 && whole.needMs(up::bodyMostBytes)<whole.mostMs-whole.joinMostMs);
        assert(whole.mayBegin(393000,1000,5600000) && !whole.mayBegin(393001,1000,5600000));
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

// A long recording goes to every service in the same bodies, each the opening lines and whole rows.
void parts() {
    const std::string all=boardTop+rows(0,30);const uint32_t most=static_cast<uint32_t>(boardTop.size()+rows(0,12).size());
    // The cut, as upload_plan.h makes it, and a body of it as it should arrive.
    const auto cutOf=[](const std::string& text,uint32_t bytes) {
        std::vector<up::Cutter::Part> cut;up::Cutter c(bytes,100000);
        for(const char ch:text)if(c.feed(static_cast<uint8_t>(ch)))cut.push_back(c.part());
        if(c.finish())cut.push_back(c.part());
        return cut;
    };
    const auto cut=cutOf(all,most);assert(cut.size()==3);
    const auto piece=[&](unsigned part) {return boardTop+all.substr(cut[part-1].begin,cut[part-1].end-cut[part-1].begin);};
    const auto named=[&](const Exchange& e,unsigned part) {return e.bytes.find("lookout_wardrive_004_part"+std::to_string(part)+".csv")!=std::string::npos;};
    const auto card=[&](const std::string& marks="") {fresh();keysOnCard();recordDrive(4,all);if(!marks.empty())spit(drive(4,"Sightings.upl"),marks);};
    const std::vector<up::Service> three(std::begin(snd::order),std::end(snd::order));
    {
        // All three services, the same three bodies under the same names, a mark for each.
        card();Bench b;b.run.limits(most,100000);
        const View v=b.send();std::string marks;
        assert(b.air.seen.size()==9 && v.sentNow==1 && v.askedNow==1 && v.due()==0);
        for(std::size_t i=0;i<9;++i) {
            const auto part=static_cast<unsigned>(i%3+1);const Exchange& e=b.air.seen[i];
            assert(whole(e) && named(e,part) && bodyOf(e).find(piece(part))!=std::string::npos && bodyOf(e).size()<piece(part).size()+400);
            marks+=mark(three[i/3],all.size(),part,3);
        }
        assert(slurp(drive(4,"Sightings.upl"))==marks && b.run.tally().sent==9);
        assert(!b.send().askedNow && b.air.seen.size()==9);
    }
    {
        // Each service cut off after its first body: the next run sends the other two of each, the same bytes, and those alone.
        card();Bench b;b.run.limits(most,100000);
        b.air.says=[&](const Exchange& e,std::size_t){return named(e,1)?Said{200,"{\"ok\":true,\"success\":true}"}:Said{500,"{}"};};
        View v=b.send();
        assert(b.air.seen.size()==6 && v.sentNow==0 && b.run.tally().later==3 && v.service[wardrift].due==1 && v.service[wigle].due==1 && v.service[wdg].due==1);
        const std::vector<Exchange> before=b.air.seen;
        b.air.says=nullptr;v=b.send();
        assert(b.air.seen.size()==12 && v.sentNow==1 && !v.due());
        for(std::size_t s=0;s<3;++s) {
            assert(named(before[2*s],1) && b.air.seen[6+2*s].bytes==before[2*s+1].bytes);      // Part 2 again, to the byte, key and name too.
            assert(named(b.air.seen[6+2*s],2) && named(b.air.seen[7+2*s],3) && bodyOf(b.air.seen[7+2*s]).find(piece(3))!=std::string::npos);
        }
    }
    {
        // CANCEL inside the second body, and between two: the first is marked, and the next run takes up from there.
        for(const bool inside:{true,false}) {
            card();Bench b;b.run.limits(most,100000);
            if(inside)b.air.writing=[&](std::size_t nth,std::size_t){if(nth==1)b.run.cancel();return true;};
            else b.air.says=[&](const Exchange&,std::size_t){b.run.cancel();return Said{200,"{}"};};
            b.send();
            assert(b.air.seen.size()==(inside?2u:1u) && slurp(drive(4,"Sightings.upl"))==mark(up::Service::Wardrift,all.size(),1,3) && b.air.leaves==1);
            b.air.writing=nullptr;b.air.says=nullptr;const std::size_t had=b.air.seen.size();
            assert(b.send().sentNow==1 && b.air.seen.size()==had+8 && named(b.air.seen[had],2));
        }
        // A recording begun: the radio is wanted, and no further body of this one is sent.
        card();Bench b;b.run.limits(most,100000);b.air.opening=[&](std::size_t){b.air.rec=true;return true;};
        b.send();assert(b.air.seen.size()==1 && slurp(drive(4,"Sightings.upl"))==mark(up::Service::Wardrift,all.size(),1,3));
    }
    {
        // Marks from before: whole at WiGLE and refused whole by WDG Wars, neither sent again; one body of WarDrift's had.
        const std::string old=mark(up::Service::Wigle,all.size(),1,1)+mark(up::Service::WdgWars,all.size(),1,1,false,413)+mark(up::Service::Wardrift,all.size(),2,3);
        card(old);Bench b;b.run.limits(most,100000);
        const View v=b.send();
        assert(b.air.seen.size()==2 && named(b.air.seen[0],1) && named(b.air.seen[1],3) && v.service[wigle].sent==1 && v.service[wdg].refused==1 && v.service[wardrift].sent==1);
        for(const auto& e:b.air.seen)assert(e.host==up::wardriftHost);
        // More pieces than there are marks for: left, with nothing sent.
        card();Bench c;c.run.limits(static_cast<uint32_t>(boardTop.size()+rows(0,1).size()+20),100000);
        const std::string longOne=boardTop+rows(0,40);recordDrive(4,longOne);
        assert(!c.send().sentNow && c.air.seen.empty() && c.run.tally().later==3);
    }
    {
        // A recording of many reads is read through once in a run, for all three services, and again in the next.
        const std::string big=boardTop+rows(0,3000);const auto limit=static_cast<uint32_t>(big.size()/3+2000);
        const std::size_t through=big.size()/snd::ioBytes;assert(through>=15 && cutOf(big,limit).size()==3);
        fresh();keysOnCard();recordDrive(4,big);
        Bench b;b.run.limits(limit,100000);std::vector<int> turns;
        b.air.opening=[&](std::size_t){turns.push_back(b.air.turns);return true;};
        b.air.closing=[&]{turns.push_back(b.air.turns);};
        const int start=b.air.turns;assert(b.send().sentNow==1 && turns.size()==18);
        assert(turns[0]-start>=static_cast<int>(through));                                // Before the first body.
        for(std::size_t i=2;i<turns.size();i+=2)assert(turns[i]-turns[i-1]<10);           // Between any two: marks, and no reading through.
        // Two of the same length in one run: the second is not cut where the first was.
        std::string other=boardTop+rows(500,1);while(other.size()+rows(501,1).size()<=big.size())other+=rows(static_cast<int>(other.size()%60000),1);
        const std::size_t kept=other.size();other.append(big.size()-kept,'x');recordDrive(5,other);fs::remove(drive(4,"Sightings.upl"));
        const auto bigCut=cutOf(big,limit),otherCut=cutOf(other,limit);assert(otherCut[0].end!=bigCut[0].end);
        b.air.opening=nullptr;b.air.closing=nullptr;b.air.seen.clear();
        assert(b.send().sentNow==2 && b.air.seen.size()==3*(bigCut.size()+otherCut.size()));
        for(std::size_t i=0;i<3*otherCut.size();++i) {
            const auto& p=otherCut[i%otherCut.size()];
            assert(bodyOf(b.air.seen[3*bigCut.size()+i]).find(boardTop+other.substr(p.begin,p.end-p.begin))!=std::string::npos);
        }
        assert(kept<other.size() && b.air.seen.back().bytes.find("xxx")==std::string::npos);
    }
    {
        // The page's percent, over a recording in pieces that are packed, will not pack, or go plain: never backwards at one
        // service, half way only when half of the recording is, all of it at the end. PACKING is said while it packs.
        const std::string big=boardTop+rows(0,3000);const auto limit=static_cast<uint32_t>(big.size()/3+2000);
        for(const int how:{0,1,2}) {
            fresh();keysOnCard();recordDrive(4,big);
            Bench b;b.run.limits(limit,100000);b.air.canPack=how>0;b.air.packStops=how==2;
            int last[3]={-1,-1,-1};unsigned packing=0,steps[3]{};
            const auto look=[&] {
                const View v=b.run.view();if(v.to>=View::services)return;
                assert(v.percent>=last[v.to]);steps[v.to]+=v.percent!=last[v.to];last[v.to]=v.percent;
                if(v.phase==View::Packing){++packing;assert(v.to==wigle);}
            };
            b.air.feeding=look;b.air.writing=[&](std::size_t,std::size_t){look();return true;};
            b.air.opening=[&](std::size_t nth){look();if(how && nth%3==1)assert(last[b.run.view().to]>=30 && last[b.run.view().to]<=60);return true;};
            b.air.closing=look;
            // And one body of the plain ones has to go twice.
            if(!how)b.air.says=[&](const Exchange&,std::size_t nth){return nth==1?Said{503,""}:Said{200,"{\"ok\":true,\"success\":true}"};};
            assert(b.send().sentNow==1 && b.air.seen.size()==(how?9u:10u) && last[0]==100 && last[1]==100 && last[2]==100 && (packing>0)==(how>0));
            for(const unsigned s:steps)assert(s>=6);
            // Room for one packed piece at a time: each let go before the next.
            assert(b.air.packs==(how?3:0) && b.air.packFrees==b.air.packs && b.run.tally().packed==(how==1?3u:0u) && b.air.heldMost<=1);
        }
        // Taken up in a later run, the page goes on from what was had.
        fresh();keysOnCard();recordDrive(4,big);spit(drive(4,"Sightings.upl"),mark(up::Service::Wardrift,big.size(),1,3)+mark(up::Service::Wardrift,big.size(),2,3));
        Bench b;b.run.limits(limit,100000);std::vector<int> at;b.air.opening=[&](std::size_t){at.push_back(b.run.view().percent);return true;};
        assert(b.send().sentNow==1 && at.size()==7 && at[0]==60 && at[1]==0);
    }
    {
        // At the limits a board has: a recording over 30 MB, which WDG Wars was never sent, goes to it in bodies it takes.
        std::string big=boardTop;big.reserve(34u<<20);const std::string some=rows(0,2000);
        while(big.size()<=33000000)big+=some;
        fresh();keysOnCard("wifi_name=Desk Net\nwdgwars_key="+wdgKey+"\n");recordDrive(4,big);
        Bench b;assert(b.send().sentNow==1 && b.air.seen.size()==4);
        std::size_t sent=0;for(const auto& e:b.air.seen){assert(whole(e) && bodyOf(e).size()<up::bodyMostBytes+1024 && bodyOf(e).size()<up::wdgwarsMost);sent+=bodyOf(e).size();}
        assert(sent>big.size() && sent<big.size()+4*1024);
    }
    {
        // Another card put in while the second body is on its way, with another recording of the same number: no body is made
        // of both, nothing of the new one is cut or marked by the old one's length, and the next run sends it whole.
        const std::string old=boardTop+rows(0,3000);std::string other=boardTop+rows(0,4000);const auto limit=static_cast<uint32_t>(old.size()/3+2000);
        for(std::size_t at=0;(at=other.find("Made Up Net",at))!=std::string::npos;)other.replace(at,11,"Second Card");
        fresh();keysOnCard();recordDrive(4,old);
        Bench b;b.run.limits(limit,100000);bool swapped=false;
        b.air.writing=[&](std::size_t nth,std::size_t bytes) {
            if(nth==1 && bytes>40000 && !swapped){swapped=true;++b.air.mounts;fs::remove(drive(4,"Sightings.upl"));recordDrive(4,other);}
            return true;
        };
        const View v=b.send();
        assert(swapped && !v.sentNow && b.run.tally().sent==1 && b.air.seen.size()>=2 && !fs::exists(drive(4,"Sightings.upl")));
        for(const auto& e:b.air.seen)assert(e.bytes.find("Second Card")==std::string::npos);
        for(std::size_t i=1;i<b.air.seen.size();++i)assert(!whole(b.air.seen[i]));
        b.air.writing=nullptr;b.air.seen.clear();
        const auto otherCut=cutOf(other,limit);assert(b.send().sentNow==1 && b.air.seen.size()==3*otherCut.size());
        for(std::size_t i=0;i<b.air.seen.size();++i) {
            const auto& p=otherCut[i%otherCut.size()];assert(bodyOf(b.air.seen[i]).find(boardTop+other.substr(p.begin,p.end-p.begin))!=std::string::npos);
        }
        // The same card mounted again part of the way through a body is no such thing: it goes on, whole.
        fresh();keysOnCard();recordDrive(4,old);b.air.seen.clear();swapped=false;
        b.air.writing=[&](std::size_t nth,std::size_t bytes){if(!nth && bytes>40000 && !swapped){swapped=true;++b.air.mounts;}return true;};
        b.send();const auto first=cutOf(old,limit)[0];
        assert(swapped && whole(b.air.seen[0]) && bodyOf(b.air.seen[0])==boardTop+old.substr(first.begin,first.end-first.begin));
    }
    {
        // A damaged recording, a stretch in it longer than a body with no line end: whole to the two that take a file that
        // long, as before there were pieces, and not to WarDrift, which does not. Neither of the two is owed it afterwards.
        const std::string hurt=boardTop+rows(0,50)+std::string(up::bodyMostBytes+1000,'x')+"\n"+rows(50,50);
        fresh();keysOnCard();recordDrive(4,hurt);
        Bench b;View v=b.send();
        assert(b.air.seen.size()==2 && b.air.seen[0].host==up::wigleHost && b.air.seen[1].host==up::wdgwarsHost && b.run.tally().later==1);
        for(const auto& e:b.air.seen)assert(whole(e) && bodyOf(e).find(hurt)!=std::string::npos && e.bytes.find("lookout_wardrive_004.csv")!=std::string::npos);
        assert(slurp(drive(4,"Sightings.upl"))==mark(up::Service::Wigle,hurt.size(),1,1)+mark(up::Service::WdgWars,hurt.size(),1,1));
        assert(v.service[wardrift].due==1 && !v.service[wigle].due && !v.service[wdg].due);
        b.send();assert(b.air.seen.size()==2);
    }
    {
        // More bodies than a spell on the network holds: back with the nodes between two of them, none cut, all sent in the one run.
        card();Bench b;b.run.limits(most,100000);snd::Aside brief;brief.mostMs=25000;b.run.aside(brief);b.air.joinTakes=3000;b.air.answerTakes=6000;
        std::vector<View> seenAt;b.air.opening=[&](std::size_t){seenAt.push_back(b.run.view());return true;};
        const View v=b.send();const auto& t=b.run.tally();
        assert(v.sentNow==1 && t.sent==9 && !t.cut && !t.later && t.spells==3 && t.asideLongestMs<=25000 && b.air.leaves==3);
        for(std::size_t i=0;i<9;++i)assert(seenAt[i].state==View::Sending && seenAt[i].to==static_cast<uint8_t>(three[i/3]));
        // The time a body needs is by its length: with less than that left it waits for the next spell, and is not cut in this one.
        const std::string big=boardTop+rows(0,3000);fresh();keysOnCard("wifi_name=Desk Net\nwardrift_key="+wardriftKey+"\n");recordDrive(4,big);
        Bench c;c.run.limits(static_cast<uint32_t>(big.size()/3+2000),100000);c.run.aside(brief);c.air.writeTakes=1600;
        assert(c.send().sentNow==1 && c.run.tally().sent==3 && !c.run.tally().cut && c.run.tally().spells==3 && c.run.tally().asideLongestMs<=25000);
        // CANCEL while back with the nodes: the rest is left, and the network not joined again.
        card();Bench s;s.run.limits(most,100000);s.run.aside(brief);s.air.joinTakes=3000;s.air.answerTakes=9000;s.air.waiting=[&](uint32_t){s.run.cancel();};
        assert(!s.send().sentNow && s.air.joins==1 && slurp(drive(4,"Sightings.upl"))==mark(up::Service::Wardrift,all.size(),1,3)+mark(up::Service::Wardrift,all.size(),2,3));
    }
    std::printf("parts: the same bodies for every service, taken up where a run left off, read through once, the percent across them all\n");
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
    const std::string temp=on(snd::packedPath);
    // The file it is packed into is on the card only while it is wanted: there as each connection is made, gone after.
    {
        card();Bench b;b.air.canPack=true;std::vector<bool> there;
        b.air.opening=[&](std::size_t){there.push_back(fs::exists(temp));return true;};
        spit(temp,"left by a power cut");
        // Off the card before the mark is written: with little room left it would have had the mark's.
        b.air.leaving=[&]{assert(!fs::exists(drive(7,"Sightings.upl")) || !fs::exists(temp));};
        assert(b.send().sentNow==1 && there==std::vector<bool>{true} && !fs::exists(temp) && b.run.tally().packed==1);
        assert(b.air.held==0 && bodyOf(b.air.seen[0]).find(b.air.packedOut)!=std::string::npos && bodyOf(b.air.seen[0]).find("power cut")==std::string::npos);
    }
    // Longer than a page many times over, and not a round number of them.
    {
        fresh();keysOnCard("wifi_name=Desk Net\nwigle_name=AIDmadeup\nwigle_token="+wigleToken+"\n");
        const std::string big=boardTop+rows(0,4000);recordDrive(7,big);
        Bench b;b.air.canPack=true;
        assert(b.send().sentNow==1 && b.air.packedOut.size()>4*snd::ioBytes && b.air.packedOut.size()%snd::ioBytes);
        assert(whole(b.air.seen[0]) && bodyOf(b.air.seen[0]).find(b.air.packedOut)!=std::string::npos && !fs::exists(temp));
    }
    // It does not come out as it went in, or the card will not have the file: the recording goes as it is, whole.
    for(const int how:{0,1}) {
        card();Bench b;b.air.canPack=true;b.air.packRefuses=!how;
        if(how)fs::create_directory(temp);                      // A thing of that name which is no file: it cannot be opened.
        assert(b.send().sentNow==1 && !b.run.tally().packed && b.air.packs==b.air.packFrees && b.air.packs==(how?0:1));
        assert(whole(b.air.seen[0]) && bodyOf(b.air.seen[0]).find(a)!=std::string::npos && (how || !fs::exists(temp)));
        if(how)fs::remove(temp);
    }
    // CANCEL while it packs: nothing is sent, and the file is gone.
    {
        card();Bench b;b.air.canPack=true;b.air.feeding=[&]{b.run.cancel();};
        assert(b.send().sentNow==0 && b.air.seen.empty() && !fs::exists(temp) && b.air.held==0 && !fs::exists(drive(7,"Sightings.upl")));
    }
    // The card pulled as the packing ends, or another put in: nothing half read is sent, and nothing is marked.
    // On another card's mount a file of the same name is not this one: it is left alone.
    for(const bool swapped:{false,true}) {
        card();Bench b;b.air.canPack=true;
        b.air.ending=[&]{if(swapped){++b.air.mounts;spit(temp,"another card's");}else b.air.cardIn=false;};
        b.send();
        assert(!b.run.tally().packed && b.air.packs==1 && b.air.packFrees==1);
        if(swapped)assert(slurp(temp)=="another card's" && whole(b.air.seen.back()) && bodyOf(b.air.seen.back()).find(a)!=std::string::npos);
        else assert(!fs::exists(drive(7,"Sightings.upl")));
        fs::remove(temp);
    }
    // Pulled between the packing and the sending: the body is cut short, which is no answer, and nothing is marked.
    {
        card();recordDrive(7,boardTop+rows(0,4000));Bench b;b.air.canPack=true;b.air.opening=[&](std::size_t){b.air.cardIn=false;return true;};
        b.send();
        assert(!b.run.tally().sent && !b.run.tally().packed && !fs::exists(drive(7,"Sightings.upl")));
        for(const auto& e:b.air.seen)assert(!whole(e));
        fs::remove(temp);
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
