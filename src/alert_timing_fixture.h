#pragma once
// What the alert-timing bench waits for (LOOKOUT_ALERT_TIMING_BENCH; no product build holds
// this). The synthetic transmitter's networks under the one label, by address and name. They
// must be on the list as entries that are told, or the bench waits for ever: the desk check
// beside the list tries each of these against it.
#include <cstdint>
#include <cstring>
namespace lookout::alerttiming {
inline constexpr char label[]="SAMSARA";
struct Fixture {uint8_t address[6];const char* name;};
inline constexpr Fixture fixtures[]={
    {{0x28,0xea,0x5b,0x00,0x0b,0x09},"SYNTH V09"},
    {{0xc0,0xd3,0x91,0xe0,0x0b,0x12},"SYNTH V18"},
    {{0xfc,0xdb,0x21,0x00,0x0b,0x15},"SYNTH V21"},
};
inline bool fixture(const uint8_t* address,const char* name) {
    for(const auto& one:fixtures)if(!std::memcmp(address,one.address,6) && !std::strcmp(name,one.name))return true;
    return false;
}
}
