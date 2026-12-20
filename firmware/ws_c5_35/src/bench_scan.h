// Bench code, kept out of the product's file. Included by main.cpp at one place, only when
// its build flag is given, and written against main.cpp's own statics.
// -DLOOKOUT_DEVICE_SCAN_BENCH
// NETWORKS repainted as fast as it will go, first with Wi-Fi started and idle,
// then with the passive scan running: what scanning costs a frame. Prints
// SCANBENCH lines; meant for a throwaway build.
namespace scanbench {
static uint32_t frame(skateboard::Rect damage={}) {
    auto& renderer=theRuntime().renderer();const uint32_t start=micros();
    if(!renderer.begin(theScreen(),board.initialScreen,theScreen().theme(),LOOKOUT_STRIP_ROWS,damage))return 0;
    while(renderer.busy())renderer.step(display);
    return micros()-start;
}
static void phase(const char* name,uint32_t seconds,skateboard::Rect step) {
    auto& app=theScreen();
    uint32_t frames=0,whole=0,wholeWorst=0,steps=0,stepWorst=0,over150=0;
    const uint32_t until=millis()+seconds*1000;
    while(static_cast<int32_t>(until-millis())>0) {
        app.tick(millis());
        const uint32_t a=frame();const uint32_t b=frame(step);++frames;
        whole+=a;steps+=b;if(a>wholeWorst)wholeWorst=a;if(b>stepWorst)stepWorst=b;over150+=a>150000;
    }
    Serial.printf("SCANBENCH,%s,seconds=%lu,frames=%lu,listed=%u,frame_us=%lu,worst_frame_us=%lu,frames_over_150ms=%lu,drag_step_us=%lu,worst_drag_step_us=%lu,"
                  "internal_free=%u,internal_low=%u\n",name,static_cast<unsigned long>(seconds),static_cast<unsigned long>(frames),
                  static_cast<unsigned>(app.recon().networkTotal()),static_cast<unsigned long>(frames?whole/frames:0),static_cast<unsigned long>(wholeWorst),
                  static_cast<unsigned long>(over150),static_cast<unsigned long>(frames?steps/frames:0),static_cast<unsigned long>(stepWorst),
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
}
static void run() {
    using K=lookout::LookoutApp;namespace h=lookout::handheld;
    auto& app=theScreen();
    app.perform(h::actionFor(h::Wifi));app.perform(K::WifiBase+0);
    frame();board.brightness(app.brightness());                  // Nothing else lights the screen before the run loop.
    delay(8000);                                                 // Time for a listener to attach.
    const auto l=app.recon().frame().layout(board.initialScreen);const int top=l.tabs.y+l.tabs.h;
    const skateboard::Rect step{0,top,board.initialScreen.width,board.initialScreen.height-top};
    Serial.printf("SCANBENCH,start,strip_rows=%d,channel_ms=%d\n",LOOKOUT_STRIP_ROWS,LOOKOUT_WIFI_SCAN_CHANNEL_MS);
    phase("wifi_idle",20,step);
    c5::WifiScan::start();
    phase("scanning_first_passes",20,step);
    phase("scanning",60,step);
    c5::WifiScan::pause(true);delay(6000);                                 // Long enough for the pass in hand to end.
    phase("same_rows_scan_paused",20,step);
    c5::WifiScan::pause(false);
    app.perform(skateboard::exitAction);app.perform(K::Navigate);
    Serial.println("SCANBENCH,done");
}
}
