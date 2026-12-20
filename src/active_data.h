#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
// Mock data for the ACTIVE task-runner UI: a static node cache to pick targets
// from, and a few functions that make the run's counters climb so the Run and
// Result screens have something to show. Nothing here was received from a
// radio. A product replaces the cache with its own and does the work behind
// active_task_ops_t.
namespace lookout::active {

// The generic tools the ACTIVE tab offers. A product supplies its own names
// and decides what each one means; the UI only gathers the choice.
inline constexpr std::array<const char*,3> tools{{"TOOL 1","TOOL 2","TOOL 3"}};

struct Node {
    const char* name;
    uint8_t id[3];
    int8_t signal;       // dBm, for showing which targets are near.
};
// The node cache the pick list is bound to.
inline constexpr std::array<Node,8> nodes{{
    {"NODE 01",{0x4F,0x2A,0x91},-41},
    {"NODE 02",{0x66,0x63,0xF6},-47},
    {"NODE 03",{0x7D,0x9C,0x5B},-52},
    {"NODE 04",{0x94,0xD5,0xC0},-58},
    {"NODE 05",{0xAB,0x0E,0x25},-63},
    {"NODE 06",{0xC2,0x47,0x8A},-69},
    {"NODE 07",{0xD9,0x80,0xEF},-74},
    {"NODE 08",{0xF0,0xB9,0x54},-82},
}};

// The run's mock progress. `elapsed` is whole seconds since it began; the
// frame counter climbs faster when the interval is shorter.
inline uint32_t frames(uint32_t elapsed,uint16_t intervalMs) {
    const uint32_t perSecond=1000u/(intervalMs<50?50:intervalMs);
    return elapsed*(perSecond?perSecond:1);
}
inline uint32_t bytesFor(uint32_t frameCount) { return frameCount*74u; }
}
