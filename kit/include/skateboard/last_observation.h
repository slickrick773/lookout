#pragma once
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include "skateboard/core.h"
#include "skateboard/core/ble_signal.h"
namespace skateboard {
// Presentation only: no freshness cutoff or distance inference.
inline void lastHeardAge(char* out,std::size_t size,uint32_t seconds) {
    const uint32_t n=seconds<60?seconds:seconds<3600?seconds/60:seconds<86400?seconds/3600:seconds/86400;
    const char* unit=seconds<60?"s":seconds<3600?"m":seconds<86400?"h":"d";
    std::snprintf(out,size,"%lu%s",static_cast<unsigned long>(n),unit);
}
inline int lastSignalBars(int dbm) {
    if(dbm==core::unavailableBleSignal)return -1;
    return dbm<=-95?1:dbm>=-45?5:(dbm+104)/10;
}
// Signal strength is independent of the severity of a detection.
inline Role lastSignalBarRole(int dbm,bool recent) {
    if(!recent)return Role::Muted;
    return dbm>=-60?Role::Success:dbm>=-75?Role::Warning:Role::AccentHigh;
}
}
