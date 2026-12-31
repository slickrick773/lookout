// Writes the settings example: each tab, in both orientations. And CHARGE MODE's page, which says the rate BATTERY set.
#include "charge_app.h"
#include "settings_app.h"
#include "ppm_display.h"
#include <cstdio>
#include <vector>
template <class App> static bool save(App& app,skateboard::Size size,const char* orientation,const char* name) {
    char path[64];std::snprintf(path,sizeof path,"settings-%s-%s.ppm",orientation,name);
    PpmDisplay display(size);std::vector<uint16_t> strip(size.width*8);
    skateboard::Renderer renderer(strip.data(),strip.size());
    if(!renderer.begin(app,size,app.theme(),8))return false;
    while(renderer.busy())if(renderer.step(display)==skateboard::Step::Retry)return false;
    return display.save(path);
}
int main() {
    using A=lookout::SettingsApp;
    for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
        const char* o=size.width>size.height?"landscape":"portrait";
        skateboard::Input input;A app(input,size);if(!app.valid())return 1;
        if(!save(app,size,o,"list"))return 1;
        static constexpr const char* names[]={"","screen","sound","alerts","scanning","recording","nodes","about","battery"};
        for(uint32_t page=A::Display;page<A::pages;++page){app.open(static_cast<A::Page>(page));if(!save(app,size,o,names[page]))return 1;}
        app.perform(A::actionFor(1));if(!save(app,size,o,"restore"))return 1;
        app.perform(A::Cancel);
        // BATTERY, on a board that sets its own charging rate: small, the question, large, a chip that did not take it, and a flash that did not.
        namespace b=lookout::battery;
        app.battery({b::Size::Small,{200,200}});app.open(A::Top);if(!save(app,size,o,"battery-list"))return 1;
        app.open(A::Battery);if(!save(app,size,o,"battery-small"))return 1;
        app.perform(A::actionFor(0));if(!save(app,size,o,"battery-ask"))return 1;
        app.perform(A::Accept);app.battery({b::Size::Large,{400,400}});if(!save(app,size,o,"battery-large"))return 1;
        app.battery({b::Size::Large,{400,200}});if(!save(app,size,o,"battery-slower"))return 1;
        app.battery({b::Size::Small,{200,200},true,true});if(!save(app,size,o,"battery-not-saved"))return 1;
        app.battery({b::Size::Small,{200,400}});if(!save(app,size,o,"battery-not-set"))return 1;
        app.open(A::Top);if(!save(app,size,o,"battery-list-not-set"))return 1;
        app.open(A::Display);app.perform(A::actionFor(0));app.perform(A::actionFor(0));app.perform(A::actionFor(0));
        if(!save(app,size,o,"themed"))return 1;
        lookout::ChargeApp charge(input,size);charge.status(64,true,true,125);
        charge.rate({200,200});if(!save(charge,size,o,"charge-mode"))return 1;
        charge.rate({200,400});if(!save(charge,size,o,"charge-mode-not-set"))return 1;
    }
    // ALERTS at its end, with the holder's own watch names: read whole, with lines that could not be read, and with no card. The 4.3" board's size too.
    using lookout::ownwatch::Shown;
    static constexpr const char* names[]={"mylist","mylist-unread","mylist-nocard"};
    const Shown own[]={{Shown::There,false,{4,0,0,0x4F2A,false}},{Shown::There,false,{12,3,0,0x91C0,false}},{Shown::NoCard,false,{}}};
    for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480},skateboard::Size{800,480}})for(int i=0;i<3;++i) {
        skateboard::Input input;A app(input,size);app.open(A::Alerts);app.ownList(own[i]);
        const auto box=app.scrollViewport();const auto g=input.generation();const skateboard::Point from{box.x+box.w/2,box.y+box.h-4},to{from.x,from.y-600};
        app.dispatch({skateboard::PointerPhase::Down,from,g},true);app.perform(app.dispatch({skateboard::PointerPhase::Move,to,g},true));
        if(app.scrollOffset()!=app.scrollLimit() || !save(app,size,size.width==800?"wide":size.width>size.height?"landscape":"portrait",names[i]))return 1;
    }
    std::puts("Wrote settings-*.ppm");
}
