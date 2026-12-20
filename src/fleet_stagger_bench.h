// Bench-only fleet policy. All calls are serialized by the node receive callback.
#pragma once
#include "skateboard/core/node_link.h"
#include <algorithm>
#include <array>
#include <cstdint>

namespace lookout::fleetbench {
using Plan = skateboard::core::nodelink::Plan;
using Targets = std::array<uint8_t, 2>;

class RecentHighs {
public:
    static constexpr uint32_t lifetimeMs = 15000;

    void observe(uint8_t channel, uint32_t now) {
        if (channel <= 1 || channel >= heard_.size()) return;
        heard_[channel] = now;
        known_[channel] = true;
    }

    Targets select(uint32_t now) {
        for (unsigned ch = 2; ch < known_.size(); ++ch)
            if (known_[ch] && now - heard_[ch] >= lifetimeMs) known_[ch] = false;
        for (auto& ch : selected_)
            if (!known_[ch]) ch = 0;
        // Keep fresh incumbents to avoid restarting sweeps on every report.
        for (auto& slot : selected_) {
            if (slot) continue;
            unsigned best = 0;
            for (unsigned ch = 2; ch < known_.size(); ++ch)
                if (known_[ch] && ch != selected_[0] && ch != selected_[1] &&
                    (!best || now - heard_[ch] < now - heard_[best])) best = ch;
            slot = static_cast<uint8_t>(best);
        }
        if (!selected_[0] || (selected_[1] && selected_[0] > selected_[1]))
            std::swap(selected_[0], selected_[1]);
        return selected_;
    }
private:
    std::array<uint32_t, 166> heard_{};
    std::array<bool, 166> known_{};
    Targets selected_{};
};

// Caller supplies the ordinary three-way partition and one or two selected channels.
inline void stagger(Plan& plan, size_t place, Targets targets) {
    if (!targets[0]) return;
    const auto ordinary = plan;
    unsigned others = 0;
    for (unsigned i = 0; i < ordinary.count; ++i) {
        const auto ch = ordinary.channels[i];
        if (ch != targets[0] && ch != targets[1]) ++others;
    }
    const unsigned count = others + 1 + (targets[1] != 0);
    if (count > Plan::most) return;
    plan.count = count;
    const unsigned first = place * count / 3;
    const unsigned second = (first + count / 2) % count;
    unsigned next = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (i == first) plan.channels[i] = targets[0];
        else if (targets[1] && i == second) plan.channels[i] = targets[1];
        else {
            while (ordinary.channels[next] == targets[0] || ordinary.channels[next] == targets[1]) ++next;
            plan.channels[i] = ordinary.channels[next++];
        }
    }
}
// Assign one listener to the selected channel and divide all remaining
// channels between the other two. Keep the ordinary plan on expiry.
template<size_t N>
inline void camp(Plan& plan, size_t place, uint8_t target, const uint8_t (&channels)[N]) {
    static_assert((N+1)/2 <= Plan::most);
    if (!target) return;
    plan.count = 0;
    if (place == 0) {
        plan.channels[plan.count++] = target;
        return;
    }
    size_t index = 0;
    for (auto channel : channels) {
        if (channel == target) continue;
        if (index % 2 == place - 1) plan.channels[plan.count++] = channel;
        ++index;
    }
}

}
