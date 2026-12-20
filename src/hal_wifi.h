#pragma once
#include <cstdint>
// What the Wi-Fi recon pages ask of the radio. Every call is an empty stub:
// the pages call them at the right moments and nothing happens. A product
// derives from Radio and does the work; results come back through the data
// the pages are bound to, not through these calls.
namespace lookout::hal_wifi {
enum class Bands : uint8_t { Both, Low, High }; // Low is 2.4 GHz, High is 5 GHz.
class Radio {
public:
    virtual ~Radio() = default;
    virtual void scan(bool /*on*/) {}                         // Listen for networks, clients and probes.
    virtual void bands(Bands /*bands*/) {}                    // Which bands the scan covers.
    virtual void survey(bool /*on*/) {}                       // Per-channel activity for the analyzer and waterfall.
    virtual void capture(bool /*on*/, uint8_t /*channel*/) {} // Save received packets to a file. Channel 0 hops.
};
}
