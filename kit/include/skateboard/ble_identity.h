#pragma once
#include <cstdint>
namespace skateboard {
// Bluetooth SIG manufacturer IDs describe the advertised company, not a
// device type or a proven physical identity. Keep unknown companies unknown.
// Source: Bluetooth SIG Assigned Numbers, company identifiers (checked 2026-11-17).
// https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Assigned_Numbers/out/en/index-en.html
inline const char* bleManufacturerName(uint16_t company) {
    switch(company) {
    case 0x0006: return "MICROSOFT";
    case 0x004C: return "APPLE";
    case 0x0075: return "SAMSUNG";
    case 0x0087: return "GARMIN";
    case 0x009E: return "BOSE";
    case 0x00E0: return "GOOGLE";
    case 0x012D: return "SONY";
    case 0x05A7: return "SONOS";
    case 0x08C3: return "CHIPOLO";
    default: return nullptr;
    }
}
// A known manufacturer gives an unnamed row a useful label without inventing
// an advertised name. Detail NAME remains the advertised name or UNNAMED.
inline const char* bleRowLabel(const char* name,uint16_t company) {
    if(name && name[0])return name;
    const auto maker=bleManufacturerName(company);
    return maker?maker:"UNNAMED";
}
// Apple's own messages say what kind they are: the first byte after the company number (the
// high byte of `makerData`, as DeviceRow keeps it). That names the message, not the device:
// FIND MY is any Apple thing in offline finding, an AirTag among them. Null for one not known.
inline const char* bleAppleMessage(uint16_t makerData) {
    if(makerData==0xFFFF)return nullptr;
    if(makerData==0x1281)return "AIRTAG";                     // core::bleFindMy: what the status byte says.
    if(makerData==0x1283)return "AIRPODS";
    switch(makerData>>8) {
    case 0x02: return "IBEACON";
    case 0x05: return "APPLE AIRDROP";
    case 0x06: return "APPLE HOMEKIT";
    case 0x07: return "AIRPODS";
    case 0x08: return "HEY SIRI";
    case 0x09: case 0x0A: return "APPLE AIRPLAY";
    case 0x0B: return "APPLE WATCH";
    case 0x0C: return "APPLE HANDOFF";
    case 0x0D: case 0x0E: return "APPLE HOTSPOT";
    case 0x0F: case 0x10: return "APPLE NEARBY";
    case 0x12: return "FIND MY";
    default: return nullptr;
    }
}
// As above, and an unnamed Apple row says which of Apple's messages it sends.
inline const char* bleRowLabel(const char* name,uint16_t company,uint16_t makerData) {
    if((!name || !name[0]) && company==0x004C)if(const char* kind=bleAppleMessage(makerData))return kind;
    return bleRowLabel(name,company);
}
}
