// The manager giving its nodes a new image (src/manager_update.h), at the desk: one board's files checked in
// the handheld's order, a whole run played frame by frame with made-up nodes, what the page says, when a run
// ends by itself, and a network's name made for one run. No radio, no card: the nodes' frames are written
// here as a node writes them and the board's answers are read as a node reads them. Made-up nodes, locally
// administered, and a made-up image.
#include "manager_update.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace lookout::manager::update;
using lookout::NodeUpdateApp;
namespace {
constexpr uint8_t net=0;
std::string hex(const uint8_t* bytes,std::size_t count) {std::string s;for(std::size_t i=0;i<count;++i){char b[3];std::snprintf(b,sizeof b,"%02x",bytes[i]);s+=b;}return s;}
// A card's two files for one board, as the tool writes them, and what can be wrong with either.
struct Card {
    bool described=true,imageThere=true,readable=true,keySigned=true;
    unsigned board=1,build=22;
    std::vector<uint8_t> image=std::vector<uint8_t>(5000,0x5A);
    uint32_t saysSize=5000;uint8_t saysDigest[32];uint8_t signature[64];
    std::string lead,extra;
    unsigned asked=0;uint32_t askedMost=0;
    Card() {for(int i=0;i<32;++i)saysDigest[i]=static_cast<uint8_t>(0xA0+i);for(int i=0;i<64;++i)signature[i]=static_cast<uint8_t>(i*3+1);}
    // A made-up digest of what is on the card: the size and a sum, spread over 32 bytes. Not SHA-256, which is the board's.
    void digestOf(uint8_t out[32]) const {
        uint32_t sum=static_cast<uint32_t>(image.size());for(uint8_t b:image)sum=sum*31+b;
        for(int i=0;i<32;++i)out[i]=static_cast<uint8_t>(sum>>(i%4*8))^static_cast<uint8_t>(i);
    }
    void agree() {saysSize=static_cast<uint32_t>(image.size());digestOf(saysDigest);}
    std::string text() const {
        char head[96];std::snprintf(head,sizeof head,"lookout_node_update=1\nboard=%u\nbuild=%u\nsize=%lu\n",board,build,static_cast<unsigned long>(saysSize));
        return lead+std::string(head)+"sha256="+hex(saysDigest,32)+"\nsignature="+hex(signature,64)+"\n"+extra;
    }
    NodeUpdateApp::Image check(uint8_t forBoard,plan::Image& out) {
        return lookout::manager::update::check(forBoard,
            [&](char* into,std::size_t room)->int {
                if(!described)return -1;
                const std::string t=text();const std::size_t n=t.size()<room?t.size():room;
                std::memcpy(into,t.data(),n);return static_cast<int>(n);
            },
            [&](const link::Offer& o) {return keySigned && !std::memcmp(o.signature,signature,64) && o.port==port;},
            [&](uint32_t most,uint32_t& bytes,uint8_t digest[32]) {
                ++asked;askedMost=most;
                if(!imageThere || !readable)return false;
                bytes=static_cast<uint32_t>(image.size()<most?image.size():most);digestOf(digest);
                return true;
            },out);
    }
};
// A node, as it speaks: its Hello, and its word on an offer.
struct Node {
    uint8_t id[3];uint16_t build;uint8_t board;
    std::vector<uint8_t> hello() const {
        link::Status s;s.build=build;s.channels=2;
        std::vector<uint8_t> f(link::helloSize);assert(link::writeHello(f.data(),f.size(),net,id,s)==link::helloSize);return f;
    }
    std::vector<uint8_t> says(uint8_t step,uint16_t ofBuild) const {
        link::UpdateState s;s.board=board;s.step=step;s.build=ofBuild;
        std::vector<uint8_t> f(link::updatedSize);assert(link::writeUpdated(f.data(),f.size(),net,id,s)==link::updatedSize);return f;
    }
};
// The board's answer to one frame, sent as the board sends it and read as a node reads it.
struct Heard {bool assigned=false,offered=false;link::Plan plan;link::Offer offer;};
Heard answer(Session& session,const std::vector<uint8_t>& frame,uint32_t now,bool radioTakes=true) {
    Heard h;uint8_t out[link::maxFrame];
    const Session::Answer a=session.take(frame.data(),frame.size(),now);
    bool assigned=false,offered=false;
    if(const std::size_t n=session.assign(out,sizeof out,a)) {
        link::Header header;assert(link::read(out,n,net,header) && header.kind==link::Assign && !std::memcmp(header.node,a.node,3));
        h.assigned=assigned=radioTakes && link::readAssign(out,n,h.plan);
    }
    if(const std::size_t n=session.offer(out,sizeof out,a)) {
        link::Header header;assert(link::read(out,n,net,header) && header.kind==link::Update && !std::memcmp(header.node,a.node,3));
        h.offered=offered=radioTakes && link::readUpdate(out,n,h.offer);
    }
    session.sent(a,assigned,offered);
    return h;
}
}
int main() {
    {   // One board's files, in the handheld's order.
        plan::Image out;out.build=7;
        Card card;card.agree();
        assert(card.check(1,out)==NodeUpdateApp::Image::Good && out.board==1 && out.build==22 && out.size==5000 && !std::memcmp(out.signature,card.signature,64));
        assert(card.askedMost==5001);                                   // Read one byte past what is described, and no further.
        const auto untouched=[&](Card c,uint8_t board,NodeUpdateApp::Image want) {
            plan::Image kept;kept.build=7;c.asked=0;
            const auto got=c.check(board,kept);
            assert(got==want && kept.build==7 && kept.size==0);         // Nothing but a good image is handed on.
            return c.asked;
        };
        Card none=card;none.described=false;
        assert(untouched(none,1,NodeUpdateApp::Image::None)==0);
        Card garbled=card;garbled.extra="extra=1\n";
        assert(untouched(garbled,1,NodeUpdateApp::Image::BadFile)==0);  // A description that does not read: the image is not looked at.
        assert(untouched(card,2,NodeUpdateApp::Image::BadFile)==0);     // The XIAO's description under the T-Dongle's name.
        Card unsignedOne=card;unsignedOne.keySigned=false;
        assert(untouched(unsignedOne,1,NodeUpdateApp::Image::NotSigned)==1);
        Card alone=card;alone.imageThere=false;
        assert(untouched(alone,1,NodeUpdateApp::Image::BadFile)==1);    // No image beside it,
        alone.keySigned=false;
        assert(untouched(alone,1,NodeUpdateApp::Image::BadFile)==1);    // which is said before an unsigned description is.
        Card empty=card;empty.image.clear();
        assert(untouched(empty,1,NodeUpdateApp::Image::BadFile)==1);
        Card shorter=card;shorter.image.resize(4999);
        assert(untouched(shorter,1,NodeUpdateApp::Image::NotTheSame)==1);
        Card longer=card;longer.image.resize(9000,0x5A);
        assert(untouched(longer,1,NodeUpdateApp::Image::NotTheSame)==1);
        Card changed=card;changed.image[2500]^=1;
        assert(untouched(changed,1,NodeUpdateApp::Image::NotTheSame)==1);
        Card both=changed;both.keySigned=false;
        assert(untouched(both,1,NodeUpdateApp::Image::NotSigned)==1);   // Unsigned is said before a changed byte, as on the handheld.
        // A description longer than is read is cut where the reading stops, and what is left does not parse.
        Card wordy=card;wordy.lead=std::string(2000,'\n');
        assert(wordy.text().size()>descriptionRoom && untouched(wordy,1,NodeUpdateApp::Image::BadFile)==0);
    }
    {   // A network for one run: a name and a passphrase a node's frame can carry, different each time.
        uint32_t seed=1;const auto dice=[&]{seed=seed*1664525u+1013904223u;return seed>>8;};
        char name[networkRoom],pass[passphraseRoom],name2[networkRoom],pass2[passphraseRoom];
        makeNetwork(name,pass,dice);makeNetwork(name2,pass2,dice);
        assert(std::strlen(name)==8 && !std::strncmp(name,"LKU-",4) && std::strlen(pass)==16 && std::strcmp(pass,pass2) && std::strcmp(name,name2));
        plan::Image image;image.board=1;image.build=22;image.size=5000;
        uint8_t frame[link::maxFrame];const uint8_t node[3]={0x02,0xB0,0x01};link::Offer read;
        const std::size_t n=link::writeUpdate(frame,sizeof frame,net,node,image.offer(port,name,pass));
        assert(n && link::readUpdate(frame,n,read) && !std::strcmp(read.network,name) && !std::strcmp(read.passphrase,pass) && read.port==8011);
    }
    {   // A whole run. The card holds the XIAO's image at build 22 and nothing for the T-Dongle.
        plan::Image xiao;xiao.board=1;xiao.build=22;xiao.size=1456096;
        for(int i=0;i<32;++i)xiao.sha256[i]=static_cast<uint8_t>(i+1);for(int i=0;i<64;++i)xiao.signature[i]=static_cast<uint8_t>(200-i);
        Session session;session.begin(net,&xiao,nullptr,nullptr,"LKU-TEST","abcdefgh23456789");
        Ending ending;ending.began(0,5);
        Node a{{0x02,0xB0,0x01},21,1},b{{0x02,0xB0,0x02},21,1},dongle{{0x02,0xB0,0x03},21,2},old{{0x02,0xB0,0x04},10,1},level{{0x02,0xB0,0x05},22,1};
        NodeUpdateApp::View view;
        const auto counts=[&]{session.fill(view);return view.counts;};
        assert(counts().heard==0 && view.now==NodeUpdateApp::Now::Waiting && ending.step(view.counts,1000)==Ending::Why::No);

        // Every Hello is answered with two channels to listen on; the first node to be done has the offer with it.
        Heard h=answer(session,a.hello(),1000);
        assert(h.assigned && h.plan.count==2 && h.plan.channels[0]==6 && h.plan.channels[1]==11 && !h.plan.active && !h.plan.bluetooth);
        assert(h.offered && h.offer.board==1 && h.offer.build==22 && h.offer.size==1456096 && h.offer.port==8011 && !std::memcmp(h.offer.sha256,xiao.sha256,32) &&
               !std::memcmp(h.offer.signature,xiao.signature,64) && !std::strcmp(h.offer.network,"LKU-TEST") && !std::strcmp(h.offer.passphrase,"abcdefgh23456789"));
        // One node at a time: the others are assigned and wait.
        for(const Node* n:{&b,&dongle,&old,&level}){h=answer(session,n->hello(),1100);assert(h.assigned && !h.offered);}
        assert(counts().heard==5 && view.counts.toDo==3 && view.counts.tooOld==1 && view.counts.current==1 && view.now==NodeUpdateApp::Now::Offering);
        assert(ending.step(view.counts,1200)==Ending::Why::No);

        // It takes the offer, fetches, and restarts.
        answer(session,a.says(link::Taken,22),1500);assert((counts(),view.now)==NodeUpdateApp::Now::Fetching);
        h=answer(session,b.hello(),3000);assert(h.assigned && !h.offered);         // Not b's turn while a fetches.
        answer(session,a.says(link::Fetched,22),20000);assert((counts(),view.now)==NodeUpdateApp::Now::Restarting);
        a.build=22;
        h=answer(session,a.hello(),26000);assert(h.assigned && !h.offered && (counts(),view.now)==NodeUpdateApp::Now::OnTrial);
        answer(session,a.says(link::Kept,22),28000);
        assert(counts().kept==1 && view.counts.toDo==2);

        // Then the next. A radio that refuses the offer is counted, and the offer goes again with the next Hello.
        h=answer(session,b.hello(),29000,false);assert(!h.offered);
        h=answer(session,b.hello(),31000);assert(h.offered && h.offer.build==22);
        answer(session,b.says(link::Taken,22),31500);
        answer(session,b.says(link::NotJoined,22),52000);                           // It could not join: tried again, three times in all.
        assert(counts().failed==0 && view.lastFailure==link::NotJoined && view.counts.toDo==2);
        // The T-Dongle is offered the one image there is, says which board it is, and has none.
        h=answer(session,dongle.hello(),53000);assert(h.offered && h.offer.board==1);
        answer(session,dongle.says(link::WrongBoard,22),53500);
        assert(counts().noImage==1 && view.counts.toDo==1);
        h=answer(session,b.hello(),54000);assert(h.offered);
        answer(session,b.says(link::Taken,22),54500);answer(session,b.says(link::Fetched,22),70000);
        b.build=22;answer(session,b.hello(),76000);answer(session,b.says(link::Kept,22),78000);
        assert(counts().heard==5 && view.counts.kept==2 && view.counts.current==1 && view.counts.tooOld==1 && view.counts.noImage==1 && view.counts.failed==0 && view.counts.toDo==0);
        assert(view.now==NodeUpdateApp::Now::AllDone);

        // No node left to update: the run ends once that has stood for twenty seconds.
        assert(ending.step(view.counts,78000)==Ending::Why::No && ending.step(view.counts,97999)==Ending::Why::No && ending.step(view.counts,98000)==Ending::Why::Done);

        // What the cable is told.
        const Tally& t=session.tally();
        assert(t.hellos==12 && t.offers==4 && t.offersRefused==1 && t.assignsRefused==1 && t.words==9);
        assert(t.taken==3 && t.fetched==2 && t.kept==2 && t.notJoined==1 && t.wrongBoard==1 && t.wentBack==0 && t.notNewer==0 && t.badSignature==0 && t.tooLarge==0 &&
               t.notFetched==0 && t.notTheSame==0 && t.notWritten==0);

        // Frames that are not for this: another network's, another kind, a short one, a word from a node never heard.
        const Tally before=t;
        auto other=a.hello();other[4]=7;answer(session,other,99000);
        std::vector<uint8_t> report(40,0);const uint8_t id[3]={0x02,0xB0,0x01};link::ReportWriter w(report.data(),report.size());assert(w.begin(net,id,1));
        Heard none=answer(session,report,99000);assert(!none.assigned && !none.offered);
        auto cut=a.hello();cut.pop_back();none=answer(session,cut,99000);assert(!none.assigned);
        Node stranger{{0x02,0xB0,0x77},21,1};answer(session,stranger.says(link::Kept,22),99000);
        assert(session.tally().hellos==before.hellos && counts().heard==5 && view.counts.kept==2);

        // A new run starts from nothing.
        session.begin(net,&xiao,nullptr,nullptr,"LKU-NEXT","abcdefgh23456789");
        assert(counts().heard==0 && session.tally().hellos==0 && view.lastFailure==0);
    }
    {   // When a run ends by itself.
        plan::Run::Counts c;Ending e;
        e.began(1000,3);
        // No node at all: five minutes, then back.
        assert(e.step(c,1000+299999)==Ending::Why::No && e.step(c,1000+300000)==Ending::Why::NoNodes);
        // Fewer heard than were being managed: all done is not believed until a minute has passed.
        e.began(1000,3);c.heard=2;c.current=2;
        assert(e.step(c,2000)==Ending::Why::No && e.step(c,30000)==Ending::Why::No && e.step(c,60999)==Ending::Why::No && e.step(c,61000)==Ending::Why::Done);
        // As many as were managed: twenty seconds of nothing to do.
        e.began(1000,3);c.heard=3;c.current=3;
        assert(e.step(c,5000)==Ending::Why::No && e.step(c,24999)==Ending::Why::No && e.step(c,25000)==Ending::Why::Done);
        // One with something to do starts the count again.
        e.began(1000,3);
        assert(e.step(c,5000)==Ending::Why::No);
        c.current=2;c.toDo=1;assert(e.step(c,20000)==Ending::Why::No && e.step(c,200000)==Ending::Why::No);
        c.toDo=0;c.kept=1;assert(e.step(c,210000)==Ending::Why::No && e.step(c,229999)==Ending::Why::No && e.step(c,230000)==Ending::Why::Done);
        // Failed nodes are done with too; and none was being managed at START: whoever comes is enough.
        e.began(0,0);c=plan::Run::Counts{};c.heard=1;c.failed=1;
        assert(e.step(c,100)==Ending::Why::No && e.step(c,20100)==Ending::Why::Done);
        // Never longer than the handheld's half hour, whatever is going on.
        e.began(0,3);c=plan::Run::Counts{};c.heard=3;c.toDo=3;
        assert(e.step(c,1799999)==Ending::Why::No && e.step(c,1800000)==Ending::Why::TooLong);
        // The board's clock going round changes nothing.
        e.began(0xFFFFF000u,1);c=plan::Run::Counts{};c.heard=1;c.kept=1;
        assert(e.step(c,0xFFFFFF00u)==Ending::Why::No && e.step(c,0xFFFFFF00u+20000u)==Ending::Why::Done);
    }
    {   // The page is drawn again only when something it shows has changed.
        NodeUpdateApp::View a,b;assert(same(a,b));
        b.stays=true;assert(!same(a,b));b=a;b.over=true;assert(!same(a,b));b=a;b.counts.kept=1;assert(!same(a,b));
        b=a;b.percent=1;assert(!same(a,b));b=a;b.build[2]=1;assert(!same(a,b));b=a;b.now=NodeUpdateApp::Now::Offering;assert(!same(a,b));
    }
    std::puts("manager update: the card's files in the handheld's order, a run of five nodes frame by frame, its end and its counts");
}
