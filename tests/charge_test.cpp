// CHARGE MODE's page at the desk: what it says for each thing the power chip can report, that
// nothing on it is cut off, and that BACK TO LOOKOUT is asked for once a tap.
#include "charge_app.h"
#include "skateboard/navbar.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace skateboard;
using namespace lookout;
using C=ChargeApp;
namespace {
struct Labels final : Painter {
    int cut=0,count=0;char seen[64][40]{};
    void fill(Rect,uint16_t) override {}
    void text(Rect r,const char* label,uint16_t,int scale=1) override {
        if(!label || !label[0])return;
        if(count<64)std::snprintf(seen[count],sizeof seen[count],"%s",label);
        ++count;const int used=fitScale(r,label,scale);
        if(static_cast<int>(std::strlen(label))*6*used>r.w || r.h<7*used)++cut;
    }
    bool has(const char* l) const {for(int i=0;i<count && i<64;++i)if(!std::strcmp(seen[i],l))return true;return false;}
};
}
int main() {
    for(Size size:{Size{480,320},Size{320,480}}) {
        Input input;C app(input,size);
        assert(app.valid() && app.check());
        // Before the first reading: said so, no figure made up.
        assert(app.state()==C::State::NoReading);
        {Labels l;app.paint(l,size,app.theme());assert(l.cut==0 && l.has("CHARGE MODE") && l.has("NO BATTERY READING") && l.has("--") && l.has("BACK TO LOOKOUT"));}
        struct Case {int8_t percent;bool charging,external;C::State state;const char* said;};
        for(const Case& c:{Case{64,true,true,C::State::Charging,"CHARGING"},Case{100,false,true,C::State::Full,"FULL"},
                           Case{82,false,true,C::State::NotCharging,"NOT CHARGING"},Case{40,false,false,C::State::OnBattery,"ON BATTERY: PLUG IN"},
                           Case{100,true,true,C::State::Charging,"CHARGING"}}) {
            app.status(c.percent,c.charging,c.external,125);
            assert(app.state()==c.state && app.check());
            char figure[8];std::snprintf(figure,sizeof figure,"%d %%",c.percent);
            Labels l;app.paint(l,size,app.theme());
            assert(l.cut==0 && l.has(c.said) && l.has(figure) && l.has("LOOKOUT OFF, 125 MIN"));
        }
        // A new reading is drawn on the next beat; the same one is not drawn again.
        app.tick(10000);app.status(55,true,true,126);assert(app.tick(12000));app.status(55,true,true,126);assert(!app.tick(14000));
        // BACK TO LOOKOUT: once for each tap.
        const uint32_t before=app.wantsLookout();
        app.perform(SectionApp::ButtonA);assert(app.wantsLookout()==before+1);
        app.perform(SectionApp::ButtonA);assert(app.wantsLookout()==before+2);
        // The owner's theme, sized for the screen, and kept through a turn of the screen.
        app.palette(slime);assert(app.theme().accent==slime.accent && app.theme().background==slime.background);
        app.resized({size.height,size.width});assert(app.theme().accent==slime.accent && app.valid() && app.check());
        std::printf("charge at %dx%d: every state said, nothing cut, BACK TO LOOKOUT counted\n",size.width,size.height);
    }
}
