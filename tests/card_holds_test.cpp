// What the card holds, and the nodes' builds beside it, at the desk: made-up files, builds and counts only.
#include "card_holds.h"
#include "node_update_app.h"
#include "settings_app.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace skateboard;
using namespace lookout;
namespace ch=lookout::cardholds;
namespace {
struct Labels final : Painter {
    int cut=0,count=0;char seen[160][48]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<160)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used)++cut;
    }
    bool has(const char* l) const {for(int i=0;i<count && i<160;++i)if(!std::strcmp(seen[i],l))return true;return false;}
};
std::string description(unsigned board,unsigned build,unsigned long size) {
    char text[400];
    std::snprintf(text,sizeof text,"lookout_node_update=1\nboard=%u\nbuild=%u\nsize=%lu\nsha256=%064d\nsignature=%0128d\n",board,build,size,0,0);
    return text;
}
ch::Holds card(uint16_t xiao,uint16_t dongle,uint32_t prefixes) {
    ch::Holds h;h.looked=h.card=true;
    h.names={prefixes?ch::File::There:ch::File::None,prefixes};
    h.image[0]={xiao?ch::File::There:ch::File::None,xiao};h.image[1]={dongle?ch::File::There:ch::File::None,dongle};h.image[2]={ch::File::None,0};
    return h;
}
}
int main() {
    // ---- The names file: four letters, a count, and a file exactly as long as that many prefixes.
    {
        uint8_t head[8]={'L','O','V','1',3,0,0,0};
        auto n=ch::readNames(head,8,8+3*46);assert(n.state==ch::File::There && n.prefixes==3);
        assert(ch::readNames(head,8,8+3*46+1).state==ch::File::BadFile);          // A file cut short or run on.
        assert(ch::readNames(head,7,8+3*46).state==ch::File::BadFile && ch::readNames(nullptr,0,0).state==ch::File::BadFile);
        head[3]='2';assert(ch::readNames(head,8,8+3*46).state==ch::File::BadFile);
        uint8_t none[8]={'L','O','V','1',0,0,0,0};assert(ch::readNames(none,8,8).state==ch::File::BadFile);
        uint8_t large[8]={'L','O','V','1',0x21,0xe4,0,0};n=ch::readNames(large,8,8+58401ull*46);assert(n.state==ch::File::There && n.prefixes==58401);
        uint8_t vast[8]={'L','O','V','1',0xff,0xff,0xff,0xff};assert(ch::readNames(vast,8,8+0xffffffffull*46).state==ch::File::BadFile);   // Past what a card file can be.
    }
    // ---- A node image: its description as the update reads it, and an image beside it of the size it names.
    {
        const std::string text=description(1,21,1456096);
        auto i=ch::readImage(1,text.data(),text.size(),true,1456096);assert(i.state==ch::File::There && i.build==21);
        i=ch::readImage(1,text.data(),text.size(),false,0);assert(i.state==ch::File::NotTheSame && i.build==21);      // The description alone.
        i=ch::readImage(1,text.data(),text.size(),true,1456095);assert(i.state==ch::File::NotTheSame);                 // An image cut short.
        assert(ch::readImage(2,text.data(),text.size(),true,1456096).state==ch::File::BadFile);                        // Another board's, under this board's name.
        assert(ch::readImage(1,text.data(),text.size()-5,true,1456096).state==ch::File::BadFile);
        assert(ch::readImage(1,"hello\n",6,true,6).state==ch::File::BadFile && ch::readImage(1,nullptr,0,false,0).state==ch::File::BadFile);
    }
    // ---- What the pages say of a card.
    {
        char text[20];
        ch::Holds h;                                                      // Not looked at, no card.
        ch::namesText(text,sizeof text,h);assert(!std::strcmp(text,"NO CARD"));
        h.looked=h.card=true;                                             // A card, nothing read yet.
        ch::namesText(text,sizeof text,h);assert(!std::strcmp(text,"CHECKING"));
        ch::imageText(text,sizeof text,h,0);assert(!std::strcmp(text,"CHECKING"));
        h=card(21,0,58401);
        ch::namesText(text,sizeof text,h);assert(!std::strcmp(text,"58401 PREFIXES"));
        ch::imageText(text,sizeof text,h,0);assert(!std::strcmp(text,"BUILD 21"));
        ch::imageText(text,sizeof text,h,1);assert(!std::strcmp(text,"NONE"));
        h.image[1]={ch::File::NotTheSame,22};ch::imageText(text,sizeof text,h,1);assert(!std::strcmp(text,"NOT THE SAME"));
        h.image[1]={ch::File::BadFile,0};ch::imageText(text,sizeof text,h,1);assert(!std::strcmp(text,"BAD FILE"));
        h.names={ch::File::BadFile,0};ch::namesText(text,sizeof text,h);assert(!std::strcmp(text,"BAD FILE"));
        h.names={ch::File::There,4294967295u};ch::namesText(text,sizeof text,h);assert(!std::strcmp(text,"4294967295 PREFIXES"));   // The longest it can be fits.
        h.image[0]={ch::File::There,65535};ch::imageText(text,sizeof text,h,0);assert(!std::strcmp(text,"BUILD 65535"));
        // The latest image there is what the nodes are set beside; one that is not whole does not count.
        assert(card(21,20,1).newest()==21 && card(0,20,1).newest()==20 && card(0,0,1).newest()==0);
        h=card(21,0,1);h.image[1]={ch::File::NotTheSame,30};assert(h.newest()==21);
        // The Zero's image is numbered apart, and says nothing of a C5 board's.
        assert(!h.s31());h.image[2]={ch::File::There,3112};assert(h.newest()==21 && h.s31()==3112);
        h.image[2].state=ch::File::NotTheSame;assert(!h.s31());h.image[2]={};
        // The S31's row only when the card holds something for it.
        assert(ch::shown(h,0) && ch::shown(h,1) && !ch::shown(h,2));
        h.image[2]={ch::File::There,3101};assert(ch::shown(h,2));h.card=false;assert(!ch::shown(h,2));
        assert(card(21,20,5)==card(21,20,5) && !(card(21,20,5)==card(21,21,5)) && !(card(21,20,5)==card(21,20,6)));
    }
    // ---- The live nodes' builds, and how they stand against the card's.
    {
        char text[28],under[40];
        auto say=[&](const uint16_t* builds,std::size_t count,uint16_t cardC5,uint16_t cardS31=0) {
            const auto f=ch::fleet(builds,count,cardC5,cardS31);ch::fleetText(text,sizeof text,f);ch::olderText(under,sizeof under,f,cardC5,cardS31);return f;
        };
        say(nullptr,0,21);assert(!std::strcmp(text,"NONE HEARD"));                            // The page has no such line then.
        const uint16_t twelve[12]={20,20,20,20,20,20,20,20,20,20,20,20};
        auto f=say(twelve,12,21);assert(f.nodes==12 && f.kinds==1 && f.older==12 && !f.needUsb);
        assert(!std::strcmp(text,"12 ON 20") && !std::strcmp(under,"12 OLDER THAN THE CARD'S 21"));
        say(twelve,12,20);assert(!std::strcmp(under,"NONE OLDER THAN THE CARD'S 20"));       // On the card's build: nothing to do.
        say(twelve,12,12);assert(!std::strcmp(under,"NONE OLDER THAN THE CARD'S 12"));       // A card behind the nodes offers them nothing.
        say(twelve,12,0);assert(!std::strcmp(under,"NO IMAGE ON THE CARD"));
        const uint16_t mixed[12]={20,21,20,20,20,21,20,20,20,20,20,20};
        f=say(mixed,12,21);assert(f.kinds==2 && f.older==10 && !std::strcmp(text,"10 ON 20, 2 ON 21") && !std::strcmp(under,"10 OLDER THAN THE CARD'S 21"));
        const uint16_t spread[6]={12,20,21,20,10,9};
        f=say(spread,6,21);assert(f.kinds==5 && f.oldest==9 && f.latest==21 && f.older==5 && f.needUsb==2);
        assert(!std::strcmp(text,"6 ON 9 TO 21") && !std::strcmp(under,"5 OLDER THAN 21, 2 NEED USB"));
        // The most a handheld takes, at the largest numbers: every word still whole.
        uint16_t many[32];for(std::size_t i=0;i<32;++i)many[i]=static_cast<uint16_t>(i&1?65534:10);
        f=say(many,32,3100,65535);assert(f.nodes==32 && f.older==32 && f.olderS31==16 && f.needUsb==16);
        assert(!std::strcmp(text,"32 ON 10 TO 65534") && !std::strcmp(under,"32 OLDER, 16 NEED USB"));
        for(std::size_t i=0;i<32;++i)many[i]=static_cast<uint16_t>(65000+i);
        say(many,32,3100,65535);assert(!std::strcmp(text,"32 ON 65000-65031") && !std::strcmp(under,"32 OLDER THAN THE CARD'S 65535"));
        for(std::size_t i=0;i<32;++i)many[i]=static_cast<uint16_t>(i&1?3099:10);
        say(many,32,3100);assert(!std::strcmp(under,"32 OLDER THAN 3100, 16 NEED USB"));

        // A release's card holds all three images, and the Zero's number is always the greatest: each kind is set beside its own.
        const uint16_t c5[12]={31,31,31,31,31,31,31,31,31,31,31,31};
        f=say(c5,12,31,3112);assert(f.c5==12 && !f.s31 && !f.older && !std::strcmp(text,"12 ON 31") && !std::strcmp(under,"NONE OLDER THAN THE CARD'S 31"));
        const uint16_t before[12]={30,30,30,30,30,30,30,30,30,30,30,30};
        f=say(before,12,31,3112);assert(f.older==12 && !f.olderS31 && !std::strcmp(under,"12 OLDER THAN THE CARD'S 31"));
        const uint16_t with[13]={31,31,31,31,31,31,31,31,31,31,31,31,3111};
        f=say(with,13,31,3112);assert(f.c5==12 && f.s31==1 && f.older==1 && f.olderS31==1);     // The Zero alone is behind.
        assert(!std::strcmp(text,"12 ON 31, 1 ON 3111") || !std::strcmp(text,"13 ON 31 TO 3111"));assert(!std::strcmp(under,"1 OLDER THAN THE CARD'S 3112"));
        const uint16_t level[3]={31,3112,31};f=say(level,3,31,3112);assert(!f.older && !std::strcmp(under,"NONE OLDER THAN THE CARD'S"));
        const uint16_t c5Behind[3]={30,3112,31};say(c5Behind,3,31,3112);assert(!std::strcmp(under,"1 OLDER THAN THE CARD'S 31"));
        const uint16_t all[3]={30,3111,30};f=say(all,3,31,3112);assert(f.older==3 && f.olderS31==1 && !std::strcmp(under,"3 OLDER THAN THE CARD'S"));
        const uint16_t zero[1]={3111};say(zero,1,31,3112);assert(!std::strcmp(under,"1 OLDER THAN THE CARD'S 3112"));
        say(zero,1,31,0);assert(!std::strcmp(under,"NO IMAGE FOR THEM ON THE CARD"));           // C5 images alone, and no C5 board heard.
        say(c5,12,0,3112);assert(!std::strcmp(under,"NO IMAGE FOR THEM ON THE CARD"));
        const uint16_t edge[2]={nodeupdate::firstS31Build-1,nodeupdate::firstS31Build};f=say(edge,2,31,3112);assert(f.c5==1 && f.s31==1);
    }
    // ---- The pages, in both ways up.
    for(Size whole:{Size{480,320},Size{320,480}}) {
        const Size size=navBarContent(whole);
        // NODE UPDATE before START.
        Input input;NodeUpdateApp app(input,size);app.hosted(true);app.open();
        auto value=[&](const char* label){
            const auto& m=app.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.rows[i].label,label))return std::string(m.rows[i].value);
            return std::string("(no such row)");
        };
        auto under=[&](const char* label){
            const auto& m=app.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.rows[i].label,label))return std::string(m.rows[i].subtitle?m.rows[i].subtitle:"");
            return std::string("(no such row)");
        };
        auto painted=[&]{Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && app.check());return l;};
        // A product that has not looked: the page as it was.
        assert(value("NODES")=="BUILD 11 AND UP" && value("IMAGES")=="FIRMWARE OR CARD" && value("XIAO IMAGE")=="(no such row)");
        const uint16_t twelve[12]={20,20,20,20,20,20,20,20,20,20,20,20};
        app.live(twelve,12);assert(value("NODES")=="BUILD 11 AND UP");          // Nodes alone say nothing of the card.
        assert(app.tick(2000) && !app.tick(4000));
        // The card looked at: nodes on 20, the card has 21.
        app.card(card(21,21,58401));
        assert(value("NODES")=="12 ON 20" && under("NODES")=="12 OLDER THAN THE CARD'S 21");
        assert(value("XIAO IMAGE")=="BUILD 21" && value("DONGLE IMAGE")=="BUILD 21" && under("XIAO IMAGE")=="ON THE CARD");
        assert(value("IMAGES")=="(no such row)" && value("S31 IMAGE")=="(no such row)" && value("MEANWHILE")=="NO SCANNING");
        assert(painted().has("START") && app.tick(6000) && !app.tick(8000));
        app.card(card(21,21,58401));app.live(twelve,12);assert(!app.tick(10000));                   // The same again draws nothing.
        // After the update: all on 21.
        const uint16_t done[12]={21,21,21,21,21,21,21,21,21,21,21,21};
        app.live(done,12);assert(value("NODES")=="12 ON 21" && under("NODES")=="NONE OLDER THAN THE CARD'S 21");painted();
        // One board's image missing, no nodes heard, no card.
        app.card(card(21,0,0));assert(value("DONGLE IMAGE")=="NONE" && under("DONGLE IMAGE")=="NONE ON THE CARD");painted();
        app.live(nullptr,0);assert(value("NODES")=="BUILD 11 AND UP" && under("NODES")=="OLDER ONES BY USB");
        ch::Holds out;out.looked=true;app.card(out);assert(value("IMAGES")=="NO CARD" && value("XIAO IMAGE")=="(no such row)");painted();
        // Every word at its longest still fits the row.
        uint16_t many[32];for(std::size_t i=0;i<32;++i)many[i]=static_cast<uint16_t>(i&1?65534:10);
        ch::Holds most=card(3100,3100,1);most.image[1]={ch::File::NotTheSame,65535};most.image[2]={ch::File::There,65535};
        app.live(many,32);app.card(most);
        assert(value("NODES")=="32 ON 10 TO 65534" && under("NODES")=="32 OLDER, 16 NEED USB" && value("DONGLE IMAGE")=="NOT THE SAME" && value("S31 IMAGE")=="BUILD 65535");
        painted();
        for(std::size_t i=0;i<32;++i)many[i]=static_cast<uint16_t>(65000+i);
        app.live(many,32);assert(value("NODES")=="32 ON 65000-65031" && under("NODES")=="32 OLDER THAN THE CARD'S 65535");painted();
        for(std::size_t i=0;i<32;++i)many[i]=static_cast<uint16_t>(i&1?3099:10);
        app.live(many,32);assert(under("NODES")=="32 OLDER THAN 3100, 16 NEED USB");painted();
        // The release's three images on the card, and twelve C5 nodes just updated: none is called older.
        ch::Holds pack=card(31,31,58401);pack.image[2]={ch::File::There,3112};uint16_t now31[12];for(auto& b:now31)b=31;
        app.card(pack);app.live(now31,12);assert(value("NODES")=="12 ON 31" && under("NODES")=="NONE OLDER THAN THE CARD'S 31" && value("S31 IMAGE")=="BUILD 3112");painted();
        app.card(card(31,0,1));for(auto& b:now31)b=3111;app.live(now31,12);assert(under("NODES")=="NO IMAGE FOR THEM ON THE CARD");painted();
        // START and a recording are as before; once started the page is the update's own.
        app.perform(SectionApp::Primary);assert(app.wantsStart()==1);
        NodeUpdateApp::View view;view.running=true;app.view(view);
        assert(value("NODES")=="(no such row)" && value("XIAO IMAGE")=="CHECKING" && painted().has("STOP"));

        // ABOUT.
        using A=SettingsApp;
        Input other;A about(other,size);about.perform(A::PageBase+A::About);
        auto item=[&](const char* label){
            const auto& m=about.listModel();
            for(std::size_t i=0;i<m.count;++i)if(!std::strcmp(m.items[i].label,label))return std::string(m.items[i].value);
            return std::string("(no such row)");
        };
        auto aboutPainted=[&]{Labels l;about.paint(l,size,about.theme());assert(l.cut==0);return l;};
        assert(about.listModel().count==2 && item("NAMES FILE")=="(no such row)");               // Not looked: VERSION and RESTORE, as before.
        about.cardHolds(card(21,21,58401));
        assert(about.listModel().count==5 && item("NAMES FILE")=="58401 PREFIXES" && item("XIAO IMAGE")=="BUILD 21" && item("DONGLE IMAGE")=="BUILD 21" && item("S31 IMAGE")=="(no such row)");
        {const auto l=aboutPainted();assert(l.has("NAMES FILE") && l.has("BUILD 21") && (l.has("58401 PREFIXES") || (l.has("58401") && l.has("PREFIXES"))));}   // Upright, a long value takes two lines.
        // RESTORE is still the last row, wherever the card's rows put it, and nothing above it asks.
        for(std::size_t i=0;i<4;++i){about.perform(A::actionFor(i));assert(!about.asking());}
        about.perform(A::actionFor(4));assert(about.asking());about.perform(A::Cancel);assert(!about.asking());
        uint8_t own[6],ble[6];for(uint8_t i=0;i<6;++i){own[i]=static_cast<uint8_t>(2+i);ble[i]=static_cast<uint8_t>(0x1A+i);}
        about.deviceAddress(own,ble);about.cardHolds(card(21,0,0));
        assert(about.listModel().count==9 && item("NAMES FILE")=="NONE" && item("DONGLE IMAGE")=="NONE");aboutPainted();
        about.perform(A::actionFor(7));assert(!about.asking());about.perform(A::actionFor(8));assert(about.asking());about.perform(A::Cancel);
        ch::Holds none;none.looked=true;about.cardHolds(none);
        assert(item("NAMES FILE")=="NO CARD" && item("XIAO IMAGE")=="NO CARD");aboutPainted();
        ch::Holds most2=card(65535,65535,4294967295u);most2.image[1]={ch::File::NotTheSame,1};most2.image[2]={ch::File::There,65535};
        about.mapCredit("(C) OPENSTREETMAP");about.cardHolds(most2);
        assert(about.listModel().count==11 && item("NAMES FILE")=="4294967295 PREFIXES" && item("S31 IMAGE")=="BUILD 65535");aboutPainted();
        about.perform(A::actionFor(9));assert(!about.asking());about.perform(A::actionFor(10));assert(about.asking());
    }
    std::puts("card holds: the names file and each image by their own word, the nodes' builds beside the card's, ABOUT and NODE UPDATE; no label cut off");
}
