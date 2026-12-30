// CHARGE MODE's page at the desk: what it says for each thing the power chip can report, that
// nothing on it is cut off, and that BACK TO LOOKOUT is asked for once a tap.
#include "charge_app.h"
#include "charge_hold.h"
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
// The 4.3" board's button: three seconds, then only on letting go; refused, once a hold, while it is working.
void held() {
    using H=charge::Hold;using S=H::Say;
    H h;uint32_t at=1000;
    assert(h.step(false,at,false)==S::Nothing && h.step(true,at,false)==S::Nothing);
    assert(h.step(true,at+2999,false)==S::Nothing && h.step(false,at+2999,false)==S::Nothing);        // Short of it: nothing, and from nothing again.
    assert(h.step(true,at+3100,false)==S::Nothing && h.step(true,at+6000,false)==S::Nothing);
    assert(h.step(true,at+6101,false)==S::LetGo && h.step(true,at+60000,false)==S::Nothing);          // Held on for a minute: no restart.
    assert(h.step(false,at+60100,false)==S::Nothing && h.step(true,at+60110,false)==S::Nothing);      // A bounce is not letting go.
    assert(h.step(false,at+60120,false)==S::Nothing && h.step(false,at+60160,false)==S::Nothing && h.step(false,at+60171,false)==S::Restart);
    H busy;assert(busy.step(true,at,true)==S::Nothing && busy.step(true,at+3001,true)==S::Refused && busy.step(true,at+9000,false)==S::Nothing);
    assert(busy.step(false,at+9100,false)==S::Nothing && busy.step(true,at+9200,false)==S::Nothing && busy.step(true,at+12300,false)==S::LetGo);
    assert(busy.step(false,at+12400,true)==S::Nothing && busy.step(false,at+12500,true)==S::Refused);  // Something began before it was let go.
    H round;const uint32_t late=0xFFFFFF00u;                                                           // Through the clock's own turn.
    assert(round.step(true,late,false)==S::Nothing && round.step(true,late+3001,false)==S::LetGo);
    assert(charge::cableIn(305) && charge::cableIn(0) && charge::cableIn(-39) && !charge::cableIn(-46));
}
int main() {
    held();
    for(Size size:{Size{480,320},Size{320,480},Size{800,480}}) {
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
        // The rate, on a board that sets its own: while it charges, and in place of the rest when the chip has not taken it.
        {
            const auto says=[&](const char* line) {Labels l;app.paint(l,size,app.theme());assert(l.cut==0);return l.has(line);};
            assert(says("CHARGING"));                            // None told, as on the 4.3" board: nothing said of it.
            app.rate({200,200});assert(says("CHARGING, 200 MA MAX"));app.rate({400,400});assert(says("CHARGING, 400 MA MAX"));
            app.rate({200,400});assert(says("CHARGE RATE NOT SET"));app.rate({200,0});assert(says("CHARGE RATE NOT SET"));
            app.status(40,false,false,125);assert(says("CHARGE RATE NOT SET"));
            app.rate({200,200});assert(says("ON BATTERY: PLUG IN"));app.status(100,false,true,125);assert(says("FULL"));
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
