// Pairing at the desk (src/pairing.h): a made-up store that can fail at any write, a made-up link that says whether a
// frame would have gone in the clear, and the cable's words. No board, no radio; the keys are made up.
#include "pairing.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>
using namespace lookout::pairing;
namespace {
struct Made final : Host {
    bool has=false;uint8_t key[32]{};uint32_t start=0;uint8_t switches=0;
    int failAt=-1,writes=0;bool unreadable=false,startUnreadable=false,noRoom=false;
    enum Link {Clear,Locked,Closed} link=Closed;uint8_t inUse[32]{};uint32_t startInUse=0;unsigned toClear=0;
    uint32_t now=0,seed=7;std::vector<std::string> said;
    bool may() {return writes++!=failAt;}
    bool readKey(uint8_t* out,bool& there) override {if(unreadable)return false;there=has;if(has)std::memcpy(out,key,32);return true;}
    bool writeKey(const uint8_t* k) override {if(!may())return false;std::memcpy(key,k,32);has=true;return true;}
    bool eraseKey() override {if(!may())return false;has=false;return true;}
    bool readStart(uint32_t& s) override {if(startUnreadable)return false;s=start;return true;}
    bool writeStart(uint32_t s) override {if(!may())return false;assert(s>start);start=s;return true;}
    bool readSwitches(uint8_t& s) override {if(unreadable)return false;s=switches;return true;}
    bool writeSwitches(uint8_t s) override {if(!may())return false;switches=s;return true;}
    void random(uint8_t* out,std::size_t n) override {for(std::size_t i=0;i<n;++i){seed=seed*1103515245+12345;out[i]=static_cast<uint8_t>(seed>>16);}}
    uint32_t clock() override {return now;}
    bool lock(const uint8_t* k,uint32_t s) override {if(noRoom)return false;assert(s==start);std::memcpy(inUse,k,32);startInUse=s;link=Locked;return true;}
    void shut() override {link=Closed;}
    void open() override {link=Clear;++toClear;}
    uint32_t digits() override {uint32_t d=0;for(uint8_t b:inUse)d=d*31+b;return d%1000000;}
    void say(const char* line) override {assert(std::strlen(line)<answerRoom-1);said.emplace_back(line);}
    std::string last() const {return said.empty()?"":said.back();}
};
std::string hex(const uint8_t* b,std::size_t n) {std::string s(2*n,'0');detail::writeHex(&s[0],b,n);return s;}
std::string sealed(std::string line) {char c[12];std::snprintf(c,sizeof c,",%08lx",static_cast<unsigned long>(detail::crc(line.data(),line.size())));return line+c;}
std::string ask(Board& b,Made& m,const std::string& line,uint32_t now=0) {const auto n=m.said.size();assert(b.line(line.data(),line.size(),now) && m.said.size()==n+1);return m.last();}
void mask(uint8_t with[32],uint32_t seed) {for(int i=0;i<32;++i)with[i]=static_cast<uint8_t>((seed+=0x9E3779B9u)*2654435761u>>24);}
}
int main() {
    {   // A new board: open, nothing written, nothing to give.
        Made m;Board b(m,Kind::Manager);b.start();
        assert(b.state()==State::Open && m.link==Made::Clear && !m.writes && !b.digits() && !b.pairedOnly() && b.alerts());
        b.give(0);assert(!b.givingMs(0) && ask(b,m,"PAIR,WHO")=="PAIR,IS,manager,open,-,0");
        // NEW KEY, with no clock and then with one.
        assert(b.makeKey() && b.locked() && m.start==1 && m.link==Made::Locked && b.digits()<1000000);
        const std::string first=hex(m.key,32);m.now=1800000000;
        assert(b.makeKey() && m.start==1800000000 && hex(m.key,32)!=first);
        m.now=1700000000;assert(b.makeKey() && m.start==1800000001);                  // A clock set back does not take the number back.
        m.now=0xFFFFFFF0u;assert(b.makeKey() && m.start==1800000002);                 // Nor does a wild one use them up.
        // Each start of the board is a higher number, written before the link has it.
        for(int i=0;i<5;++i){Board again(m,Kind::Manager);again.start();assert(again.locked() && m.startInUse==1800000003u+static_cast<unsigned>(i));}
        // The switches are kept.
        assert(b.setPairedOnly(true) && b.setAlerts(false));Board again(m,Kind::Manager);again.start();assert(again.pairedOnly() && !again.alerts());
        assert(again.setPairedOnly(false) && again.setAlerts(true) && !m.switches);
        // FORGET: open again, the number stays, and the same key given again goes on above it.
        const uint32_t was=m.start;assert(b.forget() && !m.has && m.link==Made::Clear && m.start==was);
        uint8_t k[32];mask(k,5);assert(b.take(k,0) && m.start==was+1);
        uint8_t none[32]{};assert(!b.take(none,0) && b.locked() && !std::memcmp(m.key,k,32));
    }
    {   // GIVE KEY by cable, to a node; and all that is refused.
        Made g,n;Board from(g,Kind::Manager),node(n,Kind::Node);g.now=1800000000;from.start();node.start();from.makeKey();
        uint8_t with[32];mask(with,99);const std::string please=sealed("PAIR,ASK,"+hex(with,32));
        assert(ask(from,g,please,1000)=="PAIR,NO,not_giving");
        from.give(1000);assert(from.givingMs(1000)==giveMs && ask(from,g,"PAIR,WHO",1000).back()=='1');
        for(std::size_t i=9;i<please.size();++i){std::string bad=please;bad[i]=bad[i]=='0'?'1':'0';assert(ask(from,g,bad,2000)=="PAIR,NO,line");}
        assert(ask(from,g,sealed("PAIR,ASK,"+std::string(64,'0')),2000)=="PAIR,NO,line" && ask(from,g,sealed("PAIR,ASK,"+hex(with,31)),2000)=="PAIR,NO,line" && !from.given());
        const std::string got=ask(from,g,please,2000);
        assert(got.size()==9+64+1+6+9 && !got.compare(0,9,"PAIR,KEY,") && sealed(got.substr(0,got.size()-9))==got && from.given()==1);
        uint8_t key[32];assert(detail::readHex(got.data()+9,key,32) && std::memcmp(key,g.key,32));
        for(int i=0;i<32;++i)key[i]^=with[i];
        assert(!std::memcmp(key,g.key,32));
        const std::string take=sealed("PAIR,TAKE,"+hex(key,32)+",1800000100");
        uint8_t strange[32];for(int i=0;i<32;++i)strange[i]=static_cast<uint8_t>(i+1);
        assert(ask(from,g,sealed("PAIR,TAKE,"+hex(strange,32)+",1800000100"),3000)=="PAIR,NO,giving" && from.givingMs(3000) && !std::memcmp(key,g.key,32));   // Another key, to the board that gives: no.
        // Its own again: the start number goes up to the clock, as a board whose store was put back from a copy needs, and it goes on giving.
        g.start=7;const uint32_t left=from.givingMs(3000);
        assert(ask(from,g,take,3000).compare(0,10,"PAIR,TOOK,")==0 && g.start==1800000100 && from.givingMs(3000)==left && from.given()==1 && from.locked());
        for(std::size_t i=10;i<take.size();++i){std::string bad=take;bad[i]=bad[i]=='0'?'1':'0';assert(ask(node,n,bad)=="PAIR,NO,line" && !n.has);}
        for(const char* clock:{"","18000001000","1800000x00","-1","4294967296"})assert(ask(node,n,sealed("PAIR,TAKE,"+hex(key,32)+","+clock))=="PAIR,NO,line" && !n.has);
        char took[24];std::snprintf(took,sizeof took,"PAIR,TOOK,%06lu",static_cast<unsigned long>(from.digits()));
        assert(ask(node,n,take+"\r")==took && node.locked() && !std::memcmp(n.key,g.key,32) && n.start==1800000100 && node.digits()==from.digits());
        assert(ask(node,n,please)=="PAIR,NO,not_giving");                             // A node gives nobody its key.
        assert(from.givingMs(1000+giveMs-1)==1 && !from.givingMs(1000+giveMs) && ask(from,g,please,1000+giveMs)=="PAIR,NO,not_giving");
        from.give(0xFFFFFF00u);assert(from.givingMs(0x100)==giveMs-0x200);from.stopGiving();assert(!from.givingMs(0x100));
        assert(ask(from,g,"PAIR,FORGET")=="PAIR,NO,on_its_page" && from.locked() && ask(node,n,"PAIR,FORGET")=="PAIR,FORGOT" && node.state()==State::Open);
        assert(ask(node,n,"PAIR,")=="PAIR,NO,word" && ask(node,n,"PAIR,ASK,")=="PAIR,NO,line" && ask(node,n,"PAIR,TAKE,")=="PAIR,NO,line");
        assert(!node.line("PUT",3,0) && !node.line("",0,0) && !node.line("PAIR",4,0));
        // Nothing any board printed has the key in it, nor eight characters of it.
        const std::string secret=hex(g.key,32);
        for(const Made* m:{&g,&n})for(const auto& s:m->said)for(std::size_t i=0;i+8<=secret.size();++i)assert(s.find(secret.substr(i,8))==std::string::npos);
    }
    {   // Every write that can fail, does, while a key is made, changed, taken away and the board started: never in the clear with a key in the store.
        for(int had=0;had<2;++had)for(int what=0;what<4;++what)for(int at=0;at<6;++at) {
            Made m;Board b(m,Kind::Handheld);b.start();if(had)assert(b.makeKey());
            const std::string old=hex(m.key,32);const unsigned clear=m.toClear;
            m.writes=0;m.failAt=at;bool ok=true;
            if(what==0)ok=b.makeKey();else if(what==1){uint8_t k[32];mask(k,11);ok=b.take(k,1800000000);}else if(what==2)ok=b.forget();else b.start();
            assert((m.link==Made::Clear)==!m.has);                                    // In the clear only with no key kept.
            assert((m.link==Made::Locked)==b.locked() && (!b.locked() || (!std::memcmp(m.inUse,m.key,32) && m.startInUse==m.start)));
            if(had && what<2)assert(m.toClear==clear);                                // From one key to another, never by way of none.
            if(had && !ok)assert(m.has && hex(m.key,32)==old);                        // What failed left the old key.
            m.failAt=-1;Board next(m,Kind::Handheld);next.start();assert(next.locked()==m.has);
        }
        Made m;Board b(m,Kind::Node);b.start();b.makeKey();
        m.failAt=m.writes;b.start();assert(b.state()==State::Shut && b.why()==Why::NotWritten && m.link==Made::Closed && ask(b,m,"PAIR,WHO")=="PAIR,IS,node,shut,-,0");
        m.unreadable=true;b.start();assert(b.state()==State::Shut && b.why()==Why::NotRead && b.pairedOnly());
        m.unreadable=false;m.startUnreadable=true;b.start();assert(b.state()==State::Shut);
        m.startUnreadable=false;m.noRoom=true;b.start();assert(b.state()==State::Shut && b.why()==Why::NoRoom);
        m.noRoom=false;m.start=0xFFFFFFFFu;b.start();assert(b.state()==State::Shut && m.link==Made::Closed);       // No number left: shut, and a new key does not help it.
    }
    {   // The lines on their way from the cable's task.
        Mail mail;assert(!mail.put("PUT,1",5) && !mail.put("PAIR",4) && !mail.put(std::string(wordMost+1,'A').data(),wordMost+1));
        assert(mail.put("PAIR,WHO",8) && !mail.put("PAIR,FORGET",11));
        std::string got;assert(mail.take([&](const char* t,std::size_t n){got.assign(t,n);}) && got=="PAIR,WHO" && !mail.take([](const char*,std::size_t){}) && mail.put("PAIR,FORGET",11));
    }
    {   // Anything at all from the cable: answered or left, and no key made of it.
        Made m;Board b(m,Kind::Node);b.start();uint32_t r=3;
        for(int i=0;i<200000;++i) {
            char line[140];std::size_t n=(r=r*1664525+1013904223)>>8&127;
            for(std::size_t j=0;j<n;++j)line[j]="PAIR,ASKTEWHOFG0123456789abcdef-x"[((r=r*1664525+1013904223)>>13)%33];
            if(i%2 && n>10)std::memcpy(line,i%4==1?"PAIR,TAKE,":"PAIR,ASK,0",10);
            b.line(line,n,static_cast<uint32_t>(i));m.said.clear();
        }
        assert(!m.has);
    }
    std::printf("pairing: a key made, given by cable and taken; every failed write leaves the link locked or shut, never in the clear; nothing printed holds the key\n");
}
