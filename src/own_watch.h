#pragma once
// The holder's own watch names: a text file he writes, at the top of the card, read into the list the kit
// compares with (skateboard/core/own_watch.h). docs/WATCH_NAMES.md is the page for him. One line each:
//
//     wifi=Smith Family 5G       a network, by its whole name; also a device asking for it
//     wifi=CPD-*                 a star at the end: a name that begins so
//     ble=Joe's AirPods          a Bluetooth device, by the name it gives
//     address=AA:BB:CC           anything whose address begins so: three bytes to six
//
// As Notepad and TextEdit save it: with or without the three bytes some put at the front, lines ended any way,
// blank lines, lines that begin with #, spaces around the equals sign. A line that says none of the four is
// counted and SETTINGS says how many, and so are lines past the last there is room for: nothing goes unsaid.
//
// Only "no such file" empties the list. A card that is out, or that will not be read, leaves it as it was.
// Plain C++ and the file calls both boards and the desk have. The card's one task calls it.
#include "skateboard/core/own_watch.h"
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <strings.h>
#include <unistd.h>
namespace lookout::ownwatch {
using skateboard::core::OwnEntry;
using skateboard::core::OwnWatch;
inline constexpr char fileName[]="lookout_watch.txt";      // At the card's top; not in FILES, whose lists leave it out.
inline constexpr std::size_t fileMost=2048,leastBefore=3;  // Bytes read; characters a name needs before a star.

// What the file came to: entries taken (a line said twice is one), lines that could not be read, lines that could
// and had no room, and whether there was more file than is read. `code`: the same on two boards with the same list.
struct Counts {uint16_t entries=0,unread=0,over=0,code=0;bool longer=false;};

class Parser {
public:
    explicit Parser(OwnWatch::List& to):to_(to) {}
    void take(const char* bytes,std::size_t count) {
        for(std::size_t i=0;i<count;++i) {
            if(taken_++>=fileMost){counts_.longer=true;return;}
            const char c=bytes[i];
            if(c=='\n' || c=='\r'){line();continue;}
            if(size_<sizeof line_-1)line_[size_]=c;
            ++size_;
        }
    }
    const Counts& end() {
        if(!counts_.longer)line();                         // Of a file cut short the last line is not whole.
        if(to_.count && !to_.sum)to_.sum=1;                // 0 is nothing on it.
        counts_.entries=to_.count;counts_.code=static_cast<uint16_t>(to_.sum^to_.sum>>16);
        return counts_;
    }
private:
    static bool space(char c) {return c==' ' || c=='\t';}
    void line() {
        const bool whole=size_<sizeof line_;
        std::size_t size=whole?size_:sizeof line_-1;char* at=line_;
        size_=0;
        if(first_ && size>=3 && !std::memcmp(at,"\xEF\xBB\xBF",3)){at+=3;size-=3;}
        first_=false;
        while(size && space(*at)){++at;--size;}
        while(size && space(at[size-1]))--size;
        if(!size || *at=='#')return;
        at[size]=0;
        OwnEntry entry;
        if(!whole || !read(at,size,entry)){++counts_.unread;return;}
        for(std::size_t i=0;i<to_.count;++i)if(to_.entries[i]==entry)return;
        if(to_.count==OwnWatch::most){++counts_.over;return;}
        to_.entries[to_.count++]=entry;to_.sum+=hash(entry);   // Added up: the order the lines are in does not matter.
    }
    static bool read(char* at,std::size_t size,OwnEntry& entry) {
        char* const equals=static_cast<char*>(std::memchr(at,'=',size));
        if(!equals || std::strlen(at)!=size)return false;      // A zero byte: not a text file as we read one.
        char* end=equals;while(end>at && space(end[-1]))--end;
        *end=0;
        char* value=equals+1;while(space(*value))++value;
        if(!strcasecmp(at,"wifi"))entry.kind=OwnEntry::Wifi;
        else if(!strcasecmp(at,"ble"))entry.kind=OwnEntry::Ble;
        else if(!strcasecmp(at,"address"))return address(value,entry);
        else return false;
        return name(value,entry);
    }
    static bool name(char* value,OwnEntry& entry) {
        std::size_t size=std::strlen(value);
        if(size && value[size-1]=='*'){entry.begins=true;value[--size]=0;}
        if(!text(value))return false;
        std::size_t n=0;
        for(const char* at=value;*at;){if(n==OwnEntry::nameMost)return false;entry.text[n++]=skateboard::core::ownFold(at);}
        entry.size=static_cast<uint8_t>(n);
        return n>=(entry.begins?leastBefore:1);
    }
    // Pairs of hexadecimal digits, three to six of them, with a colon or a hyphen between or nothing at all.
    static bool address(const char* at,OwnEntry& entry) {
        entry.kind=OwnEntry::Address;
        const auto digit=[](char c){return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:c>='A' && c<='F'?c-'A'+10:-1;};
        const char between=std::strlen(at)>2 && (at[2]==':' || at[2]=='-')?at[2]:0;
        std::size_t n=0;
        for(;;) {
            const int high=digit(at[0]),low=high<0?-1:digit(at[1]);
            if(low<0 || n==6)return false;
            entry.text[n++]=static_cast<char>(high<<4|low);at+=2;
            if(!*at)break;
            if(between && *at++!=between)return false;
        }
        entry.size=static_cast<uint8_t>(n);
        return n>=3;
    }
    // Text as every editor saves it today (UTF-8), with nothing in it that cannot be typed. In an older code a curly
    // apostrophe is another byte altogether, and the line would be taken and never match: better said.
    static bool text(const char* s) {
        for(const auto* u=reinterpret_cast<const uint8_t*>(s);*u;) {
            if(*u<32 || *u==127)return false;
            const int more=*u<0x80?0:*u>=0xC2 && *u<0xE0?1:*u>=0xE0 && *u<0xF0?2:*u>=0xF0 && *u<0xF5?3:-1;
            if(more<0)return false;
            ++u;
            for(int i=0;i<more;++i)if((*u++&0xC0)!=0x80)return false;   // The end is no such byte either.
        }
        return true;
    }
    static uint32_t hash(const OwnEntry& e) {
        uint32_t h=2166136261u;
        const auto byte=[&h](uint8_t b){h=(h^b)*16777619u;};
        byte(e.kind);byte(e.begins);byte(e.size);
        for(std::size_t i=0;i<e.size;++i)byte(static_cast<uint8_t>(e.text[i]));
        return h;
    }
    OwnWatch::List& to_;Counts counts_{};std::size_t taken_=0,size_=0;bool first_=true;
    char line_[128];                                       // A name of 32 characters is at most 96 bytes; a longer line is not read.
};

enum class Look : uint8_t {Read,NoFile,Failed};
// One look at the file. The list in use changes only when what was read is another one, and when there is no file.
inline Look look(const char* path,OwnWatch& own,Counts& counts) {
    OwnWatch::List* const to=own.spare();
    if(!to)return Look::Failed;                            // Somebody is still reading the list before this one.
    errno=0;
    const int file=::open(path,O_RDONLY);
    if(file<0) {
        if(errno!=ENOENT)return Look::Failed;
        counts={};if(own.sum())own.use();
        return Look::NoFile;
    }
    Parser parser(*to);char piece[256];std::size_t all=0;ssize_t n=0;
    while(all<=fileMost && (n=::read(file,piece,sizeof piece))>0){parser.take(piece,static_cast<std::size_t>(n));all+=static_cast<std::size_t>(n);}
    ::close(file);
    if(n<0)return Look::Failed;
    counts=parser.end();
    if(to->sum!=own.sum())own.use();
    return Look::Read;
}

// What SETTINGS says of it. Before a card has been looked at there is no list, and the row says why.
struct Shown {
    enum State : uint8_t {NoMemory=0,NoCard,Reading,NoFile,There,Failed};
    uint8_t state=NoMemory;bool kept=false;                // `kept`: the last look failed, and what is said is of the one before.
    Counts counts{};
    bool operator==(const Shown& o) const {
        return state==o.state && kept==o.kept && counts.entries==o.counts.entries && counts.unread==o.counts.unread && counts.over==o.counts.over &&
               counts.code==o.counts.code && counts.longer==o.counts.longer;
    }
    bool wrong() const {return state==NoMemory || state==NoCard || state==Failed || kept || counts.unread || counts.over || counts.longer;}
    void value(char* out,std::size_t room) const {
        if(state==There && counts.entries)std::snprintf(out,room,"%u, CODE %04X",unsigned(counts.entries),unsigned(counts.code));
        else std::snprintf(out,room,"%s",state==NoMemory?"NO MEMORY":state==NoCard?"NO CARD":state==Reading?"READING":state==Failed?"NOT READ":state==NoFile?"NO FILE":"EMPTY");
    }
    void hint(char* out,std::size_t room) const {
        const unsigned unread=counts.unread,over=counts.over;
        if(state!=There)std::snprintf(out,room,"%s",state==Failed || kept?"THE CARD DID NOT READ":state==NoCard?"SO THERE IS NO LIST":"LOOKOUT_WATCH.TXT");
        else if(kept)std::snprintf(out,room,"CARD NOT READ, LIST KEPT");
        else if(counts.longer && unread && over)std::snprintf(out,room,"TOO LONG, %u BAD, %u OVER",unread,over);
        else if(counts.longer && unread)std::snprintf(out,room,"TOO LONG, %u NOT READ",unread);
        else if(counts.longer && over)std::snprintf(out,room,"TOO LONG, %u OVER %u",over,unsigned(OwnWatch::most));
        else if(counts.longer)std::snprintf(out,room,"TOO LONG, READ IN PART");
        else if(unread && over)std::snprintf(out,room,"%u NOT READ, %u OVER %u",unread,over,unsigned(OwnWatch::most));
        else if(unread)std::snprintf(out,room,"%u %s NOT READ",unread,unread==1?"LINE":"LINES");
        else if(over)std::snprintf(out,room,"%u LEFT OUT, OVER %u",over,unsigned(OwnWatch::most));
        else std::snprintf(out,room,"%s",counts.entries?"NAMES YOU PUT ON THE CARD":"NO NAME IN THE FILE");
    }
};

// When to look: once for each time a card is mounted, and again when asked (a file sent by the cable). A look that
// fails is tried a few times more, and then the card is left alone until the next.
class FromCard {
public:
    static constexpr uint8_t tries=4;static constexpr uint32_t everyMs=2000;
    // Null: there was no memory for a list, and there is none.
    void begin(OwnWatch* own) {own_=own;shown_.state=own?Shown::NoCard:Shown::NoMemory;}
    // True when it looked. `mount` is which mount this is, `asked` how often a look has been asked for.
    bool step(bool card,uint32_t mount,uint32_t asked,const char* path,uint32_t nowMs) {
        if(!own_ || !card)return false;
        if(!any_ || mount!=mount_ || asked!=asked_){any_=true;mount_=mount;asked_=asked;left_=tries;at_=nowMs;if(shown_.state==Shown::NoCard)shown_.state=Shown::Reading;}
        if(!left_ || static_cast<int32_t>(nowMs-at_)<0)return false;
        --left_;at_=nowMs+everyMs;
        Counts counts;
        switch(last_=look(path,*own_,counts)) {
        case Look::Read:shown_={Shown::There,false,counts};left_=0;break;
        case Look::NoFile:shown_={Shown::NoFile,false,{}};left_=0;break;
        case Look::Failed:
            if(left_)break;
            if(shown_.state==Shown::Reading)shown_.state=Shown::Failed;else if(shown_.state!=Shown::Failed)shown_.kept=true;
            break;
        }
        return true;
    }
    const Shown& shown() const {return shown_;}
    Look last() const {return last_;}
private:
    OwnWatch* own_=nullptr;Shown shown_{};Look last_=Look::NoFile;
    bool any_=false;uint32_t mount_=0,asked_=0,at_=0;uint8_t left_=0;
};
}
