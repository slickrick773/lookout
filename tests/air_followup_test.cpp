// The air alerts, taken further: a per-network flood window, an event's level held steady while it goes on,
// and the typed path (row, notice, match log, DETAILS wording). Made-up frames and addresses throughout.
#include "lookout_app.h"
#include "twin_room.h"
#include "drive_summary.h"
#include "name_watchlist.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace lookout::airalert;
using A=lookout::AlertsApp;
namespace {
lookout::airalert::Location samplePlace{};
lookout::airalert::Location readPlace() {return samplePlace;}
bool rowHasPlace(const char* row,const lookout::airalert::Location& want) {
    const std::string text(row);
    const auto last=text.rfind(',',text.size()-2);
    const auto first=last==std::string::npos?last:text.rfind(',',last-1);
    if(first==std::string::npos)return false;
    double latitude=0,longitude=0;
    return std::sscanf(text.c_str()+first+1,"%lf,%lf",&latitude,&longitude)==2 &&
           static_cast<int32_t>(std::lround(latitude*1000000.0))==want.latitudeE6 &&
           static_cast<int32_t>(std::lround(longitude*1000000.0))==want.longitudeE6;
}
void beacon(uint8_t out[36],const uint8_t sender[6]) {
    std::memset(out,0,36);out[0]=0x80;
    for(int i=0;i<6;++i){out[4+i]=0xFF;out[10+i]=sender[i];out[16+i]=static_cast<uint8_t>(0x02+i);}
}
void deauth(uint8_t out[36],const uint8_t net[6]) {
    std::memset(out,0,36);out[0]=0xC0;
    for(int i=0;i<6;++i){out[4+i]=0xFF;out[10+i]=0x02;out[16+i]=net[i];}
}
// The flood events live now: how many, and their networks.
int floodsNow(const Findings& f,uint32_t ms,uint8_t addrs[][6]) {
    Findings::Event ev[8];const std::size_t n=f.events(ev,8,ms);int c=0;
    for(std::size_t i=0;i<n;++i)if(!std::strcmp(ev[i].label,floodWord)){if(addrs)std::memcpy(addrs[c],ev[i].address,6);++c;}
    return c;
}
uint32_t raisedOf(const Findings& f,uint32_t ms,const char* label) {
    Findings::Event ev[8];const std::size_t n=f.events(ev,8,ms);
    for(std::size_t i=0;i<n;++i)if(!std::strcmp(ev[i].label,label))return ev[i].raised;
    return 0;
}
std::string field(const A& page,const char* label) {
    const auto& d=page.detailModel();
    for(std::size_t i=0;i<d.count;++i)if(!std::strcmp(label,d.fields[i].label))return d.fields[i].value;
    return {};
}
int noticeCount(const lookout::LookoutApp& app,const char* title,skateboard::Role* role=nullptr) {
    auto q=app.notices();int c=0;                           // A copy of the queue, drained without touching the app's.
    while(!q.empty()){if(!std::strcmp(q.front().title,title)){++c;if(role)*role=q.front().role;}q.pop();}
    return c;
}
lookout::LookoutApp* airApp(skateboard::Input& input,Findings& air) {
    static const lookout::recon::Watchlist wl{nullptr,0,nullptr,0,lookout::nameWatchShippedEntries,lookout::nameWatchShipped};
    lookout::LookoutFeeds feeds{};feeds.watchlist=&wl;feeds.air=&air;
    auto* app=new lookout::LookoutApp(input,{480,320},feeds);assert(app->valid());
    lookout::LookoutApp::Power pw{};pw.battery=100;pw.external=true;app->power(pw,100);app->tick(100);  // No battery/node notices.
    return app;
}
}
int main() {
    const uint8_t netA[6]={0x0A,0,0,0,0,1},netB[6]={0x0B,0,0,0,0,2};
    {   // Flood: a five-second window, not a consecutive run. Thirty frames nine seconds apart are not a flood.
        Findings f;uint8_t de[36];deauth(de,netA);uint32_t ms=1000;
        for(int i=0;i<30;++i){f.frame(de,36,-50,1,ms);ms+=9000;}
        assert(floodsNow(f,ms,nullptr)==0 && f.thrownOff()==30);
    }
    {   // Two networks attacked at once, interleaved, thirty each inside five seconds: each is told.
        Findings f;uint8_t da[36],db[36];deauth(da,netA);deauth(db,netB);uint32_t ms=1000;
        for(int i=0;i<30;++i){f.frame(da,36,-40,1,ms);f.frame(db,36,-50,6,ms+1);ms+=160;}
        uint8_t addrs[8][6];const int c=floodsNow(f,ms,addrs);
        assert(c==2);
        bool sawA=false,sawB=false;
        for(int i=0;i<c;++i){if(!std::memcmp(addrs[i],netA,6))sawA=true;if(!std::memcmp(addrs[i],netB,6))sawB=true;}
        assert(sawA && sawB);
    }
    {   // One network's frames neither add to nor reset another's: a flurry at B does not stop A reaching its own.
        Findings f;uint8_t da[36],db[36];const uint8_t a[6]={0x0A,0,0,0,0,3},b[6]={0x0B,0,0,0,0,4};deauth(da,a);deauth(db,b);
        uint32_t ms=1000;
        for(int i=0;i<29;++i){f.frame(da,36,-40,1,ms);if(i%3==0)f.frame(db,36,-50,6,ms);ms+=150;}
        assert(floodsNow(f,ms,nullptr)==0);                 // A short of thirty; B only a handful.
        f.frame(da,36,-40,1,ms);uint8_t addrs[8][6];const int c=floodsNow(f,ms,addrs);
        assert(c==1 && !std::memcmp(addrs[0],a,6));
    }
    {   // A level held steady: repeated beacons are one episode; a beacon after a long quiet is a fresh one.
        Findings f;uint8_t pb[36];beacon(pb,pwnagotchiSender);
        f.frame(pb,36,-60,6,1000);const uint32_t r1=raisedOf(f,1000,pwnagotchiWord);assert(r1);
        f.frame(pb,36,-60,6,1200);const uint32_t r2=raisedOf(f,1200,pwnagotchiWord);
        assert(r1==r2);                                     // Continuous: the same episode.
        f.frame(pb,36,-60,6,1200+Findings::listMs+1);
        assert(raisedOf(f,1200+Findings::listMs+1,pwnagotchiWord)!=r2);   // After a long quiet: new.
    }
    {   // A twin's level is steady while it keeps being seen, and an hour without it makes a new time.
        WatchedAir f;const uint8_t open[6]={2,0,0,0,0,1},lock[6]={6,0,0,0,0,3};
        const Net pair[]={{"HOME",open,false},{"HOME",lock,true}};
        const uint32_t t=1000+TwinWatch::holdMs;                              // A twin is held holdMs before it is told.
        f.networks(pair,2,nullptr,nullptr,1000);assert(!raisedOf(f,1000,twinWord));
        f.networks(pair,2,nullptr,nullptr,t);const uint32_t r1=raisedOf(f,t,twinWord);assert(r1);
        f.networks(pair,2,nullptr,nullptr,t+1000);assert(raisedOf(f,t+1000,twinWord)==r1);
        assert(!raisedOf(f,t+1000+Findings::listMs,twinWord));
        const uint32_t late=t+1000+TwinWatch::quietMs;
        f.networks(pair,2,nullptr,nullptr,late);assert(!raisedOf(f,late,twinWord));   // After the hour it is held afresh,
        f.networks(pair,2,nullptr,nullptr,late+TwinWatch::holdMs);
        const uint32_t r2=raisedOf(f,late+TwinWatch::holdMs,twinWord);assert(r2 && r2!=r1);   // and is a new time.
    }
    {   // A flood's level is steady while frames keep coming, fresh after the quiet.
        Findings f;uint8_t de[36];const uint8_t a[6]={0x0A,0,0,0,0,9};deauth(de,a);uint32_t ms=1000;
        for(int i=0;i<30;++i){f.frame(de,36,-40,1,ms);ms+=150;}
        const uint32_t r1=raisedOf(f,ms,floodWord);assert(r1);
        for(int i=0;i<5;++i){f.frame(de,36,-40,1,ms);ms+=150;}
        assert(raisedOf(f,ms,floodWord)==r1);
        ms+=20000;for(int i=0;i<30;++i){f.frame(de,36,-40,1,ms);ms+=150;}
        assert(raisedOf(f,ms,floodWord)!=r1);
    }
    {   // The ACK contract (AlertsApp): the same episode keeps its acknowledgement; a new one clears it.
        skateboard::Input input;A page(input,skateboard::navBarContent({480,320}));
        A::LiveAlert a{};a.key=0xA1000001u;a.kind=pwnagotchiWord;std::strcpy(a.name,"PWNAGOTCHI");std::strcpy(a.why,"PWNAGOTCHI");
        a.evidence=1;a.raised=1;a.heardAtMs=1000;
        a.seen=page.stillSeen(a);page.live(&a,1);page.ackAll();assert(page.acknowledged(0));
        a.heardAtMs=1500;a.seen=page.stillSeen(a);assert(a.seen);page.live(&a,1);assert(page.acknowledged(0));
        a.raised=2;a.heardAtMs=2000;a.seen=page.stillSeen(a);assert(!a.seen);page.live(&a,1);assert(!page.acknowledged(0));
    }
    {   // The typed path through LookoutApp: a notice once per occurrence, at the right tier, and the row.
        skateboard::Input input;Findings air;auto* app=airApp(input,air);
        uint8_t de[36];deauth(de,netA);
        for(int i=0;i<30;++i)air.frame(de,36,-44,36,1000+i*120);
        app->tick(5000);
        skateboard::Role role=skateboard::Role::Accent;
        assert(noticeCount(*app,floodWord,&role)==1 && role==skateboard::Role::Danger);
        const auto* row=app->alerts().findMatch(0xA1000003u);
        assert(row && row->evidence==2 && !std::strcmp(row->name,floodWord));
        // The row's title is the thing's own word, and its small line names the radio, as any other row's does.
        assert(!std::strcmp(row->why,floodWord));
        for(const char* word:{pwnagotchiWord,floodWord,twinWord})assert(!std::strcmp(A::rowRadio(word),"WIFI"));
        assert(!std::strcmp(A::rowRadio("WIFI CLIENT"),"CLIENT") && !std::strcmp(A::rowRadio("BLE"),"BLE"));
        for(int i=0;i<10;++i)air.frame(de,36,-44,36,4600+i*120);   // Same flood going on.
        app->tick(6000);
        assert(noticeCount(*app,floodWord)==1);                    // Still one: told per occurrence, not per frame.
    }
    {   // A Pwnagotchi notice is a medium (Warning), once per occurrence.
        skateboard::Input input;Findings air;auto* app=airApp(input,air);
        uint8_t pb[36];beacon(pb,pwnagotchiSender);
        air.frame(pb,36,-60,6,1000);app->tick(1000);
        skateboard::Role role=skateboard::Role::Accent;
        assert(noticeCount(*app,pwnagotchiWord,&role)==1 && role==skateboard::Role::Warning);
        // HOME's band: the word in large letters, and a small line no longer than any other Wi-Fi alert's.
        assert(!std::strcmp(app->overviewModel().state,pwnagotchiWord) && !std::strncmp(app->overviewModel().detail,"MEDIUM WIFI -60 dBm",19));
        air.frame(pb,36,-60,6,1500);app->tick(1500);
        assert(noticeCount(*app,pwnagotchiWord)==1);
    }
    {   // DETAILS describes the air evidence; it does not say the alert matched a network name.
        skateboard::Input input;Findings air;auto* app=airApp(input,air);
        uint8_t pb[36];beacon(pb,pwnagotchiSender);air.frame(pb,36,-60,6,1000);app->tick(1000);
        const auto* row=app->alerts().findMatch(0xA1000001u);assert(row);
        A::LiveAlert a=*row;A page(input,skateboard::navBarContent({480,320}));
        page.live(&a,1);page.perform(lookout::SectionApp::RowBase);
        assert(field(page,"MATCHED").find("NETWORK NAME")==std::string::npos);
        bool saysAir=false;const auto& d=page.detailModel();
        for(std::size_t i=0;i<d.count;++i) {
            const std::string v=d.fields[i].value,l=d.fields[i].label;
            if(v.find("BEACON")!=std::string::npos || v.find("AIR")!=std::string::npos || l.find("AIR")!=std::string::npos)saysAir=true;
        }
        assert(saysAir);
    }
    {   // The ACK holds through LookoutApp while the beacon keeps coming: the row stays acknowledged.
        skateboard::Input input;Findings air;auto* app=airApp(input,air);
        uint8_t pb[36];beacon(pb,pwnagotchiSender);
        air.frame(pb,36,-60,6,1000);app->tick(1000);
        assert(app->alerts().findMatch(0xA1000001u));
        app->alerts().ackAll();
        air.frame(pb,36,-60,6,1500);app->tick(1500);               // Continuous beacon, same episode.
        const auto* row=app->alerts().findMatch(0xA1000001u);
        assert(row && row->seen);
    }
    {   // Two different twins in successive passes within a minute are two episodes, not the first inherited.
        WatchedAir f;
        const uint8_t lockA[6]={6,0,0,0,0,1},openA[6]={2,0,0,0,0,2},lockB[6]={6,0,0,0,0,3},openB[6]={2,0,0,0,0,4};
        const Net passA[]={{"ALPHA",lockA,false},{"ALPHA",openA,true}};
        const Net passB[]={{"BETA",lockB,false},{"BETA",openB,true}};
        const uint32_t tA=1000+TwinWatch::holdMs,tB=tA+1000+TwinWatch::holdMs;   // Each held holdMs before it is told.
        f.networks(passA,2,nullptr,nullptr,1000);f.networks(passA,2,nullptr,nullptr,tA);const uint32_t rA=raisedOf(f,tA,twinWord);assert(rA);
        f.networks(passB,2,nullptr,nullptr,tA+1000);assert(raisedOf(f,tA+1000,twinWord)==rA);   // B held: A is still the one told.
        f.networks(passB,2,nullptr,nullptr,tB);const uint32_t rB=raisedOf(f,tB,twinWord);
        assert(rB && rB!=rA);
        Findings::Event ev[8];const std::size_t n=f.events(ev,8,tB);const uint8_t* a=nullptr;
        for(std::size_t i=0;i<n;++i)if(!std::strcmp(ev[i].label,twinWord))a=ev[i].address;
        assert(a && !std::memcmp(a,openB,6));                              // The live twin is now B's open network.
        f.networks(passB,2,nullptr,nullptr,tB+1000);assert(raisedOf(f,tB+1000,twinWord)==rB);   // Same twin again: one episode.
    }
    {   // Through LookoutApp: the second, different twin is told afresh and does not inherit the first's ACK.
        skateboard::Input input;WatchedAir air;auto* app=airApp(input,air);
        const uint8_t lockA[6]={6,0,0,0,0,1},openA[6]={2,0,0,0,0,2},lockB[6]={6,0,0,0,0,3},openB[6]={2,0,0,0,0,4};
        const Net passA[]={{"ALPHA",lockA,false},{"ALPHA",openA,true}};
        const Net passB[]={{"BETA",lockB,false},{"BETA",openB,true}};
        const uint32_t tA=1000+TwinWatch::holdMs,tB=tA+1000+TwinWatch::holdMs;
        air.networks(passA,2,nullptr,nullptr,1000);app->tick(1000);
        assert(noticeCount(*app,twinWord)==0);                             // Held: nothing told yet.
        air.networks(passA,2,nullptr,nullptr,tA);app->tick(tA);
        assert(noticeCount(*app,twinWord)==1);
        app->alerts().ackAll();
        air.networks(passB,2,nullptr,nullptr,tA+1000);app->tick(tB-1);
        const int before=noticeCount(*app,twinWord);                       // The first's notice may have run its time by now.
        air.networks(passB,2,nullptr,nullptr,tB);app->tick(tB);
        assert(noticeCount(*app,twinWord)==before+1);                      // A second occurrence, told.
        const auto* row=app->alerts().findMatch(0xA1000002u);
        assert(row && !row->seen && !std::memcmp(row->address,openB,6));   // Not carrying the first twin's acknowledgement.
    }
    {   // Five networks flooded at once: at most floodSlots are told, each a different real network, none bogus.
        Findings f;uint8_t de[36];uint32_t ms=1000;
        for(int round=0;round<30;++round)for(int nnet=0;nnet<5;++nnet) {
            const uint8_t net[6]={0x0A,0,0,0,0,static_cast<uint8_t>(nnet+1)};deauth(de,net);f.frame(de,36,-40,1,ms);ms+=33;
        }
        uint8_t addrs[8][6];const int c=floodsNow(f,ms,addrs);
        assert(c==static_cast<int>(Findings::floodSlots) && f.thrownOff()==150);
        bool seen[6]={};for(int i=0;i<c;++i){assert(addrs[i][0]==0x0A && addrs[i][5]>=1 && addrs[i][5]<=5);seen[addrs[i][5]]=true;}
        int distinct=0;for(int t=1;t<=5;++t)distinct+=seen[t];assert(distinct==c);   // Each told flood is its own network.
    }
    {   // The match-log record: the air word is the list column, the level its tier, no watch-list index, air has no name.
        Findings::Event flood{floodWord,"DEAUTH RUN",floodLevel,{0x0A,0,0,0,0,7},-44,36,0xA1000003u,1,5000};
        flood.location={100000,200000,true};
        char row[144];const std::size_t len=matchRow(row,sizeof row,flood);
        assert(len && std::string(row).find(",WIFI,DEAUTH FLOOD,ALERT,")!=std::string::npos &&
               std::string(row).find(",,36,-44,")!=std::string::npos && rowHasPlace(row,flood.location));
        Findings::Event pwn{pwnagotchiWord,"ITS BEACON",pwnagotchiLevel,{0xDE,0xAD,0xBE,0xEF,0xDE,0xAD},-60,6,0xA1000001u,1,1000};
        char row2[144];matchRow(row2,sizeof row2,pwn);
        assert(std::string(row2).find(",WIFI,PWNAGOTCHI,WARN,")!=std::string::npos &&
               std::string(row2).find(",,6,-60,,\n")!=std::string::npos);
        // Once per episode: the same occurrence is recorded once, a new one again, and keys are kept apart.
        AirEpisodes log;
        assert(log.fresh(0xA1000003u,1) && !log.fresh(0xA1000003u,1) && !log.fresh(0xA1000003u,1));
        assert(log.fresh(0xA1000003u,2));
        assert(log.fresh(0xA1000001u,1) && !log.fresh(0xA1000001u,1));
    }
    {   // Issue 1: a flood that began and ended before the card writer ran (a pass longer than the quiet) is
        // still kept to be logged — the live view is empty, the pending queue is not.
        Findings f;uint8_t de[36];const uint8_t net[6]={0x0A,0,0,0,0,1};deauth(de,net);uint32_t ms=1000;
        for(int i=0;i<30;++i){f.frame(de,36,-44,36,ms);ms+=120;}      // A flood, within five seconds.
        const uint32_t endOfPass=ms+Findings::quietMs+5000;           // A long pass: by its end the flood has expired.
        Findings::Event ev[8];assert(f.events(ev,8,endOfPass)==0);    // Nothing live to show now.
        std::vector<Findings::Event> logged;
        f.drainLog([&](const Findings::Event& e){logged.push_back(e);return true;});
        assert(logged.size()==1 && logged[0].evidence==floodLevel && !std::memcmp(logged[0].address,net,6) && logged[0].channel==36);
    }
    {   // Issue 2: an episode is marked logged only when the write succeeds — a failed append is retried, once.
        Findings f;uint8_t de[36];const uint8_t net[6]={0x0A,0,0,0,0,2};deauth(de,net);uint32_t ms=1000;
        for(int i=0;i<30;++i){f.frame(de,36,-44,36,ms);ms+=120;}
        std::vector<Findings::Event> written;int call=0;
        f.drainLog([&](const Findings::Event& e){if(++call==1)return false;written.push_back(e);return true;});  // First write fails.
        assert(written.empty());                                      // Kept, not consumed.
        f.drainLog([&](const Findings::Event& e){written.push_back(e);return true;});                           // Retry succeeds.
        assert(written.size()==1 && !std::memcmp(written[0].address,net,6));
        f.drainLog([&](const Findings::Event& e){written.push_back(e);return true;});                           // Nothing left.
        assert(written.size()==1);                                    // Written once, not duplicated.
    }
    {   // Issue 3: a slot made over to a new network never logs or shows the old episode with the new address.
        Findings f;uint8_t de[36];uint32_t ms=1000;
        for(int nnet=1;nnet<=4;++nnet){const uint8_t net[6]={0x0A,0,0,0,0,static_cast<uint8_t>(nnet)};deauth(de,net);for(int i=0;i<30;++i){f.frame(de,36,-40,1,ms);ms+=8;}}
        std::vector<Findings::Event> first;f.drainLog([&](const Findings::Event& e){first.push_back(e);return true;});
        assert(first.size()==4);
        bool got[6]={};uint32_t raisedNet1=0;
        for(auto& e:first){assert(e.address[0]==0x0A && e.address[5]>=1 && e.address[5]<=4 && !got[e.address[5]]);got[e.address[5]]=true;if(e.address[5]==1)raisedNet1=e.raised;}
        ms+=Findings::quietMs+5000;                                   // All four go quiet; their slots free.
        const uint8_t net5[6]={0x0A,0,0,0,0,5};deauth(de,net5);for(int i=0;i<30;++i){f.frame(de,36,-50,6,ms);ms+=8;}
        Findings::Event ev[8];const std::size_t n=f.events(ev,8,ms);
        for(std::size_t i=0;i<n;++i)if(!std::strcmp(ev[i].label,floodWord)){assert(ev[i].address[5]==5 && ev[i].raised!=raisedNet1);}  // only net 5, its own episode
        std::vector<Findings::Event> second;f.drainLog([&](const Findings::Event& e){second.push_back(e);return true;});
        assert(second.size()==1 && second[0].address[5]==5 && second[0].raised!=raisedNet1);   // the reused slot's new episode, new address
    }
    {   // The card row keeps the position from the episode, even when the writer runs after the board has moved.
        samplePlace={123456,234567,true};Findings f(readPlace);
        uint8_t de[36];deauth(de,netA);
        for(int i=0;i<30;++i)f.frame(de,36,-44,36,1000+i*100);
        samplePlace={345678,456789,true};
        std::vector<Findings::Event> queued;
        f.drainLog([&](const Findings::Event& e){queued.push_back(e);return true;});
        assert(queued.size()==1 && queued[0].location.fixed && queued[0].location.latitudeE6==123456 && queued[0].location.longitudeE6==234567);
        char row[144];assert(matchRow(row,sizeof row,queued[0]));
        assert(rowHasPlace(row,queued[0].location) && !rowHasPlace(row,samplePlace));
    }
    {   // A stopped card writer fills the bounded queue; loss is counted and draining makes room again.
        Findings f;uint8_t pb[36];beacon(pb,pwnagotchiSender);
        for(unsigned i=0;i<17;++i)f.frame(pb,36,-60,6,1000+i*(Findings::listMs+1));
        assert(f.logDropped()==1);
        unsigned written=0;f.drainLog([&](const Findings::Event&){++written;return true;});
        assert(written==16);
        f.frame(pb,36,-60,6,1000+17*(Findings::listMs+1));
        f.drainLog([&](const Findings::Event&){++written;return true;});
        assert(written==17 && f.logDropped()==1);
    }
    {   // A delayed append counts for the drive that heard it, including a STOP just before the drain.
        assert(duringDrive(1500,1000,2000,false));
        assert(duringDrive(1500,1000,0,true));
        assert(!duringDrive(900,1000,2000,false));
        assert(!duringDrive(2100,1000,2000,false));
        assert(duringDrive(5,0xFFFFFFF0u,16,false));       // A short drive across tick wrap.
    }
    {   // A refused card append keeps the episode queued but does not erase it from the drive's alert count.
        Findings f;uint8_t de[36];deauth(de,netA);
        for(int i=0;i<30;++i)f.frame(de,36,-44,36,1000+i*100);
        uint32_t room[32]{};lookout::drives::Distinct told(room,32);unsigned attempts=0;
        const auto append=[&](const Findings::Event& e){
            if(duringDrive(e.heardAtMs,1000,5000,false))told.add(e.address,false);
            return ++attempts>1;
        };
        f.drainLog(append);assert(attempts==1 && told.count()==1);
        f.drainLog(append);assert(attempts==2 && told.count()==1);
    }
    {   // An evil twin says which network it wears: live, whole, and the next twin's in its place.
        WatchedAir f;const uint8_t lock[6]={6,0,0,0,0,1},open[6]={2,0,0,0,0,2},lock2[6]={6,0,0,0,0,3},open2[6]={2,0,0,0,0,4};
        const char* whole="ABCDEFGHIJKLMNOPQRSTUVWXYZ012345";                       // Thirty-two letters, a name's most.
        const Net first[]={{whole,lock,false},{whole,open,true}},second[]={{"CAFE",lock2,false},{"CAFE",open2,true}};
        Findings::Event ev[8];
        const uint32_t t1=1000+TwinWatch::holdMs,t2=t1+1000+TwinWatch::holdMs;
        f.networks(first,2,nullptr,nullptr,1000);f.networks(first,2,nullptr,nullptr,t1);
        assert(f.events(ev,8,t1)==1 && !std::strcmp(ev[0].name,whole));
        f.networks(second,2,nullptr,nullptr,t1+1000);
        assert(f.events(ev,8,t1+1000)==1 && !std::strcmp(ev[0].name,whole));          // The second is held: the first's name stands.
        f.networks(second,2,nullptr,nullptr,t2);
        assert(f.events(ev,8,t2)==1 && !std::strcmp(ev[0].name,"CAFE") && !std::memcmp(ev[0].address,open2,6));
        uint8_t pb[36];beacon(pb,pwnagotchiSender);f.frame(pb,36,-60,6,t2+500);
        const std::size_t n=f.events(ev,8,t2+500);assert(n==2);
        for(std::size_t i=0;i<n;++i)assert((ev[i].name[0]!=0)==!std::strcmp(ev[i].label,twinWord));   // Only the twin has one.
    }
    {   // The card's line has the name in its column: plain as it is, in quotes when a comma or a quote is in it,
        // and nothing in it that would break the line. Its place is still the last two fields.
        Findings::Event twin{twinWord,"OPEN COPY",twinLevel,{2,0,0,0,0,2},-50,11,0xA1000002u,1,7000};
        twin.location={100000,200000,true};
        char row[208];
        std::snprintf(twin.name,sizeof twin.name,"%s","HARBOR CAFE");
        assert(matchRow(row,sizeof row,twin) && std::string(row).find(",WIFI,EVIL TWIN,WARN,02:00:00:00:00:02,HARBOR CAFE,11,-50,")!=std::string::npos && rowHasPlace(row,twin.location));
        std::snprintf(twin.name,sizeof twin.name,"%s","A, \"B\"\nC");
        assert(matchRow(row,sizeof row,twin) && std::string(row).find(",\"A, \"\"B\"\" C\",11,-50,")!=std::string::npos && rowHasPlace(row,twin.location));
        assert(std::count(row,row+std::strlen(row),'\n')==1);
        std::memset(twin.name,'"',sizeof twin.name-1);twin.name[sizeof twin.name-1]=0;       // The longest a name's field can be.
        assert(matchRow(row,sizeof row,twin) && rowHasPlace(row,twin.location));
    }
    {   // The name waits for the card with its episode, in room the caller gives; without that room the line has none.
        static char room[Findings::logCapacity*Findings::nameCap];
        const uint8_t lock[6]={6,0,0,0,0,1},open[6]={2,0,0,0,0,2};const Net pair[]={{"HARBOR CAFE",lock,false},{"HARBOR CAFE",open,true}};
        WatchedAir kept;kept.logNames(room);
        uint8_t pb[36];beacon(pb,pwnagotchiSender);kept.frame(pb,36,-60,6,900);
        kept.networks(pair,2,nullptr,nullptr,1000);kept.networks(pair,2,nullptr,nullptr,1000+TwinWatch::holdMs);
        std::vector<Findings::Event> queued;kept.drainLog([&](const Findings::Event& e){queued.push_back(e);return true;});
        assert(queued.size()==2 && !queued[0].name[0] && !std::strcmp(queued[1].name,"HARBOR CAFE"));
        WatchedAir bare;bare.networks(pair,2,nullptr,nullptr,1000);bare.networks(pair,2,nullptr,nullptr,1000+TwinWatch::holdMs);
        queued.clear();bare.drainLog([&](const Findings::Event& e){queued.push_back(e);return true;});
        assert(queued.size()==1 && !queued[0].name[0]);
        Findings::Event live[8];assert(bare.events(live,8,1000+TwinWatch::holdMs)==1 && !std::strcmp(live[0].name,"HARBOR CAFE"));   // The page still has it.
    }
    {   // On the page: the twin's network on the card and in DETAILS, whole; its reason said once; a Pwnagotchi has none.
        skateboard::Input input;WatchedAir air;auto* app=airApp(input,air);
        const uint8_t lock[6]={6,0,0,0,0,1},open[6]={2,0,0,0,0,2};
        const char* name="HARBOR CAFE GUEST WIFI";                                    // Longer than a row's own name has room for.
        const Net pair[]={{name,lock,false},{name,open,true}};
        const uint32_t told=1000+TwinWatch::holdMs;
        air.networks(pair,2,nullptr,nullptr,1000);air.networks(pair,2,nullptr,nullptr,told);
        uint8_t pb[36];beacon(pb,pwnagotchiSender);air.frame(pb,36,-60,6,told);app->tick(told);
        const auto opened=[&](uint32_t key){
            const auto& list=app->alerts().listModel();
            const auto* row=app->alerts().findMatch(key);assert(row);
            for(std::size_t i=0;i<list.count;++i)if(list.rows[i].label && !std::strcmp(list.rows[i].label,row->why)){app->perform(lookout::SectionApp::RowBase+static_cast<skateboard::Action>(i));return;}
            assert(false);
        };
        app->perform(lookout::LookoutApp::BarAlerts);opened(0xA1000002u);
        const auto& card=app->alerts().cardModel();
        assert(!std::strcmp(card.named,name) && !std::strcmp(card.why,"SAME NAME SEEN LOCKED"));
        assert(std::strcmp(card.why,lookout::thingFor(card.what,card.name).says));   // Not the card's own words a second time.
        app->perform(card.footer[0].action);                                          // DETAILS.
        std::string network;bool nameIsKind=false;const auto& d=app->alerts().detailModel();
        for(std::size_t i=0;i<d.count;++i) {
            if(!std::strcmp(d.fields[i].label,"NETWORK") || (!network.empty() && !*d.fields[i].label && network.size()%12==0 && network.size()<std::strlen(name)))network+=d.fields[i].value;
            if(!std::strcmp(d.fields[i].label,"NAME") && !std::strcmp(d.fields[i].value,twinWord))nameIsKind=true;
            assert(std::strlen(d.fields[i].value)<=13 || std::strcmp(d.fields[i].label,"NETWORK"));
        }
        assert(network==name && !nameIsKind);
        // What it was, at the page's full size: rows of fourteen letters at most, the label on the first, the words whole.
        for(const char* word:{pwnagotchiWord,floodWord,twinWord}) {
            A::LiveAlert one{};one.key=7;one.kind=word;one.matched=A::ByAir;one.evidence=1;one.signal=-50;
            std::snprintf(one.name,sizeof one.name,"%s",word);std::snprintf(one.why,sizeof one.why,"%s",word);
            A page(input,skateboard::navBarContent({320,480}));page.live(&one,1);page.perform(lookout::SectionApp::RowBase);
            page.perform(page.cardModel().footer[0].action);
            std::string said;bool in=false;const auto& m=page.detailModel();
            for(std::size_t i=0;i<m.count;++i) {
                if(!std::strcmp(m.fields[i].label,"FROM AIR"))in=true;else if(*m.fields[i].label)in=false;
                if(in){assert(std::strlen(m.fields[i].value)<=14);said+=(said.empty()?"":" ")+std::string(m.fields[i].value);}
            }
            assert(said==A::airReads(word));
        }
        app->perform(skateboard::exitAction);app->perform(lookout::LookoutApp::BarAlerts);opened(0xA1000001u);
        assert(!*app->alerts().cardModel().named);
        app->perform(app->alerts().cardModel().footer[0].action);
        for(std::size_t i=0;i<app->alerts().detailModel().count;++i)assert(std::strcmp(app->alerts().detailModel().fields[i].label,"NETWORK"));
    }
    std::puts("air follow-up: flood window+bound, steady+per-address episodes, notice+row+DETAILS+match-log, pending queue, a twin's network name");
}
