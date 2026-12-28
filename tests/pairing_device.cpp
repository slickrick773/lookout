// A board's side of pairing by cable (src/pairing.h) as a program at the desk: the port on its input and output, a
// made-up store in memory. tests/pair_test.py runs tools/pair.py against several of these at once.
//
//     pairing-device node|handheld|manager [--key] [--give] [--give-after-ms N] [--round-ms N] [--chatter]
//                    [--garble N]... [--refuse-writes] [--die-at-line N]
//
// --key: it has made one. --give: GIVE KEY is pressed. --round-ms: it looks at the port that seldom, as a node does.
// --chatter: other lines around its answers. --garble: a character of the Nth line that comes is changed on the way in.
#include "card_put.h"
#include "pairing.h"
#include <chrono>
#include <cstdlib>
#include <poll.h>
#include <set>
#include <string>
#include <thread>
#include <unistd.h>
using namespace lookout::pairing;
namespace {
void out(const std::string& s) {if(::write(1,s.data(),s.size())<0)std::exit(0);}
struct Made final : Host {
    bool has=false,refuse=false;uint8_t key[32]{};uint32_t start=0;uint8_t switches=0;skateboard::core::nodelink::NodeLock link;skateboard::core::nodelink::LockPeer peers[2];
    bool readKey(uint8_t* k,bool& there) override {there=has;std::memcpy(k,key,32);return true;}
    bool writeKey(const uint8_t* k) override {if(refuse)return false;std::memcpy(key,k,32);return has=true;}
    bool eraseKey() override {has=false;return true;}
    bool readStart(uint32_t& s) override {s=start;return true;}
    bool writeStart(uint32_t s) override {if(refuse)return false;start=s;return true;}
    bool readSwitches(uint8_t& s) override {s=switches;return true;}
    bool writeSwitches(uint8_t s) override {switches=s;return true;}
    void random(uint8_t* o,std::size_t n) override {FILE* f=std::fopen("/dev/urandom","rb");if(!f || std::fread(o,1,n,f)!=n)std::abort();std::fclose(f);}
    uint32_t clock() override {return 0;}
    bool lock(const uint8_t* k,uint32_t s) override {const uint8_t own[6]={2,0,0,0,0,1};return link.begin(k,own,s,peers,2);}
    void shut() override {link.end();}
    void open() override {link.end();}
    uint32_t digits() override {return link.digits();}
    void say(const char* line) override {out(std::string("\n")+line+"\n");}
};
}
int main(int n,char** a) {
    const std::string kind=n>1?a[1]:"node";Made made;bool key=false,give=false,chatter=false;long after=-1,round=5,die=0,lines=0;std::set<long> garble;
    for(int i=2;i<n;++i) {
        const std::string o=a[i];
        if(o=="--key")key=true;else if(o=="--give")give=true;else if(o=="--chatter")chatter=true;else if(o=="--refuse-writes")made.refuse=true;
        else if(o=="--give-after-ms")after=std::atol(a[++i]);else if(o=="--round-ms")round=std::atol(a[++i]);else if(o=="--garble")garble.insert(std::atol(a[++i]));else if(o=="--die-at-line")die=std::atol(a[++i]);
    }
    Board board(made,kind=="node"?Kind::Node:kind=="handheld"?Kind::Handheld:Kind::Manager);board.start();
    const auto began=std::chrono::steady_clock::now();
    const auto now=[&]{return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-began).count());};
    if(key)board.makeKey();
    if(give)board.give(now());
    char text[wordMost];lookout::cardput::Lines reader(text,sizeof text);
    for(;;) {
        if(after>=0 && now()>=static_cast<uint32_t>(after)){after=-1;if(!board.locked())board.makeKey();board.give(now());}
        if(chatter)out("NODE,sweeps=12,held=4,sent=PAIR,of=2\r\nNODE_PAIR,sta");              // One line whole and one that something else runs into.
        for(pollfd p{0,POLLIN,0};::poll(&p,1,0)>0;) {
            char c;if(::read(0,&c,1)<=0)return 0;
            if(reader.byte(static_cast<uint8_t>(c))!=lookout::cardput::Lines::Got::Line || !reader.size())continue;
            if(++lines==die)return 0;
            if(garble.count(lines))text[reader.size()/2]^=1;
            board.line(reader.text(),reader.size(),now());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(round));
    }
}
