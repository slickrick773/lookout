#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "zip_one.h"

// A computer putting one of the card's small files on the card through the handheld's cable,
// so that nobody needs a card reader. This is the handheld's half as pure logic: lines in,
// answers out, and the card behind an interface a desk test fills with memory. The computer's
// halves are tools/card_send.py and web/flasher/card_put.mjs. docs/CARD_OVER_USB.md has the
// whole of it.
//
// Every line the computer sends is printable text, so a file's own line ends and zero bytes
// never reach the port as themselves:
//
//     put <body> <crc>\n        <crc>: eight hex digits, CRC-32 of <body> as it is written
//
//     b <name> <length> <sha256>    begin: one of the names below, its bytes, 64 hex digits
//     d <offset> <base64>           data: the piece that starts at <offset>
//     e                             end: check what was written, then give it its name
//     x                             abort: drop what was taken
//     ?                             where it stands
//     s <baud>                      another speed for the line, where the cable is a serial line and no file is under way
//
// The handheld answers each with one line and no more: PUT,ok=<0|1>,at=<bytes taken>,why=<word>.
// `at` is the offset the next piece must start at, and is the only thing the computer need
// believe: an answer that never arrives is settled by sending the same line again, since a
// piece that is not the next one is answered with where the next one starts and written
// nowhere. One line is in flight at a time, because the port's receive queue on the board is
// 256 bytes and drops what does not fit (the usual piece of 150 bytes makes a line of 224).
//
// Bytes go to a temporary file. Only when all of them are there, read back from the card and
// of the SHA-256 the computer named, does the file get its name: the one it replaces steps
// aside first and goes last, so a transfer that breaks at any point leaves the old file.
namespace lookout::cardput {

// ---- What the top folder is meant to hold, and how large each may be.
struct Allowed {const char* name;uint32_t most;};
constexpr uint32_t imageMost=3264u*1024u;          // As src/node_update_plan.h: what a node's flash has room for.
constexpr uint32_t descriptionMost=1023;           // The handheld reads a description into 1,024 bytes.
constexpr uint32_t vendorsMost=8u*1024u*1024u;     // Makers' names: 2.7 MB when this was written.
constexpr uint32_t boardMost=0x5f0000u;               // The 4.3" board's own image: what one of its two places holds (partitions_ota.csv).
constexpr uint32_t watchMost=2048;                 // The holder's own watch names: as much as is read of them (src/own_watch.h).
constexpr uint32_t textMost=64u*1024u;             // The pack's list and notice: a few kilobytes of text.
inline constexpr Allowed allowed[]={
    {"vendors.bin",vendorsMost},
    {"lookout_node_1.bin",imageMost},{"lookout_node_1.upd",descriptionMost},
    {"lookout_node_2.bin",imageMost},{"lookout_node_2.upd",descriptionMost},
    {"lookout_node_3.bin",imageMost},{"lookout_node_3.upd",descriptionMost},
    {"lookout_board_1.bin",boardMost},{"lookout_board_1.upd",descriptionMost},   // That board's update (tools/board_image.py).
    {"lookout_board_2.bin",boardMost},{"lookout_board_2.upd",descriptionMost},   // The handheld's.
    {"lookout_watch.txt",watchMost},
    {"lookout_card.json",textMost},{"vendors_notice.txt",textMost},     // The card pack's list and its notice (tools/card_pack.py).
};
constexpr std::size_t nameMost=24;                 // Longer than any name above.
inline constexpr char tempPath[]="/lookout_put.tmp";
constexpr std::size_t lineMost=512;                // The longest line taken, without its end.
constexpr std::size_t pieceMost=360;               // Bytes in one data line at most: 480 characters of base64.
constexpr std::size_t pieceUsual=150;              // What the computer sends unless told otherwise: a line of 224.
constexpr std::size_t bufferLeast=4096;            // The working buffer is at least this, and whole pieces fit.
constexpr uint32_t quietMs=60000;                  // A transfer no good line has reached for this long is dropped.

inline const Allowed* find(const char* name,std::size_t length) {
    for(const Allowed& one:allowed)if(std::strlen(one.name)==length && !std::memcmp(one.name,name,length))return &one;
    return nullptr;
}

// ---- SHA-256, here so that the desk and the board run the same one.
class Sha256 {
public:
    Sha256() {reset();}
    void reset() {
        static constexpr uint32_t start[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
        std::memcpy(state_,start,sizeof state_);total_=0;held_=0;
    }
    void add(const uint8_t* data,std::size_t n) {
        total_+=n;
        while(n) {
            const std::size_t take=n<64-held_?n:64-held_;
            std::memcpy(block_+held_,data,take);held_+=take;data+=take;n-=take;
            if(held_==64){mix();held_=0;}
        }
    }
    void finish(uint8_t out[32]) {
        const uint64_t bits=total_*8;
        const uint8_t one=0x80,zero=0;
        add(&one,1);
        while(held_!=56)add(&zero,1);
        uint8_t length[8];
        for(int i=0;i<8;++i)length[i]=static_cast<uint8_t>(bits>>(56-8*i));
        add(length,8);
        for(int i=0;i<8;++i)for(int b=0;b<4;++b)out[i*4+b]=static_cast<uint8_t>(state_[i]>>(24-8*b));
    }
private:
    static uint32_t turn(uint32_t x,int n) {return x>>n|x<<(32-n);}
    void mix() {
        static constexpr uint32_t k[64]={
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
            0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
            0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
            0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
        uint32_t w[64];
        for(int i=0;i<16;++i)w[i]=uint32_t(block_[i*4])<<24|uint32_t(block_[i*4+1])<<16|uint32_t(block_[i*4+2])<<8|block_[i*4+3];
        for(int i=16;i<64;++i) {
            const uint32_t a=turn(w[i-15],7)^turn(w[i-15],18)^w[i-15]>>3,b=turn(w[i-2],17)^turn(w[i-2],19)^w[i-2]>>10;
            w[i]=w[i-16]+a+w[i-7]+b;
        }
        uint32_t v[8];std::memcpy(v,state_,sizeof v);
        for(int i=0;i<64;++i) {
            const uint32_t s1=turn(v[4],6)^turn(v[4],11)^turn(v[4],25),choose=(v[4]&v[5])^(~v[4]&v[6]);
            const uint32_t t1=v[7]+s1+choose+k[i]+w[i];
            const uint32_t s0=turn(v[0],2)^turn(v[0],13)^turn(v[0],22),most=(v[0]&v[1])^(v[0]&v[2])^(v[1]&v[2]);
            v[7]=v[6];v[6]=v[5];v[5]=v[4];v[4]=v[3]+t1;v[3]=v[2];v[2]=v[1];v[1]=v[0];v[0]=t1+s0+most;
        }
        for(int i=0;i<8;++i)state_[i]+=v[i];
    }
    uint32_t state_[8];uint64_t total_=0;uint8_t block_[64];std::size_t held_=0;
};

namespace detail {
inline int hexDigit(char c) {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;}
inline bool hexBytes(const char* text,std::size_t length,uint8_t* out,std::size_t bytes) {
    if(length!=bytes*2)return false;
    for(std::size_t i=0;i<bytes;++i) {
        const int high=hexDigit(text[i*2]),low=hexDigit(text[i*2+1]);
        if(high<0 || low<0)return false;
        out[i]=static_cast<uint8_t>(high<<4|low);
    }
    return true;
}
// Digits only, at most nine of them: a count of bytes.
inline bool number(const char* text,std::size_t length,uint32_t& out) {
    if(!length || length>9)return false;
    uint32_t n=0;
    for(std::size_t i=0;i<length;++i){if(text[i]<'0' || text[i]>'9')return false;n=n*10+static_cast<uint32_t>(text[i]-'0');}
    out=n;return true;
}
inline int base64Digit(char c) {
    return c>='A' && c<='Z'?c-'A':c>='a' && c<='z'?c-'a'+26:c>='0' && c<='9'?c-'0'+52:c=='+'?62:c=='/'?63:-1;
}
// The ordinary alphabet, padded. Returns the bytes, or -1 for anything that is not whole.
inline int base64(const char* text,std::size_t length,uint8_t* out,std::size_t room) {
    if(!length || length%4)return -1;
    std::size_t made=0;
    for(std::size_t i=0;i<length;i+=4) {
        const bool last=i+4==length;
        const int a=base64Digit(text[i]),b=base64Digit(text[i+1]);
        const bool pad3=text[i+2]=='=',pad4=text[i+3]=='=';
        const int c=pad3?0:base64Digit(text[i+2]),d=pad4?0:base64Digit(text[i+3]);
        if(a<0 || b<0 || c<0 || d<0 || ((pad3 || pad4) && !last) || (pad3 && !pad4))return -1;
        const std::size_t bytes=pad3?1:pad4?2:3;
        if(made+bytes>room)return -1;
        const uint32_t word=uint32_t(a)<<18|uint32_t(b)<<12|uint32_t(c)<<6|uint32_t(d);
        out[made++]=static_cast<uint8_t>(word>>16);
        if(bytes>1)out[made++]=static_cast<uint8_t>(word>>8);
        if(bytes>2)out[made++]=static_cast<uint8_t>(word);
    }
    return static_cast<int>(made);
}
// The next word of a line: up to the next space, which is stepped over.
inline bool word(const char*& at,const char* end,const char*& from,std::size_t& length) {
    if(at>=end)return false;
    from=at;
    while(at<end && *at!=' ')++at;
    length=static_cast<std::size_t>(at-from);
    if(at<end)++at;
    return length!=0;
}
}

// ---- What the handheld says. A word each, and the same words on both computers' sides.
enum class Why : uint8_t {
    Go,          // Taken: send the piece that starts at `at`.
    Checking,    // All of it is there and is being read back.
    Done,        // Read back, the SHA-256 right, and the file has its name.
    Idle,        // Nothing is being taken.
    Stopped,     // Dropped at the computer's asking.
    Crc,         // The line's checksum is not the line's.
    Form,        // The line does not read.
    Long,        // The line is longer than any that is taken.
    Name,        // Not a name the top folder holds: any other name, and any path.
    Size,        // No bytes, more than that name may have, or a piece past the end.
    NoCard,      // No card is mounted.
    Recording,   // A recording is running or closing.
    Update,      // The handheld is updating its nodes.
    Busy,        // The card is taken up with something else for now: ask again.
    Order,       // Not the next piece: `at` says where the next one starts.
    Card,        // The card refused a write, a read or the temporary file.
    Short,       // End asked for before every byte had come.
    Hash,        // What the card holds is not of the SHA-256 named: the old file stays.
    Swap,        // The file could not be given its name: the old file stays.
    Quiet,       // Nothing came for a minute: dropped.
    Speed,       // The line goes to the speed asked for, once this answer has gone at the old one.
};
inline const char* word(Why why) {
    static constexpr const char* words[]={"go","checking","done","idle","stopped","crc","form","long","name","size","nocard",
                                          "recording","update","busy","order","card","short","hash","swap","quiet","speed"};
    return words[static_cast<std::size_t>(why)];
}
struct Answer {bool ok=true;uint32_t at=0;Why why=Why::Idle;};
// The line as the port carries it, its end included. Counts and a word: never a name, never a byte of a file.
inline int format(char* out,std::size_t room,const Answer& a) {
    return std::snprintf(out,room,"PUT,ok=%u,at=%lu,why=%s\n",a.ok?1u:0u,static_cast<unsigned long>(a.at),word(a.why));
}

// What else the handheld is doing, as whoever calls sees it. Anything but Clear refuses a
// begin, and drops a transfer that is under way.
enum class Gate : uint8_t {Clear,NoCard,Recording,Update,Busy};
inline Why refusal(Gate gate) {
    return gate==Gate::NoCard?Why::NoCard:gate==Gate::Recording?Why::Recording:gate==Gate::Update?Why::Update:Why::Busy;
}

// The card and the port, as the logic needs them. Paths are from the card's top folder and
// begin with a stroke. One file is open for writing at a time.
struct Io {
    virtual ~Io()=default;
    virtual bool create(const char* path)=0;                       // A new empty file in place of any there, open for write().
    virtual bool write(const uint8_t* bytes,std::size_t count)=0;
    virtual bool close()=0;                                        // What was written is on the card, or false.
    virtual int read(const char* path,uint32_t offset,uint8_t* out,std::size_t room)=0;   // Bytes read; 0 at the end; -1 refused.
    virtual bool exists(const char* path)=0;
    virtual bool remove(const char* path)=0;
    virtual bool rename(const char* from,const char* to)=0;        // Refused when `to` is there.
    virtual void say(const Answer& answer)=0;
    // Only where the cable is a serial line with a speed of its own (the 4.3" board's bridge): a handheld's port
    // has none and offers none. speed() is called after the answer has been said, and changes it.
    virtual bool speedOffered(uint32_t baud) {(void)baud;return false;}
    virtual void speed(uint32_t baud) {(void)baud;}
};

// Bytes from the port into lines. A line's end is \n; \r is dropped; anything else is kept
// as it came, since the checksum is what decides whether a line is one of ours.
class Lines {
public:
    enum class Got : uint8_t {More,Line,TooLong};
    Lines(char* room,std::size_t bytes) : at_(room),room_(bytes) {}
    Got byte(uint8_t c) {
        if(fresh_){used_=0;over_=false;fresh_=false;}
        if(c=='\n'){fresh_=true;return over_?Got::TooLong:Got::Line;}
        if(c=='\r')return Got::More;
        if(used_<room_)at_[used_++]=static_cast<char>(c);
        else over_=true;
        return Got::More;
    }
    const char* text() const {return at_;}
    std::size_t size() const {return used_;}      // Of a line too long: as much as was kept.
private:
    char* at_;std::size_t room_,used_=0;bool over_=false,fresh_=true;
};

class Put {
public:
    enum class State : uint8_t {Idle,Taking,Checking};
    // The buffer is where pieces gather before a write and where the file is read back into:
    // external memory on the board.
    Put(uint8_t* buffer,std::size_t bytes) : buffer_(buffer),room_(buffer && bytes>=bufferLeast?bytes:0) {}

    State state() const {return state_;}
    bool active() const {return state_!=State::Idle;}
    uint32_t taken() const {return taken_;}
    // The name of a file that has just been given its name, once; then nothing.
    const char* finished() {const char* name=finished_;finished_=nullptr;return name;}
    static bool ours(const char* text,std::size_t length) {return length>=4 && !std::memcmp(text,"put ",4);}

    // A line too long to keep. Answered only if it set out as one of ours.
    void tooLong(const char* text,std::size_t kept,Io& io) {
        if(ours(text,kept)){++refused_;io.say({false,at(),Why::Long});}
    }
    // One whole line, without its end. False: not one of ours, and nothing was said.
    bool line(const char* text,std::size_t length,uint32_t now,Gate gate,Io& io) {
        if(!ours(text,length))return false;
        ++lines_;
        // The checksum is the last word; the body is all between.
        const char* body=text+4;const char* const end=text+length;
        uint8_t sum[4];
        if(length<4+1+1+8 || end[-9]!=' ' || !detail::hexBytes(end-8,8,sum,4)){refuse(io,Why::Form);return true;}
        const char* const bodyEnd=end-9;
        const uint32_t said=uint32_t(sum[0])<<24|uint32_t(sum[1])<<16|uint32_t(sum[2])<<8|sum[3];
        if(zip::crc32(0,reinterpret_cast<const uint8_t*>(body),static_cast<std::size_t>(bodyEnd-body))!=said){refuse(io,Why::Crc);return true;}
        const char* at=body;const char* verb;std::size_t verbLength;
        if(!detail::word(at,bodyEnd,verb,verbLength) || verbLength!=1){refuse(io,Why::Form);return true;}
        switch(*verb) {
            case 'b': begin(at,bodyEnd,now,gate,io);break;
            case 'd': data(at,bodyEnd,now,io);break;
            case 'e': if(at<bodyEnd)refuse(io,Why::Form);else finish(now,io);break;
            case 'x': if(at<bodyEnd)refuse(io,Why::Form);else{drop(io);last_={true,0,Why::Stopped};io.say(last_);}break;
            case '?': if(at<bodyEnd)refuse(io,Why::Form);else io.say(standing());break;
            case 's': speed(at,bodyEnd,io);break;
            default: refuse(io,Why::Form);
        }
        return true;
    }
    // As often as the caller likes: what else the handheld is doing, the minute's quiet, and
    // the reading back, a buffer of it at a call.
    void poll(uint32_t now,Gate gate,Io& io) {
        if(state_==State::Idle)return;
        if(gate!=Gate::Clear){fail(io,refusal(gate));return;}
        if(state_==State::Taking){if(now-heardAt_>=quietMs)fail(io,Why::Quiet);return;}
        const int got=io.read(tempPath,checked_,buffer_,room_);
        if(got<0){fail(io,Why::Card);return;}
        if(got>0) {
            if(static_cast<uint32_t>(got)>length_-checked_){fail(io,Why::Hash);return;}    // Longer on the card than what was sent.
            hash_.add(buffer_,static_cast<std::size_t>(got));checked_+=static_cast<uint32_t>(got);
            if(checked_<length_)return;
        }
        uint8_t digest[32];hash_.finish(digest);
        if(checked_!=length_ || std::memcmp(digest,sha_,32)){fail(io,Why::Hash);return;}
        if(!swap(io)){fail(io,Why::Swap);return;}
        state_=State::Idle;finished_=file_->name;++done_;
        last_={true,length_,Why::Done};io.say(last_);
    }

    // Counts, for the line the firmware prints and for the desk.
    uint32_t linesTaken() const {return lines_;}
    uint32_t linesRefused() const {return refused_;}
    uint32_t piecesRepeated() const {return repeated_;}
    uint32_t filesDone() const {return done_;}
    uint32_t filesFailed() const {return failed_;}

private:
    uint32_t at() const {return state_==State::Idle?0:state_==State::Taking?taken_:length_;}
    Answer standing() const {
        return state_==State::Taking?Answer{true,taken_,Why::Go}:state_==State::Checking?Answer{true,length_,Why::Checking}:last_;
    }
    void refuse(Io& io,Why why) {++refused_;io.say({false,at(),why});}
    // Another speed for the line. Not with a file under way: its pieces are counted by answers, and an answer
    // lost at the change would be asked for at the wrong speed. A port that offers none reads it as no line of its own.
    void speed(const char* at,const char* end,Io& io) {
        const char* text;std::size_t length;uint32_t baud=0;
        if(!detail::word(at,end,text,length) || at<end || !detail::number(text,length,baud) || !io.speedOffered(baud)){refuse(io,Why::Form);return;}
        if(state_!=State::Idle){refuse(io,Why::Busy);return;}
        io.say({true,0,Why::Speed});
        io.speed(baud);
    }
    static void path(char* out,std::size_t room,const char* name,const char* tail="") {std::snprintf(out,room,"/%s%s",name,tail);}
    // A transfer under way ends here, and what it had taken goes. Said once.
    void fail(Io& io,Why why) {
        const uint32_t reached=at();
        drop(io);++failed_;
        last_={false,reached,why};io.say(last_);
    }
    void drop(Io& io) {
        if(state_==State::Taking)io.close();
        if(state_!=State::Idle)io.remove(tempPath);
        state_=State::Idle;held_=0;taken_=0;
    }
    bool flush(Io& io) {
        if(!held_)return true;
        const bool ok=io.write(buffer_,held_);
        held_=0;
        return ok;
    }
    void begin(const char* at,const char* end,uint32_t now,Gate gate,Io& io) {
        const char *name,*count,*sha;std::size_t nameLength,countLength,shaLength;
        uint32_t length=0;uint8_t digest[32];
        if(!detail::word(at,end,name,nameLength) || !detail::word(at,end,count,countLength) || !detail::word(at,end,sha,shaLength) ||
           at<end || !detail::number(count,countLength,length) || !detail::hexBytes(sha,shaLength,digest,32)){refuse(io,Why::Form);return;}
        const Allowed* file=find(name,nameLength);
        if(!file){refuse(io,Why::Name);return;}
        if(!length || length>file->most){refuse(io,Why::Size);return;}
        if(!room_){refuse(io,Why::Busy);return;}                   // No memory for the buffer: nothing can be taken.
        if(gate!=Gate::Clear){refuse(io,refusal(gate));return;}    // poll() drops what is under way.
        if(state_==State::Checking){refuse(io,Why::Busy);return;}
        // The same begin again, its answer lost or the computer starting over: carry on from here.
        if(state_==State::Taking && file==file_ && length==length_ && !std::memcmp(digest,sha_,32)){heardAt_=now;io.say({true,taken_,Why::Go});return;}
        drop(io);
        // A swap the power cut short left the old file stepped aside and nothing in its place.
        char named[nameMost+8],aside[nameMost+8];
        path(named,sizeof named,file->name);path(aside,sizeof aside,file->name,".old");
        if(!io.exists(named) && io.exists(aside))io.rename(aside,named);
        if(!io.create(tempPath)){++failed_;last_={false,0,Why::Card};io.say(last_);return;}
        file_=file;length_=length;std::memcpy(sha_,digest,32);
        state_=State::Taking;taken_=0;held_=0;heardAt_=now;
        io.say({true,0,Why::Go});
    }
    void data(const char* at,const char* end,uint32_t now,Io& io) {
        const char *offsetText,*packed;std::size_t offsetLength,packedLength;uint32_t offset=0;
        if(!detail::word(at,end,offsetText,offsetLength) || !detail::word(at,end,packed,packedLength) || at<end ||
           !detail::number(offsetText,offsetLength,offset) || packedLength>pieceMost/3*4){refuse(io,Why::Form);return;}
        if(state_!=State::Taking){refuse(io,state_==State::Checking?Why::Checking:Why::Idle);return;}
        heardAt_=now;                                               // The computer is there, whatever it sent.
        if(offset!=taken_){if(offset<taken_)++repeated_;refuse(io,Why::Order);return;}
        if(held_+pieceMost>room_ && !flush(io)){fail(io,Why::Card);return;}
        const int bytes=detail::base64(packed,packedLength,buffer_+held_,pieceMost);
        if(bytes<=0){refuse(io,Why::Form);return;}
        if(static_cast<uint32_t>(bytes)>length_-taken_){refuse(io,Why::Size);return;}
        held_+=static_cast<std::size_t>(bytes);taken_+=static_cast<uint32_t>(bytes);
        io.say({true,taken_,Why::Go});
    }
    void finish(uint32_t now,Io& io) {
        if(state_==State::Idle){if(last_.why==Why::Done)io.say(last_);else refuse(io,Why::Idle);return;}
        if(state_==State::Checking){io.say({true,length_,Why::Checking});return;}
        heardAt_=now;
        if(taken_!=length_){refuse(io,Why::Short);return;}
        const bool written=flush(io),closed=io.close();
        state_=State::Checking;                                     // The file is closed: fail() must not close it again.
        if(!written || !closed){fail(io,Why::Card);return;}
        checked_=0;hash_.reset();
        io.say({true,length_,Why::Checking});
    }
    // The new file takes the name. The one there steps aside first and goes last: with the
    // power cut at any step, either the old file is there or the new one is, whole.
    bool swap(Io& io) {
        char named[nameMost+8],aside[nameMost+8];
        path(named,sizeof named,file_->name);path(aside,sizeof aside,file_->name,".old");
        if(io.exists(aside) && !io.remove(aside))return false;
        const bool was=io.exists(named);
        if(was && !io.rename(named,aside))return false;
        if(!io.rename(tempPath,named)){if(was)io.rename(aside,named);return false;}
        if(was)io.remove(aside);
        return true;
    }

    uint8_t* buffer_;std::size_t room_,held_=0;
    State state_=State::Idle;
    const Allowed* file_=nullptr;const char* finished_=nullptr;
    uint32_t length_=0,taken_=0,checked_=0,heardAt_=0;
    uint8_t sha_[32]{};Sha256 hash_;
    Answer last_{true,0,Why::Idle};
    uint32_t lines_=0,refused_=0,repeated_=0,done_=0,failed_=0;
};
}
