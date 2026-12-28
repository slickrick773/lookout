// Which nodes went quiet and which came (src/node_comings.h), and how NODES shows it. Addresses are made up.
#include "lookout_app.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace skateboard;
using namespace lookout;
using C=NodeDiagnostics::Coming;
namespace {
NodeDiagnostics node(uint8_t last,uint32_t age=1000) {NodeDiagnostics d;d.id[0]=2;d.id[2]=last;d.ageMs=age;d.build=29;d.detailed=true;d.held=321;return d;}
struct Labels final : Painter {
    int cut=0;std::string all;
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        all+=label;all+='\n';
        const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w && std::strcmp(label,"DEG F")){++cut;std::fprintf(stderr,"cut: %s\n",label);}
    }
    bool has(const char* l) const {return ("\n"+all).find(std::string("\n")+l+"\n")!=std::string::npos;}
};
}
int main() {
    {
        NodeComings c;NodeDiagnostics rows[mostNodes];uint32_t now=0xFFFFF000u;    // Over the clock's turn.
        const auto live=[&](std::initializer_list<uint8_t> ids){std::size_t n=0;for(uint8_t i:ids)rows[n++]=node(i);return c.step(rows,n,mostNodes,now);};
        assert(live({1,2,3})==3 && rows[0].coming==C::None);                     // The first ones are not news.
        now+=20000;std::size_t n=live({1,3});                                  // 2 has gone: kept, first, with what it last was and its age still counting.
        assert(n==3 && rows[0].id[2]==2 && rows[0].coming==C::Gone && rows[0].timesGone==1 && rows[0].ageMs==21000 && rows[0].held==321 && rows[1].id[2]==1);
        now+=1000;live({1,3});assert(rows[0].ageMs==22000 && rows[0].timesGone==1);   // One going, however often it is looked at.
        now+=1000;n=live({1,2,3});assert(n==3 && rows[0].id[2]==2 && rows[0].coming==C::Back && rows[0].timesGone==1 && rows[0].silentMs==22000);
        now+=NodeComings::markMs-1;live({1,2,3});assert(rows[0].coming==C::Back);
        now+=1;live({1,2,3});assert(rows[0].id[2]==1 && rows[1].coming==C::None && rows[1].timesGone==1);   // The mark goes, the count stays, and the row its place.
        n=live({1,2,3,4});assert(n==4 && rows[0].id[2]==4 && rows[0].coming==C::New);
        now+=16000;live({1,3,4});now+=1000;live({1,2,3,4});assert(rows[0].id[2]==2 && rows[0].timesGone==2);
        const auto f=c.figures();assert(f.drops==2 && f.went==1 && f.most==2 && !f.gone && f.lastSilentMs==17000);
        now+=20000;live({1,2,3});now+=NodeComings::keepMs;n=live({1,2,3});assert(n==3);   // Gone for ten minutes: let go.
        now+=20000;assert(live({1})==3);c.clear();assert(live({1})==1 && rows[0].coming==C::None);
        // A handheld is quiet for longer before it is gone.
        c.clear();const auto hand=[&](bool heard){rows[0]=node(1);rows[1]=node(9,0);rows[1].handheld=true;return c.step(rows,heard?2:1,mostNodes,now);};
        const auto before=c.figures().drops;hand(true);now+=NodeComings::handQuietMs-1;
        assert(hand(false)==2 && rows[1].handheld && rows[1].coming==C::None && rows[1].ageMs==NodeComings::handQuietMs-1 && c.figures().drops==before);
        hand(true);assert(rows[1].coming==C::None && !rows[1].timesGone);
        now+=NodeComings::handQuietMs;assert(hand(false)==2 && rows[0].handheld && rows[0].coming==C::Gone && rows[0].timesGone==1);
        c.clear();
        // A full table: what is live is never put out by what has gone, and more than can be followed are listed all the same.
        for(uint8_t round=0;round<4;++round){std::size_t k=0;for(;k<mostNodes;++k)rows[k]=node(static_cast<uint8_t>(round*mostNodes+k));now+=20000;assert(c.step(rows,k,mostNodes,now)==mostNodes);for(const auto& d:rows)assert(d.coming!=C::Gone);}
        assert(c.step(rows,0,0,now)==0);
    }
    for(Size whole:{Size{800,480},Size{480,320},Size{320,480}}) {
        Input input;LookoutApp app(input,whole,{});NodeComings c;auto* list=app.fleetRosterBuffer();
        (void)c;
        const auto show=[&](std::initializer_list<uint8_t> ids,uint32_t now){app.tick(now);std::size_t n=0;for(uint8_t i:ids)list[n++]=node(i);app.nodeDiagnostics(list,n);Labels l;app.connections().paint(l,whole,app.theme());assert(!l.cut);return l;};
        assert(!show({1,2,3},1000).has("GONE"));auto gone=show({1,3},20000);
        assert(!gone.has("GONE") && app.connections().fleet().count==2);         // A board that does not follow them is as it was.
        app.followNodes(&c);
        assert(!std::strcmp(app.connections().fleet().columns[7].heading,"GONE"));
        show({1,2,3},100000);show({1,3},120000);const auto& f=app.connections().fleet();
        assert(f.count==3 && !std::strcmp(f.nodes[0].name,"020002") && !std::strcmp(f.nodes[0].cells[0],"GONE") && !std::strcmp(f.nodes[0].cells[3],"21") && !std::strcmp(f.nodes[0].cells[6],"1") && f.nodes[0].role==Role::Danger);
        assert(app.connections().nodesHeld()==2);
        show({1,2,3},123000);assert(f.count==3 && !std::strcmp(f.nodes[0].cells[0],"BACK") && !std::strcmp(f.nodes[1].cells[0],"WIFI"));
        app.perform(LookoutApp::OpenMenu);app.perform(LookoutApp::MenuBase+1);app.perform(SettingsApp::PageBase+SettingsApp::Nodes);app.perform(SettingsApp::OpenConnections);assert(app.child()==LookoutApp::Connections);
        app.perform(f.nodes[0].action);show({1,2,3},124000);
        assert(!std::strcmp(f.facts[f.factCount-1].label,"TIMES GONE") && !std::strcmp(f.facts[f.factCount-1].value,"1, LAST 23 S"));
    }
    std::printf("nodes that go and come: kept, marked, counted and let go; NODES as it was where nobody follows them\n");
}
