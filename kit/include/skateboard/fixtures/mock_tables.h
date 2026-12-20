#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
// Test fixture: static tables of made-up networks, clients, probes and BLE
// devices, and a few functions that make the readings wander with time so a
// page has something to redraw. Nothing here was received from a radio. For
// desk tests, previews and demonstrations; a product's own build shows none of
// it.
namespace skateboard::fixture {
struct Network {
    const char* name;            // Empty: the network hides its name.
    uint8_t bssid[6];
    const char* vendor;
    const char* security;        // "OPEN" marks an unprotected network.
    uint8_t channel, widthMhz;
    int8_t signal;               // dBm.
    uint16_t firstMinutes, timesSeen;
};
struct Client {
    uint8_t address[6];
    const char* vendor;
    int8_t network;              // Index into networks, or -1: not connected to one.
    int8_t signal;
    uint16_t packets;
};
struct Probe {
    uint8_t client;              // Index into clients.
    const char* asked;           // Empty: asking for any network.
    int8_t signal;
    uint16_t count;
};
struct Device {
    const char* name;            // Empty: the device does not advertise a name.
    uint8_t address[6];
    bool randomAddress;
    const char* vendor;
    const char* type;
    const char* services;
    int8_t signal;
    uint16_t firstMinutes;
};

inline constexpr std::array<Network,12> networks{{
    {"NET 01",   {0x02,0x00,0x5E,0x10,0x25,0x5B},"ALPHA","WPA2", 6,20,-41, 2,96},
    {"NET 02",   {0x02,0x00,0x5E,0x11,0x4A,0xB6},"BRAVO","WPA3",36,80,-47, 2,90},
    {"GUEST",    {0x02,0x00,0x5E,0x12,0x6F,0x11},"ALPHA","OPEN", 1,20,-52, 3,71},
    {"NET 04",   {0x02,0x00,0x5E,0x13,0x94,0x6C},"CORAL","WPA2",11,40,-55, 3,64},
    {"",         {0x02,0x00,0x5E,0x14,0xB9,0xC7},"BRAVO","WPA2",44,40,-58, 5,52},
    {"GARAGE", {0x02,0x00,0x5E,0x15,0xDE,0x22},"DELTA","WPA2", 6,20,-61, 6,47},
    {"NET 07",   {0x02,0x00,0x5E,0x16,0x03,0x7D},"ALPHA","WPA3",149,80,-64, 8,40},
    {"CAFE",     {0x02,0x00,0x5E,0x17,0x28,0xD8},"CORAL","OPEN",11,20,-69, 9,33},
    {"NET 09",   {0x02,0x00,0x5E,0x18,0x4D,0x33},"DELTA","WPA2", 1,20,-73,11,21},
    {"",         {0x02,0x00,0x5E,0x19,0x72,0x8E},"BRAVO","WPA2",157,80,-77,14,15},
    {"NET 11",   {0x02,0x00,0x5E,0x1A,0x97,0xE9},"ALPHA","WPA2", 6,20,-82,17, 9},
    {"PRINTER",  {0x02,0x00,0x5E,0x1B,0xBC,0x44},"CORAL","OPEN",48,20,-88,21, 4},
}};
inline constexpr std::array<Client,10> clients{{
    {{0x02,0x00,0xC1,0x31,0x0A,0x4F},"EMBER", 0,-44,812},
    {{0x02,0x00,0xC1,0x32,0x2B,0x90},"FLINT", 0,-51,640},
    {{0x02,0x00,0xC1,0x33,0x4C,0xD1},"EMBER", 1,-53,455},
    {{0x02,0x00,0xC1,0x34,0x6D,0x12},"GROVE", 2,-57,301},
    {{0x02,0x00,0xC1,0x35,0x8E,0x53},"FLINT", 3,-60,274},
    {{0x02,0x00,0xC1,0x36,0xAF,0x94},"EMBER", 0,-63,150},
    {{0x02,0x00,0xC1,0x37,0xD0,0xD5},"GROVE",-1,-66, 88},
    {{0x02,0x00,0xC1,0x38,0xF1,0x16},"FLINT", 5,-71, 61},
    {{0x02,0x00,0xC1,0x39,0x12,0x57},"EMBER",-1,-76, 23},
    {{0x02,0x00,0xC1,0x3A,0x33,0x98},"GROVE", 1,-84,  7},
}};
inline constexpr std::array<Probe,8> probes{{
    {6,"HOME",    -66,14}, {6,"NET 21",  -66, 9}, {8,"",        -76,22}, {3,"OFFICE",  -57, 5},
    {8,"HOTEL",   -76, 3}, {1,"NET 22",  -51, 2}, {9,"",        -84, 6}, {4,"AIRPORT", -60, 1},
}};
inline constexpr std::array<Device,12> devices{{
    {"WATCH 01", {0x02,0x00,0xB1,0x51,0x1C,0x2D},true, "HARBOR","WATCH", "HEART RATE",-43, 1},
    {"BUDS 02",  {0x02,0x00,0xB1,0x52,0x3D,0x6E},false,"JUNO","AUDIO", "AUDIO",     -48, 1},
    {"",         {0x02,0x00,0xB1,0x53,0x5E,0xAF},true, "UNKNOWN", "OTHER","NONE",     -52, 2},
    {"TAG 04",   {0x02,0x00,0xB1,0x54,0x7F,0xF0},true, "KITE","TAG",   "FIND ME",   -56, 4},
    {"PHONE 05", {0x02,0x00,0xB1,0x55,0xA0,0x31},true, "HARBOR","PHONE", "BATTERY",   -59, 4},
    {"",         {0x02,0x00,0xB1,0x56,0xC1,0x72},true, "UNKNOWN", "BEACON","NONE",      -63, 6},
    {"TEMP 07",{0x02,0x00,0xB1,0x57,0xE2,0xB3},false,"LARK","SENSOR","TEMPERATURE",-67,7},
    {"TAG 08",   {0x02,0x00,0xB1,0x58,0x03,0xF4},true, "KITE","TAG",   "FIND ME",   -70, 9},
    {"",         {0x02,0x00,0xB1,0x59,0x24,0x35},true, "UNKNOWN", "OTHER","NONE",     -74,10},
    {"LOCK 10",  {0x02,0x00,0xB1,0x5A,0x45,0x76},false,"LARK","LOCK",  "BATTERY",   -79,12},
    {"TV 11",    {0x02,0x00,0xB1,0x5B,0x66,0xB7},false,"JUNO","AUDIO", "AUDIO",     -83,15},
    {"",         {0x02,0x00,0xB1,0x5C,0x87,0xF8},true, "UNKNOWN", "BEACON","NONE",      -89,19},
}};
// `beat` counts two-second steps since start; `item` keeps things out of step.
inline int wander(uint32_t beat,std::size_t item) {
    const int phase=static_cast<int>((beat+item*3)%8);
    return (phase<4?phase:8-phase)*2-4;                         // -4 .. +4
}
inline int signalNow(int8_t base,uint32_t beat,std::size_t item) {return base+wander(beat,item);}
// Seconds since something was last heard: strong things are fresh, weak ones lag.
inline unsigned secondsSince(int8_t base,uint32_t beat,std::size_t item) {
    return base>-70?static_cast<unsigned>((beat+item)%4):static_cast<unsigned>((-70-base)*3+(beat+item)%6);
}
// Percent of time a channel is busy. `index` is the position in lowChannels or highChannels.
inline int busy(bool high,std::size_t index,uint32_t beat) {
    const int base=high?static_cast<int>(12+index*29%40):index==0 || index==5 || index==10?62:static_cast<int>(10+index*7%18);
    return base+static_cast<int>((beat+index)%4)*6;
}
}
