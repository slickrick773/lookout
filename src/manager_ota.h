#pragma once
// The 4.3" board given a new image of its own firmware: the part with no card, no flash and no radio in it.
//
// An image for this board is two files, as a node's is (src/node_update_plan.h): the image, and a description
// that says which board it is for, the build it is (the stamp the firmware already says of itself,
// 0.3.0-02B441D: the number in VERSION.txt and the commit), its size, its SHA-256 and a signature over those.
// The signature is made as a node image's is (ECDSA on P-256 over the SHA-256 of signedBytes(), r then s) with
// a key of this board's own (src/board_update_key.h) and other first letters, so that what is signed for a
// node is never taken for a board, whichever key signed it.
//
// What is decided here: whether a description reads and is this board's; whether its build is later than the
// one running; whether an update may begin now; where an update stands, from the check to the restart; and
// whether an image started for the first time is kept or given up. The firmware's half is
// firmware/s31_43c_manager/main/manager_ota_run.h. Desk-built: on no board.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::manager::ota {

// The numbers a board's firmware is built with. 1 is the 4.3" ESP32-S31 board that manages nodes, 2 the 3.5" C5
// handheld (firmware/ws_c5_35/src/self_update_run.h). The same key signs for both, and the number is signed.
constexpr uint8_t boardManager43=1,boardHandheld35=2;
// The two files, in the card's top folder.
inline void imagePath(char* out,std::size_t room,uint8_t board) {std::snprintf(out,room,"/lookout_board_%u.bin",static_cast<unsigned>(board));}
inline void descriptionPath(char* out,std::size_t room,uint8_t board) {std::snprintf(out,room,"/lookout_board_%u.upd",static_cast<unsigned>(board));}
constexpr std::size_t descriptionMost=1023;        // A description is read into 1,024 bytes.

// ---- The build stamp: <number>.<number>.<number>-<seven hex digits of the commit>, and a plus sign when the
// tree it was built from had changes not committed (tools/build_version.py, the firmware's CMakeLists.txt).
struct Stamp {
    uint16_t major=0,minor=0,patch=0;
    uint32_t commit=0;                             // Seven hex digits: 28 bits.
    bool changed=false;                            // The plus sign.
    bool operator==(const Stamp& o) const {return major==o.major && minor==o.minor && patch==o.patch && commit==o.commit && changed==o.changed;}
};
namespace detail {
inline int hexDigit(char c) {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;}
inline bool hex(const char* text,std::size_t length,uint8_t* out,std::size_t bytes) {
    if(length!=2*bytes)return false;
    for(std::size_t i=0;i<bytes;++i) {
        const int high=hexDigit(text[2*i]),low=hexDigit(text[2*i+1]);
        if(high<0 || low<0)return false;
        out[i]=static_cast<uint8_t>(high<<4|low);
    }
    return true;
}
// Digits only, one to `digits` of them, no more than `most`. Zero is a number here: 0.3.0.
inline bool number(const char* text,std::size_t length,std::size_t digits,uint32_t most,uint32_t& out) {
    if(!length || length>digits)return false;
    uint64_t value=0;
    for(std::size_t i=0;i<length;++i){if(text[i]<'0' || text[i]>'9')return false;value=value*10+static_cast<unsigned>(text[i]-'0');}
    if(value>most)return false;
    out=static_cast<uint32_t>(value);
    return true;
}
// Three numbers with a stop between each.
inline bool numbers(const char* text,std::size_t length,Stamp& out) {
    uint32_t part[3]{};std::size_t at=0;
    for(int i=0;i<3;++i) {
        std::size_t end=at;while(end<length && text[end]!='.')++end;
        if(!number(text+at,end-at,5,65535,part[i]))return false;
        if(i<2){if(end>=length)return false;at=end+1;}
        else if(end!=length)return false;
    }
    out.major=static_cast<uint16_t>(part[0]);out.minor=static_cast<uint16_t>(part[1]);out.patch=static_cast<uint16_t>(part[2]);
    return true;
}
inline bool commit(const char* text,std::size_t length,uint32_t& out) {
    if(length!=7)return false;
    uint32_t value=0;
    for(std::size_t i=0;i<7;++i){const int d=hexDigit(text[i]);if(d<0)return false;value=value<<4|static_cast<uint32_t>(d);}
    out=value;
    return true;
}
}
// False for anything that is not a stamp whole: UNKNOWN, which a build with no commit to read says, among them.
inline bool parseStamp(const char* text,std::size_t length,Stamp& out) {
    Stamp s;
    if(length && text[length-1]=='+'){s.changed=true;--length;}
    std::size_t hyphen=0;while(hyphen<length && text[hyphen]!='-')++hyphen;
    if(hyphen>=length || !detail::numbers(text,hyphen,s) || !detail::commit(text+hyphen+1,length-hyphen-1,s.commit))return false;
    out=s;
    return true;
}
inline bool parseStamp(const char* text,Stamp& out) {return parseStamp(text,std::strlen(text),out);}

// An offered build beside the one running. Only the three numbers put one build after another: two commits
// under one number are not in any order that can be read from them.
enum class Than : uint8_t {
    Later,       // A later number.
    Same,        // The same number and the same commit, and the running build made from that commit unchanged.
    Beside,      // The same number, another commit or a running build with changes: neither is the later.
    Earlier,     // An earlier number.
    Unsure,      // The running build's stamp does not read.
};
inline Than compare(const Stamp& offered,const Stamp* running) {
    if(!running)return Than::Unsure;
    const uint64_t a=static_cast<uint64_t>(offered.major)<<32|static_cast<uint64_t>(offered.minor)<<16|offered.patch;
    const uint64_t b=static_cast<uint64_t>(running->major)<<32|static_cast<uint64_t>(running->minor)<<16|running->patch;
    if(a>b)return Than::Later;
    if(a<b)return Than::Earlier;
    return offered.commit==running->commit && !offered.changed && !running->changed?Than::Same:Than::Beside;
}

// ---- What a description says of its image.
struct Image {
    uint8_t board=0;
    Stamp stamp;
    uint32_t size=0;
    uint8_t sha256[32]{};
    uint8_t signature[64]{};
};
// What the signature is over: these four letters, the board, the three numbers and the commit low byte first,
// the size, the SHA-256. A node image's begins SNU1 (Skateboard, core/node_link.h).
constexpr std::size_t signedSize=4+1+2+2+2+4+4+32;
inline void signedBytes(const Image& i,uint8_t out[signedSize]) {
    const auto put16=[](uint8_t* p,uint16_t v){p[0]=static_cast<uint8_t>(v);p[1]=static_cast<uint8_t>(v>>8);};
    const auto put32=[](uint8_t* p,uint32_t v){for(int b=0;b<4;++b)p[b]=static_cast<uint8_t>(v>>(8*b));};
    out[0]='L';out[1]='B';out[2]='U';out[3]='1';
    out[4]=i.board;put16(out+5,i.stamp.major);put16(out+7,i.stamp.minor);put16(out+9,i.stamp.patch);put32(out+11,i.stamp.commit);put32(out+15,i.size);
    std::memcpy(out+19,i.sha256,32);
}
// A key is there: an uncompressed point (04, X, Y) with something in it. The placeholder is all zeros, and
// with it every image is refused before anything is read.
inline bool keySet(const uint8_t key[65]) {
    if(key[0]!=0x04)return false;
    for(std::size_t i=1;i<65;++i)if(key[i])return true;
    return false;
}
// A description, as written: one `name=value` to a line. False unless it says it is one and names the board,
// the version, the commit, the size, the SHA-256 and the signature, each once and well formed. A line it does
// not know is refused too: this file says what the board will run. A description is never of a build with
// changes not committed: there is no place in it for the plus sign.
inline bool parseDescription(const char* text,std::size_t length,Image& out) {
    Image image;unsigned seen=0;
    for(std::size_t at=0;at<length;) {
        std::size_t end=at;while(end<length && text[end]!='\n')++end;
        std::size_t stop=end;if(stop>at && text[stop-1]=='\r')--stop;
        if(stop>at) {
            std::size_t equals=at;while(equals<stop && text[equals]!='=')++equals;
            if(equals==stop)return false;
            const std::size_t name=equals-at,value=stop-equals-1;const char* v=text+equals+1;
            auto is=[&](const char* word){return std::strlen(word)==name && !std::memcmp(text+at,word,name);};
            uint32_t n=0;unsigned bit=0;
            if(is("lookout_board_update")){bit=1;if(value!=1 || v[0]!='1')return false;}
            else if(is("board")){bit=2;if(!detail::number(v,value,3,255,n) || !n)return false;image.board=static_cast<uint8_t>(n);}
            else if(is("version")){bit=4;if(!detail::numbers(v,value,image.stamp))return false;}
            else if(is("commit")){bit=8;if(!detail::commit(v,value,image.stamp.commit))return false;}
            else if(is("size")){bit=16;if(!detail::number(v,value,10,0xFFFFFFFFu,n) || !n)return false;image.size=n;}
            else if(is("sha256")){bit=32;if(!detail::hex(v,value,image.sha256,32))return false;}
            else if(is("signature")){bit=64;if(!detail::hex(v,value,image.signature,64))return false;}
            else return false;
            if(seen&bit)return false;
            seen|=bit;
        }
        at=end+1;
    }
    if(seen!=127)return false;
    out=image;
    return true;
}

// ---- Why not. One word each, and the number the cable says.
enum class Why : uint8_t {
    None=0,
    NoCard=1,        // No card is in.
    NoImage=2,       // The card holds no description for this board.
    BadFile=3,       // The description does not read, or there is no image beside it.
    WrongBoard=4,    // It is another board's.
    NoSlot=5,        // This board's flash has no second place for an image: it is on the table from before.
    TooLarge=6,      // Larger than that place.
    NoKey=7,         // This build carries no key: the placeholder.
    NotSigned=8,     // Not the key's signature.
    NotTheSame=9,    // The image is not the size or the SHA-256 its description says.
    UpToDate=10,     // It is the build that is running.
    NotLater=11,     // An earlier build, one beside the running one, or the running one unreadable: only when asked for by name.
    Recording=12,    // A recording is on.
    NodesUpdating=13,// The nodes are being given an image.
    Sending=14,      // A drive is being sent.
    OnTrial=15,      // The running image is itself not yet kept.
    NotWritten=16,   // The flash refused, or what was written is not an image.
    NotReadBack=17,  // What the flash holds is not what the description says.
    NotSet=18,       // The new place could not be made the one to start from.
    CardLost=19,     // The card went, or the file would not read, part way.
    Stopped=20,      // Stopped at the asking.
    NoMemory=21,     // No room for the work.
    NoNetwork=22,    // Online: the card holds no network to join, or this build has no way to one.
    NotJoined=23,    // Online: the network was not joined.
    NotFetched=24,   // Online: no checked connection, no answer, an answer that is not the file, or it stopped coming.
};
// Where an image is looked for: the card's top folder, or the project's release page, fetched (manager_ota_fetch.h).
enum class Source : uint8_t {Card=0,Online=1};

// What else the board is doing.
struct Busy {
    bool recording=false,nodesUpdating=false,sending=false,onTrial=false;
    Why why() const {return recording?Why::Recording:nodesUpdating?Why::NodesUpdating:sending?Why::Sending:onTrial?Why::OnTrial:Why::None;}
};

// The card's two files looked at, in this order, the dear step last: the description, whose it is, whether it
// fits, the key, the signature, and only then the image read through.
//   readDescription(char* text,size_t room) -> bytes read, or below zero for no such file
//   signedBy(const Image&) -> bool
//   hashImage(uint32_t most,uint32_t& bytes,uint8_t digest[32]) -> false if it would not read
// `slotBytes`: the room the flash has for a second image; none is no such place.
//
// described() is all of that short of the image: a description in hand, from the card or fetched, down to its
// signature. An image that is fetched is not read through first: it is hashed as it is written and read back
// from the flash, and nothing is made to start unless both are what the signed description says.
template<class Signed>
Why described(uint8_t board,uint32_t slotBytes,bool key,const char* text,int have,Signed&& signedBy,Image& out) {
    if(have<0)return Why::NoImage;
    Image image;
    if(have==0 || static_cast<std::size_t>(have)>descriptionMost || !parseDescription(text,static_cast<std::size_t>(have),image))return Why::BadFile;
    if(image.board!=board)return Why::WrongBoard;
    if(!slotBytes)return Why::NoSlot;
    if(image.size>slotBytes || image.size==0xFFFFFFFFu)return Why::TooLarge;
    if(!key)return Why::NoKey;
    if(!signedBy(image))return Why::NotSigned;
    out=image;
    return Why::None;
}
template<class Describe,class Signed,class Hash>
Why examine(uint8_t board,uint32_t slotBytes,bool key,Describe&& readDescription,Signed&& signedBy,Hash&& hashImage,Image& out) {
    char text[descriptionMost+1];
    const int have=readDescription(text,sizeof text);
    Image image;
    if(const Why no=described(board,slotBytes,key,text,have,signedBy,image);no!=Why::None)return no;
    uint32_t bytes=0;uint8_t digest[32];
    if(!hashImage(image.size+1,bytes,digest))return Why::BadFile;      // One byte more than it says: a longer file is not the same.
    if(bytes!=image.size || std::memcmp(digest,image.sha256,32))return Why::NotTheSame;
    out=image;
    return Why::None;
}

// ---- One update, from the check to the restart. Not safe from two tasks at once: the caller holds a lock
// around every call.
class Update {
public:
    enum class State : uint8_t {
        Idle,
        Checking,        // The card's files are being looked at.
        Offered,         // A good image is on the card. Nothing is written until it is asked for.
        Fetching,        // The image is going into the flash's other place.
        Verifying,       // All of it is there, and is being read back.
        Ready,           // Read back and the same: the new place is being made the one to start from.
        Restarting,      // Made so. The board restarts into it, on trial.
        Refused,         // Not this time: why() says.
    };
    struct Counts {uint32_t checks=0,offers=0,applies=0,refusals=0,restarts=0,written=0,total=0;};

    // A look at the card is asked for. False, with a reason, when it may not begin now.
    bool check(const Busy& busy,Source source=Source::Card) {
        if(inHand())return false;                      // One thing at a time; why() is left as it was.
        if(const Why no=busy.why();no!=Why::None){refuse(no);return false;}
        source_=source;
        state_=State::Checking;why_=Why::None;than_=Than::Unsure;++counts_.checks;counts_.written=counts_.total=0;
        return true;
    }
    // What examine() found, and the stamp of the build that is running (nullptr if it does not read).
    void found(Why why,const Image& image,const Stamp* running) {
        if(state_!=State::Checking)return;
        if(why!=Why::None){refuse(why);return;}
        const Than than=compare(image.stamp,running);
        if(than==Than::Same){refuse(Why::UpToDate);return;}
        image_=image;than_=than;state_=State::Offered;why_=Why::None;++counts_.offers;counts_.total=image.size;
    }
    // The offered image is asked for. `evenNotLater`: asked for by name though it is not a later build.
    // Anything but None: nothing begins, and the offer stands.
    Why apply(const Busy& busy,bool evenNotLater) {
        if(state_!=State::Offered)return why_=state_==State::Refused?why_:Why::NoImage;
        if(const Why no=busy.why();no!=Why::None)return why_=no;
        if(than_!=Than::Later && !evenNotLater)return why_=Why::NotLater;
        state_=State::Fetching;why_=Why::None;++counts_.applies;counts_.written=0;
        return Why::None;
    }
    // Bytes written. False: stop now, nothing is made to start (a recording began, or it was stopped).
    bool wrote(uint32_t bytes,const Busy& busy) {
        if(state_!=State::Fetching)return false;
        counts_.written+=bytes;
        if(busy.recording){refuse(Why::Recording);return false;}
        return true;
    }
    // The writing ended: whole, or why not (NotWritten, CardLost, NotTheSame).
    void fetched(Why why) {
        if(state_!=State::Fetching)return;
        if(why!=Why::None){refuse(why);return;}
        if(counts_.written!=counts_.total){refuse(Why::NotTheSame);return;}
        state_=State::Verifying;
    }
    // Read back from the flash: the size and the SHA-256 the description says, or not.
    void verified(bool same) {
        if(state_!=State::Verifying)return;
        if(same)state_=State::Ready;else refuse(Why::NotReadBack);
    }
    // The new place made the one to start from, or not.
    void set(bool done) {
        if(state_!=State::Ready)return;
        if(done){state_=State::Restarting;++counts_.restarts;}else refuse(Why::NotSet);
    }
    // Stopped at the asking, while anything is in hand short of the restart. An offer is let go.
    void stop() {
        if(state_==State::Checking || state_==State::Fetching || state_==State::Verifying || state_==State::Ready)refuse(Why::Stopped);
        else if(state_==State::Offered || state_==State::Refused){state_=State::Idle;why_=Why::None;}
    }
    State state() const {return state_;}
    Why why() const {return why_;}
    Than than() const {return than_;}
    Source source() const {return source_;}            // Of the last look, and so of what is offered.
    const Image& image() const {return image_;}
    const Counts& counts() const {return counts_;}
    // Work is under way that another asking must not cut across.
    bool inHand() const {return state_==State::Checking || state_==State::Fetching || state_==State::Verifying || state_==State::Ready || state_==State::Restarting;}
    uint8_t percent() const {
        if(state_==State::Verifying || state_==State::Ready || state_==State::Restarting)return 100;
        if(state_!=State::Fetching || !counts_.total)return 0;
        return static_cast<uint8_t>(counts_.written>=counts_.total?100:100ull*counts_.written/counts_.total);
    }

private:
    void refuse(Why why) {state_=State::Refused;why_=why;++counts_.refusals;}
    State state_=State::Idle;Why why_=Why::None;Than than_=Than::Unsure;Source source_=Source::Card;
    Image image_;Counts counts_;
};

// ---- An image started for the first time is on trial. It is kept once the board has run `keepMs` on end with
// its screen lit, its card in and its node link listening; without that by `mostMs` it gives itself up and the
// board restarts into the image before it. The card is asked of an image that came from the card; one that was
// fetched is kept without one (`cardNeeded`). A restart for any reason before it is kept goes back by itself:
// that is the bootloader's doing, not this.
class Trial {
public:
    enum class Do : uint8_t {Wait,Keep,GoBack};
    static constexpr uint32_t keepMs=60000,mostMs=180000;
    // `pending`: the running image has not been kept yet.
    void begin(uint32_t now,bool pending,bool cardNeeded=true) {pending_=pending;began_=now;well_=false;cardNeeded_=cardNeeded;}
    bool cardNeeded() const {return cardNeeded_;}
    bool pending() const {return pending_;}
    // Keep and GoBack are each said once.
    Do step(uint32_t now,bool screen,bool card,bool link) {
        if(!pending_)return Do::Wait;
        const bool all=screen && (card || !cardNeeded_) && link;
        if(all && !well_){well_=true;wellSince_=now;}
        if(!all)well_=false;
        if(well_ && now-wellSince_>=keepMs){pending_=false;return Do::Keep;}
        if(now-began_>=mostMs){pending_=false;return Do::GoBack;}
        return Do::Wait;
    }
    // How long it has been well, for the cable.
    uint32_t wellMs(uint32_t now) const {return pending_ && well_?now-wellSince_:0;}

private:
    bool pending_=false,well_=false,cardNeeded_=true;uint32_t began_=0,wellSince_=0;
};

// ---- The cable's words, beside the page: a whole line each. Answered in counts.
enum class Word : uint8_t {Nothing,Status,Check,Apply,ApplyNotLater,Stop,CheckOnline};
inline Word said(const char* text,std::size_t length) {
    const auto is=[&](const char* word){return std::strlen(word)==length && !std::memcmp(text,word,length);};
    return is("OTA,STATUS")?Word::Status:is("OTA,CHECK")?Word::Check:is("OTA,APPLY")?Word::Apply:is("OTA,APPLY,NOT-LATER")?Word::ApplyNotLater:is("OTA,STOP")?Word::Stop:is("OTA,CHECK,ONLINE")?Word::CheckOnline:Word::Nothing;
}
}
