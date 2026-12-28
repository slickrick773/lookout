#pragma once
// The 4.3 inch manager giving the nodes it manages a new image, as a handheld does (docs/NODE_UPDATES.md):
// the part with no radio, no card and no screen in it. Whose turn it is and what a description says are the
// handheld's own (node_update_plan.h), and the page is the handheld's (node_update_app.h); both are used as
// they are. What is here is what the handheld does in its firmware file and a board cannot take from there:
// one board's files checked in the handheld's order, a frame from the link turned into an answer, what the
// page says is happening, a network's name made for one run, and what the cable is told. And one thing the
// handheld has no need of: when a run ends by itself, since this board goes back to managing.
//
// Counts only. One caller at a time: the board guards what two tasks reach.
#include "node_update_app.h"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::manager::update {
namespace plan=lookout::nodeupdate;
namespace link=skateboard::core::nodelink;
using Page=lookout::NodeUpdateApp;

constexpr uint16_t port=8011;                          // The handheld's.
constexpr std::size_t descriptionRoom=1024;            // As much of a description as the handheld reads.

// One board's two files, checked as the handheld checks them and in its order, before anything is offered:
// the description reads and is for this board; its signature is the key's; the image beside it can be read,
// and is the size and the SHA-256 the description says. A node checks the same for itself; this is so that
// a bad copy on the card is found before any node is asked to fetch it. `out` is written only for Good.
//   description(text, room)        how many bytes of the description were read, or less than 0 with no file
//   signedBy(offer)                whether the offer's signature is the key's
//   hashed(most, bytes, digest)    the image read through, never more than `most` bytes of it: how long it
//                                  was found to be and its SHA-256. False if it cannot be read.
template<class Description,class Signed,class Hashed>
Page::Image check(uint8_t board,Description&& description,Signed&& signedBy,Hashed&& hashed,plan::Image& out) {
    char text[descriptionRoom];
    const int n=description(text,sizeof text);
    if(n<0)return Page::Image::None;
    plan::Image described;
    if(!plan::parseDescription(text,static_cast<std::size_t>(n),described) || described.board!=board)return Page::Image::BadFile;
    Page::Image state=Page::Image::Good;
    if(!signedBy(described.offer(port,"-","")))state=Page::Image::NotSigned;
    uint32_t bytes=0;uint8_t digest[32]{};
    // One byte more than described is enough to know it is not the image described.
    if(!hashed(described.size+1,bytes,digest) || !bytes)return Page::Image::BadFile;
    if(state==Page::Image::Good && (bytes!=described.size || std::memcmp(digest,described.sha256,32)))state=Page::Image::NotTheSame;
    if(state==Page::Image::Good)out=described;
    return state;
}

// A name and a passphrase for one run, from the board's random numbers, as the handheld makes them. Kept
// nowhere: they go to a node in the Update frame, and nothing depends on their being secret.
constexpr std::size_t networkRoom=16,passphraseRoom=20;
template<class Random> void makeNetwork(char name[networkRoom],char passphrase[passphraseRoom],Random&& random) {
    static constexpr char letters[]="abcdefghjkmnpqrstuvwxyz23456789";
    std::snprintf(name,networkRoom,"LKU-%04X",static_cast<unsigned>(random()&0xFFFF));
    for(std::size_t i=0;i<16;++i)passphrase[i]=letters[random()%(sizeof letters-1)];
    passphrase[16]=0;
}

// What the page says is happening, from whose turn it is.
inline Page::Now nowOf(const plan::Run::Node* target,const plan::Run::Counts& counts) {
    using S=plan::Run::State;
    if(!target)return counts.heard && !counts.toDo?Page::Now::AllDone:Page::Now::Waiting;
    switch(target->state) {
    case S::Fetching: return Page::Now::Fetching;
    case S::Restarting: return Page::Now::Restarting;
    case S::Trial: return Page::Now::OnTrial;
    default: return Page::Now::Offering;
    }
}
inline bool same(const Page::View& a,const Page::View& b) {
    for(std::size_t i=0;i<plan::boardCount;++i)if(a.image[i]!=b.image[i] || a.build[i]!=b.build[i])return false;
    const auto &x=a.counts,&y=b.counts;
    return a.running==b.running && a.recording==b.recording && a.stays==b.stays && a.over==b.over && a.now==b.now && a.percent==b.percent && a.lastFailure==b.lastFailure &&
           x.heard==y.heard && x.kept==y.kept && x.current==y.current && x.tooOld==y.tooOld && x.noImage==y.noImage && x.failed==y.failed && x.toDo==y.toDo;
}

// What the cable is told of a run: counts of what was heard, sent and said.
struct Tally {
    uint32_t hellos=0,offers=0,offersRefused=0,assignsRefused=0,words=0;
    uint32_t taken=0,fetched=0,kept=0,wentBack=0;                       // What nodes said, by step.
    uint32_t wrongBoard=0,notNewer=0,badSignature=0,tooLarge=0;         // Refused, and why.
    uint32_t notJoined=0,notFetched=0,notTheSame=0,notWritten=0;        // Taken, and failed.
    void said(uint8_t step) {
        ++words;
        switch(step) {
        case link::Taken: ++taken;break;
        case link::Fetched: ++fetched;break;
        case link::Kept: ++kept;break;
        case link::WentBack: ++wentBack;break;
        case link::WrongBoard: ++wrongBoard;break;
        case link::NotNewer: ++notNewer;break;
        case link::BadSignature: ++badSignature;break;
        case link::TooLarge: ++tooLarge;break;
        case link::NotJoined: ++notJoined;break;
        case link::NotFetched: ++notFetched;break;
        case link::NotTheSame: ++notTheSame;break;
        case link::NotWritten: ++notWritten;break;
        default: break;
        }
    }
};

// One run's frames. A node's Hello is answered as the handheld answers one while it updates: always with
// an assignment of two channels to listen on, so that the node knows whose it is and is back in two
// seconds; and, when it is that node's turn, with the offer of its image. A node's Updated is its word on
// what came of an offer. Every other frame is left: while this runs the board does nothing else.
class Session {
public:
    struct Answer {
        bool hello=false,offer=false;
        uint8_t node[3]{};
        plan::Image image;
    };
    // A new run: the images found good on the card (any may be null), and where a node fetches.
    void begin(uint8_t linkNetwork,const plan::Image* xiao,const plan::Image* dongle,const plan::Image* s31,const char* network,const char* passphrase) {
        run_=plan::Run{};tally_=Tally{};linkNetwork_=linkNetwork;
        run_.images(xiao,dongle,s31);
        std::snprintf(network_,sizeof network_,"%s",network);std::snprintf(passphrase_,sizeof passphrase_,"%s",passphrase);
    }
    // A frame from the link. What to send in answer, if anything.
    Answer take(const uint8_t* frame,std::size_t length,uint32_t now) {
        Answer a;link::Header header;
        if(!link::read(frame,length,linkNetwork_,header))return a;
        if(header.kind==link::Hello) {
            link::Status status;
            if(!link::readHello(frame,length,status))return a;
            ++tally_.hellos;
            a.hello=true;std::memcpy(a.node,header.node,3);
            if(const plan::Image* next=run_.hello(header.node,status.build,now)){a.image=*next;a.offer=true;}
        } else if(header.kind==link::Updated) {
            link::UpdateState said;
            if(!link::readUpdated(frame,length,said))return a;
            tally_.said(said.step);
            run_.updated(header.node,said,now);
        }
        return a;
    }
    // The frames for an answer. How long each is, or 0.
    std::size_t assign(uint8_t* out,std::size_t room,const Answer& a) const {
        if(!a.hello)return 0;
        link::Plan listen;listen.count=2;listen.channels[0]=6;listen.channels[1]=11;listen.active=false;
        return link::writeAssign(out,room,linkNetwork_,a.node,listen);
    }
    std::size_t offer(uint8_t* out,std::size_t room,const Answer& a) const {
        return a.offer?link::writeUpdate(out,room,linkNetwork_,a.node,a.image.offer(port,network_,passphrase_)):0;
    }
    // What the radio did with them.
    void sent(const Answer& a,bool assigned,bool offered) {
        if(a.hello && !assigned)++tally_.assignsRefused;
        if(a.offer)++(offered?tally_.offers:tally_.offersRefused);
    }
    void tick(uint32_t now) {run_.tick(now);}
    const plan::Run& run() const {return run_;}
    const Tally& tally() const {return tally_;}
    // The page's counts, its last failure and what is happening now.
    void fill(Page::View& view) const {
        view.counts=run_.counts();view.lastFailure=run_.lastFailure();view.now=nowOf(run_.target(),view.counts);
    }

private:
    plan::Run run_;Tally tally_;
    uint8_t linkNetwork_=0;
    char network_[33]{},passphrase_[64]{};
};

// When a run ends by itself and the board goes back to managing. A handheld stays in its update until STOP
// or half an hour; this board has other work, so it also goes back once no node is left to update: every
// node heard is done with (updated, up to date, too old, without an image, or failed), that has stood for
// a while, and either as many nodes have been heard as it was managing at START or a minute has passed for
// the slow ones to say hello. With no node heard at all it waits five minutes.
class Ending {
public:
    enum class Why : uint8_t {No,Done,NoNodes,TooLong};
    static constexpr uint32_t restMs=20000,settleMs=60000,noneMs=300000,longestMs=1800000;
    void began(uint32_t now,std::size_t expected) {began_=now;expected_=expected;resting_=false;}
    Why step(const plan::Run::Counts& c,uint32_t now) {
        if(now-began_>=longestMs)return Why::TooLong;
        if(!c.heard || c.toDo){resting_=false;return !c.heard && now-began_>=noneMs?Why::NoNodes:Why::No;}
        if(!resting_){resting_=true;rested_=now;}
        return now-rested_>=restMs && (c.heard>=expected_ || now-began_>=settleMs)?Why::Done:Why::No;
    }

private:
    uint32_t began_=0,rested_=0;std::size_t expected_=0;bool resting_=false;
};
}
