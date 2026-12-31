// The holder's own watch names (src/own_watch.h): the file as Notepad and TextEdit write it, what is taken and what
// is counted as not read, when a card is looked at, what SETTINGS says; and then the pages with such a list: who has
// the bar, the switches, MINE, DETAILS, a saved drive, and one board telling another. Made-up names and addresses.
#include "device_tracker.h"
#include "drive_route.h"
#include "lookout_app.h"
#include "network_tracker.h"
#include "own_watch.h"
#include "told_alerts.h"
#include "skateboard/core/client_link.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>
using namespace lookout::ownwatch;
namespace recon=lookout::recon;namespace nl=skateboard::core::nodelink;namespace told=lookout::told;
using lookout::NetworkTracker;using S=NetworkTracker::Sighting;using D=lookout::DeviceTracker::Sighting;using A=lookout::AlertsApp;
using skateboard::core::OwnHeard;
namespace {
Counts parse(OwnWatch& own,const std::string& text,std::size_t piece=100000) {
    OwnWatch::List* const to=own.spare();assert(to);
    Parser parser(*to);
    for(std::size_t at=0;at<text.size();at+=piece)parser.take(text.data()+at,std::min(piece,text.size()-at));
    const Counts counts=parser.end();own.use();return counts;
}
bool wifi(const OwnWatch& own,const char* name) {return own.name(OwnEntry::Wifi,name);}
bool ble(const OwnWatch& own,const char* name) {return own.name(OwnEntry::Ble,name);}
void write(const std::string& path,const std::string& text) {
    std::FILE* f=std::fopen(path.c_str(),"wb");assert(f && std::fwrite(text.data(),1,text.size(),f)==text.size());std::fclose(f);
}
std::string value(const Shown& s) {char text[20];s.value(text,sizeof text);return text;}
std::string hint(const Shown& s) {char text[28];s.hint(text,sizeof text);return text;}

// --- One board at the desk.
const recon::WatchEntry makers[]={{{0x02,0x00,0x5E},"MADE UP CAM"},{{0x02,0x00,0x5F},"MADE UP CAR"},{{0x02,0x00,0x5D},"SAMSARA"},{{0x02,0x00,0x5C},"MOTIVE"}};
const recon::NameWatchEntry names[]={{"BENCH MED","MADE UP MED",recon::watchWarn}};
const uint8_t families[]={lookout::family::Cameras,lookout::family::Vehicles,lookout::family::Vehicles,lookout::family::Vehicles,lookout::family::Other};
S network(unsigned n,const char* name,int signal,uint8_t third=0x70) {return S{{0x02,0x00,third,0,0,static_cast<uint8_t>(n)},name,6,20,1,static_cast<int8_t>(signal)};}
struct Board {
    OwnWatch own;recon::Watchlist list{makers,4,nullptr,0,names,1};lookout::airalert::Findings air;
    NetworkTracker networks;lookout::DeviceTracker devices;lookout::ProbeTracker probes;skateboard::core::ClientTracker clients;skateboard::Input input;lookout::LookoutApp* app=nullptr;
    std::vector<nl::Alert> saidOn;std::vector<std::string> bars;uint32_t seen=0;
    explicit Board(const char* file,bool hasOwn=true) {
        if(hasOwn){list.own=&own;parse(own,file);}
        networks.watch(&list);devices.watch(&list);probes.watch(&list);networks.alertAgainAfter(2);
        lookout::LookoutFeeds feeds{};feeds.watchlist=&list;feeds.networks=&networks.store();feeds.networkPins=&networks.pins();
        feeds.devices=&devices.store();feeds.devicePins=&devices.pins();feeds.probes=&probes.store();feeds.families=families;feeds.familyCount=5;feeds.clients=&clients.store();feeds.air=&air;
        app=new lookout::LookoutApp(input,{480,320},feeds);assert(app->valid());
        lookout::LookoutApp::Power power{};power.battery=100;power.external=true;app->power(power,100);app->tick(100);
        app->onTold([](void* self,const nl::Alert& a){static_cast<Board*>(self)->saidOn.push_back(a);},this);
    }
    ~Board() {delete app;}
    // What has the bar, one of his that is under the line too; and how many of his are not in it but up.
    std::string front() const {const auto n=app->inFront();return n.title[0]?std::string(n.title)+"|"+n.message:"";}
    unsigned up() const {return static_cast<unsigned>(app->notices().size()) + (app->notices().empty() && app->alertShowing());}
    // Whose bar is in front, since two of MY LIST read alike: the number its row has in the table.
    template<class Tracker> bool isFront(const Tracker& tracker,const uint8_t address[6],uint32_t space) const {
        const auto lease=tracker.store().acquire();
        for(std::size_t i=0;lease && i<lease->count;++i)if(!std::memcmp(addressOf(lease->rows[i]),address,6))return app->inFront().tag==(lease->rows[i].id|space);
        return false;
    }
    static const uint8_t* addressOf(const recon::NetworkRow& r) {return r.bssid;}
    static const uint8_t* addressOf(const recon::DeviceRow& r) {return r.address;}
    std::string bar() const {return app->bannerShown()?app->bannerSays():"-";}                                       // What is on the glass, a mapped reader's too.
    void hear(uint32_t ms,const std::vector<S>& heard) {assert(networks.pass(heard.data(),heard.size(),ms));tick(ms);}
    // A device by its two ways: joined to a network, on channel 6, and asking for one.
    void device(uint32_t ms,const D& heard,bool joined,bool asks) {
        D link=heard;link.name="0200700000A1";link.service=6;
        assert(clients.pass(&link,joined,ms) && probes.pass(&heard,asks,ms));tick(ms);
    }
    // Nothing more heard: until this bar is up, and when that was. 0: not within two minutes.
    uint32_t until(const char* bar,uint32_t from) {for(uint32_t ms=from;ms<from+120000;ms+=250){tick(ms);if(front()==bar)return ms;}return 0;}
    void tick(uint32_t ms) {
        app->tick(ms);
        if(const auto n=app->inFront();n.tag!=seen){seen=n.tag;if(seen)bars.push_back(front());}
    }
};
std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
}
int main() {
    static OwnWatch own;
    {   // The four lines the guide shows, as each editor saves them, in pieces of any size: one list, one code.
        const std::string plain="# my list\nwifi=Smith Family 5G\nwifi=CPD-*\n\nble=Joe's AirPods\naddress=AA:BB:CC\n";
        std::string windows="\xEF\xBB\xBF";for(char c:plain){if(c=='\n')windows+='\r';windows+=c;}
        std::string old=plain;for(char& c:old)if(c=='\n')c='\r';
        const std::string loose="  WiFi =  Smith Family 5G \t\nWIFI= cpd-*\n\t# a comment, = and all\nble = JOE\xE2\x80\x99S AIRPODS\naddress = aa-bb-cc",other="address=AABBCC\nwifi=CPD-*\nble=Joe's AirPods\nwifi=smith family 5g\nWIFI=Smith Family 5G";
        uint16_t code=0;
        for(const std::string& text:{plain,windows,old,loose,other})for(const std::size_t piece:{1,7,256}) {
            const Counts c=parse(own,text,piece);
            assert(c.entries==4 && !c.unread && !c.over && !c.longer && c.code && (!code || c.code==code));code=c.code;
            assert(wifi(own,"SMITH family 5g") && !wifi(own,"Smith Family") && !wifi(own,"Smith Family 5G_EXT") && wifi(own,"cpd-77") && !wifi(own,"CPD"));
            assert(ble(own,"Joe\xE2\x80\x99s AirPods") && ble(own,"joe's airpods") && !ble(own,"Joe's AirPods Pro") && !ble(own,"CPD-1") && !wifi(own,"Joe's AirPods"));
            const uint8_t near[6]={0xAA,0xBB,0xCC,1,2,3},far[6]={0xAA,0xBB,0xCD,1,2,3};assert(own.address(near) && !own.address(far));
        }
        assert(parse(own,"wifi=CPD-*\nwifi=Smith Family 5G\nble=Joe's AirPods\naddress=AA:BB:CD").code!=code);
        assert(parse(own,"wifi=CPD-\nwifi=Smith Family 5G\nble=Joe's AirPods\naddress=AA:BB:CC").code!=code && !wifi(own,"CPD-1"));   // Without its star.
    }
    {   // A line that cannot be read is counted, each one, and the rest stand.
        for(const char* bad:{"Smith Family 5G","wifi","wifi=","wifi=   ","wifi=*","wifi=AB*","ble=A*","name=Joe","wi-fi=Home","=Home","address=AA:BB","address=AA:BB:C","address=AA:BB:CC:",
                             "address=AA:BB-CC","address=AABBCCD","address=AA:BB:CC*","address=AA:BB:CC:DD:EE:FF:00","address=GG:BB:CC","wifi=A name of thirty-three characters",
                             "ble=Joe\x92s AirPods","wifi=half a letter \xE2\x80","wifi=a\tb"}) {
            const Counts c=parse(own,std::string("wifi=Home\n")+bad+"\nble=Pen\n");
            if(c.entries!=2 || c.unread!=1)std::printf("taken: %s\n",bad);
            assert(c.entries==2 && c.unread==1 && wifi(own,"home") && ble(own,"pen"));
        }
        for(const char* good:{"wifi=AB","wifi=ABC*","wifi=a=b","wifi=#1 Dad","wifi=A name of thirty-two characters","ble=x","address=AA:BB:CC:DD:EE:FF","address=aabbccdd","wifi=Caf\xC3\xA9"})
            assert(parse(own,good).entries==1 && !parse(own,good).unread);
        assert(parse(own,"wifi=a=b").entries==1 && wifi(own,"A=B"));
        assert(parse(own,std::string("wifi=")+std::string(200,'x')+"\n#"+std::string(200,'-')+"\nwifi=Home").unread==1 && wifi(own,"Home"));
        // The other coding Notepad offers has a zero beside every letter: nothing is taken for a name, and it is said.
        std::string wide="\xFF\xFE";for(char c:std::string("wifi=Home\r\nble=Pen\r\n")){wide+=c;wide+='\0';}
        const Counts c=parse(own,wide);assert(!c.entries && c.unread>=2 && !own.sum());
    }
    {   // No more than there is room for: what is past it is counted.
        std::string many;for(int i=0;i<36;++i)many+="wifi=Network "+std::to_string(100+i)+"\n";
        Counts c=parse(own,many+"nonsense\nwifi=network 100\n");
        assert(c.entries==32 && c.over==4 && c.unread==1 && wifi(own,"Network 131") && !wifi(own,"Network 132"));
        // A file that is exactly as much as is read, and one a byte longer: its last line is not taken for whole.
        const std::string head="wifi=First\n#",tail="\nwifi=The last one";
        const std::string full=head+std::string(fileMost-head.size()-tail.size(),'-')+tail;assert(full.size()==fileMost);
        c=parse(own,full,256);assert(c.entries==2 && !c.longer && wifi(own,"The last one"));
        c=parse(own,full+"X",256);assert(c.entries==1 && c.longer && !wifi(own,"The last one") && wifi(own,"First"));
    }
    {   // The card: looked at once for each mount, and what a look leaves.
        char folder[]="build/own-watch-XXXXXX";assert(mkdtemp(folder));
        const std::string path=std::string(folder)+"/lookout_watch.txt";
        static OwnWatch list;FromCard card;
        card.begin(nullptr);assert(!card.step(true,1,0,path.c_str(),0) && value(card.shown())=="NO MEMORY" && card.shown().wrong());
        card.begin(&list);
        assert(!card.step(false,0,0,path.c_str(),0) && value(card.shown())=="NO CARD" && card.shown().wrong() && !list.sum());
        write(path,"wifi=Home\nwifi=Work\nwhat\n");
        assert(card.step(true,1,0,path.c_str(),1000) && card.last()==Look::Read && list.sum() && wifi(list,"work"));
        assert(value(card.shown()).rfind("2, CODE ",0)==0 && hint(card.shown())=="1 LINE NOT READ" && card.shown().wrong());
        for(uint32_t t=1000;t<60000;t+=500)assert(!card.step(true,1,0,path.c_str(),t));                       // Once.
        const uint32_t sum=list.sum();const Shown was=card.shown();
        assert(!card.step(false,1,0,path.c_str(),60000) && card.shown()==was && list.sum()==sum);              // Card out: kept.
        write(path,"wifi=Work\nwifi=Home\n");
        assert(card.step(true,2,0,path.c_str(),61000) && list.sum()==sum && !card.shown().wrong() && hint(card.shown())=="NAMES YOU PUT ON THE CARD");
        write(path,"wifi=Work\n");
        assert(!card.step(true,2,0,path.c_str(),70000) && card.step(true,2,1,path.c_str(),70500) && !wifi(list,"home"));   // The cable put it there.
        // A card that will not read keeps the list, is tried again a few times, and is then left alone.
        const std::string shut=std::string(folder)+"/lookout_watch.txt/on";                                       // Not "no such file": a file is no folder.
        unsigned looks=0;for(uint32_t t=80000;t<120000;t+=100)looks+=card.step(true,3,1,shut.c_str(),t);
        assert(looks==FromCard::tries && card.last()==Look::Failed && wifi(list,"work") && hint(card.shown())=="CARD NOT READ, LIST KEPT" && card.shown().wrong());
        mkdir((std::string(folder)+"/dir").c_str(),0777);                                                       // Opened, and then not read.
        assert(card.step(true,4,1,(std::string(folder)+"/dir").c_str(),130000) && card.last()==Look::Failed && wifi(list,"work"));
        assert(card.step(true,4,1,path.c_str(),133000) && !card.shown().wrong());                              // The next try did it.
        // No such file: the list is empty.
        unlink(path.c_str());
        assert(card.step(true,5,1,path.c_str(),140000) && card.last()==Look::NoFile && !list.sum() && !wifi(list,"work") && value(card.shown())=="NO FILE" && !card.shown().wrong());
        FromCard first;static OwnWatch none;first.begin(&none);
        for(uint32_t t=0;t<20000;t+=100)first.step(true,1,0,(std::string(folder)+"/dir").c_str(),t);
        assert(value(first.shown())=="NOT READ" && first.shown().wrong());
        rmdir((std::string(folder)+"/dir").c_str());rmdir(folder);
    }
    {   // Every word fits the row it is for.
        for(int state=Shown::NoMemory;state<=Shown::Failed;++state)for(const bool kept:{false,true})for(const uint16_t bad:{0,1,999})for(const uint16_t over:{0,2,999})for(const bool longer:{false,true}) {
            const Shown s{static_cast<uint8_t>(state),kept,{32,bad,over,0xFFFF,longer}};
            char small[64];s.hint(small,sizeof small);assert(std::strlen(small)<28 && hint(s)==small);
            s.value(small,sizeof small);assert(std::strlen(small)<20 && value(s)==small);
        }
    }
    {   // A file too long says what else is wrong with the part that was read: nothing goes unsaid.
        const auto says=[](uint16_t bad,uint16_t over){return hint(Shown{Shown::There,false,{32,bad,over,0x4F2A,true}});};
        assert(says(0,0)=="TOO LONG, READ IN PART" && says(2,0)=="TOO LONG, 2 NOT READ" && says(0,3)=="TOO LONG, 3 OVER 32" && says(2,3)=="TOO LONG, 2 BAD, 3 OVER");
        const Counts c=parse(own,"wifi=Home\nwhat\nble=\n#"+std::string(fileMost,'-'),256);
        assert(c.longer && c.unread==2 && hint(Shown{Shown::There,false,c})=="TOO LONG, 2 NOT READ");
    }
    {   // Told as MY LIST, a HIGH, with his word for why; whatever the family switches say; not when it is his own.
        auto* b=new Board("wifi=Smith Family 5G\naddress=02:00:5F:00:00:07");
        S home=network(1,"Smith Family 5G",-60);
        assert(b->networks.pass(&home,1,1000));b->tick(1000);
        assert(b->bars==std::vector<std::string>{"MY LIST|HIGH ALERT"} && b->app->alertsTold()==1 && b->app->alertsNow()==1);
        assert(b->saidOn.size()==1 && b->saidOn[0].entry==0xFFFF && b->saidOn[0].level==told::HisLevel && !b->saidOn[0].marks);
        b->app->perform(lookout::LookoutApp::BarAlerts);
        assert(!std::strcmp(b->app->alerts().listModel().rows[0].label,"MY LIST"));
        b->app->perform(lookout::SectionApp::RowBase);b->app->perform(b->app->alerts().cardModel().footer[0].action);
        assert(field(b->app->alerts(),"MATCHED")=="MY LIST");
        assert(!std::strcmp(lookout::thingFor("",skateboard::core::OwnWatch::label).says,"SOMETHING YOU ASKED IT TO WATCH FOR"));
        // VEHICLES off: the maker's others are quiet, and the one he listed is told.
        auto set=b->app->settings().values();set.vehicles=false;b->app->loadSettings(set);
        const S cars[]={network(7,"",-50,0x5F),network(8,"",-40,0x5F)};
        b->hear(7000,{cars[0],cars[1]});assert(b->app->alertsTold()==2 && b->app->alertsNow()==2);
        for(uint32_t t=8000;t<12000;t+=250)b->tick(t);                                                           // The first one's bar has its ten seconds.
        assert(b->bars.size()==2 && b->bars[1]=="MY LIST|HIGH ALERT");
        b->app->alerts().mine().add(home.bssid);
        for(const uint32_t at:{140000u,150000u}){assert(b->networks.pass(&home,1,at));b->tick(at);}
        assert(b->app->alertsTold()==2);
        delete b;
    }
    // A bar of Lookout's own list, HIGH or MED, never waits behind one of his and is never dropped for one, whatever way it comes.
    {   // Of one table: Lookout's own has the bar, a medium too, however new his is; his sounds at once and its bar comes after.
        for(const bool medium:{false,true}) {
            auto* b=new Board("wifi=Smith Family 5G");const char* first=medium?"MADE UP MED|MED ALERT":"MADE UP CAM|HIGH ALERT";
            b->hear(1000,{medium?network(9,"BENCH MED",-80):network(9,"",-80,0x5E),network(1,"Smith Family 5G",-40)});
            assert(b->front()==first && b->app->alertsNow()==2 && b->saidOn.size()==2 && b->app->alertsTold()==(medium?1u:2u));
            const uint32_t his=b->until("MY LIST|HIGH ALERT",1250);
            assert(his==(medium?5250u:11250u) && b->app->alertsTold()==(medium?1u:2u) && b->up()==1);
            delete b;
        }
    }
    {   // His by Wi-Fi and Lookout's by Bluetooth in one turn, his table looked at first.
        auto* b=new Board("wifi=Smith Family 5G");const S home=network(1,"Smith Family 5G",-40);
        const D cam{{0x02,0x00,0x5E,0,0,9},"",false,recon::noCompany,-70};
        assert(b->networks.pass(&home,1,1000) && b->devices.pass(&cam,1,1000));b->tick(1000);
        assert(b->front()=="MADE UP CAM|HIGH ALERT" && b->until("MY LIST|HIGH ALERT",1250)==11250);
        delete b;
    }
    // A star that meets a street of networks, and then one of Lookout's own: up in that same turn, by every way one comes.
    struct Street {unsigned count;uint32_t every;};
    for(const Street street:{Street{1,3000},{6,3000},{12,3000},{12,6500},{20,6500}})for(int way=0;way<5;++way) {
        auto* b=new Board("wifi=CPD-*");uint32_t ms=1000;
        for(unsigned n=1;n<=street.count;++n,ms+=street.every){b->hear(ms,{network(n,"CPD-UNIT",-50)});for(uint32_t t=ms+250;t<ms+street.every;t+=250)b->tick(t);}
        assert(b->front()=="MY LIST|HIGH ALERT" && b->up()==1);
        const char* bar="MADE UP CAM|HIGH ALERT";
        if(way==0)b->hear(ms,{network(99,"",-70,0x5E)});
        else if(way==1){b->hear(ms,{network(99,"BENCH MED",-70)});bar="MADE UP MED|MED ALERT";}
        else if(way==2){const D cam{{0x02,0x00,0x5E,0,0,9},"",false,recon::noCompany,-70};assert(b->devices.pass(&cam,1,ms));b->tick(ms);}
        else if(way==3) {
            nl::Alert a;a.number=1;a.level=nl::AlertHigh;a.radio=nl::AlertWifi;a.entry=1;const S cam=network(99,"",-70,0x5E);std::memcpy(a.address,cam.bssid,6);
            assert(b->app->managerTold(a,b->app->listSum(),ms));
        } else {for(uint32_t t=ms;t<ms+3000;t+=500)b->air.handedBeacon(-60,6,t,t);b->tick(ms+3000);bar="PWNAGOTCHI|MED ALERT";}
        if(b->front()!=bar)std::printf("street of %u, way %d: %s\n",street.count,way,b->front().c_str());
        assert(b->front()==bar && !b->app->notices().dropped());
        delete b;
    }
    {   // One of his told by the manager waits as well, and the queue is Lookout's: eight cameras in a row lose none to it.
        auto* b=new Board("wifi=CPD-*");
        nl::Alert a;a.number=1;a.level=nl::AlertHigh;a.radio=nl::AlertWifi;a.entry=0xFFFF;a.address[0]=2;a.address[5]=77;
        b->hear(1000,{network(1,"CPD-1",-50)});assert(b->front()=="MY LIST|HIGH ALERT");
        for(unsigned n=0;n<8;++n) {
            b->hear(1250+n*250,{network(100+n,"",-70,0x5E),network(2+n,"CPD-2",-50)});
            if(n==3)assert(b->app->managerTold(a,0,2000));
            assert(b->up()==n+1 && b->front()=="MADE UP CAM|HIGH ALERT" && !b->app->notices().dropped());
        }
        assert(b->until("MY LIST|HIGH ALERT",3250)==83250);
        delete b;
    }
    // A truck that stayed waits for other bars, and not for his, however long his has been up.
    for(uint32_t his=1;his<=4;++his) {
        auto* b=new Board("wifi=CPD-*");const uint32_t stays=1000+lookout::trucks::stayMinutes*60000u;
        for(uint32_t ms=1000;ms<stays;ms+=3000) {
            std::vector<S> heard{network(1,"",-60,0x5D)};if(ms==stays-his*3000)heard.push_back(network(2,"CPD-1",-50));
            b->hear(ms,heard);
        }
        assert(b->front()=="MY LIST|HIGH ALERT");
        b->hear(stays,{network(1,"",-60,0x5D)});assert(b->front()=="SAMSARA|NEAR AGAIN" && b->up()==1);
        delete b;
    }
    {   // One of his that waits is not told once it is acknowledged, made his own, or TELL ME says nothing aloud.
        for(int how=0;how<3;++how) {
            auto* b=new Board("wifi=Smith Family 5G");const S home=network(1,"Smith Family 5G",-40);
            b->hear(1000,{network(9,"",-80,0x5E),home});
            if(how==0)b->app->perform(lookout::LookoutApp::HomeAck);
            else if(how==1)b->app->alerts().mine().add(home.bssid);
            else {auto set=b->app->settings().values();set.alertMinimum=2;b->app->loadSettings(set);}
            if(how==1)b->hear(1250,{home});
            assert(!b->until("MY LIST|HIGH ALERT",1500));
            delete b;
        }
    }
    {   // A mapped reader and one of his: his bar is heard, and lies over a mapped one, not by being counted but by being up.
        const S home=network(1,"Smith Family 5G",-40),cam=network(9,"",-80,0x5E);
        const auto away=[](Board* b){b->app->perform(lookout::LookoutApp::BarNearby);return b;};                      // Home says the alert itself, and has no bar for it.
        auto* b=away(new Board("wifi=Smith Family 5G"));b->hear(1000,{cam,home});
        assert(b->until("MY LIST|HIGH ALERT",1250)==11250);                                                           // It waited; counted ten seconds ago.
        b->app->mappedAhead(false,false,true);b->hear(11500,{cam,home});assert(b->bar()=="HIGH ALERT" && !b->app->mappedShown() && b->app->mappedTones()==1);
        delete b;
        // Over a mapped one that keeps a plain notice waiting, his is up for that time alone: then the notice as ever, then his again.
        b=away(new Board("wifi=Smith Family 5G"));b->tick(900);b->app->tell("CARD","TIDY");b->app->mappedAhead(false,false,true);b->tick(1000);
        b->hear(1500,{home});assert(b->app->alertsTold()==1 && b->bar()=="HIGH ALERT" && !b->app->mappedShown());
        b->tick(4800);assert(b->bar()=="HIGH ALERT");b->tick(5000);assert(b->bar()=="TIDY");b->tick(8900);assert(b->bar()=="TIDY");
        for(uint32_t ms=9000;ms<=9500;ms+=250)b->tick(ms);assert(b->front()=="MY LIST|HIGH ALERT" && b->bar()=="HIGH ALERT");
        delete b;
        // And told while his is up, the mapped one still holds a plain notice back, so that a camera after it is up at once, as with no list.
        for(const char* listed:{"","wifi=Smith Family 5G"}) {
            b=away(new Board(listed));b->hear(1000,{home});b->tick(2000);b->app->mappedAhead(false,false,true);b->tick(2250);b->app->tell("CARD","TIDY");b->tick(2500);
            assert(b->bar()==(*listed?"HIGH ALERT":"AHEAD"));b->hear(4000,{home,cam});assert(b->front()=="MADE UP CAM|HIGH ALERT");
            delete b;
        }
        // With nothing before it, his is up at once, over the mapped one.
        b=away(new Board("wifi=Smith Family 5G"));b->app->mappedAhead(false,false,true);b->tick(900);assert(b->bar()=="AHEAD");
        b->hear(1000,{home});assert(b->front()=="MY LIST|HIGH ALERT" && b->bar()=="HIGH ALERT" && !b->app->mappedShown());
        delete b;
    }
    // A thing on Lookout's own list and on his: MY LIST in words, and the place it has without his. In a street of his it is up in that
    // turn, for ten seconds, or four for a medium, whatever of his is heard meanwhile, and a medium after it waits behind it.
    // By Wi-Fi, Bluetooth and what asks.
    for(const char* listed:{"wifi=CPD-*\naddress=02:00:5E","wifi=CPD-*\nble=Joe*\nwifi=BENCH MED\naddress=02:00:5E:00:00:63"})for(int way=0;way<4;++way) {
        auto* b=new Board(listed);uint32_t ms=1000;const uint8_t cam[6]={0x02,0x00,0x5E,0,0,99},med[6]={0x02,0x00,0x70,0,0,99};
        const auto street=[&](uint32_t at){std::vector<S> all;for(unsigned n=1;n<=(at-1000)/3000+1;++n)all.push_back(network(n,"CPD-UNIT",-50));b->hear(at,all);};
        for(;ms<13000;ms+=250)if(ms%3000==1000)street(ms);else b->tick(ms);
        assert(b->front()=="MY LIST|HIGH ALERT" && b->up()==1);
        const auto up=[&] {
            return way==0?b->isFront(b->networks,cam,0):way==1?b->isFront(b->devices,cam,0x80000000u):way==2?b->isFront(b->probes,cam,0x40000000u):b->isFront(b->networks,med,0);
        };
        const uint32_t from=ms;
        if(way==0)b->hear(ms,{network(99,"",-70,0x5E)});
        else if(way==3)b->hear(ms,{network(99,"BENCH MED",-70)});
        else {const D d{{0x02,0x00,0x5E,0,0,99},way==1?"Joe's pen":"",false,recon::noCompany,-70};assert(way==1?b->devices.pass(&d,1,ms):b->probes.pass(&d,1,ms));b->tick(ms);}
        if(way==3 && std::strstr(listed,"BENCH")==nullptr){assert(b->front()=="MADE UP MED|MED ALERT");delete b;continue;}   // Not on his: as ever.
        assert(b->front()=="MY LIST|HIGH ALERT" && up());
        const D medium{{0x52,0,0,0,0,7},"BENCH MED",true,recon::noCompany,-60};                                            // Of Lookout's alone in the first list, a second after.
        for(ms+=250;ms<from+(way==3?4000u:10000u);ms+=250) {                                                                 // A medium's time is a medium's.
            if(ms%3000==1000)street(ms);
            else {if(ms==from+1000)assert(b->probes.pass(&medium,1,ms));b->tick(ms);}
            assert(b->front()=="MY LIST|HIGH ALERT" && up());
        }
        b->tick(ms);assert(!up() && b->front()==(std::strstr(listed,"BENCH")?"MY LIST|HIGH ALERT":"MADE UP MED|MED ALERT") && !b->app->notices().dropped());
        delete b;
    }
    {   // At the level Lookout gives it: a medium of both lists leaves the bar to a camera of the same table, and comes after as his do.
        auto* b=new Board("wifi=BENCH MED");const uint8_t med[6]={0x02,0x00,0x70,0,0,2};
        b->app->tell("CARD","TIDY");b->hear(1000,{network(1,"",-80,0x5E),network(2,"BENCH MED",-40)});
        assert(b->up()==2 && b->until("MADE UP CAM|HIGH ALERT",1250) && b->until("MY LIST|HIGH ALERT",7000) && b->isFront(b->networks,med,0));
        delete b;
        // What Lookout would not tell now has his place alone: its kind switched off, or a medium with TELL ME at HIGH.
        for(const bool medium:{false,true}) {
            b=new Board("wifi=BENCH MED\naddress=02:00:5F");auto set=b->app->settings().values();if(medium)set.alertMinimum=1;else set.vehicles=false;b->app->loadSettings(set);
            b->app->tell("CARD","TIDY");b->tick(900);
            b->hear(1000,{medium?network(1,"BENCH MED",-60):network(1,"",-60,0x5F)});
            assert(b->up()==1 && b->front()=="CARD|TIDY" && b->app->alertsTold()==1 && b->until("MY LIST|HIGH ALERT",1250));
            delete b;
        }
    }
    {   // A truck of both lists: the first of ten minutes has a truck's bar, which a camera's still takes down; the next has his place.
        auto* b=new Board("address=02:00:5D\nwifi=CPD-*");const uint8_t one[6]={0x02,0x00,0x5D,0,0,1};
        b->hear(1000,{network(9,"CPD-1",-50)});b->hear(2000,{network(1,"",-60,0x5D)});assert(b->front()=="MY LIST|HIGH ALERT" && b->isFront(b->networks,one,0));
        b->hear(3000,{network(2,"",-60,0x5D),network(10,"CPD-2",-50)});assert(b->isFront(b->networks,one,0) && b->up()==1);
        b->hear(4000,{network(3,"",-60,0x5E)});assert(b->front()=="MADE UP CAM|HIGH ALERT" && b->up()==1);
        delete b;
        // Beside another of the maker's in one table, the newest has the pack's one bar, as with no list: his, or the other's and his comes after.
        for(const bool first:{false,true}) {
            b=new Board("address=02:00:5D:00:00:01");const S his=network(1,"",-60,0x5D),other=network(2,"",-60,0x5D);
            b->hear(1000,first?std::vector<S>{his,other}:std::vector<S>{other,his});
            assert(b->front()==(first?"SAMSARA|HIGH ALERT":"MY LIST|HIGH ALERT") && b->up()==1 && b->app->alertsTold()==1);
            if(first)assert(b->until("MY LIST|HIGH ALERT",1250)==11250);
            assert(b->isFront(b->networks,one,0));
            delete b;
        }
    }
    {   // In ALERTS his truck has its own line, and the maker's line counts the others.
        auto* b=new Board("address=02:00:5D:00:00:01");
        b->hear(1000,{network(1,"",-60,0x5D),network(2,"",-60,0x5D),network(3,"",-60,0x5D)});unsigned own=0,pack=0;
        for(std::size_t i=0;const auto* row=b->app->alerts().listed(i);++i){if(!std::strcmp(row->why,"MY LIST"))++own;else pack+=row->together;}
        assert(own==1 && pack==2);
        delete b;
    }
    // Plain notices that come while a bar of his is up: the line is as it would be with no list, tick for tick, so a camera's after them
    // comes no later and none of them is lost for it, of more than there is room for either. His is up in between and never has one behind it.
    for(const unsigned plain:{1u,2u,3u,6u,12u})for(const uint32_t every:{250u,1000u,5000u})for(const uint32_t camera:{1500u,4000u,10000u,31000u}) {
        using Line=std::vector<std::pair<uint32_t,std::string>>;                     // What came to the front, and when.
        Line shown[2];uint32_t dropped[2]{},his=0,most=0;
        for(const int listed:{0,1}) {
            auto* b=new Board(listed?"wifi=Smith Family 5G":"");unsigned said=0;
            for(uint32_t ms=1000;ms<100000;ms+=250) {
                if(ms>=2000 && said<plain && ms>=2000+said*every){char text[16];std::snprintf(text,sizeof text,"NUMBER %u",++said);b->app->tell("CARD",text);}
                if(ms==1000)b->hear(ms,{network(1,"Smith Family 5G",-60)});
                else if(ms==camera)b->hear(ms,{network(2,"",-60,0x5E)});
                else b->tick(ms);
                const std::string now=b->front();
                if(now=="MY LIST|HIGH ALERT"){++his;most=std::max(most,static_cast<uint32_t>(b->up()));continue;}
                if(!now.empty() && (shown[listed].empty() || shown[listed].back().second!=now))shown[listed].push_back({ms,now});
            }
            dropped[listed]=b->app->notices().dropped();delete b;
        }
        if(shown[0]!=shown[1])std::printf("%u plain, %u ms apart, a camera at %u: not as with no list\n",plain,every,camera);
        assert(shown[0]==shown[1] && dropped[0]==dropped[1] && his && most==1);
    }
    {   // Taken down by one before it was up as long as a plain one is, it comes again; after that, it does not.
        for(const uint32_t at:{3000u,8000u}) {
            auto* b=new Board("wifi=Smith Family 5G");b->hear(1000,{network(1,"Smith Family 5G",-60)});
            for(uint32_t ms=1250;ms<at;ms+=250)b->tick(ms);
            assert(b->front()=="MY LIST|HIGH ALERT");b->app->tell("NODE","JOINED");b->tick(at);assert(b->front()=="NODE|JOINED" && b->up()==1);
            assert(b->until("MY LIST|HIGH ALERT",at+250)==(at==3000?at+4250:0) && b->app->alertsTold()==1);
            delete b;
        }
    }
    // A device of both lists that CLIENTS has first and PROBES after: Lookout's own place in the line from the hearing that Lookout's
    // list is tried on, tick for tick as with no list, behind plain notices and before a medium; and it has sounded once.
    for(const bool busy:{false,true}) {
        const D cam{{0x02,0x00,0x5E,0,0,9},"",false,recon::noCompany,-60},med{{0x02,0x00,0x71,0,0,8},"BENCH MED",true,recon::noCompany,-60};
        std::vector<uint32_t> up[2];
        for(const int listed:{0,1}) {
            auto* b=new Board(listed?"address=02:00:5E":"");
            if(busy)for(int n=0;n<3;++n)b->app->tell("CARD","TIDY");
            for(uint32_t ms=1000;ms<40000;ms+=250) {
                if(ms==4000)b->device(ms,cam,true,false);
                else if(ms==6000)b->device(ms,cam,false,true);
                else if(ms==7000){const D both[2]={cam,med};assert(b->probes.pass(both,2,ms));b->tick(ms);}
                else b->tick(ms);
                if(!b->app->notices().empty() && b->front()==(listed?"MY LIST|HIGH ALERT":"MADE UP CAM|HIGH ALERT"))up[listed].push_back(ms);
            }
            assert(b->app->alertsTold()==1 && b->app->warnsTold()==1 && b->app->noticesTold()==(busy?5u:2u));
            delete b;
        }
        assert(up[0]==up[1] && up[0].size()>=40 && up[0][0]==(busy?13500u:6000u));
    }
    {   // The same with a mapped reader's bar over a plain notice as it gets its place: before both, and no light for the change.
        auto* b=new Board("address=02:00:5E");const D cam{{0x02,0x00,0x5E,0,0,9},"",false,recon::noCompany,-60};
        b->app->perform(lookout::LookoutApp::BarNearby);
        b->device(1000,cam,true,false);for(uint32_t ms=1250;ms<12000;ms+=250)b->tick(ms);
        assert(b->front().empty() && b->app->noticesTold()==1);
        b->app->tell("CARD","TIDY");b->app->mappedAhead(false,false,false);b->tick(12000);assert(b->app->mappedShown() && b->app->noticesTold()==2);
        b->device(13000,cam,false,true);
        assert(b->front()=="MY LIST|HIGH ALERT" && !b->app->mappedShown() && b->app->notices().size()==2 && b->app->noticesTold()==2 && b->app->alertsTold()==1);
        delete b;
    }
    {   // With no room in the line it has his own bar when the line is empty, and is told as his: with its sound and its light.
        auto* b=new Board("address=02:00:5E");for(int n=0;n<8;++n)b->app->tell("CARD","TIDY");
        b->hear(1000,{network(1,"",-60,0x5E)});assert(b->app->notices().size()==8 && b->app->alertsTold()==1 && b->app->noticesTold()==9);
        assert(b->until("MY LIST|HIGH ALERT",1250) && b->app->notices().empty());
        delete b;
    }
    // A medium of both lists has the time of a medium, so that a camera a second after it is up as soon as with no list.
    for(const char* listed:{"","wifi=BENCH MED"}) {
        auto* b=new Board(listed);
        b->hear(1000,{network(1,"BENCH MED",-60)});assert(b->front()==(*listed?"MY LIST|HIGH ALERT":"MADE UP MED|MED ALERT"));
        b->hear(2000,{network(2,"",-60,0x5E)});assert(b->until("MADE UP CAM|HIGH ALERT",2250)==5000);
        delete b;
    }
    {   // Taken down by one node after another, his comes again between them for what is left of its ten seconds, without a sound or a light.
        auto* b=new Board("wifi=Smith Family 5G");uint32_t ticks=0,times=0;bool was=false;
        for(uint32_t ms=1000;ms<60000;ms+=250) {
            if(ms==1000)b->hear(ms,{network(1,"Smith Family 5G",-60)});
            else{if(ms>=3000 && ms<=17000 && (ms-3000)%7000==0)b->app->tell("NODE","JOINED");b->tick(ms);}
            const bool now=b->front()=="MY LIST|HIGH ALERT";ticks+=now;times+=now && !was;was=now;
        }
        assert(b->app->alertsTold()==1 && b->app->noticesTold()==4 && b->app->notices().posted()==3 && times==2 && ticks>=16 && ticks<=40);
        delete b;
    }
    {   // Told first as his alone, and then by its name as a medium of Lookout's: one bar at a time and one sound, and with its place had, his own is not up after.
        auto* b=new Board("address=02:00:70:00:00:01");
        b->hear(1000,{network(1,"",-60)});assert(b->front()=="MY LIST|HIGH ALERT" && b->app->notices().empty());
        b->hear(2000,{network(1,"BENCH MED",-60)});assert(b->front()=="MY LIST|HIGH ALERT" && b->app->notices().size()==1);
        for(uint32_t ms=2250;ms<6000;ms+=250){b->tick(ms);assert(b->app->notices().size()==1);}
        for(uint32_t ms=6000;ms<20000;ms+=250){b->tick(ms);assert(b->front().empty());}
        assert(b->app->alertsTold()==1 && b->app->noticesTold()==1);
        delete b;
    }
    // Trucks of two makers in one table, one of them his: a bar for each, one after the other, and his in his words.
    for(const char* listed:{"address=02:00:5C","address=02:00:5D"}) {
        auto* b=new Board(listed);const uint8_t one[6]={0x02,0x00,0x5D,0,0,1},other[6]={0x02,0x00,0x5C,0,0,2};const bool newest=listed[15]=='C';
        b->hear(1000,{network(1,"",-60,0x5D),network(2,"",-60,0x5C)});
        assert(b->app->notices().size()==2 && b->isFront(b->networks,other,0) && b->front()==(newest?"MY LIST|HIGH ALERT":"MOTIVE|HIGH ALERT"));
        for(uint32_t ms=1250;ms<=11250;ms+=250)b->tick(ms);
        assert(b->isFront(b->networks,one,0) && b->front()==(newest?"SAMSARA|HIGH ALERT":"MY LIST|HIGH ALERT") && b->app->alertsTold()==2);
        delete b;
    }
    {   // One of his truck's that makes way for a camera before it was up four seconds has his own bar after.
        auto* b=new Board("address=02:00:5D");const uint8_t truck[6]={0x02,0x00,0x5D,0,0,1};
        b->hear(1000,{network(1,"",-60,0x5D)});b->hear(3000,{network(2,"",-60,0x5E)});assert(b->front()=="MADE UP CAM|HIGH ALERT" && b->app->notices().size()==1);
        assert(b->until("MY LIST|HIGH ALERT",3250)==13250 && b->isFront(b->networks,truck,0) && b->app->alertsTold()==2);
        delete b;
    }
    {   // The bar of one that PROBES had first and CLIENTS has since says how old it is by the later hearing.
        auto* b=new Board("address=02:00:71");const D his{{0x02,0x00,0x71,0,0,1},"NET",true,recon::noCompany,-60};
        b->app->perform(lookout::LookoutApp::BarNearby);b->device(1000,his,false,true);assert(b->bar()=="HIGH ALERT");
        for(int n=0;n<8;++n)b->app->tell("CARD","TIDY");
        b->tick(1250);                                                                                                // It waits behind plain ones for over two minutes.
        for(uint32_t ms=6000;ms<=141000;ms+=5000){b->device(ms,his,true,false);if(ms%30000==1000)for(int n=0;n<8;++n)b->app->tell("CARD","TIDY");}
        uint32_t at=0;for(uint32_t ms=141250;ms<240000 && !at;ms+=250){if((ms-1000)%5000==0)b->device(ms,his,true,false);else b->tick(ms);if(b->front()=="MY LIST|HIGH ALERT")at=ms;}
        assert(at && b->bar()=="HIGH ALERT");
        delete b;
    }
    {   // A device asking for a network of his is told, by the twelve characters known.
        auto* b=new Board("wifi=Smith Family 5G");
        const D asks{{0x52,0,0,0,0,1},"Smith Family",true,recon::noCompany,-60};
        assert(b->probes.pass(&asks,1,1000));b->tick(1000);
        assert(b->bars==std::vector<std::string>{"MY LIST|HIGH ALERT"} && b->saidOn.size()==1 && b->saidOn[0].radio==nl::AlertWifiClient);
        delete b;
    }
    {   // Between two boards: named on the other whatever either's file says, and left alone by one from before, whose own alerts it would hold up.
        auto* manager=new Board("wifi=Smith Family 5G");auto* hand=new Board("");auto* before=new Board("",false);
        const S home=network(1,"Smith Family 5G",-60);
        assert(manager->networks.pass(&home,1,1000));manager->tick(1000);
        assert(manager->saidOn.size()==1 && manager->app->listSum()==hand->app->listSum() && manager->app->listSum()==before->app->listSum());   // His list is no part of the sum.
        nl::Alert said=manager->saidOn[0];said.number=7;
        uint8_t frame[nl::maxFrame];const uint8_t end[3]={2,0,1};nl::AlertsWriter writer(frame,sizeof frame);
        assert(writer.begin(0,end,manager->app->listSum(),1) && writer.add(said));
        for(Board* to:{hand,before}) {
            nl::AlertsReader reader;nl::Alert got;assert(reader.begin(frame,writer.size()) && reader.next(got) && got.entry==0xFFFF);
            assert(got.level!=nl::AlertWarn && got.level!=nl::AlertHigh);                                                  // Which is all that one from before knows.
            assert(to->app->managerTold(got,reader.list(),1000)==(to==hand));to->tick(1100);
            assert(to==hand?to->bars.size()==1 && to->bars[0]=="MY LIST|HIGH ALERT":to->bars.empty() && !to->app->alerts().listed(0));
        }
        assert(!std::strcmp(hand->app->toldLabel(said,0x1234),"MY LIST"));
        delete manager;delete hand;delete before;
    }
    // And a thing of both lists there: here it has the place of Lookout's own alert, its time and its level, as MY LIST, whether
    // this board has a file or not. One from before the holder's list calls it what Lookout's does.
    for(const bool medium:{false,true}) {
        auto* manager=new Board(medium?"wifi=BENCH MED":"address=02:00:5E");auto* plain=new Board("");
        const S thing=medium?network(1,"BENCH MED",-60):network(1,"",-60,0x5E),camera=network(2,"",-60,0x5E);
        for(auto* b:{manager,plain}){assert(b->networks.pass(&thing,1,1000));b->tick(1000);assert(b->saidOn.size()==1);b->saidOn[0].number=7;}
        uint8_t frame[nl::maxFrame];const uint8_t end[3]={2,0,1};nl::AlertsWriter writer(frame,sizeof frame);nl::AlertsReader reader;nl::Alert got;
        assert(writer.begin(0,end,manager->app->listSum(),1) && writer.add(manager->saidOn[0]) && reader.begin(frame,writer.size()) && reader.next(got));
        assert(got.entry==plain->saidOn[0].entry && told::ofHis(got) && !told::ofHis(plain->saidOn[0]) && told::levelOfHis(got)==(medium?1:2) && got.level==nl::AlertHigh);
        uint32_t next[3]{};int n=0;
        for(const char* file:{"-","","wifi=Another"}) {                                                                  // The first: what is told with no list anywhere.
            auto* b=new Board(file[0]=='-'?"":file);const bool his=file[0]!='-';
            assert(b->app->managerTold(his?got:plain->saidOn[0],reader.list(),1000));b->tick(1000);
            assert(b->front()==(his?"MY LIST|HIGH ALERT":medium?"MADE UP MED|MED ALERT":"MADE UP CAM|HIGH ALERT") && b->app->notices().size()==1);
            b->hear(2000,{camera});for(uint32_t ms=2250;!next[n] && ms<30000;ms+=250){b->tick(ms);if(b->isFront(b->networks,camera.bssid,0))next[n]=ms;}
            assert(next[n]==next[0] && next[0]==(medium?5000u:11000u) && b->app->noticesTold()==2);
            ++n;delete b;
        }
        auto* before=new Board("",false);assert(before->app->managerTold(got,reader.list(),1000));before->tick(1000);
        assert(before->front()==(medium?"MADE UP MED|HIGH ALERT":"MADE UP CAM|HIGH ALERT"));
        delete before;delete manager;delete plain;
    }
    {   // A saved drive's marks: the file has an underscore for what it could not carry.
        recon::Watchlist list{makers,2,nullptr,0,names,1};list.own=&own;
        parse(own,"wifi=Smith, Jones\nble=Joe's AirPods\naddress=02:00:70:00:00:09");
        const uint8_t a[6]={2,0,0x70,0,0,1},listed[6]={2,0,0x70,0,0,9},cam[6]={2,0,0x5E,0,0,1};
        const auto by=[&](const uint8_t* address,bool bluetooth,const char* name){return lookout::drives::toldBy(list,{address,bluetooth,name,recon::noCompany});};
        assert(by(a,false,"Smith_ Jones")==4 && by(a,true,"Joe___s AirPods")==4 && by(listed,true,"")==4 && by(cam,false,"smith, jones")==4);
        assert(!by(a,false,"Smith Jones") && !by(a,false,"Joe's AirPods") && by(cam,false,"")==1 && !by(a,false,"Smith_ Jon"));
    }
    {   // SETTINGS, ALERTS: a row at its end that says how it stands and sets nothing. A board that never says has none.
        skateboard::Input input;lookout::SettingsApp page(input,{480,320});page.open(lookout::SettingsApp::Alerts);
        assert(page.listModel().count==10);
        page.ownList({Shown::There,false,{12,0,0,0x4F2A,false}});
        assert(page.listModel().count==11 && page.valid());
        const auto& row=page.listModel().items[10];
        assert(!std::strcmp(row.label,"MY LIST") && !std::strcmp(row.value,"12, CODE 4F2A") && !row.action && row.valueRole==skateboard::Role::Count);
        page.ownList({Shown::There,false,{12,3,0,0x4F2A,false}});
        assert(!std::strcmp(page.listModel().items[10].hint,"3 LINES NOT READ") && page.listModel().items[10].valueRole==skateboard::Role::Warning);
        page.perform(lookout::SettingsApp::actionFor(9));assert(!page.values().mappedCityCams && page.values().mappedReaders && page.listModel().count==11);    // The row above it is as it was.
    }
    {   // And whole on the glass, at each size: no word trimmed to dots, none cut.
        struct Trimmed final : skateboard::Painter {
            int bad=0;
            void fill(skateboard::Rect,uint16_t) override {}
            void text(skateboard::Rect r,const char* label,uint16_t,int scale=1) override {
                if(!label || !*label)return;
                const int used=skateboard::fitScale(r,label,scale);
                if(std::strstr(label,"...") || static_cast<int>(std::strlen(label))*6*used>r.w){++bad;std::printf("  trimmed: %s\n",label);}
            }
        } glass;
        for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}})for(int state=Shown::NoMemory;state<=Shown::Failed;++state)
            for(const bool kept:{false,true})for(const uint16_t entries:{0,32})for(const uint16_t bad:{0,36})for(const uint16_t over:{0,36})for(const bool longer:{false,true}) {
                skateboard::Input input;lookout::SettingsApp page(input,size);page.open(lookout::SettingsApp::Alerts);
                page.ownList({static_cast<uint8_t>(state),kept,{entries,bad,over,0xD0D0,longer}});
                const auto box=page.scrollViewport();const auto g=input.generation();const skateboard::Point from{box.x+box.w/2,box.y+box.h-4},to{from.x,from.y-600};
                page.dispatch({skateboard::PointerPhase::Down,from,g},true);page.perform(page.dispatch({skateboard::PointerPhase::Move,to,g},true));
                assert(page.scrollOffset()==page.scrollLimit());page.paint(glass,size,page.theme());
            }
        assert(!glass.bad);
    }
    std::puts("own watch test passed");
}
