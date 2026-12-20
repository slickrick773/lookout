#pragma once
#include <cstddef>
#include <cstdint>
// How busy each Wi-Fi channel is, as a radio that visits channels in turn can tell: frames
// heard while it was on the channel, the strongest of them, and how long it listened. A rate
// needs the time, so the time is kept beside the count. This is counting, not measuring the
// air: a frame too weak or too garbled for the radio to hand over is not here, and a channel
// nobody visited says nothing at all.
//
// Pure: no radio, no clock, no allocation. One writer adds frames (a driver's callback), one
// reader takes the tally when the writer is known to be out.
namespace skateboard::core {
struct ChannelCount {
    uint8_t channel = 0;
    uint16_t frames = 0;         // Stops at 65535.
    int8_t strongest = -128;     // dBm; -128 when no frame was heard.
    uint16_t listenedMs = 0;     // Stops at 65535.
};
class ChannelTally {
public:
    static constexpr std::size_t highest = 177;                  // The highest channel number there is in 5 GHz.
    void heard(uint8_t channel, int8_t signal) {
        if (!channel || channel > highest) return;
        if (frames_[channel] != 0xFFFF) ++frames_[channel];
        if (signal > strongest_[channel]) strongest_[channel] = signal;
    }
    void listened(uint8_t channel, uint32_t ms) {
        if (!channel || channel > highest) return;
        const uint32_t sum = listened_[channel] + ms;
        listened_[channel] = static_cast<uint16_t>(sum > 0xFFFF ? 0xFFFF : sum);
    }
    // Every channel listened to since the last take, lowest first, into `out`; the tally starts
    // again. Returns how many; channels beyond `room` are let go with the rest.
    std::size_t take(ChannelCount* out, std::size_t room) {
        std::size_t count = 0;
        for (std::size_t c = 1; c <= highest; ++c) {
            if (listened_[c] && count < room) out[count++] = {static_cast<uint8_t>(c), frames_[c], frames_[c] ? strongest_[c] : int8_t(-128), listened_[c]};
            frames_[c] = 0; listened_[c] = 0; strongest_[c] = -128;
        }
        return count;
    }
    ChannelTally() { for (auto& s : strongest_) s = -128; }
private:
    uint16_t frames_[highest + 1]{}, listened_[highest + 1]{};
    int8_t strongest_[highest + 1];
};
}
