// GLOSSARY: every entry opens by touch, reads to its end on both screens, and is drawn at full size.
#include "lookout_app.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace skateboard;using K=lookout::LookoutApp;using G=lookout::GlossaryApp;using S=lookout::SectionApp;
struct Words : Painter {                     // What was written, and whether any of it had to shrink or be cut.
    std::string all;std::vector<std::string> lines;int scale;bool small=false;Rect last{};
    explicit Words(int s):scale(s){}
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* s,uint16_t,int at=1) override {all+=s;all+=' ';if(*s)lines.push_back(s);if(at<scale || int(std::strlen(s))*6*at>r.w+at)small=true;last=r;}
};
struct ReaderPage {                          // The page at a place of our choosing.
    skateboard::ReaderScreen screen;
    ReaderPage(const lookout::glossary::Part& p,int at){screen.show(p,at);}
    void paint(Painter& to,Size size,const Theme& t) const {screen.paint(to,size,t);}
};
int main() {
    const auto& parts=lookout::glossary::parts;std::size_t total=0;
    for(const Size size:{Size{480,320},Size{320,480}}) {
        Input input;K app(input,size,{});assert(app.valid());
        lookout::SettingsApp::Values v;v.portrait=size.height>size.width;app.loadSettings(v);
        app.perform(K::OpenMenu);
        {Words w(1);app.paint(w,size,app.theme());assert(w.all.find("GLOSSARY ")!=std::string::npos);}
        app.perform(K::MenuBase+4);assert(app.child()==K::Glossary && !app.glossary().reading());
        const Size inside=app.glossary().contentSize();const int scale=app.theme().textScale;
        const auto drag=[&](int by) {        // A finger moved by so much; down is positive.
            const Rect view=app.glossary().scrollViewport();const auto g=input.generation();const int x=view.x+view.w/2,from=by<0?view.y+view.h-4:view.y+4;
            for(const auto& step:{std::pair<PointerPhase,int>{PointerPhase::Down,from},{PointerPhase::Move,from+by/2},{PointerPhase::Move,from+by},{PointerPhase::Up,from+by}})
                if(const Action did=app.dispatch({step.first,{x,step.second},g},true))app.perform(did);
        };
        for(std::size_t part=0;part<parts.size();++part) {
            app.perform(S::TabBase+part);assert(app.glossary().part()==part);
            for(std::size_t i=0;i<parts[part].count;++i) {
                const auto& e=parts[part].entries[i];++total;
                for(const char* c=e.says;*c;++c)assert(*c=='\n' || (*c>=32 && *c<127));
                assert(!std::strstr(e.says,"  ") && e.says[std::strlen(e.says)-1]=='.');
                // In the list its name is whole, and at full size.
                const int room=inside.width-2*chrome(inside).body.x-12-16;
                assert(int(std::strlen(e.name))*6*scale+(*e.mark?int(std::strlen(e.mark))*6*scale+8:0)<=room);
            }
            // The list leads to each entry: tapped, its name is the first thing on the page.
            for(std::size_t i=0;i<parts[part].count;++i) {
                int guard=0;bool tapped=false;
                while(!tapped && guard++<40) {
                    const Rect view=app.glossary().scrollViewport();
                    for(int y=view.y+2;y<view.y+view.h && !tapped;y+=4) {
                        const auto& m=app.glossary().listModel();const Action hit=app.glossary().hits(app.glossary().size()).at({view.x+30,y});
                        if(hit>=S::RowBase && hit<S::RowBase+S::maxRows && !std::strcmp(m.rows[hit-S::RowBase].label,parts[part].entries[i].name)){app.perform(hit);tapped=true;}
                    }
                    if(!tapped)drag(-40);
                }
                assert(tapped && app.glossary().reading());
                Words w(scale);const Size open=app.glossary().contentSize();
                ReaderPage page(parts[part],app.glossary().scrollOffset());page.paint(w,open,app.theme());
                assert(!w.lines.empty() && w.lines[0]==parts[part].entries[i].name);
                app.perform(S::Navigate);assert(!app.glossary().reading());
            }
            // From the first entry, dragging alone reads the whole part to its last word.
            while(app.glossary().scrollOffset()>0)drag(60);
            app.perform(S::RowBase);assert(app.glossary().reading() && app.glossary().scrollOffset()==0);
            const int limit=app.glossary().scrollLimit();assert(limit>0);
            const Size open=app.glossary().contentSize();std::vector<std::string> seen;
            for(int before=-1;app.glossary().scrollOffset()!=before;) {
                before=app.glossary().scrollOffset();
                Words w(scale);ReaderPage page(parts[part],before);page.paint(w,open,app.theme());assert(!w.small);
                for(const auto& line:w.lines)if(seen.empty() || std::find(seen.end()-std::min<std::ptrdiff_t>(30,std::ptrdiff_t(seen.size())),seen.end(),line)==seen.end())seen.push_back(line);
                drag(-40);
            }
            assert(app.glossary().scrollOffset()==limit);
            std::string got;for(const auto& line:seen)for(char c:line)if(c!=' ')got+=c;
            for(std::size_t i=0;i<parts[part].count;++i) {
                std::string want;for(const char* c=parts[part].entries[i].says;*c;++c)if(*c!=' ' && *c!='\n')want+=*c;
                assert(got.find(want)!=std::string::npos);
            }
            app.perform(S::Navigate);assert(app.child()==K::Glossary && !app.glossary().reading());
        }
        {Words w(scale);app.glossary().paint(w,app.glossary().size(),app.theme());}
        app.perform(K::BarHome);assert(app.child()==K::None);
    }
    std::printf("glossary: %zu entries read to the end, upright and on its side\n",total/2);
}
