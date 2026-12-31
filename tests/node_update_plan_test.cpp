// Updating nodes over the air: an image's description read, and whose turn it is at each word
// from a node. Made-up nodes and a made-up image.
#include "node_update_plan.h"
#include "node_diagnostics.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace lookout::nodeupdate;
namespace nl=skateboard::core::nodelink;

static std::string description(unsigned board=1,unsigned build=11,unsigned long size=1475904) {
    std::string sha,signature;
    for(int i=0;i<32;++i){char b[3];std::snprintf(b,sizeof b,"%02x",0xa0+i);sha+=b;}
    for(int i=0;i<64;++i){char b[3];std::snprintf(b,sizeof b,"%02x",i*3+1);signature+=b;}
    char head[96];std::snprintf(head,sizeof head,"lookout_node_update=1\nboard=%u\nbuild=%u\nsize=%lu\n",board,build,size);
    return std::string(head)+"sha256="+sha+"\nsignature="+signature+"\n";
}
static bool parses(const std::string& text,Image* out=nullptr) {Image image;const bool ok=parseDescription(text.data(),text.size(),image);if(ok && out)*out=image;return ok;}
static std::string swapped(std::string text,const std::string& from,const std::string& to) {
    const auto at=text.find(from);assert(at!=std::string::npos);
    return text.replace(at,from.size(),to);
}
static nl::UpdateState said(uint8_t step,uint8_t board=1,uint16_t build=11) {nl::UpdateState s;s.board=board;s.step=step;s.build=build;return s;}

int main() {
    {   // A description, as the tool writes it.
        Image image;assert(parses(description(),&image));
        assert(image.board==1 && image.build==11 && image.size==1475904 && image.sha256[0]==0xa0 && image.sha256[31]==0xbf && image.signature[0]==1 && image.signature[63]==190);
        assert(parses(swapped(description(),"\n","\r\n")));                                    // A file that passed through another system's editor.
        assert(parses(description()+"\n\n"));
        // The offer made from it carries the same, and where to fetch.
        const nl::Offer offer=image.offer(8011,"MADE-UP-NET","sixteen-letters!");
        assert(offer.board==1 && offer.build==11 && offer.size==1475904 && offer.port==8011 && !std::memcmp(offer.sha256,image.sha256,32) && !std::memcmp(offer.signature,image.signature,64));
        uint8_t frame[nl::maxFrame];const uint8_t node[3]={2,0,1};
        assert(nl::writeUpdate(frame,sizeof frame,0,node,offer));
        // Refused: not one, a part missing, a part twice, a part it does not know, a number or a
        // run of hex that is not one, an image larger than a node has room for.
        assert(!parses("") && !parses("board=1\n") && !parses(swapped(description(),"lookout_node_update=1","lookout_node_update=2")));
        for(const char* part:{"lookout_node_update=1\n","board=1\n","build=11\n","size=1475904\n"})assert(!parses(swapped(description(),part,"")));
        assert(!parses(swapped(description(),"sha256=","sha255=")) && !parses(swapped(description(),"signature=","sig=")));
        assert(!parses(description()+"board=1\n") && !parses(description()+"extra=1\n") && !parses(description()+"no equals sign\n"));
        assert(!parses(description(0)) && !parses(description(256)) && !parses(description(1,0)) && !parses(description(1,65536)) && !parses(description(1,11,0)));
        assert(parses(description(1,11,largestImage)) && !parses(description(1,11,largestImage+1)));
        assert(!parses(swapped(description(),"build=11","build=1x")) && !parses(swapped(description(),"build=11","build=")) && !parses(swapped(description(),"build=11","build=-1")));
        assert(!parses(swapped(description(),"sha256=a0","sha256=A0")) && !parses(swapped(description(),"sha256=a0","sha256=g0")) && !parses(swapped(description(),"sha256=a0","sha256=")));
        assert(!parses(swapped(description(),"signature=01","signature=0")));
        char path[32];imagePath(path,sizeof path,2);assert(!std::strcmp(path,"/lookout_node_2.bin"));
        descriptionPath(path,sizeof path,1);assert(!std::strcmp(path,"/lookout_node_1.upd"));
    }
    Image xiao,dongle;assert(parses(description(1,11),&xiao) && parses(description(2,11),&dongle));
    const uint8_t a[3]={2,0,1},b[3]={2,0,2},c[3]={2,0,3},d[3]={2,0,4};
    using S=Run::State;
    {   // Nothing to do: a node already on the build, and one from before nodes could do this.
        Run run;run.images(&xiao,nullptr);
        const Image* offer=run.hello(a,11,1000);assert(!offer && run.node(0).state==S::Current);   // Already there.
        offer=run.hello(b,10,1100);assert(!offer && run.node(1).state==S::TooOld);                  // From before nodes could: USB.
        assert(!run.target() && run.counts().heard==2 && run.counts().current==1 && run.counts().tooOld==1 && !run.counts().toDo);
    }
    {   // One node, start to finish; a second waits its turn and goes next.
        Run run;Image later=xiao;later.build=12;run.images(&later,nullptr);
        const Image* offer=run.hello(a,11,1000);
        assert(offer && offer->build==12 && run.target()==&run.node(0) && run.node(0).state==S::Offered && run.node(0).offers==1);
        assert(!run.hello(b,11,1200) && run.node(1).state==S::Waiting);                         // Not its turn.
        assert(run.hello(a,11,3200) && run.node(0).offers==2);                                  // Asked again at each hello until it answers.
        run.updated(a,said(nl::Taken,1,12),3300);assert(run.node(0).state==S::Fetching && run.node(0).board==1);
        assert(!run.hello(a,11,5000) && !run.hello(b,11,5100));                                 // Nothing more to say while it fetches.
        run.updated(a,said(nl::Fetched,1,12),20000);assert(run.node(0).state==S::Restarting);
        assert(!run.hello(a,12,26000) && run.node(0).state==S::Trial);                          // Back on the new build, on trial.
        run.tick(30000);assert(run.target()==&run.node(0));
        run.updated(a,said(nl::Kept,1,12),28000);
        assert(run.node(0).state==S::Kept && run.node(0).build==12 && !run.target() && run.counts().kept==1 && run.counts().toDo==1);
        offer=run.hello(b,11,30000);assert(offer && run.target()==&run.node(1));                // The next one's turn.
        assert(!run.hello(a,12,31000) && run.node(0).state==S::Kept);
    }
    {   // A node of the other board says so and is offered its own image; with none on the card, it is left alone.
        Run run;run.images(&xiao,&dongle);
        assert(run.hello(a,10,0)==nullptr);                                                     // Too old, whatever its board.
        Run both;Image x12=xiao,d12=dongle;x12.build=12;d12.build=12;both.images(&x12,&d12);
        const Image* offer=both.hello(a,11,1000);assert(offer && offer->board==boardXiao);      // Not known yet: the XIAO's image first.
        both.updated(a,said(nl::WrongBoard,boardDongle,12),1100);
        assert(both.node(0).state==S::Waiting && both.node(0).board==boardDongle && both.target()==&both.node(0));
        offer=both.hello(a,11,3000);assert(offer && offer->board==boardDongle);
        Run one;one.images(&x12,nullptr);
        assert(one.hello(a,11,1000));
        one.updated(a,said(nl::WrongBoard,boardDongle,12),1100);
        assert(one.node(0).state==S::NoImage && !one.target() && one.counts().noImage==1);
        assert(!one.hello(a,11,3000) && one.node(0).state==S::NoImage);
        // The later build is offered first to a node that has not said its board.
        Run later;Image d13=dongle;d13.build=13;later.images(&x12,&d13);
        offer=later.hello(a,11,0);assert(offer && offer->board==boardDongle && offer->build==13);
        // A third board, the S31: its image has the latest build, so a node that has not said its board is offered
        // it first. A C5 node refuses it, says which it is, and is then up to date on its own board's image; the
        // S31 takes it. With none on the card for it, an S31 node is left alone.
        {
            const uint8_t c5[3]={0x10,0x20,0x31},s31[3]={0x10,0x20,0x32};
            Image x20=xiao,s3101=xiao;x20.build=20;s3101.board=boardS31;s3101.build=3101;
            Run three;three.images(&x20,nullptr,&s3101);
            offer=three.hello(c5,20,0);assert(offer && offer->board==boardS31 && offer->build==3101);
            three.updated(c5,said(nl::WrongBoard,boardXiao,3101),100);
            assert(three.node(0).state==S::Current && three.node(0).board==boardXiao && !three.target());
            assert(!three.hello(c5,20,2000));
            offer=three.hello(s31,3100,3000);assert(offer && offer->board==boardS31 && three.target()==&three.node(1));
            three.updated(s31,said(nl::Taken,boardS31,3101),3100);assert(three.node(1).state==S::Fetching && three.node(1).board==boardS31);
            Run none;none.images(&x20,nullptr);
            assert(!none.hello(s31,3100,0) && none.node(0).state==S::Current);                  // Its build is past the only image: never offered.
            Run later;Image x3200=xiao;x3200.build=3200;later.images(&x3200,nullptr);
            assert(later.hello(s31,3100,0));later.updated(s31,said(nl::WrongBoard,boardS31,3200),100);
            assert(later.node(0).state==S::NoImage && later.counts().noImage==1);
        }
        // A node that says the image is no newer than its own is up to date.
        Run same;same.images(&x12,nullptr);
        assert(same.hello(a,11,0));same.updated(a,said(nl::NotNewer,1,12),100);
        assert(same.node(0).state==S::Current && !same.target());
    }
    {   // Failures: tried three times, then left; a bad signature is not tried again.
        Run run;Image x12=xiao;x12.build=12;run.images(&x12,nullptr);
        for(int attempt=1;attempt<=3;++attempt) {
            assert(run.hello(a,11,attempt*10000u) && run.target()==&run.node(0));
            run.updated(a,said(nl::Taken,1,12),attempt*10000u+100);
            run.updated(a,said(nl::NotJoined,1,12),attempt*10000u+5000);
            assert(!run.target() && run.node(0).tries==attempt && run.node(0).state==(attempt<3?S::Waiting:S::Failed));
        }
        assert(run.node(0).why==nl::NotJoined && run.lastFailure()==nl::NotJoined && run.counts().failed==1 && !run.hello(a,11,50000));
        // Having failed, it gives its turn to another.
        assert(run.hello(b,11,51000) && run.target()==&run.node(1));
        run.updated(b,said(nl::BadSignature,1,12),51100);
        assert(run.node(1).state==S::Failed && run.node(1).why==nl::BadSignature && run.node(1).tries==0 && !run.target());
        assert(run.hello(c,11,52000));run.updated(c,said(nl::Taken,1,12),52100);run.updated(c,said(nl::Fetched,1,12),60000);
        run.updated(c,said(nl::WentBack,1,11),70000);                                           // The new image did not keep.
        assert(run.node(2).state==S::Waiting && run.node(2).tries==1 && run.lastFailure()==nl::WentBack);
        // A word that fits no state changes nothing: a failure from a node that was offered nothing.
        run.updated(d,said(nl::NotFetched,1,12),71000);
        assert(run.hello(d,11,72000));
        Run quiet;quiet.images(&x12,nullptr);
        quiet.hello(a,11,0);quiet.updated(b,said(nl::Kept,1,12),10);                            // From a node never heard: nothing.
        assert(quiet.counts().heard==1);
    }
    {   // Going quiet: never answering the offer, or silent part way.
        Run run;Image x12=xiao;x12.build=12;run.images(&x12,nullptr);
        for(unsigned i=0;i<Run::mostOffers;++i)assert(run.hello(a,11,i*2000u));
        assert(!run.hello(a,11,30000) && run.node(0).state==S::Failed && run.node(0).why==Run::NoAnswer && !run.target());
        // Offered, then not heard for half a minute: its turn passes, and it may have another.
        assert(run.hello(b,11,40000));run.tick(40000+Run::silentMs-1);assert(run.target());
        run.tick(40000+Run::silentMs);assert(!run.target() && run.node(1).state==S::Waiting && run.node(1).offers==0);
        // Fetching, and no word in time.
        assert(run.hello(b,11,100000));run.updated(b,said(nl::Taken,1,12),100100);
        run.tick(100100+Run::fetchMs-1);assert(run.node(1).state==S::Fetching);
        run.tick(100100+Run::fetchMs);assert(run.node(1).state==S::Waiting && run.node(1).tries==1 && run.lastFailure()==Run::NoWord && !run.target());
        // Restarting, and never seen again; on trial, and never kept.
        assert(run.hello(b,11,400000));run.updated(b,said(nl::Fetched,1,12),400100);
        run.tick(400100+Run::restartMs);assert(run.node(1).tries==2 && run.node(1).state==S::Waiting);
        assert(run.hello(b,11,600000));run.updated(b,said(nl::Fetched,1,12),600100);assert(!run.hello(b,12,610000) && run.node(1).state==S::Trial);
        run.tick(610000+Run::trialMs);assert(run.node(1).state==S::Failed && run.node(1).why==Run::NoWord);
        run.updated(b,said(nl::Kept,1,12),800000);assert(run.node(1).state==S::Kept);           // Late, but it said so.
    }
    {   // Every node a board takes has a place in one run, and each is brought to the new build in its turn: none is left under ALL DONE.
        static_assert(Run::most>=lookout::mostNodes,"a run must have room for every node a board takes");
        Run run;Image later=xiao;later.build=12;run.images(&later,nullptr);uint32_t now=0;constexpr unsigned all=lookout::mostNodes;uint16_t build[all];
        for(auto& b:build)b=11;
        for(unsigned round=0;round<all*8 && run.counts().kept<all;++round)for(unsigned i=0;i<all;++i) {
            const uint8_t id[3]={2,3,static_cast<uint8_t>(i)};now+=100;
            if(!run.hello(id,build[i],now))continue;
            run.updated(id,said(nl::Fetched,1,12),now);build[i]=12;run.hello(id,12,now+50);run.updated(id,said(nl::Kept,1,12),now+60);
        }
        const auto c=run.counts();assert(c.heard==all && c.kept==all && !c.toDo && !c.failed && !run.turnedAway());
    }
    {   // More nodes than there is room for: the rest are turned away and counted.
        Run run;run.images(&xiao,nullptr);
        for(unsigned i=0;i<Run::most+3;++i){const uint8_t id[3]={2,1,static_cast<uint8_t>(i)};run.hello(id,10,i);}
        assert(run.counts().heard==Run::most && run.turnedAway()==3);
    }
    std::printf("node update plan: a description read and refused, turns taken, the other board, failures tried again, silence timed out\n");
}
