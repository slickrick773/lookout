// Lookout's windows, read back by Skateboard's strict reader: sealed when the
// close was written, unsealed when the power went, never a gap when a line
// found no room, and one journal across files when the card refuses a write.
#include "window_journal.h"
#include "coverage_record.h"
#include "skateboard/core/storage_owner.h"
#include <cassert>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
using lookout::WindowJournal;
using namespace skateboard::core;
using V=JournalReader::Verdict;
namespace {
struct Lines {std::string text;int refuseEvery=0,calls=0;};
bool take(void* context,const char* line,std::size_t length) {
    auto& out=*static_cast<Lines*>(context);
    if(out.refuseEvery && ++out.calls%out.refuseEvery==0)return false;
    out.text.append(line,length);return true;
}
PassCounts counts(uint32_t heard) {
    PassCounts c{};c.heard=heard;c.kept=heard-3;c.over=3;c.updated=heard-5;c.added=2;c.refused=0;
    return c;
}
JournalReader read(const std::vector<std::string>& files) {
    JournalReader r;
    for(const auto& f:files){r.beginFile();r.feed(f.data(),f.size());r.endFile();}
    r.endStream();
    return r;
}
}
int main() {
    {
        const lookout::CoverageRecord sample{1234,9,true,true,3,1,20,32,40,400,2,1,0,true,3,2,7,9,5,4096,98765};
        char line[lookout::CoverageRecord::lineRoom];
        const auto size=sample.format(line,sizeof line);
        assert(size>0 && size==strlen(line));
        assert(std::string(line)=="1234,9,1,1,3,1,20,32,40,400,2,1,0,1,3,2,7,9,5,4096,98765,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n");
        assert(std::string(lookout::CoverageRecord::header).find(",rec_fault_stage,rec_fault_errno,rec_fault_offset,rec_fault_ms,phone_connected,feed_given_total,feed_new_total,feed_stale_total,gps_heard,gps_fix,gps_dated,gps_used,gps_in_view,bt_feed_given_total,bt_feed_over_total,bt_feed_stale_total,bt_feed_conn_total,bt_feed_long_total,bt_feed_waiting,feed_over_new_total,feed_replaced_total,internal_free,internal_low,psram_free,psram_low,phone_dbm,phone_interval,phone_held_total,phone_retries_total,spectrum_open,radar_open\n")!=std::string::npos);
        {auto open=sample;open.spectrumOpen=true;assert(open.format(line,sizeof line)>0 && std::string(line).find(",1,0\n")!=std::string::npos);
         open.spectrumOpen=false;open.radarOpen=true;assert(open.format(line,sizeof line)>0 && std::string(line).find(",0,1\n")!=std::string::npos);}
        {auto phone=sample;phone.phoneConnected=true;phone.feedGiven=5000;phone.feedGivenNew=4100;phone.feedStale=12;
         assert(phone.format(line,sizeof line)>0 && std::string(line).find(",98765,1,5000,4100,12,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n")!=std::string::npos);}
        // The GPS: heard, fix, dated, used, in view. A fix lost on the road shows as 1,0,...
        {auto gps=sample;gps.gpsHeard=true;gps.gpsFix=true;gps.gpsDated=true;gps.gpsUsed=9;gps.gpsInView=23;
         assert(gps.format(line,sizeof line)>0 && std::string(line).find(",0,0,0,0,1,1,1,9,23,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n")!=std::string::npos);
         gps.gpsFix=false;gps.gpsUsed=0;assert(gps.format(line,sizeof line)>0 && std::string(line).find(",1,0,1,0,23,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n")!=std::string::npos);
         // The longest line still fits the firmware's buffer.
         auto most=gps;most.atMs=most.pass=most.reportFrames=most.nodeRows=most.nodeNoRoom=most.fallbackRequests=most.feedOverflow=UINT32_MAX;
         most.recordingErrors=most.recordingRestarts=most.recordingDropped=most.faultOffset=most.faultAtMs=most.feedGiven=most.feedGivenNew=most.feedStale=UINT32_MAX;
         most.liveNodes=most.lowRows=most.highRows=most.faultStage=most.faultError=UINT32_MAX;most.localRecords=INT32_MIN;most.gpsUsed=most.gpsInView=255;
         most.btFeedGiven=most.btFeedOver=most.btFeedStale=most.btFeedConnectable=most.btFeedLongName=most.btFeedWaiting=most.feedOverNew=most.feedReplaced=UINT32_MAX;
         most.internalFree=most.internalLow=most.psramFree=most.psramLow=most.phoneHeld=most.phoneRetries=UINT32_MAX;most.phoneInterval=UINT32_MAX;most.phoneDbm=-128;
         assert(most.format(line,sizeof line)>0 && strlen(line)<sizeof line-1);
         // The Bluetooth feed's six come last but for the two of a full waiting batch: new ones turned away, and repeats that gave up their place.
         auto bt=sample;bt.btFeedGiven=900;bt.btFeedOver=7;bt.btFeedStale=3;bt.btFeedConnectable=500;bt.btFeedLongName=40;bt.btFeedWaiting=12;
         bt.feedOverNew=4;bt.feedReplaced=21;
         assert(bt.format(line,sizeof line)>0 && std::string(line).find(",0,0,0,0,0,900,7,3,500,40,12,4,21,0,0,0,0,0,0,0,0,0,0\n")!=std::string::npos);
         // Memory and the phone's link, last of all.
         auto link=sample;link.internalFree=22300;link.internalLow=11596;link.psramFree=2516072;link.psramLow=2254000;link.phoneDbm=-71;link.phoneInterval=24;link.phoneHeld=1300;link.phoneRetries=260;
         assert(link.format(line,sizeof line)>0 && std::string(line).find(",0,0,22300,11596,2516072,2254000,-71,24,1300,260,0,0\n")!=std::string::npos);}
        assert(sample.format(line,4)==0);
        auto failed=sample;failed.localRecords=-1;failed.published=false;failed.liveNodes=0;
        assert(failed.format(line,sizeof line)>0 && std::string(line).find(",0,1,0,-1,")!=std::string::npos);
    }
    {   // Twelve minutes of passes, three sources: two windows sealed at five minutes each, the third open at the end.
        Lines out;WindowJournal journal(take,&out);journal.base(42);
        uint32_t now=1000;
        for(;now<12*60000;now+=3000) {
            journal.pass("ble",counts(30),now);
            if(now%12000==1000){journal.pass("networks",counts(80),now);journal.pass("probers",counts(5),now);}
        }
        assert(journal.opened()==3 && journal.closed()==2 && journal.refused()==0 && journal.window()==420003);
        const auto r=read({out.text});
        assert(r.sessions().size()==3 && r.orphans()==0);
        assert(r.sessions()[0].id==420001 && r.sessions()[1].id==420002 && r.sessions()[2].id==420003);
        assert(r.sessions()[0].verdict==V::Sealed && r.sessions()[1].verdict==V::Sealed && r.sessions()[2].verdict==V::Unsealed);
        assert(r.sessions()[0].records==r.sessions()[0].passes+2 && r.sessions()[0].passes>100);
        // The power goes part way through a line: the window open then is unsealed, and the two before it stand.
        const std::size_t cut=out.text.rfind('\n',out.text.size()-2)-20;
        const auto after=read({out.text.substr(0,cut)});
        assert(after.sessions().size()==3 && after.sessions()[1].verdict==V::Sealed && after.sessions()[2].verdict==V::Unsealed && after.cutTails()==1);
    }
    {   // A window also closes when it holds enough passes.
        Lines out;WindowJournal::Settings settings;settings.windowPasses=10;
        WindowJournal journal(take,&out,settings);
        for(uint32_t i=0;i<35;++i)journal.pass("ble",counts(30),1000+i*100);
        const auto r=read({out.text});
        assert(r.sessions().size()==4 && r.sessions()[0].passes==10 && r.sessions()[0].verdict==V::Sealed && r.sessions()[3].passes==5 && r.sessions()[3].verdict==V::Unsealed);
    }
    {   // No room for some lines: those passes are missing from the journal and counted, and there is still no gap.
        Lines out;out.refuseEvery=4;WindowJournal::Settings settings;settings.windowPasses=20;
        WindowJournal journal(take,&out,settings);
        for(uint32_t i=0;i<200;++i)journal.pass("networks",counts(80),1000+i*100);
        assert(journal.refused()>0 && journal.passesWritten()<200);
        const auto r=read({out.text});
        for(const auto& s:r.sessions())assert(s.verdict==V::Sealed || s.verdict==V::Unsealed);
        uint32_t passes=0;for(const auto& s:r.sessions())passes+=s.passes;
        assert(passes==journal.passesWritten() && r.orphans()==0 && r.sessions().size()==journal.opened());
    }
    {   // Through the storage owner into a card that refuses a write: several files, one journal, nothing missing.
        struct Card final : LogSink {
            std::vector<std::string> files{std::string()};int writes=0,refuseAt=0;bool dead=false;
            bool write(const uint8_t* b,std::size_t n) override {
                if(dead)return false;
                if(refuseAt && ++writes==refuseAt){files.back().append(reinterpret_cast<const char*>(b),n/3);dead=true;return false;}
                files.back().append(reinterpret_cast<const char*>(b),n);return true;
            }
            bool sync() override {return !dead;}
            bool restart() override {files.emplace_back();dead=false;return true;}
        };
        static uint8_t ring[16384];
        Card card;card.refuseAt=6;
        StorageOwner::Settings how;how.chunk=512;how.flushAt=512;how.flushEveryMs=20;how.syncEveryMs=100;how.retryEveryMs=10;
        static StorageOwner* owner=nullptr;StorageOwner made(ring,sizeof ring,card,how);owner=&made;
        WindowJournal::Settings settings;settings.windowPasses=25;
        WindowJournal journal([](void*,const char* line,std::size_t n){return owner->append(line,n);},nullptr,settings);
        uint32_t now=0;
        for(uint32_t i=0;i<120;++i){now+=15;journal.pass(i%3?"ble":"networks",counts(40+i%7),now);owner->service(now);}
        assert(owner->finish(now+2000) && card.files.size()>=2 && journal.refused()==0);
        const auto r=read(card.files);
        uint32_t sealed=0,unsealed=0,passes=0,repeats=0;
        for(const auto& s:r.sessions()){sealed+=s.verdict==V::Sealed;unsealed+=s.verdict==V::Unsealed;passes+=s.passes;repeats+=s.repeats;}
        assert(r.sessions().size()==journal.opened() && sealed==journal.closed() && unsealed==1 && passes==120 && repeats>0 && r.orphans()==0);
        std::printf("windows: %u opened, %u sealed and 1 unsealed across %u files after a refused write, %u passes, %u records repeated at the join\n",
                    journal.opened(),sealed,static_cast<unsigned>(card.files.size()),passes,repeats);
    }
    std::puts("journal test passed");
}
