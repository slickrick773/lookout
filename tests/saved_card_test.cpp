// The finished drive's card taken out and put back: DRIVE says CHECK CARD while it is out, and not once it is back.
#include "lookout_app.h"
#include "manager_card.h"
#include "saved_card.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
using lookout::SavedCard;
using Report=lookout::DriveReport;
namespace {
struct Words final : skateboard::Painter {
    std::vector<std::string> said;
    void fill(skateboard::Rect,uint16_t) override {}
    void pixels(int,int,const uint16_t*,int) override {}
    void text(skateboard::Rect,const char* s,uint16_t,int) override {if(s && *s)said.push_back(s);}
    bool has(const char* s) const {for(const auto& one:said)if(one==s)return true;return false;}
};
// A card as a look sees it: the length of one drive's file, and how often it was asked.
struct Card {int number=-1;int64_t length=0;bool dumb=false;unsigned asked=0;
    auto size() {return [this](int n)->int64_t {++asked;return dumb?SavedCard::notKnown:n==number?length:SavedCard::notThere;};}
};
void rule() {
    SavedCard s;Card card{1007,81920};
    assert(!s.look(1,0,card.size()) && !card.asked);                         // No drive yet: the card is left alone.
    s.closed(1007,81920,1);assert(s.on(1) && !s.on(2) && s.where(1)==1 && s.where(2)==1);
    assert(!s.look(1,0,card.size()) && !card.asked);                         // On the card it was closed on.
    assert(s.look(2,1000,card.size()) && card.asked==1 && s.on(2) && s.where(2)==2);         // Out and back: found.
    assert(!s.look(2,9000,card.size()) && card.asked==1);
    assert(!s.on(3) && s.look(3,10000,card.size()) && s.on(3) && !s.on(2));   // And again.
    Card other{1007,81921};assert(s.look(4,20000,other.size()) && !s.on(4));  // Another card, with a drive of that number: not this one,
    assert(!s.look(4,90000,other.size()) && other.asked==1);                  // and it is asked once.
    Card shorter{1007,81919};assert(s.look(40,20500,shorter.size()) && !s.on(40));
    Card none;assert(s.look(5,91000,none.size()) && !s.on(5));                // A card without it.
    assert(s.look(6,92000,card.size()) && s.on(6));                           // The right one after two wrong ones.
    // A card that gives no answer is asked again, a second apart, and then no more.
    Card dumb{1007,81920,true};uint32_t now=UINT32_MAX-1500;
    assert(s.look(7,now,dumb.size()) && !s.look(7,now+999,dumb.size()) && s.look(7,now+1000,dumb.size()) && !s.on(7));
    dumb.dumb=false;assert(s.look(7,now+2000,dumb.size()) && s.on(7));        // Over the clock's end too.
    dumb.dumb=true;dumb.asked=0;for(uint32_t t=0;t<60000;t+=20)s.look(8,t,dumb.size());
    assert(dumb.asked==SavedCard::mostTries && !s.on(8));
    // A write the card refused may have been made all the same: either length is the drive's, and nothing between or beside them.
    s.closed(1006,500,7,900);
    for(const auto& [length,there]:std::vector<std::pair<int64_t,bool>>{{500,true},{900,true},{700,false},{901,false},{0,false}}){
        static uint32_t in=100;Card one{1006,length};++in;assert(s.look(in,in*5000,one.size()) && s.on(in)==there);}
    s.closed(1006,0,7,900);Card late{1006,900};assert(s.look(200,0,late.size()) && s.on(200));
    // A new drive is looked for by itself; one with nothing on a card is not looked for.
    s.closed(1008,500,8);assert(s.on(8) && !s.on(7));
    s.closed(1009,0,8);card.asked=0;assert(!s.look(9,0,card.size()) && !card.asked && !s.on(9));
    s.closed(-1,500,8);assert(!s.look(9,0,card.size()) && !card.asked && !s.on(9));
    // Closed while the one before is being looked for: what was found is not said of the new one.
    s.closed(1010,700,9);
    assert(s.look(10,0,[&](int n) {assert(n==1010);s.closed(1011,900,9);return int64_t{700};}));
    assert(!s.on(10));
    Card next{1011,900};assert(s.look(10,1,next.size()) && s.on(10));         // Nor is it left unlooked for.
}
// Drives closed by one task while the other looks: only a card that holds the drive is ever called its card.
void twoTasks() {
    SavedCard s;std::atomic<bool> over{false};
    std::thread closer([&]{for(int n=1;n<=20000;++n)s.closed(n,static_cast<uint32_t>(n),1);over=true;});
    for(uint32_t t=0;!over;++t)s.look(2,t*2000,[](int n)->int64_t {return n%2?n:SavedCard::notThere;});
    closer.join();
    assert(!s.on(2));                                                        // 20000 is even: not on that card.
}
// The 4.3" board's own question, of a folder.
void folder() {
    namespace cf=lookout::manager::cardfiles;namespace fs=std::filesystem;
    const fs::path root=fs::temp_directory_path()/"lookout-saved-card-test";fs::remove_all(root);
    fs::create_directories(root/"Lookout/Drives/Drive 007");
    std::ofstream(root/"Lookout/Drives/Drive 007/Sightings.csv")<<std::string(1234,'x');
    const std::string at=root.string();
    assert(cf::rowsLength(at.c_str(),7)==1234 && cf::rowsLength(at.c_str(),8)==SavedCard::notThere);
    fs::create_directories(root/"Lookout/Drives/Drive 009");assert(cf::rowsLength(at.c_str(),9)==SavedCard::notThere);
    fs::create_directory_symlink("Drive 010",root/"Lookout/Drives/Drive 010");           // One that cannot be followed: no answer, which is not "no such file".
    assert(cf::rowsLength(at.c_str(),10)==SavedCard::notKnown);
    fs::remove_all(root);
}
// The page itself, both ways up and on the 4.3" board's size.
void page(int w,int h) {
    using K=lookout::LookoutApp;using D=lookout::DriveApp;
    skateboard::Input input;const auto made=std::make_unique<K>(input,skateboard::Size{w,h},K::Feeds{});K& app=*made;
    SavedCard s;Card card{1023,4096};uint32_t in=1;
    Report r;r.card=1;r.stage=Report::Ready;r.fixed=r.dated=true;app.driveReport(r);
    app.perform(K::BarDrive);app.perform(D::Primary);
    r.stage=Report::Writing;app.driveReport(r);
    app.perform(D::Primary);app.perform(D::Yes);
    s.closed(1023,4096,in);
    r.stage=Report::Saved;r.csv=1023;r.track=1023;r.uploadable=s.on(in);app.driveReport(r);
    const auto says=[&](const char* what) {Words p;app.paint(p,{w,h},app.theme());return p.has(what);};
    assert(app.drive().page()==D::Saved && !says("CHECK CARD") && says("SAVED >") && app.drive().canUpload());
    r.stage=Report::Ready;r.card=0;++in;r.uploadable=false;app.driveReport(r);           // Out.
    assert(says("CHECK CARD") && !app.drive().canUpload());
    r.card=1;r.uploadable=s.on(in);app.driveReport(r);assert(says("CHECK CARD"));         // Back in, not yet looked at.
    assert(s.look(in,0,card.size()));r.uploadable=s.on(in);app.driveReport(r);
    assert(!says("CHECK CARD") && says("SAVED >") && app.drive().canUpload());
}
}
int main() {
    rule();twoTasks();folder();page(480,320);page(320,480);page(800,480);
    std::puts("saved card: a finished drive is found again on its card put back, by its number and its length to the byte; on no other");
}
