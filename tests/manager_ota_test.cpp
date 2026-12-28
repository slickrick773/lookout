// The 4.3" board's own update (src/manager_ota.h), at the desk: the build stamp read and two builds put in
// order, a description read, the card's files checked in order with the dear step last, one update played
// from the check to the restart and stopped at each rule, an image on trial kept or given up, and the cable's
// words. No card, no flash: a made-up image and a made-up digest.
#include "manager_ota.h"
#include "board_update_key.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace lookout::manager::ota;
namespace {
std::string hex(const uint8_t* bytes,std::size_t count) {std::string s;for(std::size_t i=0;i<count;++i){char b[3];std::snprintf(b,sizeof b,"%02x",bytes[i]);s+=b;}return s;}
Stamp stamp(const char* text) {Stamp s;const bool ok=parseStamp(text,s);assert(ok);(void)ok;return s;}

// A card's two files, as a tool would write them, and what can be wrong with either.
struct Card {
    bool described=true,readable=true,keySigned=true;
    unsigned board=boardManager43;
    std::string version="0.4.0",commit="0A1B2C3";
    std::vector<uint8_t> image=std::vector<uint8_t>(6000,0x5A);
    uint32_t saysSize=6000;uint8_t saysDigest[32];uint8_t signature[64];
    std::string lead,extra;
    unsigned signedAsked=0,hashAsked=0;uint32_t askedMost=0;
    Card() {for(int i=0;i<64;++i)signature[i]=static_cast<uint8_t>(i*5+3);agree();}
    // A made-up digest of what is on the card. Not SHA-256, which is the board's.
    void digestOf(uint8_t out[32]) const {
        uint32_t sum=static_cast<uint32_t>(image.size());for(uint8_t b:image)sum=sum*31+b;
        for(int i=0;i<32;++i)out[i]=static_cast<uint8_t>(sum>>(i%4*8))^static_cast<uint8_t>(i);
    }
    void agree() {saysSize=static_cast<uint32_t>(image.size());digestOf(saysDigest);}
    std::string text() const {
        char head[160];std::snprintf(head,sizeof head,"lookout_board_update=1\nboard=%u\nversion=%s\ncommit=%s\nsize=%lu\n",board,version.c_str(),commit.c_str(),static_cast<unsigned long>(saysSize));
        return lead+std::string(head)+"sha256="+hex(saysDigest,32)+"\nsignature="+hex(signature,64)+"\n"+extra;
    }
    Why check(uint32_t slot,bool key,Image& out) {
        return examine(boardManager43,slot,key,
            [&](char* into,std::size_t room)->int {
                if(!described)return -1;
                const std::string t=text();const std::size_t n=t.size()<room?t.size():room;
                std::memcpy(into,t.data(),n);return static_cast<int>(n);
            },
            [&](const Image&){++signedAsked;return keySigned;},
            [&](uint32_t most,uint32_t& bytes,uint8_t digest[32]) {
                ++hashAsked;askedMost=most;
                if(!readable)return false;
                bytes=static_cast<uint32_t>(image.size()<most?image.size():most);digestOf(digest);
                return true;
            },out);
    }
};
constexpr uint32_t slot=0x5F0000;

void stamps() {
    Stamp s;
    assert(parseStamp("0.3.0-02B441D",s) && s.major==0 && s.minor==3 && s.patch==0 && s.commit==0x02B441D && !s.changed);
    assert(parseStamp("1.12.7-abcdef0+",s) && s.major==1 && s.minor==12 && s.patch==7 && s.commit==0xABCDEF0 && s.changed);
    // What a build with no commit to read says, and what is not whole.
    for(const char* bad:{"UNKNOWN","","0.3.0","0.3-02B441D","0.3.0-02B441","0.3.0-02B441DD","0.3.0-02B441G","0.3.0.1-02B441D","0..0-02B441D","a.3.0-02B441D","0.3.0-02B441D++","70000.0.0-02B441D","-02B441D","0.3.0-"})
        assert(!parseStamp(bad,s));
    assert(s.major==1);                                         // A stamp that does not read leaves what was there.
    // Only the numbers put one after another.
    const Stamp running=stamp("0.3.0-02B441D");
    assert(compare(stamp("0.3.1-0000001"),&running)==Than::Later);
    assert(compare(stamp("0.4.0-0000001"),&running)==Than::Later);
    assert(compare(stamp("1.0.0-0000001"),&running)==Than::Later);
    {const Stamp nine=stamp("0.9.9-0000001");assert(compare(stamp("0.10.0-0000001"),&nine)==Than::Later);}   // Numbers, not letters.
    assert(compare(stamp("0.2.9-FFFFFFF"),&running)==Than::Earlier);
    assert(compare(stamp("0.3.0-02B441D"),&running)==Than::Same);
    assert(compare(stamp("0.3.0-02B441E"),&running)==Than::Beside);
    const Stamp changed=stamp("0.3.0-02B441D+");
    assert(compare(stamp("0.3.0-02B441D"),&changed)==Than::Beside);  // The running one had changes: not the same build.
    assert(compare(stamp("0.3.1-02B441D"),&changed)==Than::Later);
    assert(compare(stamp("9.9.9-02B441D"),nullptr)==Than::Unsure);
}

void descriptions() {
    Card card;Image image;
    const std::string good=card.text();
    assert(parseDescription(good.data(),good.size(),image));
    assert(image.board==boardManager43 && image.stamp==stamp("0.4.0-0A1B2C3") && image.size==6000);
    assert(!std::memcmp(image.sha256,card.saysDigest,32) && !std::memcmp(image.signature,card.signature,64));
    // Line ends of either kind, and an empty line.
    std::string dos;for(char c:good){if(c=='\n')dos+='\r';dos+=c;}
    assert(parseDescription(dos.data(),dos.size(),image));
    const std::string spaced=good+"\n";
    assert(parseDescription(spaced.data(),spaced.size(),image));
    const auto refused=[&](const std::string& text){Image kept;kept.size=77;const bool ok=parseDescription(text.data(),text.size(),kept);assert(kept.size==77 || ok);return !ok;};
    assert(refused(""));
    assert(refused(good+"note=1\n"));                           // A line it does not know.
    assert(refused(good+"board=1\n"));                          // Twice.
    assert(refused(good.substr(good.find('\n')+1)));            // Does not say it is one.
    {Card c;c.lead="lookout_node_update=1\n";assert(refused(c.text()));}   // A node's description is not a board's.
    {Card c;c.version="0.4";assert(refused(c.text()));}
    {Card c;c.version="0.4.0+";assert(refused(c.text()));}      // No place for a build with changes.
    {Card c;c.commit="0A1B2C";assert(refused(c.text()));}
    {Card c;c.board=0;assert(refused(c.text()));}
    {Card c;c.board=256;assert(refused(c.text()));}
    {Card c;c.saysSize=0;assert(refused(c.text()));}
    {std::string t=good;t.replace(t.find("sha256=")+7,2,"zz");assert(refused(t));}
    {std::string t=good;t.erase(t.find("signature=")+10,2);assert(refused(t));}
    {std::string t=good;t.replace(t.find("size=6000"),9,"size=99999999999");assert(refused(t));}
    // What is signed: the letters, and every fact a change of which is a change of what runs.
    uint8_t a[signedSize],b[signedSize];
    signedBytes(image,a);
    assert(!std::memcmp(a,"LBU1",4) && a[4]==boardManager43 && a[5]==0 && a[7]==4 && a[9]==0);
    assert(a[11]==0xC3 && a[12]==0xB2 && a[13]==0xA1 && a[14]==0x00);
    assert(a[15]==0x70 && a[16]==0x17 && a[17]==0 && a[18]==0);             // 6000.
    assert(!std::memcmp(a+19,image.sha256,32));
    for(int field=0;field<7;++field) {
        Image other=image;
        switch(field){case 0:other.board=2;break;case 1:++other.stamp.major;break;case 2:++other.stamp.minor;break;case 3:++other.stamp.patch;break;
                      case 4:++other.stamp.commit;break;case 5:++other.size;break;default:other.sha256[31]^=1;break;}
        signedBytes(other,b);
        assert(std::memcmp(a,b,signedSize));
    }
}

void keys() {
    // The placeholder is no key: all zeros, as the header is tracked until the owner bakes his key in
    // (tools/board_image.py pub). The header itself is not asked here: once it holds a key this must still pass.
    static const uint8_t placeholder[65]{};
    assert(!keySet(placeholder));(void)lookout::boardUpdateKey;
    uint8_t key[65]{};
    key[0]=0x04;assert(!keySet(key));
    key[40]=1;assert(keySet(key));
    key[0]=0x02;assert(!keySet(key));
}

void examined() {
    Image image;
    {Card c;assert(c.check(slot,true,image)==Why::None && image.size==6000 && c.signedAsked==1 && c.hashAsked==1 && c.askedMost==6001);}
    {Card c;c.described=false;assert(c.check(slot,true,image)==Why::NoImage && !c.signedAsked && !c.hashAsked);}
    {Card c;c.extra="what=1\n";assert(c.check(slot,true,image)==Why::BadFile && !c.signedAsked && !c.hashAsked);}
    {Card c;c.extra=std::string(2000,'\n');assert(c.check(slot,true,image)==Why::BadFile);}          // Longer than is read.
    {Card c;c.board=2;assert(c.check(slot,true,image)==Why::WrongBoard && !c.signedAsked && !c.hashAsked);}
    {Card c;assert(c.check(0,true,image)==Why::NoSlot && !c.signedAsked && !c.hashAsked);}           // A board on the table from before.
    {Card c;assert(c.check(5999,true,image)==Why::TooLarge && !c.signedAsked && !c.hashAsked);}
    {Card c;assert(c.check(6000,true,image)==Why::None);}
    // No key: refused before the signature is tried and before the image is read.
    {Card c;assert(c.check(slot,false,image)==Why::NoKey && !c.signedAsked && !c.hashAsked);}
    {Card c;c.keySigned=false;assert(c.check(slot,true,image)==Why::NotSigned && c.signedAsked==1 && !c.hashAsked);}   // The image is not read for a signature that is not the key's.
    {Card c;c.readable=false;assert(c.check(slot,true,image)==Why::BadFile);}
    {Card c;c.image.push_back(0);assert(c.check(slot,true,image)==Why::NotTheSame);}                 // A byte longer than it says.
    {Card c;c.image.pop_back();assert(c.check(slot,true,image)==Why::NotTheSame);}
    {Card c;c.image[100]^=1;assert(c.check(slot,true,image)==Why::NotTheSame);}
    {Card c;Image kept;kept.size=5;c.image[0]^=1;assert(c.check(slot,true,kept)!=Why::None && kept.size==5);}   // Nothing is given out of a refusal.
}

Image offered(const char* build) {Image i;i.board=boardManager43;i.stamp=stamp(build);i.size=10000;return i;}

void updates() {
    using State=Update::State;
    const Stamp running=stamp("0.3.0-02B441D");const Busy clear;
    // The whole of it.
    {
        Update u;
        assert(u.state()==State::Idle && !u.inHand() && u.percent()==0);
        assert(u.apply(clear,true)==Why::NoImage && u.state()==State::Idle);    // Nothing was offered.
        assert(u.check(clear) && u.state()==State::Checking && u.inHand());
        assert(!u.check(clear) && u.state()==State::Checking);                  // One at a time.
        u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);
        assert(u.state()==State::Offered && u.than()==Than::Later && !u.inHand() && u.counts().total==10000);
        assert(u.apply(clear,false)==Why::None && u.state()==State::Fetching && u.percent()==0);
        assert(u.wrote(2500,clear) && u.percent()==25);
        assert(u.wrote(2500,clear) && u.percent()==50);
        assert(u.wrote(5000,clear) && u.percent()==100);
        u.fetched(Why::None);assert(u.state()==State::Verifying && u.percent()==100);
        u.verified(true);assert(u.state()==State::Ready);
        u.set(true);assert(u.state()==State::Restarting && u.inHand());
        u.stop();assert(u.state()==State::Restarting);                          // Too late to stop.
        const auto& c=u.counts();
        assert(c.checks==1 && c.offers==1 && c.applies==1 && c.refusals==0 && c.restarts==1 && c.written==10000);
    }
    // Not while recording, nor while nodes are given an image, nor while a drive is sent, nor on trial: not even a look.
    for(int what=0;what<4;++what) {
        Busy busy;Why why=Why::None;
        switch(what){case 0:busy.recording=true;why=Why::Recording;break;case 1:busy.nodesUpdating=true;why=Why::NodesUpdating;break;
                     case 2:busy.sending=true;why=Why::Sending;break;default:busy.onTrial=true;why=Why::OnTrial;break;}
        Update u;
        assert(!u.check(busy) && u.state()==State::Refused && u.why()==why && u.counts().checks==0);
        // Clear at the look, busy at the asking: the offer stands and nothing is written.
        assert(u.check(clear));u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);
        assert(u.apply(busy,false)==why && u.state()==State::Offered && u.why()==why && u.counts().applies==0);
        assert(u.apply(clear,false)==Why::None && u.state()==State::Fetching);
    }
    {Busy all;all.recording=all.nodesUpdating=all.sending=all.onTrial=true;assert(all.why()==Why::Recording);}
    // A recording begun while it writes: stopped, and nothing made to start.
    {
        Update u;u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);u.apply(clear,false);
        assert(u.wrote(4000,clear));
        Busy recording;recording.recording=true;
        assert(!u.wrote(1000,recording) && u.state()==State::Refused && u.why()==Why::Recording);
        assert(!u.wrote(1000,clear));                                           // Nothing more is taken.
        u.fetched(Why::None);u.verified(true);u.set(true);
        assert(u.state()==State::Refused && u.counts().restarts==0);
        // Nodes given an image meanwhile do not cut a write short: only a recording does.
    }
    // Never an earlier build, nor one beside the running one, without its being asked for by name.
    for(const char* build:{"0.2.0-0A1B2C3","0.3.0-0A1B2C3"}) {
        Update u;u.check(clear);u.found(Why::None,offered(build),&running);
        assert(u.state()==State::Offered && u.than()!=Than::Later);
        assert(u.apply(clear,false)==Why::NotLater && u.state()==State::Offered && u.counts().applies==0);
        assert(u.apply(clear,true)==Why::None && u.state()==State::Fetching);
    }
    {   // The running build's stamp unreadable: the same.
        Update u;u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),nullptr);
        assert(u.than()==Than::Unsure && u.apply(clear,false)==Why::NotLater && u.apply(clear,true)==Why::None);
    }
    {   // The build that is running is not offered at all.
        Update u;u.check(clear);u.found(Why::None,offered("0.3.0-02B441D"),&running);
        assert(u.state()==State::Refused && u.why()==Why::UpToDate && u.apply(clear,true)==Why::UpToDate && u.state()==State::Refused);
    }
    // What the check found wrong is why.
    for(Why why:{Why::NoCard,Why::NoImage,Why::BadFile,Why::WrongBoard,Why::NoSlot,Why::TooLarge,Why::NoKey,Why::NotSigned,Why::NotTheSame}) {
        Update u;u.check(clear);u.found(why,Image{},&running);
        assert(u.state()==State::Refused && u.why()==why && u.counts().offers==0 && u.counts().refusals==1);
        assert(u.apply(clear,true)==why && u.state()==State::Refused);
        assert(u.check(clear) && u.state()==State::Checking);                   // Another look may be asked for.
    }
    // Each step that can fail, and nothing after it happens.
    {
        Update u;u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);u.apply(clear,false);u.wrote(3000,clear);
        u.fetched(Why::CardLost);assert(u.state()==State::Refused && u.why()==Why::CardLost);
        u.verified(true);u.set(true);assert(u.state()==State::Refused);
    }
    {
        Update u;u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);u.apply(clear,false);u.wrote(9999,clear);
        u.fetched(Why::None);assert(u.state()==State::Refused && u.why()==Why::NotTheSame);     // Said whole, a byte short.
    }
    {
        Update u;u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);u.apply(clear,false);u.wrote(10000,clear);u.fetched(Why::None);
        u.verified(false);assert(u.state()==State::Refused && u.why()==Why::NotReadBack);
        u.set(true);assert(u.state()==State::Refused && u.counts().restarts==0);
    }
    {
        Update u;u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);u.apply(clear,false);u.wrote(10000,clear);u.fetched(Why::None);u.verified(true);
        u.set(false);assert(u.state()==State::Refused && u.why()==Why::NotSet && u.counts().restarts==0);
    }
    // Stopped: work in hand is refused, an offer is let go.
    {
        Update u;u.check(clear);u.stop();assert(u.state()==State::Refused && u.why()==Why::Stopped);
        u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);assert(u.state()==State::Refused);      // The check's word comes too late.
        u.stop();assert(u.state()==State::Idle && u.why()==Why::None);
        u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);
        u.stop();assert(u.state()==State::Idle && u.apply(clear,true)==Why::NoImage);
        u.check(clear);u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);u.apply(clear,false);u.wrote(100,clear);
        u.stop();assert(u.state()==State::Refused && u.why()==Why::Stopped && !u.wrote(100,clear));
    }
    {Update u;u.found(Why::None,offered("0.4.0-0A1B2C3"),&running);assert(u.state()==State::Idle);}  // A word nobody asked for.
}

void trials() {
    using Do=Trial::Do;
    {Trial t;t.begin(0,false);assert(!t.pending() && t.step(1000000,true,true,true)==Do::Wait);}   // An image already kept: nothing to decide.
    {   // Well from the start: kept after a minute on end, said once.
        Trial t;t.begin(1000,true);assert(t.pending());
        assert(t.step(1000,true,true,true)==Do::Wait);
        assert(t.step(1000+Trial::keepMs-1,true,true,true)==Do::Wait && t.wellMs(1000+Trial::keepMs-1)==Trial::keepMs-1);
        assert(t.step(1000+Trial::keepMs,true,true,true)==Do::Keep && !t.pending());
        assert(t.step(1000+Trial::mostMs+5,false,false,false)==Do::Wait);
    }
    {   // The minute begins again whenever one of the three is missing.
        Trial t;t.begin(0,true);
        assert(t.step(0,true,true,true)==Do::Wait);
        assert(t.step(50000,true,false,true)==Do::Wait && t.wellMs(50000)==0);
        assert(t.step(55000,true,true,true)==Do::Wait);
        assert(t.step(60000,true,true,true)==Do::Wait);
        assert(t.step(55000+Trial::keepMs,true,true,true)==Do::Keep);
    }
    // Each of the three missing by itself: given up at three minutes, said once.
    for(int missing=0;missing<3;++missing) {
        Trial t;t.begin(0,true);
        for(uint32_t now=0;now<Trial::mostMs;now+=1000)assert(t.step(now,missing!=0,missing!=1,missing!=2)==Do::Wait);
        assert(t.step(Trial::mostMs,missing!=0,missing!=1,missing!=2)==Do::GoBack && !t.pending());
        assert(t.step(Trial::mostMs+1000,true,true,true)==Do::Wait);
    }
    {   // Well only late: kept if the minute ends before the three are up, and it is the keeping that is looked at first.
        Trial t;t.begin(0,true);
        assert(t.step(Trial::mostMs-Trial::keepMs,true,true,true)==Do::Wait);
        assert(t.step(Trial::mostMs,true,true,true)==Do::Keep);
    }
    {   // The clock going round does not end a trial early.
        Trial t;t.begin(0xFFFFF000u,true);
        assert(t.step(0xFFFFF000u,true,true,true)==Do::Wait);
        assert(t.step(0xFFFFF000u+Trial::keepMs-1,true,true,true)==Do::Wait);
        assert(t.step(0xFFFFF000u+Trial::keepMs,true,true,true)==Do::Keep);
    }
}

void words() {
    const auto of=[](const char* text){return said(text,std::strlen(text));};
    assert(of("OTA,STATUS")==Word::Status && of("OTA,CHECK")==Word::Check && of("OTA,APPLY")==Word::Apply && of("OTA,APPLY,NOT-LATER")==Word::ApplyNotLater && of("OTA,STOP")==Word::Stop);
    for(const char* no:{"","OTA","OTA,","OTA,APPLY,","OTA,APPLY ","ota,apply","OTA,APPLY,OLDER","BURST,ON","put b x 1 2"})assert(of(no)==Word::Nothing);
}
}

int main() {
    stamps();
    descriptions();
    keys();
    examined();
    updates();
    trials();
    words();
    char path[32];
    imagePath(path,sizeof path,boardManager43);assert(!std::strcmp(path,"/lookout_board_1.bin"));
    descriptionPath(path,sizeof path,boardManager43);assert(!std::strcmp(path,"/lookout_board_1.upd"));
    std::puts("manager ota: all desk tests passed");
    return 0;
}
