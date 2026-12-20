#pragma once
#include <cstdint>
namespace lookout {
// With nodes enabled, allow several report opportunities on the meeting
// channel. If none supplies off-channel APs, do one local full-band pass,
// then return to the meeting channel so the nodes can reconnect.
class NodeCoverageFallback {
public:
    void start(uint32_t now) { since_ = now; waitMs_ = 15000; sweeping_ = false; }
    bool afterPass(uint32_t now, bool offChannelReport) {
        if (offChannelReport) start(now);
        else if (sweeping_) {
            start(now);
            waitMs_ = 5000; // Two ordinary node report intervals before the next local sweep.
        }
        else if (now - since_ >= waitMs_) sweeping_ = true;
        return sweeping_;
    }
private:
    uint32_t since_ = 0, waitMs_ = 15000;
    bool sweeping_ = false;
};
}
