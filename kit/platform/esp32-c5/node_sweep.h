#pragma once
#include <cstddef>
#include <cstdint>

namespace skateboard::platform::esp32c5 {
// Counts a completed plan only when each channel scan and AP retrieval succeeded.
// Receiving a different assignment discards the partial cycle.
struct NodeSweep {
    size_t next = 0;
    uint32_t completed = 0, successfulChannels = 0, failedChannels = 0;
    void restartPlan() { next = 0; complete_ = true; }
    void record(bool success, size_t channelCount) {
        if (success) ++successfulChannels;
        else { ++failedChannels; complete_ = false; }
        if (++next == channelCount) {
            if (complete_) ++completed;
            restartPlan();
        }
    }
private:
    bool complete_ = true;
};
}
