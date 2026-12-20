#pragma once
#include <cstdint>
namespace skateboard::core {
// Bluetooth GAP's explicit unavailable-RSSI value, not a measured strength.
inline constexpr int8_t unavailableBleSignal=127;
inline constexpr bool bleSignalAvailable(int8_t signal) {return signal!=unavailableBleSignal;}
}
