// A handheld's side of putting a file on the card through the cable (src/card_put.h), as a
// program at the desk: bytes in on its input, answers out on its output, and a folder for a
// card. The two computer-side tools are tested against it (tests/card_send_test.py and
// web/flasher/test/card_put.test.mjs), so what they speak to is the logic the board runs.
// It can also behave badly, as a port and a board do:
//
//     card-put-device FOLDER [--chatter] [--drop N]... [--tear N]... [--garble N]...
//                     [--gate WORD] [--gate-clear-after-ms N] [--gate-at-line N WORD]
//                     [--flip] [--die-at-line N] [--line]
//
// --chatter: other lines around every answer, as a handheld prints them. --drop: the Nth
// answer is never sent. --tear: the Nth answer is cut short and runs into the next line.
// --garble: a character of the Nth line of ours is changed on the way in. --gate: what the
// handheld is doing (clear, nocard, recording, update, busy), for a time or from a line on.
// --flip: the card changes a byte it is given. --die-at-line: gone, as with the cable pulled.
// --line: the cable is a serial line that offers 921,600 baud, as the 4.3" handheld's is; the speed itself is the test's to keep.
#include "card_put.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <set>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
using namespace lookout::cardput;

static std::set<unsigned> drops,tears,garbles;
static bool chatter=false,flip=false,serialLine=false;
static unsigned answers=0;
static void out(const std::string& text) {
    for(std::size_t done=0;done<text.size();) {
        const ssize_t n=::write(1,text.data()+done,text.size()-done);
        if(n<=0)std::exit(0);                       // Nobody is listening any more.
        done+=static_cast<std::size_t>(n);
    }
}
struct Folder : Io {
    std::string root;int writing=-1;
    std::string whole(const char* path) const {return root+path;}
    bool create(const char* path) override {
        if(writing>=0)::close(writing);
        writing=::open(whole(path).c_str(),O_WRONLY|O_CREAT|O_TRUNC,0666);
        return writing>=0;
    }
    bool write(const uint8_t* bytes,std::size_t count) override {
        if(writing<0)return false;
        std::vector<uint8_t> copy(bytes,bytes+count);
        if(flip && !copy.empty())copy[copy.size()/2]^=0x04;
        return ::write(writing,copy.data(),count)==static_cast<ssize_t>(count);
    }
    bool close() override {if(writing<0)return false;const bool ok=::close(writing)==0;writing=-1;return ok;}
    int read(const char* path,uint32_t offset,uint8_t* to,std::size_t room) override {
        const int fd=::open(whole(path).c_str(),O_RDONLY);
        if(fd<0)return -1;
        const ssize_t n=::pread(fd,to,room,static_cast<off_t>(offset));
        ::close(fd);
        return n<0?-1:static_cast<int>(n);
    }
    bool exists(const char* path) override {struct stat is;return ::stat(whole(path).c_str(),&is)==0;}
    bool remove(const char* path) override {return ::unlink(whole(path).c_str())==0;}
    bool rename(const char* from,const char* to) override {return !exists(to) && ::rename(whole(from).c_str(),whole(to).c_str())==0;}
    bool speedOffered(uint32_t baud) override {return serialLine && (baud==115200 || baud==921600);}
    void say(const Answer& answer) override {
        char line[48];format(line,sizeof line,answer);
        const unsigned number=++answers;
        // A line of another kind that has the answer's letters in it, and ordinary counts.
        if(chatter)out("MEM,internal_free=11648,internal_low=7976\nNOTE,seen=PUT,ok=1,at=7,why=go,more=1\n");
        if(drops.count(number))return;
        if(tears.count(number)){out(std::string(line).substr(0,12)+"LOG,lines=3,files=1,written=512\n");return;}
        out(line);
        if(chatter)out("BRIDGE,available=1,connected=0\n");
    }
};
static Gate gateOf(const std::string& word) {
    return word=="nocard"?Gate::NoCard:word=="recording"?Gate::Recording:word=="update"?Gate::Update:word=="busy"?Gate::Busy:Gate::Clear;
}

int main(int count,char** value) {
    if(count<2){std::fputs("card-put-device FOLDER [options]\n",stderr);return 2;}
    Folder card;card.root=value[1];
    Gate gate=Gate::Clear,gateLater=Gate::Clear;
    long clearAfterMs=-1;unsigned gateAtLine=0,dieAtLine=0;
    for(int i=2;i<count;++i) {
        const std::string option=value[i];
        auto next=[&]{return i+1<count?std::string(value[++i]):std::string();};
        if(option=="--chatter")chatter=true;
        else if(option=="--flip")flip=true;
        else if(option=="--line")serialLine=true;
        else if(option=="--drop")drops.insert(static_cast<unsigned>(std::atoi(next().c_str())));
        else if(option=="--tear")tears.insert(static_cast<unsigned>(std::atoi(next().c_str())));
        else if(option=="--garble")garbles.insert(static_cast<unsigned>(std::atoi(next().c_str())));
        else if(option=="--gate")gate=gateOf(next());
        else if(option=="--gate-clear-after-ms")clearAfterMs=std::atol(next().c_str());
        else if(option=="--gate-at-line"){gateAtLine=static_cast<unsigned>(std::atoi(next().c_str()));gateLater=gateOf(next());}
        else if(option=="--die-at-line")dieAtLine=static_cast<unsigned>(std::atoi(next().c_str()));
        else {std::fprintf(stderr,"unknown option %s\n",option.c_str());return 2;}
    }
    std::vector<uint8_t> buffer(8192);
    std::vector<char> room(lineMost);
    Lines lines(room.data(),room.size());
    Put put(buffer.data(),buffer.size());
    const auto began=std::chrono::steady_clock::now();
    auto now=[&]{return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count());};
    unsigned ours=0;
    for(;;) {
        if(clearAfterMs>=0 && now()>=static_cast<uint32_t>(clearAfterMs)){gate=Gate::Clear;clearAfterMs=-1;}
        pollfd in{0,POLLIN,0};
        const int ready=::poll(&in,1,put.active()?2:50);
        if(ready>0) {
            char bytes[256];
            const ssize_t n=::read(0,bytes,sizeof bytes);
            if(n<=0)return 0;                       // The computer has gone.
            for(ssize_t i=0;i<n;++i) {
                const Lines::Got got=lines.byte(static_cast<uint8_t>(bytes[i]));
                if(got==Lines::Got::TooLong)put.tooLong(lines.text(),lines.size(),card);
                else if(got==Lines::Got::Line && Put::ours(lines.text(),lines.size())) {
                    ++ours;
                    if(dieAtLine && ours==dieAtLine)return 0;
                    if(gateAtLine && ours==gateAtLine)gate=gateLater;
                    std::string line(lines.text(),lines.size());
                    if(garbles.count(ours))line[line.size()/2]^=0x01;
                    put.line(line.data(),line.size(),now(),gate,card);
                }
            }
        }
        put.poll(now(),gate,card);
    }
}
