// Writes the Wi-Fi and BLE recon pages in both orientations.
#include "mock_feed.h"
#include "recon_app.h"
#include "ppm_display.h"
#include <cstdio>
#include <vector>
static bool save(lookout::ReconApp& app,skateboard::Size size,const char* orientation,const char* name) {
    char path[64];std::snprintf(path,sizeof path,"recon-%s-%s.ppm",orientation,name);
    PpmDisplay display(size);std::vector<uint16_t> strip(size.width*8);
    skateboard::Renderer renderer(strip.data(),strip.size());
    if(!renderer.begin(app,size,app.theme(),8))return false;
    while(renderer.busy())if(renderer.step(display)==skateboard::Step::Retry)return false;
    return display.save(path);
}
int main() {
    using A=lookout::ReconApp;
    for(const auto size:{skateboard::Size{480,320},skateboard::Size{320,480}}) {
        const char* o=size.width>size.height?"landscape":"portrait";
        skateboard::Input input;lookout::hal_wifi::Radio wifi;lookout::hal_ble::Radio ble;
        lookout::RecorderJob recorder(wifi);lookout::MockScanner scanner;A app(input,size,wifi,ble,recorder,scanner.store());if(!app.valid())return 1;
        app.hosted(true);
        for(uint32_t beat=1;beat<=8;++beat)app.tick(beat*2000);
        app.open(A::Networks);if(!save(app,size,o,"networks"))return 1;
        app.perform(A::OpenBase+0);if(!save(app,size,o,"network-info"))return 1;
        app.perform(A::TabBase+1);if(!save(app,size,o,"network-clients"))return 1;
        app.perform(A::TabBase+2);if(!save(app,size,o,"network-signal"))return 1;
        app.open(A::Clients);if(!save(app,size,o,"clients"))return 1;
        app.perform(A::OpenBase+2);if(!save(app,size,o,"client"))return 1;
        app.open(A::Probes);if(!save(app,size,o,"probes"))return 1;
        app.open(A::Channels);if(!save(app,size,o,"channels"))return 1;
        app.open(A::Waterfall);if(!save(app,size,o,"waterfall"))return 1;
        app.open(A::Capture);app.perform(A::Record);app.tick(18000);app.tick(20000);if(!save(app,size,o,"capture"))return 1;
        app.open(A::WifiFilter);if(!save(app,size,o,"wifi-filter"))return 1;
        app.open(A::Networks);app.perform(A::Find);
        app.perform(A::KeyBase+26);app.perform(A::KeyBase+12);app.perform(A::KeyBase+14);   // j e t
        if(!save(app,size,o,"find"))return 1;
        app.perform(A::KeyBase+42);app.perform(A::KeyBase+42);app.perform(A::KeyBase+42);   // DEL x3
        app.perform(A::KeyBase+34);app.perform(A::KeyBase+12);app.perform(A::KeyBase+14);app.perform(A::KeyBase+43);   // n e t OK
        if(!save(app,size,o,"networks-found"))return 1;
        app.open(A::Devices);if(!save(app,size,o,"devices"))return 1;
        app.perform(A::OpenBase+0);if(!save(app,size,o,"device-info"))return 1;
        app.perform(A::TabBase+1);if(!save(app,size,o,"device-signal"))return 1;
        app.open(A::BleFilter);if(!save(app,size,o,"ble-filter"))return 1;
    }
    std::puts("Wrote recon-*.ppm");
}
