// Writes the settings example: each tab, in both orientations.
#include "settings_app.h"
#include "ppm_display.h"
#include <cstdio>
#include <vector>
static bool save(lookout::SettingsApp& app,skateboard::Size size,const char* orientation,const char* name) {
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
        static constexpr const char* names[]={"","screen","sound","alerts","scanning","recording","nodes","about"};
        for(uint32_t page=A::Display;page<A::pages;++page){app.open(static_cast<A::Page>(page));if(!save(app,size,o,names[page]))return 1;}
        app.perform(A::actionFor(1));if(!save(app,size,o,"restore"))return 1;
        app.perform(A::Cancel);app.open(A::Display);app.perform(A::actionFor(0));app.perform(A::actionFor(0));app.perform(A::actionFor(0));
        if(!save(app,size,o,"themed"))return 1;
    }
    std::puts("Wrote settings-*.ppm");
}
