// Bench code, kept out of the product's file. Included by main.cpp at one place, only when
// its build flag is given, and written against main.cpp's own statics.
// -DLOOKOUT_WATCH_TEST: nothing on the watchlist is in range at a desk, so after the third pass
// of each scan the strongest network's maker, and the maker number of the strongest BLE device
// that advertises one, are listed as TEST. The strongest network at a desk is the desk's own.
namespace watchtest {
// Both test entries are listed from the start, matching nothing: a network prefix with the
// group bit set, which no access point has, and a maker number nobody is assigned with a name
// nothing advertises. The Wi-Fi one is a high alert and the Bluetooth one a medium, so both
// sounds are heard.
static void begin() {
    auto& wifi=watchEntries[watchShipped];
    wifi.prefix[0]=wifi.prefix[1]=wifi.prefix[2]=0xFF;strcpy(wifi.label,"TEST HIGH");wifi.bits=24;wifi.tier=lookout::recon::watchAlert;
    watchlist.count=watchShipped+1;
    auto& ble=bleWatchEntries[bleShipped];
    ble.company=0xFFFE;ble.nameStarts[0]=0;strcpy(ble.label,"TEST MEDIUM");ble.tier=lookout::recon::watchWarn;
    watchlist.bleCount=bleShipped+1;
}
static void networks(lookout::NetworkTracker::Sighting* heard,size_t kept,uint32_t passes) {
    // The slot is on the list from the start (begin(), below) with a prefix no network has, so
    // that filling it in does not move the numbers of rows already marked.
    static bool planted=false;
    if(passes==3 && kept && !planted) {
        size_t strongest=0;for(size_t i=1;i<kept;++i)if(heard[i].signal>heard[strongest].signal)strongest=i;
        memcpy(watchEntries[watchShipped].prefix,heard[strongest].bssid,3);
        planted=true;
    }
}
static void ble(lookout::DeviceTracker::Sighting* heard,size_t kept,uint32_t passes) {
    static bool planted=false;
    if(passes==3 && !planted) {
        size_t strongest=kept;
        for(size_t i=0;i<kept;++i)if(heard[i].company!=lookout::recon::noCompany && (strongest==kept || heard[i].signal>heard[strongest].signal))strongest=i;
        if(strongest!=kept) {
            bleWatchEntries[bleShipped].company=heard[strongest].company;
            planted=true;
        }
    }
}
}
