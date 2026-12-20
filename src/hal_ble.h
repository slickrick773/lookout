#pragma once
#include <cstdint>
// What the BLE recon pages ask of the radio. Every call is an empty stub; see
// hal_wifi.h for how a product is expected to use them.
namespace lookout::hal_ble {
class Radio {
public:
    virtual ~Radio() = default;
    virtual void scan(bool /*on*/) {}             // Listen for advertising devices.
    virtual void minimumSignal(int8_t /*dbm*/) {} // Ignore anything weaker than this.
};
}
