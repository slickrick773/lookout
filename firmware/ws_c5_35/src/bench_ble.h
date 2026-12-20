// Bench code, kept out of the product's file. Included by main.cpp at one place, only when
// its build flag is given, and written against main.cpp's own statics.
// -DLOOKOUT_BLE_BENCH: how much Bluetooth the one radio hears. Every advertisement is counted,
// not one for each device, through four ways of listening in turn, ten passes each (twenty with -DLOOKOUT_BLE_BENCH_SWEEP_ONLY, the first two ways only): as shipped
// beside the Wi-Fi sweep; the whole interval beside the sweep; then both again with the sweep
// stopped. Counts only.
namespace blebench {
static void after(const c5::BlePassReport& r) {
    static uint32_t passes=0;
#ifdef LOOKOUT_BLE_BENCH_SWEEP_ONLY
    // The two ways beside the sweep only, twenty passes each: for what the sweep loses.
    static const struct {uint16_t window;bool wifi;} ways[]={{128,true},{256,true},{128,true},{256,true}};
    static constexpr uint32_t each=20;
#else
    static const struct {uint16_t window;bool wifi;} ways[]={{128,true},{256,true},{128,false},{256,false}};
    static constexpr uint32_t each=10;
#endif
    const size_t way=(passes/each)%4;
    Serial.printf("BLEBENCH,way=%u,window=%u,wifi=%d,reports=%lu,devices=%u\n",static_cast<unsigned>(way),ways[way].window,ways[way].wifi,
                  static_cast<unsigned long>(r.reportsAdmitted),r.kept);
    ++passes;
    const auto& next=ways[(passes/each)%4];
    c5::BleScanConfig config;
    config.active=LOOKOUT_BLE_SCAN_ACTIVE;config.seconds=LOOKOUT_BLE_SCAN_SECONDS;config.window=next.window;config.everyReport=true;
    c5::BleScan::configure(config);c5::WifiScan::pause(!next.wifi);
}
}
