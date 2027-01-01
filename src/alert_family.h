#pragma once
#include <cstdint>
#include <cstring>
// The families an alert belongs to, each of which the settings page can turn off. A product's
// firmware says which family each entry of its watchlist is in; an entry in no family is
// always told.
namespace lookout::family {
enum : uint8_t {Other=0,Cameras=1,Trackers=2,Drones=3,Vehicles=4,Toys=5,Gear=6};
// For the Bluetooth and name entries, whose labels Lookout writes itself.
inline uint8_t ofLabel(const char* label) {
    auto is=[&](const char* word){return !std::strcmp(label,word);};
    if(is("BODY CAM") || is("AXON GEAR") || is("CAM GLASSES") || is("SMART GLASSES") || is("FLOCK NAME") || is("FLOCK BATTERY") || is("FLOCK WI-FI") || is("CAMERA") || is("DASH CAM") || is("SPY CAMERA") || is("MOTIVE") || is("ACTION CAM"))return Cameras;
    if(is("FIND MY TAG") || is("AIRTAG") || is("AIRPODS") || is("APPLE DEVICE") || is("FIND HUB TAG") || is("TILE") || is("SMARTTAG") || is("TRACKER"))return Trackers;
    if(is("DRONE ID") || is("DRONE") || is("DJI GEAR"))return Drones;
    if(is("KARR ALARM"))return Vehicles;
    if(is("ADULT TOY"))return Toys;
    // Radios and tools: what an officer carries that is not a camera, and what a hobbyist does.
    if(is("FLIPPER") || is("PINEAPPLE") || is("PWNAGOTCHI") || is("DEAUTH FLOOD") || is("EVIL TWIN") || is("SKIMMER?") || is("MESHTASTIC") || is("MESHCORE") || is("WARDRIVE RIG") || is("GUNSHOT SENSOR") || is("BLE SERIAL") || is("BT SERIAL") || is("RADIO") || is("RECORDER"))return Gear;
    return Other;
}
// What the maker behind an address entry makes, from the category its source file gives it.
// An alert's row says it, since such an entry's label is the maker's name and not the kind.
// The generated list carries one of these for each entry (tools/watchlist_from_csv.py).
enum : uint8_t {NoKind=0,PlateReader,BodyCam,Camera,DashCam,ActionCam,Drone,Vehicle,Radio,Radar,Lightbar,Sensor,Train,Medical,kindCount};
inline const char* kindWord(uint8_t kind) {
    static const char* const words[kindCount]={"","PLATE READER","BODY CAM","CAMERA","DASH CAM","ACTION CAM","DRONE","VEHICLE","RADIO","RADAR","LIGHTBAR","SENSOR","TRAIN GEAR","MEDICAL GEAR"};
    return kind<kindCount?words[kind]:"";
}
}
