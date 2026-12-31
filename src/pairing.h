#pragma once
// Pairing: one secret key for a person's set of boards, so that the node link between them is locked (Skateboard's
// core/node_lock.h). This is the part with no radio, no store and no screen: when a key is made, taken, given and
// forgotten, what the cable's words are, and what the board does when its store will not have it. A board supplies the
// rest (Host). One caller, the board's loop: a word from the cable is handed over to it (Mail).
//
// The rules:
//   - A key goes from one board to another by cable alone (tools/pair.py). The board that has it says it only when asked,
//     only for the minute after GIVE KEY is pressed on its screen, and never as it is: whoever asks sends 32 bytes of its
//     own first, and what is said is the key added to those. What the board prints therefore holds nothing of the key.
//   - A board that has a key and cannot use it (its store cannot be read, or its next start number not written down) says
//     and takes nothing on the link, rather than going back to speaking in the clear.
//   - The start number is written down before a frame goes out under it, and never goes down: a new key, the same key
//     again and FORGET all leave it. Two things outside this do take it back: a saved copy of the settings store put back
//     on the board, and a store the chip has to erase before it can start (there the key is gone as well). After the first,
//     what was heard of the board before could be said to it again, and two frames could go out locked alike: so the board is
//     paired again, which lifts the number to the computer's clock. The tools do that for every board, whether or not it has
//     the key already, the one that gives it included.
//
// The words, one to a line, each answer beginning PAIR:
//   PAIR,WHO                                 PAIR,IS,<node|handheld|manager>,<open|locked|shut>,<digits or ->,<giving 0|1>
//   PAIR,ASK,<64 hex>,<crc>                  PAIR,KEY,<64 hex>,<digits>,<crc>     or  PAIR,NO,<why>
//   PAIR,TAKE,<64 hex>,<seconds>,<crc>       PAIR,TOOK,<digits>                   or  PAIR,NO,<why>
//   PAIR,FORGET                              PAIR,FORGOT                          or  PAIR,NO,<why>     (a node's only: a board with a screen has it there)
// The seconds are the computer's clock, since 1970, or 0. The CRC-32 is of everything before its own comma.
#include "skateboard/core/node_lock.h"
#include "zip_one.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace lookout::pairing {
constexpr std::size_t keySize=skateboard::core::chachapoly::keySize,wordMost=128,answerRoom=128;
constexpr uint32_t giveMs=60000;
enum class Kind : uint8_t {Node,Handheld,Manager};
enum class State : uint8_t {Open,Locked,Shut};                 // No key; a key in use; a key that cannot be used, and nothing said or taken.
enum class Why : uint8_t {None,NotRead,NotWritten,NoRoom};
enum Switch : uint8_t {PairedOnly=1,AlertsOff=2};              // As they are kept: nought is a new board.

inline void wipe(void* at,std::size_t n) {skateboard::core::chachapoly::detail::wipe(static_cast<uint8_t*>(at),n);}

struct Host {
    virtual ~Host()=default;
    // The board's own store. False: it could not be read, or not written. Nothing there is no failure.
    virtual bool readKey(uint8_t key[keySize],bool& there)=0;
    virtual bool writeKey(const uint8_t key[keySize])=0;
    virtual bool eraseKey()=0;
    virtual bool readStart(uint32_t& start)=0;                 // Nought if there is none.
    virtual bool writeStart(uint32_t start)=0;
    virtual bool readSwitches(uint8_t& switches)=0;
    virtual bool writeSwitches(uint8_t switches)=0;
    virtual void random(uint8_t* out,std::size_t n)=0;         // The chip's own source, with its radio on.
    virtual uint32_t clock()=0;                                // Seconds since 1970, or nought for not known.
    // The link: the key and start to use from here on; nothing said or taken; as with no key.
    virtual bool lock(const uint8_t key[keySize],uint32_t start)=0;
    virtual void shut()=0;
    virtual void open()=0;
    virtual uint32_t digits()=0;
    virtual void say(const char* line)=0;                      // To the cable, with no line's end.
};

// A computer's clock is believed between 2023 and 2096: one far off would use up the start numbers at once.
constexpr uint32_t clockOf(uint32_t seconds) {return seconds>=1672531200u && seconds<4000000000u?seconds:0;}

// What the board has seen of the others: nodes here now with the key and without, frames of another key since the start, and
// places a handheld with no key said, once a second, that a board with the key did not take.
struct Seen {uint8_t paired=0,open=0;uint32_t otherKey=0,clearPlaces=0;};

namespace detail {
inline int hexOf(char c) {return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;}
inline bool readHex(const char* at,uint8_t* out,std::size_t n) {
    for(std::size_t i=0;i<n;++i){const int a=hexOf(at[2*i]),b=hexOf(at[2*i+1]);if(a<0 || b<0)return false;out[i]=static_cast<uint8_t>(a<<4|b);}
    return true;
}
inline void writeHex(char* out,const uint8_t* from,std::size_t n) {static constexpr char d[]="0123456789abcdef";for(std::size_t i=0;i<n;++i){out[2*i]=d[from[i]>>4];out[2*i+1]=d[from[i]&15];}}
inline uint32_t crc(const char* text,std::size_t n) {return zip::crc32(0,reinterpret_cast<const uint8_t*>(text),n);}
inline bool is(const char* text,std::size_t n,const char* word) {return n==std::strlen(word) && !std::memcmp(text,word,n);}
inline bool begins(const char* text,std::size_t n,const char* word) {const std::size_t w=std::strlen(word);return n>=w && !std::memcmp(text,word,w);}
}

class Board {
public:
    Board(Host& host,Kind kind) : host_(host),kind_(kind) {}
    // Once, before the link is brought up; and again after a write that failed.
    void start() {
        host_.shut();
        uint8_t switches=0;
        if(host_.readSwitches(switches))switches_=switches;else switches_=PairedOnly;       // Not known: the careful one.
        uint8_t key[keySize]{};bool there=false;uint32_t kept=0;
        if(!host_.readKey(key,there)){state_=State::Shut;why_=Why::NotRead;}
        else if(!there){state_=State::Open;why_=Why::None;host_.open();}
        else {
            uint32_t next=0;
            if(!host_.readStart(kept))fail(Why::NotRead);
            else if(!(next=skateboard::core::nodelink::nextStart(kept)) || !host_.writeStart(next))fail(Why::NotWritten);
            else use(key,next);
        }
        wipe(key,sizeof key);
    }
    State state() const {return state_;}
    Why why() const {return why_;}
    bool locked() const {return state_==State::Locked;}
    uint32_t digits() {return locked()?host_.digits():0;}
    bool pairedOnly() const {return switches_&PairedOnly;}
    bool alerts() const {return !(switches_&AlertsOff);}         // Whether a board that manages says its alerts to the others.
    bool setPairedOnly(bool on) {return set(PairedOnly,on);}
    bool setAlerts(bool on) {return set(AlertsOff,!on);}

    // A key of this board's own making. The others are paired again after it.
    bool makeKey() {
        uint8_t key[keySize]{};host_.random(key,sizeof key);
        const bool ok=take(key,host_.clock());
        wipe(key,sizeof key);
        return ok;
    }
    bool take(const uint8_t key[keySize],uint32_t clock) {
        bool any=false;for(std::size_t i=0;i<keySize;++i)any=any || key[i];
        if(!any)return false;                                    // A source that gives nothing, or a line of noughts.
        stopGiving();
        host_.shut();                                            // Nothing in the clear between the old key and the new.
        uint32_t kept=0;
        const uint32_t start=host_.readStart(kept)?skateboard::core::nodelink::pairedStart(kept,clockOf(clock)):0;
        // The number first: with the power gone between the two, the old key goes on from a higher one.
        uint8_t back[keySize]{};bool there=false;
        const bool ok=start && host_.writeStart(start) && host_.writeKey(key) && host_.readKey(back,there) && there && !std::memcmp(back,key,keySize);
        wipe(back,sizeof back);
        if(ok)use(key,start);else this->start();                 // Whatever the store has now is what the board goes on with.
        return ok && locked();
    }
    // Back to no key. The start number stays, for the same key given again.
    bool forget() {
        stopGiving();
        host_.shut();
        const bool ok=host_.eraseKey();
        if(ok){state_=State::Open;why_=Why::None;host_.open();}else start();
        return ok;
    }
    // GIVE KEY: for a minute from now, and no longer.
    void give(uint32_t now) {if(locked()){giving_=true;gaveAt_=now;given_=0;}}
    void stopGiving() {giving_=false;}
    uint32_t givingMs(uint32_t now) {if(giving_ && now-gaveAt_>=giveMs)giving_=false;return giving_?giveMs-(now-gaveAt_):0;}
    unsigned given() const {return given_;}                      // How many times it was asked for and given, since GIVE KEY.

    // A line from the cable. False: not one of these.
    bool line(const char* text,std::size_t n,uint32_t now) {
        using namespace detail;
        while(n && (text[n-1]=='\r' || text[n-1]==' '))--n;
        if(!begins(text,n,"PAIR,"))return false;
        text+=5;n-=5;
        char out[answerRoom];
        if(is(text,n,"WHO")) {
            static constexpr const char* kinds[]={"node","handheld","manager"};static constexpr const char* states[]={"open","locked","shut"};
            char six[8]="-";if(locked())std::snprintf(six,sizeof six,"%06lu",static_cast<unsigned long>(digits()));
            std::snprintf(out,sizeof out,"PAIR,IS,%s,%s,%s,%d",kinds[static_cast<int>(kind_)],states[static_cast<int>(state_)],six,givingMs(now)?1:0);
            host_.say(out);
        } else if(begins(text,n,"ASK,")) {
            uint8_t with[keySize]{},key[keySize]{};bool there=false;
            if(n!=4+2*keySize+9 || !sound(text,n) || !readHex(text+4,with,keySize))no("line");
            else if(kind_==Kind::Node || !givingMs(now))no("not_giving");
            else if(!mixed(with))no("line");                     // Noughts, or the like, would have it said as it is.
            else if(!host_.readKey(key,there) || !there)no("store");
            else {
                for(std::size_t i=0;i<keySize;++i)key[i]^=with[i];
                int at=std::snprintf(out,sizeof out,"PAIR,KEY,");
                writeHex(out+at,key,keySize);at+=2*static_cast<int>(keySize);
                at+=std::snprintf(out+at,sizeof out-static_cast<std::size_t>(at),",%06lu",static_cast<unsigned long>(digits()));
                std::snprintf(out+at,sizeof out-static_cast<std::size_t>(at),",%08lx",static_cast<unsigned long>(crc(out,static_cast<std::size_t>(at))));
                ++given_;
                host_.say(out);
            }
            wipe(key,sizeof key);wipe(with,sizeof with);
        } else if(begins(text,n,"TAKE,")) {
            uint8_t key[keySize]{};uint32_t clock=0;
            const std::size_t at=5+2*keySize;                    // TAKE,<64 hex>,<seconds>,<crc>
            bool good=n>at+1+1+9-1 && sound(text,n) && text[at]==',' && readHex(text+5,key,keySize);
            for(std::size_t i=at+1;good && i<n-9;++i){good=text[i]>='0' && text[i]<='9' && i-at<=10 && clock<=429496728u;clock=clock*10+static_cast<uint32_t>(text[i]-'0');}
            if(!good)no("line");
            else if(givingMs(now) && !same(key))no("giving");    // This is the board the others get theirs from: another key it does not take.
            else if(!again(key,clock))no("store");
            else {std::snprintf(out,sizeof out,"PAIR,TOOK,%06lu",static_cast<unsigned long>(digits()));host_.say(out);}
            wipe(key,sizeof key);
        } else if(is(text,n,"FORGET")) {
            if(kind_!=Kind::Node)no("on_its_page");
            else if(!forget())no("store");
            else host_.say("PAIR,FORGOT");
        } else no("word");
        return true;
    }

private:
    void use(const uint8_t key[keySize],uint32_t start) {
        if(host_.lock(key,start)){state_=State::Locked;why_=Why::None;}else fail(Why::NoRoom);
    }
    void fail(Why why) {host_.shut();state_=State::Shut;why_=why;}
    bool set(uint8_t which,bool on) {
        const uint8_t next=static_cast<uint8_t>(on?switches_|which:switches_&~which);
        if(next==switches_)return true;
        if(!host_.writeSwitches(next))return false;
        switches_=next;return true;
    }
    // Whether that is the key this board has.
    bool same(const uint8_t key[keySize]) {
        uint8_t own[keySize]{};bool there=false;
        uint8_t apart=!(host_.readKey(own,there) && there);
        for(std::size_t i=0;i<keySize;++i)apart|=own[i]^key[i];
        wipe(own,sizeof own);
        return !apart;
    }
    // A key by the cable. The board that is giving takes its own again for the number's sake, and its minute goes on.
    bool again(const uint8_t key[keySize],uint32_t clock) {
        const bool giving=giving_;const bool ok=take(key,clock);
        giving_=giving && ok;
        return ok;
    }
    void no(const char* why) {char out[40];std::snprintf(out,sizeof out,"PAIR,NO,%s",why);host_.say(out);}
    // The last nine characters are a comma and the CRC of the whole line before it, PAIR and all.
    static bool sound(const char* text,std::size_t n) {
        uint8_t said[4];
        if(n<10 || text[n-9]!=',' || !detail::readHex(text+n-8,said,4))return false;
        const uint32_t crc=static_cast<uint32_t>(said[0])<<24|static_cast<uint32_t>(said[1])<<16|static_cast<uint32_t>(said[2])<<8|said[3];
        return zip::crc32(zip::crc32(0,reinterpret_cast<const uint8_t*>("PAIR,"),5),reinterpret_cast<const uint8_t*>(text),n-9)==crc;
    }
    // Whether what was sent to add the key to is fit to hide it: chance never has eight bytes of the 32 the same.
    static bool mixed(const uint8_t with[keySize]) {
        for(std::size_t i=0;i<keySize;++i){unsigned same=0;for(std::size_t j=0;j<keySize;++j)same+=with[j]==with[i];if(same>=8)return false;}
        return true;
    }
    Host& host_;Kind kind_;
    State state_=State::Shut;Why why_=Why::None;uint8_t switches_=0;
    bool giving_=false;uint32_t gaveAt_=0;unsigned given_=0;
};

// One line on its way from the task that reads the cable to the loop. One not taken yet is not written over: the
// computer asks again.
class Mail {
public:
    bool put(const char* text,std::size_t n) {
        if(n<5 || n>wordMost || std::memcmp(text,"PAIR,",5) || full_.load(std::memory_order_acquire))return false;
        std::memcpy(text_,text,n);size_=n;full_.store(true,std::memory_order_release);
        return true;
    }
    template<class Take> bool take(Take&& each) {
        if(!full_.load(std::memory_order_acquire))return false;
        each(static_cast<const char*>(text_),size_);
        wipe(text_,sizeof text_);size_=0;full_.store(false,std::memory_order_release);
        return true;
    }
private:
    char text_[wordMost];std::size_t size_=0;std::atomic<bool> full_{false};
};
}
